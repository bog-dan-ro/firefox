/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_V9Assembler_h
#define jit_sparc64_V9Assembler_h

#include <stddef.h>
#include <stdint.h>

#include "jit/sparc64/V9Registers.h"

namespace js::jit::sparc64 {

enum class Condition : uint32_t {
  Equal = 1,
  LessEqual = 2,
  Less = 3,
  BelowEqual = 4,
  Below = 5,
  Negative = 6,
  Overflow = 7,
  Always = 8,
  NotEqual = 9,
  Greater = 10,
  GreaterEqual = 11,
  Above = 12,
  AboveEqual = 13,
  PositiveOrZero = 14,
  NoOverflow = 15,
};

enum class FCondition : uint32_t {
  NotEqual = 1,
  Less = 4,
  Greater = 6,
  Unordered = 7,
  Equal = 9,
  GreaterEqual = 11,
  LessEqual = 13,
};

enum class FloatRegister : uint32_t {
  f0 = 0,
  f2 = 2,
  f4 = 4,
  f6 = 6,
  f8 = 8,
  f10 = 10,
  f12 = 12,
  f14 = 14,
  f16 = 16,
  f18 = 18,
  f20 = 20,
  f22 = 22,
  f24 = 24,
  f26 = 26,
  f28 = 28,
  f30 = 30,
};

enum class CC : uint32_t { Icc = 0, Xcc = 2 };

class Label {
  friend class Assembler;
  uint32_t offset_ = 0;
  bool bound_ = false;

 public:
  Label() = default;
  Label(const Label&) = delete;
  void operator=(const Label&) = delete;
};

// Offsets and branch displacements here are in instruction words.
class Assembler {
  static constexpr uint32_t DispMask = (1 << 19) - 1;
  static constexpr size_t MaxWords = DispMask >> 1;
  uint32_t* words_;
  size_t capacity_;
  uint32_t cursor_ = 0;
  bool failed_ = false;
  size_t unresolved_ = 0;

  void emit(uint32_t word) {
    if (cursor_ == capacity_) {
      failed_ = true;
      return;
    }
    words_[cursor_++] = word;
  }

  static constexpr uint32_t format3(uint32_t op, uint32_t op3, uint32_t rd,
                                    Register rs1, uint32_t operand) {
    return (op << 30) | (rd << 25) | (op3 << 19) | (rs1 << 14) | operand;
  }

  uint32_t imm(int32_t value) {
    if (!IsSimm13(value)) {
      failed_ = true;
    }
    return (1 << 13) | (uint32_t(value) & 0x1fff);
  }

 public:
  Assembler(uint32_t* words, size_t capacity)
      : words_(words), capacity_(capacity > MaxWords ? MaxWords : capacity) {}

  bool complete() const { return !failed_ && !unresolved_; }
  size_t size() const { return cursor_ * sizeof(uint32_t); }
  static constexpr bool IsSimm13(int32_t n) { return n >= -4096 && n <= 4095; }

  void nop() { emit(0x01000000); }
  void sethi(uint32_t bits, Register dest) {
    emit((dest << 25) | (4 << 22) | (bits >> 10));
  }

  void bind(Label& label) {
    if (label.bound_) {
      failed_ = true;
      return;
    }
    // Before binding, each disp19 holds the previous use plus one.
    uint32_t link = label.offset_;
    while (link) {
      uint32_t use = link - 1;
      link = words_[use] & DispMask;
      words_[use] = (words_[use] & ~DispMask) | (cursor_ - use);
      unresolved_--;
    }
    label.offset_ = cursor_;
    label.bound_ = true;
  }

 private:
  void branchTo(uint32_t prefix, Label& label) {
    if (cursor_ == capacity_) {
      failed_ = true;
      return;
    }
    uint32_t displacement;
    if (label.bound_) {
      displacement = (label.offset_ - cursor_) & DispMask;
    } else {
      displacement = label.offset_;
      label.offset_ = cursor_ + 1;
      unresolved_++;
    }
    emit(prefix | (uint32_t(label.bound_) << 19) | displacement);
    nop();
  }

  void fpOp(uint32_t opf, FloatRegister a, FloatRegister b,
            FloatRegister dest) {
    emit(0x81a00000 | (uint32_t(dest) << 25) | (uint32_t(a) << 14) |
         (opf << 5) | uint32_t(b));
  }

 public:
  void branch(Condition cond, Label& label, CC cc = CC::Icc) {
    branchTo((uint32_t(cond) << 25) | (1 << 22) | (uint32_t(cc) << 20), label);
  }
  void branch(FCondition cond, Label& label) {
    branchTo((uint32_t(cond) << 25) | (5 << 22), label);
  }
  void save(int32_t bytes) {
    if (bytes < 176 || bytes > 4096 || (bytes & 15)) {
      failed_ = true;
      return;
    }
    emit(format3(2, 0x3c, sp, sp, imm(-bytes)));
  }
  void ret(Register result) {
    emit(format3(2, 0x38, g0, i7, imm(8)));
    emit(format3(2, 0x3d, o0, g0, result));
  }

  void jmpl(Register target, Register link) {
    emit(format3(2, 0x38, link, target, imm(0)));
    nop();
  }

  void addcc(Register a, Register b, Register dest) {
    emit(format3(2, 0x10, dest, a, b));
  }
  void addcc(Register a, int32_t n, Register dest) {
    emit(format3(2, 0x10, dest, a, imm(n)));
  }
  void subcc(Register a, Register b, Register dest) {
    emit(format3(2, 0x14, dest, a, b));
  }
  void sdivx(Register a, Register b, Register dest) {
    emit(format3(2, 0x2d, dest, a, b));
  }
  void mulx(Register a, Register b, Register dest) {
    emit(format3(2, 0x09, dest, a, b));
  }
  void andcc(Register a, int32_t n, Register dest) {
    emit(format3(2, 0x11, dest, a, imm(n)));
  }
  void andr(Register a, Register b, Register dest) {
    emit(format3(2, 0x01, dest, a, b));
  }
  void orr(Register a, Register b, Register dest) {
    emit(format3(2, 0x02, dest, a, b));
  }
  void orr(Register a, int32_t n, Register dest) {
    emit(format3(2, 0x02, dest, a, imm(n)));
  }
  void xorr(Register a, Register b, Register dest) {
    emit(format3(2, 0x03, dest, a, b));
  }
  void bitNot(Register src, Register dest) {
    emit(format3(2, 0x07, dest, src, g0));
  }
  void sll(Register a, Register b, Register dest) {
    emit(format3(2, 0x25, dest, a, b));
  }
  void srl(Register a, Register b, Register dest) {
    emit(format3(2, 0x26, dest, a, b));
  }
  void sra(Register a, Register b, Register dest) {
    emit(format3(2, 0x27, dest, a, b));
  }
  void sllx(Register src, uint32_t shift, Register dest) {
    if (shift > 63) {
      failed_ = true;
      return;
    }
    emit(format3(2, 0x25, dest, src, 0x3000 | shift));
  }
  void srlx(Register src, uint32_t shift, Register dest) {
    if (shift > 63) {
      failed_ = true;
      return;
    }
    emit(format3(2, 0x26, dest, src, 0x3000 | shift));
  }
  void sllx32(Register src, Register dest) { sllx(src, 32, dest); }
  void srlx32(Register src, Register dest) { srlx(src, 32, dest); }
  void ldsb(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x09, dest, base, imm(offset)));
  }
  void ldub(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x01, dest, base, imm(offset)));
  }
  void ldsh(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x0a, dest, base, imm(offset)));
  }
  void lduh(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x02, dest, base, imm(offset)));
  }
  void ldsw(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x08, dest, base, imm(offset)));
  }
  void lduw(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x00, dest, base, imm(offset)));
  }
  void ldx(Register base, int32_t offset, Register dest) {
    emit(format3(3, 0x0b, dest, base, imm(offset)));
  }
  void ldx(Register base, Register index, Register dest) {
    emit(format3(3, 0x0b, dest, base, index));
  }
  void stw(Register src, Register base, int32_t offset) {
    emit(format3(3, 0x04, src, base, imm(offset)));
  }
  void stx(Register src, Register base, int32_t offset) {
    emit(format3(3, 0x0e, src, base, imm(offset)));
  }
  // Alternate-space accesses require natural alignment and a register offset.
  void lduha(Register base, Register index, ASI asi, Register dest) {
    emit(format3(3, 0x12, dest, base, (uint32_t(asi) << 5) | index));
  }
  void lduwa(Register base, Register index, ASI asi, Register dest) {
    emit(format3(3, 0x10, dest, base, (uint32_t(asi) << 5) | index));
  }
  void ldxa(Register base, Register index, ASI asi, Register dest) {
    emit(format3(3, 0x1b, dest, base, (uint32_t(asi) << 5) | index));
  }
  void stha(Register src, Register base, Register index, ASI asi) {
    emit(format3(3, 0x16, src, base, (uint32_t(asi) << 5) | index));
  }
  void stwa(Register src, Register base, Register index, ASI asi) {
    emit(format3(3, 0x14, src, base, (uint32_t(asi) << 5) | index));
  }
  void stxa(Register src, Register base, Register index, ASI asi) {
    emit(format3(3, 0x1e, src, base, (uint32_t(asi) << 5) | index));
  }
  void casa(Register base, ASI asi, Register expected, Register replacement) {
    emit(format3(3, 0x3c, replacement, base, (uint32_t(asi) << 5) | expected));
  }
  void casxa(Register base, ASI asi, Register expected, Register replacement) {
    emit(format3(3, 0x3e, replacement, base, (uint32_t(asi) << 5) | expected));
  }
  void membarStoreLoad() { emit(0x8143e002); }

  void fzero(FloatRegister dest) { emit(0x81b00c00 | (uint32_t(dest) << 25)); }

  void ldf(Register base, int32_t offset, FloatRegister dest) {
    emit(format3(3, 0x20, uint32_t(dest), base, imm(offset)));
  }
  void ldd(Register base, int32_t offset, FloatRegister dest) {
    emit(format3(3, 0x23, uint32_t(dest), base, imm(offset)));
  }
  void stf(FloatRegister src, Register base, int32_t offset) {
    emit(format3(3, 0x24, uint32_t(src), base, imm(offset)));
  }
  void stdf(FloatRegister src, Register base, int32_t offset) {
    emit(format3(3, 0x27, uint32_t(src), base, imm(offset)));
  }
  void fabsd(FloatRegister src, FloatRegister dest) {
    fpOp(0x0a, FloatRegister::f0, src, dest);
  }
  void fsqrtd(FloatRegister src, FloatRegister dest) {
    fpOp(0x2a, FloatRegister::f0, src, dest);
  }
  void fdtos(FloatRegister src, FloatRegister dest) {
    fpOp(0xc6, FloatRegister::f0, src, dest);
  }
  void fstod(FloatRegister src, FloatRegister dest) {
    fpOp(0xc9, FloatRegister::f0, src, dest);
  }
  void fitod(FloatRegister src, FloatRegister dest) {
    fpOp(0xc8, FloatRegister::f0, src, dest);
  }
  void fmovs(FloatRegister src, FloatRegister dest) {
    fpOp(0x01, FloatRegister::f0, src, dest);
  }
  void fmovd(FloatRegister src, FloatRegister dest) {
    fpOp(0x02, FloatRegister::f0, src, dest);
  }
  void faddd(FloatRegister a, FloatRegister b, FloatRegister dest) {
    fpOp(0x42, a, b, dest);
  }
  void fsubd(FloatRegister a, FloatRegister b, FloatRegister dest) {
    fpOp(0x46, a, b, dest);
  }
  void fmuld(FloatRegister a, FloatRegister b, FloatRegister dest) {
    fpOp(0x4a, a, b, dest);
  }
  void fdivd(FloatRegister a, FloatRegister b, FloatRegister dest) {
    fpOp(0x4e, a, b, dest);
  }
  void fcmpd(FloatRegister a, FloatRegister b) {
    emit(0x81a80a40 | (uint32_t(a) << 14) | uint32_t(b));
    nop();
  }
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_V9Assembler_h
