/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

function accumulate(n) {
  let sum = 0;
  for (let i = 0; i < n; i++) {
    sum += i & 7;
  }
  return sum;
}

for (let n of [0, 127, 128, 129, 4223, 4224, 4225, 200000]) {
  let tail = n % 8;
  assertEq(accumulate(n), Math.floor(n / 8) * 28 + tail * (tail - 1) / 2);
}

function partialIteration(n) {
  let x = 2147483400, y = 0;
  while (n > 0) {
    n--;
    y += 2;
    x++;
  }
  return [x, y, n].join();
}
assertEq(partialIteration(1000), "2147484400,2000,0");

function shifts(n) {
  let x = 0x7fffa5a5, y = -1;
  while (n !== 0) {
    x = (x << n) ^ (x >>> 9);
    y = (y >> 1) ^ ~x;
    n--;
  }
  return x ^ y;
}
function referenceShifts(n) {
  let x = 0x7fffa5a5, y = -1;
  while (n !== 0) {
    x = (x << Math.floor(n)) ^ (x >>> 9);
    y = (y >> 1) ^ ~x;
    n--;
  }
  return x ^ y;
}
assertEq(shifts(10003), referenceShifts(10003));

function multiply(n) {
  let x = 0;
  while (n >= 0) {
    x = n * -3;
    n--;
  }
  return x;
}
assertEq(multiply(500), -0);

function product(n) {
  let x = 0;
  for (let i = 1; i <= n; i++) {
    x = i * 10000000;
  }
  return x;
}
assertEq(product(1000), 10000000000);

function guard(n, limit) {
  let i = 0;
  while (i < n) {
    i++;
    if (i > limit) {
      break;
    }
  }
  return i;
}
assertEq(guard(5000, 4000), 4001);

function alias(n) {
  let a = arguments;
  while (n > 0) {
    n--;
  }
  return a[0];
}
assertEq(alias(500), 0);

function sideEffects(n, obj) {
  let sum = 0;
  for (let i = 0; i < n; i++) {
    sum += obj.x;
  }
  return sum;
}
let count = 0;
assertEq(sideEffects(500, { get x() { return ++count; } }), 125250);
assertEq(count, 500);

function floating(n, x) {
  let s = 0.125;
  for (let i = 0; i < n; i++) {
    s += i * x + 0.5;
    s -= 0.25;
  }
  return s;
}
assertEq(floating(10000, 0.5), 25000000.125);
assertEq(floating(10000, -0.5), -24994999.875);
assertEq(floating(10000, NaN), NaN);

function divide(n, x) {
  let result = 1.5;
  for (let i = 0; i < n; i++) {
    result = x / (n - i - 1);
  }
  return result;
}
assertEq(divide(1000, 0), NaN);
assertEq(divide(1000, -0.25), -Infinity);

function mixedCompare(x, n) {
  let count = 0;
  while (x <= n) {
    x += 0.25;
    count++;
  }
  return count;
}
assertEq(mixedCompare(0.125, 1000), 4000);

function truthyDouble(x) {
  let n = 0;
  while (x) {
    x -= 0.125;
    n++;
  }
  return n;
}
assertEq(truthyDouble(1024), 8192);
assertEq(truthyDouble(-0), 0);
assertEq(truthyDouble(NaN), 0);

function readSlot(p, n) {
  let total = 0;
  for (let i = 0; i < n; i++) {
    if (i === 500) {
      gc();
    }
    if (i === 700) {
      Object.defineProperty(p, "x", {get() { return 7; }});
    }
    total += p.x;
  }
  return total;
}
assertEq(readSlot({a: 1, x: 5}, 1000), 5600);
let many = {};
for (let i = 0; i < 80; i++) {
  many["f" + i] = 100 + i;
}
many.x = 9;
assertEq(readSlot(many, 1000), 8400);

function readShapes() {
  let objs = [{x: 1}, {y: 0, x: 2}, Object.create({x: 3})];
  let total = 0;
  for (let i = 0; i < 3000; i++) {
    total += objs[i % 3].x;
  }
  return total;
}
assertEq(readShapes(), 6000);

function hotProperty(p, n) {
  let total = 0;
  for (let i = 0; i < n; i++) {
    total += p.x;
  }
  return total;
}
assertEq(hotProperty({a: 3, x: -7}, 10000), -70000);
Object.defineProperty(many, "x", {value: 9});
assertEq(hotProperty(many, 10000), 90000);
assertEq(hotProperty({x: 10000000}, 1000), 10000000000);

function localResult(a, b) {
  var temp = a + b;
  a = temp - b;
  return temp + a;
}
for (let i = 0; i < 1000; i++) {
  assertEq(localResult(i, 3), 2 * i + 3);
}
assertEq(localResult(0x7fffffff, 2), 4294967296);
assertEq(localResult(0.25, 0.5), 1);

function choose(a, b) {
  a += 1;
  if (a < 0) {
    return a;
  }
  return a + b;
}
for (let i = 0; i < 500; i++) {
  assertEq(choose(i, 1.5), i + 2.5);
}
// The taken branch must restart with the original argument.
assertEq(choose(-2, 1.5), -1);

function pointMethod() {
  return this.x * this.x + this.y * this.y;
}
let point = {x: 7, y: 3, lengthSquared: pointMethod};
for (let i = 0; i < 1000; i++) {
  if (i === 256) {
    gc();
  }
  assertEq(point.lengthSquared(), 58);
}
let calls = 0;
Object.defineProperty(point, "x", {get() { return ++calls; }});
assertEq(point.lengthSquared(), 11);
assertEq(calls, 2);

function productOrZero(a, b) {
  return a * b;
}
for (let i = 1; i < 500; ++i) {
  assertEq(productOrZero(i, -2), -i * 2);
}
assertEq(productOrZero(0, -2), -0);
assertEq(productOrZero(1, undefined), NaN);

function remainder(n, d) {
  let total = 0;
  for (let i = 0; i < n; ++i) {
    total += i % d;
  }
  return total;
}
assertEq(remainder(10000, 5), 20000);
assertEq(remainder(10000, -5), 20000);
assertEq(remainder(10000, 0), NaN);

function floatRemainder(n, d) {
  let total = 0.125;
  let next = 0.5;
  for (let i = 0; i < n; ++i) {
    next += 0.5;
    total += i + (next % d);
  }
  return total;
}
// Sum of i and a periodic sequence of 1, 0, 0.5.
assertEq(floatRemainder(3000, 1.5), 4500000.125);
assertEq(floatRemainder(3000, 0.0), NaN);
function mod(a, b) { return a % b; }
for (let i = 0; i < 500; ++i) {
  assertEq(mod(i, 2), i & 1);
}
assertEq(mod(-2147483648, -1), -0);
