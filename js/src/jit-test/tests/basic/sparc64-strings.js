/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

function packedCharacters(re, prefix, token, suffix) {
  let input = prefix + token + suffix;
  let match = re.exec(input);
  assertEq(match.index, prefix.length);
  assertEq(match[0], token);
  assertEq(match[1], token.slice(0, 2));
  assertEq(re.test(prefix + token.slice(1) + suffix), false);
}

for (let i = 0; i < 500; i++) {
  let prefix = "x".repeat(i & 15);
  packedCharacters(/(aB)cd\1/, prefix, "aBcdaB", "!");
  packedCharacters(/(\u0101\u20ac)cd\1/, prefix, "\u0101\u20accd\u0101\u20ac", "!");
  packedCharacters(/(\xf0\xf1)\xf2\xf3\1/, prefix, "\xf0\xf1\xf2\xf3\xf0\xf1", "!");
}

function enumerate(obj, remove) {
  let keys = "";
  for (let key in obj) {
    keys += key;
    if (remove && key === "a") {
      delete obj.b;
    }
  }
  return keys;
}

for (let i = 0; i < 1000; i++) {
  let obj = {a: 1, b: 2, c: 3};
  assertEq(enumerate(obj, false), "abc");
  assertEq(enumerate(obj, true), "ac");
  assertEq(enumerate(obj, false), "ac");
}
