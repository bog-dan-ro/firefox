/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */


function sum(a, n) {
  let total = 0;
  for (let i = 0; i < n; ++i) {
    total += a[i];
  }
  return total;
}

function checkArray(Type, val) {
  let a = new Type(10000);
  a.fill(val);
  let expected = 10000 * a[0];
  assertEq(sum(a, 10000), expected);
  assertEq(sum(a, 10001), NaN);
}

for (let Type of [Int8Array, Uint8Array, Uint8ClampedArray, Int16Array,
                  Uint16Array, Int32Array, Uint32Array, Array]) {
  checkArray(Type, 37);
  checkArray(Type, -42);
}
for (let Type of [Float32Array, Float64Array]) {
  checkArray(Type, 1.125);
  checkArray(Type, -0.5);
  checkArray(Type, NaN);
}
function dense(a) {
  let result = 0;
  for (let i = 0; i < a.length; i++) {
    result += a[i];
  }
  return result;
}
let a = new Array(5000).fill(1);
assertEq(dense(a), 5000);
let got = 0;
delete a[4000];
Object.setPrototypeOf(a, {get 4000() { ++got; return 100; }});
assertEq(dense(a), 5099);
assertEq(got, 1);

function elem(a, i) {
  return a[i];
}
let b = new Uint16Array(32).fill(20);
for (let i = 0; i < 500; ++i) {
  assertEq(elem(b, i & 31), 20);
}
assertEq(elem(b, -1), undefined);
assertEq(elem(new Int16Array([-17]), 0), -17);
detachArrayBuffer(b.buffer);
assertEq(elem(b, 0), undefined);
