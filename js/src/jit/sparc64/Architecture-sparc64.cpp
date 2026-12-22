/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/Architecture-sparc64.h"

#include <stdint.h>
#include <string.h>
#include <sys/auxv.h>

#include "jit/FlushICache.h"
#include "jit/RegisterSets.h"

bool js::jit::sparc64::HasVIS() {
  static const bool hasVis = (getauxval(AT_HWCAP) & HWCAP_SPARC_VIS) != 0;
  return hasVis;
}

void js::jit::FlushICache(void* code, size_t size) {
  if (!size) {
    return;
  }
  uintptr_t start = uintptr_t(code) & ~uintptr_t(7);
  uintptr_t end = (uintptr_t(code) + size + 7) & ~uintptr_t(7);
  uintptr_t p = start;
  for (; end - p >= 32; p += 32) {
    asm volatile(
        "flush %0\n\t"
        "flush %0 + 8\n\t"
        "flush %0 + 16\n\t"
        "flush %0 + 24"
        :
        : "r"(p)
        : "memory");
  }
  for (; p < end; p += 8) {
    asm volatile("flush %0" : : "r"(p) : "memory");
  }
}

namespace js::jit {
#ifdef JS_CODEGEN_SPARC64
bool CPUFlagsHaveBeenComputed() {
  // The target guarantees V9. VIS is detected on the first query.
  (void)sparc64::HasVIS();
  return true;
}
#endif
const char* Registers::GetName(Code code) {
  static constexpr const char* names[] = {
      "g0", "g1", "g2", "g3", "g4", "g5", "g6", "g7", "o0", "o1", "o2",
      "o3", "o4", "o5", "sp", "o7", "l0", "l1", "l2", "l3", "l4", "l5",
      "l6", "l7", "i0", "i1", "i2", "i3", "i4", "i5", "fp", "i7"};
  static_assert(std::size(names) == Total);
  return code < Total ? names[code] : "invalid";
}

Registers::Code Registers::FromName(const char* name) {
  if (*name == '%') {
    name++;
  }
  if (!strcmp(name, "o6")) {
    return sparc64::sp;
  }
  if (!strcmp(name, "i6")) {
    return sparc64::fp;
  }
  for (Code i = 0; i < Total; i++) {
    if (!strcmp(name, GetName(i))) {
      return i;
    }
  }
  return Invalid;
}

const char* FloatRegisters::GetName(Code code) {
  static constexpr const char* names[] = {
      "f0",  "f1",  "f2",  "f3",  "f4",  "f5",  "f6",  "f7",  "f8",  "f9",
      "f10", "f11", "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19",
      "f20", "f21", "f22", "f23", "f24", "f25", "f26", "f27", "f28", "f29",
      "f30", "f31", "d0",  "d1",  "d2",  "d3",  "d4",  "d5",  "d6",  "d7",
      "d8",  "d9",  "d10", "d11", "d12", "d13", "d14", "d15"};
  static_assert(std::size(names) == Total);
  return code < Total ? names[code] : "invalid";
}

FloatRegisters::Code FloatRegisters::FromName(const char* name) {
  if (*name == '%') {
    name++;
  }
  for (Code i = 0; i < Total; i++) {
    if (!strcmp(name, GetName(i))) {
      return i;
    }
  }
  return Invalid;
}

FloatRegisterSet FloatRegister::ReduceSetForPush(const FloatRegisterSet& set) {
  SetType bits = set.bits();
  for (uint32_t i = 0; i < Codes::TotalDouble; i++) {
#ifdef JS_CODEGEN_SPARC64
    // Keep an eight-byte slot even for a single. This maintains alignment
    // across register saves followed by calls and Value pushes.
    if (bits & (SetType(3) << (2 * i))) {
      bits |= SetType(1) << (Codes::TotalSingle + i);
    }
#endif
    if (bits & (SetType(1) << (Codes::TotalSingle + i))) {
      bits &= ~(SetType(3) << (2 * i));
    }
  }
  return FloatRegisterSet(bits);
}

uint32_t FloatRegister::GetPushSizeInBytes(const FloatRegisterSet& set) {
  SetType bits = ReduceSetForPush(set).bits();
  return SetSize(bits & Codes::AllSingleMask) * sizeof(float) +
         SetSize(bits & Codes::AllDoubleMask) * sizeof(double);
}

}  // namespace js::jit
