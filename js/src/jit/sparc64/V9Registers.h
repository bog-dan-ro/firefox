/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_V9Registers_h
#define jit_sparc64_V9Registers_h

#include <stdint.h>

namespace js::jit::sparc64 {

enum Register : uint32_t {
  g0,
  g1,
  g2,
  g3,
  g4,
  g5,
  g6,
  g7,
  o0,
  o1,
  o2,
  o3,
  o4,
  o5,
  sp,
  o7,
  l0,
  l1,
  l2,
  l3,
  l4,
  l5,
  l6,
  l7,
  i0,
  i1,
  i2,
  i3,
  i4,
  i5,
  fp,
  i7,
};

enum class ASI : uint32_t { Primary = 0x80, PrimaryLittle = 0x88 };

// Linux advertises VIS per machine through AT_HWCAP.
bool HasVIS();

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_V9Registers_h
