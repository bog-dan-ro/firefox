/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_V9MacroAssembler_h
#define jit_sparc64_V9MacroAssembler_h

#include "jit/sparc64/V9Assembler.h"

namespace js::jit::sparc64 {

class MacroAssembler : public Assembler {
 public:
  static constexpr int32_t StackBias = 2047;
  static constexpr int32_t ScratchSlot = StackBias + 176;

  using Assembler::Assembler;
  static constexpr size_t PointerWords = 6;
  static constexpr size_t CallWords = PointerWords + 2;
  static constexpr int32_t PayloadOffset = 4;

  void enterFrame() { save(192); }

  void move(Register src, Register dest) { orr(g0, src, dest); }

  void move32(int32_t value, Register dest) {
    if (IsSimm13(value)) {
      orr(g0, value, dest);
    } else {
      sethi(value, dest);
      orr(dest, value & 1023, dest);
    }
  }

  void movePtrWithPatch(uint64_t value, Register dest, Register scratch) {
    uint32_t high = value >> 32;
    uint32_t low = uint32_t(value);
    sethi(high, dest);
    orr(dest, high & 1023, dest);
    sllx32(dest, dest);
    sethi(low, scratch);
    orr(scratch, low & 1023, scratch);
    orr(dest, scratch, dest);
  }

  static void PatchPointer(uint32_t* words, uint64_t value) {
    Register dest = Register(words[0] >> 25);
    Register scratch = Register(words[3] >> 25);
    MacroAssembler(words, PointerWords).movePtrWithPatch(value, dest, scratch);
  }

  void callWithPatch(uint64_t target) {
    movePtrWithPatch(target, g1, o7);
    jmpl(g1, o7);
  }

  void convertInt32ToDouble(Register src, FloatRegister dest) {
    stx(src, sp, ScratchSlot);
    ldf(sp, ScratchSlot + PayloadOffset, dest);
    fitod(dest, dest);
  }

  void zeroDouble(FloatRegister dest) {
    if (HasVIS()) {
      fzero(dest);
    } else {
      moveToDouble(g0, dest);
    }
  }

  static bool HasVIS() { return sparc64::HasVIS(); }

  void moveToDouble(Register src, FloatRegister dest) {
    stx(src, sp, ScratchSlot);
    ldd(sp, ScratchSlot, dest);
  }
  void moveFromDouble(FloatRegister src, Register dest) {
    stdf(src, sp, ScratchSlot);
    ldx(sp, ScratchSlot, dest);
  }
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_V9MacroAssembler_h
