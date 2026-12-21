/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */


// Check both native ASI transfers and cases that must use the builtin.
let buf = new ArrayBuffer(32);
let bytes = new Uint8Array(buf);
let view = new DataView(buf);
for (let i = 0; i < 250; i++) {
  view.setUint16(0, -2, true);
  assertEq(view.getInt16(0, true), -2);
  assertEq(view.getUint16(0, true), 65534);
  assertEq(view.getUint16(0, false), 0xfeff);
  assertEq(bytes[0], 0xfe);
  assertEq(bytes[1], 0xff);
  view.setInt32(4, -0x1234567, true);
  assertEq(view.getInt32(4, true), -0x1234567);
  assertEq(view.getUint32(4, true), 0xfedcba99);
  assertEq(bytes[4], 0x99);
  assertEq(bytes[7], 0xfe);
  let x = i % 2 ? -0 : 1.5;
  view.setFloat64(8, x, true);
  assertEq(view.getFloat64(8, true), x);
  assertEq(bytes[15], i % 2 ? 0x80 : 0x3f);
}
view.setFloat64(1, -3.25, true);
assertEq(view.getFloat64(1, true), -3.25);
let odd = new DataView(buf, 1, 24);
odd.setUint32(3, 0x01234567, true);
assertEq(odd.getInt32(3, true), 0x01234567);
assertEq(odd.getUint32(3), 0x67452301);
odd.setInt16(0, -5, true);
assertEq(odd.getInt16(0, true), -5);
view.setFloat64(16, NaN, true);
assertEq(view.getFloat64(16, true), NaN);
for (let index of [-1, 29, 0x7fffffff]) {
  let threw = false;
  try {
    view.setInt32(index, 42, true);
  } catch (e) {
    threw = e instanceof RangeError;
  }
  assertEq(threw, true);
}
let converted = 0;
view.setUint32(24, {valueOf() { converted++; return 17; }}, true);
assertEq(converted, 1);
assertEq(view.getUint32(24, true), 17);
view.getUint32 = function() { return 73; };
assertEq(view.getUint32(24, true), 73);
detachArrayBuffer(buf);
let detached = false;
try {
  view.getUint16(0, true);
} catch (e) {
  detached = e instanceof TypeError;
}
assertEq(detached, true);
