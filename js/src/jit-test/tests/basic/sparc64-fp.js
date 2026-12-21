/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Observe the sign of zero, ties, NaN boxing and the signed int32 boundaries
// after the arithmetic has become hot.
const clamped = new Uint8ClampedArray(1);
function checkNumber(x, floor, ceil, trunc, round, even) {
  assertEq(Math.floor(x), floor);
  assertEq(Math.ceil(x), ceil);
  assertEq(Math.trunc(x), trunc);
  assertEq(Math.round(x), round);
  clamped[0] = x;
  assertEq(clamped[0], even);
}

function nanPair(x) {
  let v = x - x;
  return {x: v, a: [v, -v, Math.fround(v)]};
}
function signedZero(a, b) {
  assertEq(Math.min(a, b), -0);
  assertEq(Math.max(a, b), 0);
  assertEq(Math.min(Math.fround(a), Math.fround(b)), -0);
  assertEq(Math.max(Math.fround(a), Math.fround(b)), 0);
}
for (let i = 0; i < 2000; i++) {
  signedZero(-0, 0);
  signedZero(0, -0);
  checkNumber(0.5, 0, 1, 0, 1, 0);
  checkNumber(-0.5, -1, -0, -0, -0, 0);
  checkNumber(-0, -0, -0, -0, -0, 0);
  checkNumber(1.5, 1, 2, 1, 2, 2);
  checkNumber(2.5, 2, 3, 2, 3, 2);
  checkNumber(-3.75, -4, -3, -3, -4, 0);
  checkNumber(4294967295.5, 4294967295, 4294967296, 4294967295, 4294967296, 255);
  checkNumber(-2147483648, -2147483648, -2147483648, -2147483648, -2147483648, 0);
  let o = nanPair(Infinity);
  assertEq(o.x, NaN);
  assertEq(o.a[0], NaN);
  assertEq(o.a[1], NaN);
  assertEq(o.a[2], NaN);
}
checkNumber(NaN, NaN, NaN, NaN, NaN, 0);
checkNumber(Infinity, Infinity, Infinity, Infinity, Infinity, 255);
