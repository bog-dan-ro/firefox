/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Exercise C++ entry, argument rectification, OSR, and a return through an IC.
function outer(a, b, c) {
  function inner(x, y, z) {
    return [x, y, z];
  }
  return inner(a + b, arguments.length, c);
}

function check(a) {
  assertEq(a.length, 3);
  assertEq(a[0], 42);
  assertEq(a[1], 2);
  assertEq(a[2], undefined);
}

for (let i = 0; i < 4000; i++) {
  check(outer(40, 2));
}
assertEq(outer.length, 3);
assertEq(outer.name, 'outer');
assertEq(outer.call(null, 37, 5, 6, 8)[2], 6);

function Point(x, y) {
  this.x = x;
  this.y = y;
}
function sum(p) {
  return p.x + p.y;
}
function nested(p, k) {
  let result;
  try {
    result = sum(p);
    if (k) throw result;
  } catch (e) {
    return e + 1;
  } finally {
    p.y += 1;
  }
  return result;
}
let p = new Point(2, 0);
for (let i = 0; i < 5000; i++) {
  assertEq(nested(p, i & 1), i + 2 + (i & 1));
}
p.x = 2.5;
assertEq(nested(p, false), 5002.5);
Object.defineProperty(p, "x", {get() { return 11; }});
assertEq(nested(p, true), 5013);

function* pairs() {
  for (let i = 0; i < 100; i++) yield [i, 1.25, -2130706431];
}
let n = 0;
for (let pair of pairs()) {
  assertEq(pair[0], n++);
  assertEq(pair[1], 1.25);
  assertEq(pair[2], -2130706431);
}
assertEq(n, 100);
