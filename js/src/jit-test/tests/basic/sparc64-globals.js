/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */


let slotValue = 2;
var anotherValue = 7;
globalThis.slotName = 1;
let reads = 0;
for (let i = 0; i < 1000; i++) {
  if (i === 150) {
    gc();
    slotName = 2;
    slotValue = 22;
    anotherValue = 17;
  }
  if (i === 300) {
    Object.defineProperty(globalThis, "slotName", {
      configurable: true, get() { ++reads; return 3; }
    });
  }
  if (i === 450) {
    delete globalThis.slotName;
    let absent = false;
    try {
      void slotName;
    } catch (e) {
      absent = e instanceof ReferenceError;
    }
    assertEq(absent, true);
    globalThis.replacement = 97;
    globalThis.slotName = 4;
  }
  if (i === 600) {
    evaluate("let slotName = 5;");
  }
  assertEq(slotName, Math.min(1 + Math.floor(i / 150), 5));
  assertEq(anotherValue, i < 150 ? 7 : 17);
  assertEq(slotValue, i < 150 ? 2 : 22);
}
assertEq(reads, 150);
assertEq(globalThis.slotName, 4);

let cross = newGlobal({sameCompartmentAs: this});
cross.slotName = 61;
let getCross = cross.evaluate("(function() { return slotName; })");
for (let i = 0; i < 200; ++i) {
  assertEq(getCross(), 61);
  assertEq(slotName, 5);
}

for (let i = 0; i < 500; ++i) {
  assertEq(Math.abs(-i), i);
  assertEq(Math.sqrt(i * i), i);
  assertEq(Math.fround(i + 0.125), i + 0.125);
}
assertEq(Math.abs(-0), 0);
assertEq(Math.abs(-2147483648), 2147483648);
assertEq(Math.abs(NaN), NaN);
assertEq(Math.sqrt(-1), NaN);
assertEq(Math.sqrt(-0), -0);
assertEq(Math.fround(16777217), 16777216);
assertEq(Math.fround(-0), -0);
assertEq(Math.fround(Infinity), Infinity);
let conversions = 0;
assertEq(Math.sqrt({valueOf() { conversions++; return 36; }}), 6);
assertEq(conversions, 1);
const savedAbs = Math.abs;
Math.abs = function() { return 73; };
assertEq(Math.abs(-1), 73);
Math.abs = savedAbs;
