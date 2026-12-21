// Linear memory is little-endian even on a big-endian host. Check the
// representation separately from round trips through the same load path.
const memory = new WebAssembly.Memory({initial: 1});
const bytes = new Uint8Array(memory.buffer);
const expected = new DataView(new ArrayBuffer(8));

for (let [type, setter, value] of [
    ["i32", "setInt32", -0x1234567],
    ["i64", "setBigInt64", -0x123456789abcdefn],
    ["f32", "setFloat32", -71.25],
    ["f64", "setFloat64", Math.PI],
]) {
    let {read, write} = wasmEvalText(`(module
        (import "" "m" (memory 1))
        (func (export "read") (param i32) (result ${type})
            local.get 0 ${type}.load offset=3)
        (func (export "write") (param i32 ${type})
            local.get 0 local.get 1 ${type}.store offset=3))`,
        {"": {m: memory}}).exports;
    let width = type.endsWith("32") ? 4 : 8;
    expected[setter](0, value, true);
    for (let i = 0; i < width; i++) {
        let addr = 8 + i;
        bytes.fill(0xa5, 0, 32);
        write(addr - 3, value);
        assertEq(bytes[addr - 1], 0xa5);
        for (let j = 0; j < width; j++) {
            assertEq(bytes[addr + j], expected.getUint8(j));
        }
        assertEq(bytes[addr + width], 0xa5);
        assertEq(read(addr - 3), value);
    }

    // The aligned last element is valid. Every following misaligned
    // store must trap without committing the leading bytes in the page.
    let last = bytes.length - width;
    write(last - 3, value);
    assertEq(read(last - 3), value);
    for (let i = 1; i <= width; i++) {
        let p = last + i - 3;
        assertThrowsInstanceOf(() => write(p, value), WebAssembly.RuntimeError);
        assertThrowsInstanceOf(() => read(p), WebAssembly.RuntimeError);
        assertEq(read(last - 3), value);
    }
}

const halves = wasmEvalText(`(module
    (import "" "m" (memory 1))
    (func (export "readS") (param i32) (result i32) local.get 0 i32.load16_s)
    (func (export "readU") (param i32) (result i64) local.get 0 i64.load16_u)
    (func (export "write") (param i32) local.get 0 i32.const 0x8123 i32.store16))`,
    {"": {m: memory}}).exports;
for (let p = 0; p < 2; p++) {
    halves.write(p);
    assertEq(bytes[p], 0x23);
    assertEq(bytes[p + 1], 0x81);
    assertEq(halves.readS(p), 0x8123 - 0x10000);
    assertEq(halves.readU(p), 0x8123n);
}
