// |jit-test| skip-if: !this.SharedArrayBuffer

// Check every byte lane, including the unchanged neighbours in each CAS word.
// Build the expected bytes with host-order views on a separate buffer.
for (let Type of [Uint8Array, Int8Array, Uint16Array, Int16Array,
                  Uint32Array, Int32Array]) {
  let shared = new SharedArrayBuffer(16);
  let bytes = new Uint8Array(shared);
  let reference = new Uint8Array(bytes.length);
  let view = new Type(shared);
  let expected = new Type(reference.buffer);
  for (let i = 0; i < bytes.length; i++) {
    reference[i] = bytes[i] = 0x11 * i;
  }

  function check() {
    for (let j = 0; j < bytes.length; j++) {
      assertEq(bytes[j], reference[j]);
    }
  }
  for (let i = 0; i < view.length; i++) {
    let old = expected[i];
    let value = 0x88995566;
    assertEq(Atomics.compareExchange(view, i, old ^ 1, value), old);
    check();
    assertEq(Atomics.compareExchange(view, i, old, value), old);
    expected[i] = value;
    check();
    assertEq(Atomics.add(view, i, -0x5678), expected[i]);
    expected[i] -= 0x5678;
    check();
    assertEq(Atomics.xor(view, i, -1), expected[i]);
    expected[i] ^= -1;
    check();
    assertEq(Atomics.exchange(view, i, old), expected[i]);
    expected[i] = old;
    check();
  }
}

for (let Type of [BigInt64Array, BigUint64Array]) {
  let a = new Type(new SharedArrayBuffer(16));
  let n = 0x1234fedc56789abcn;
  Atomics.store(a, 0, n);
  assertEq(Atomics.compareExchange(a, 0, n, 4n), n);
  assertEq(Atomics.add(a, 0, n), 4n);
  assertEq(Atomics.load(a, 0), n + 4n);
  assertEq(Atomics.load(a, 1), 0n);
}

// A word-sized CAS used for either subword must retry when the other
// thread updates a neighbouring lane. Check both the old and final values.
if (helperThreadCount() > 0) {
  const count = 30001;
  const shared = new SharedArrayBuffer(16);
  const bytes = new Uint8Array(shared);
  const halves = new Uint16Array(shared);
  const flags = new Int32Array(shared, 4);
  bytes[0] = 0xa5;
  setSharedObject(shared);
  evalInWorker(`
    const shared = getSharedObject();
    const bytes = new Uint8Array(shared);
    const flags = new Int32Array(shared, 4);
    Atomics.store(flags, 0, 1);
    Atomics.notify(flags, 0);
    Atomics.wait(flags, 1, 0, 30000);
    let ok = true;
    for (let i = 0; i < ${count}; i++) {
      if (Atomics.add(bytes, 1, 1) !== (i & 255)) {
        ok = false;
      }
    }
    Atomics.store(flags, 2, ok ? 1 : -1);
    Atomics.notify(flags, 2);
  `);
  Atomics.wait(flags, 0, 0, 30000);
  assertEq(Atomics.load(flags, 0), 1);
  Atomics.store(flags, 1, 1);
  Atomics.notify(flags, 1);
  for (let i = 0; i < count; i++) {
    assertEq(Atomics.compareExchange(halves, 1, i, i + 1), i);
  }
  Atomics.wait(flags, 2, 0, 30000);
  assertEq(Atomics.load(flags, 2), 1);
  setSharedObject(null);
  assertEq(bytes[0], 0xa5);
  assertEq(bytes[1], count & 255);
  assertEq(halves[1], count);
}
