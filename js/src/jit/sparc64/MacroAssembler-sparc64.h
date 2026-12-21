/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Copyright 2021 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#ifndef jit_sparc64_MacroAssembler_sparc64_h
#define jit_sparc64_MacroAssembler_sparc64_h

#include "mozilla/Maybe.h"

#include <bit>
#include <type_traits>

#include "jit/MoveResolver.h"
#include "jit/sparc64/Assembler-sparc64.h"
#include "wasm/WasmTypeDecls.h"

using js::wasm::FaultingCodeRange;
using js::wasm::FaultingCodeRangePair;

namespace js {
namespace jit {

static constexpr Register CallReg = l7;

class CompactBufferReader;
enum LoadStoreSize {
  SizeByte = 8,
  SizeHalfWord = 16,
  SizeWord = 32,
  SizeDouble = 64
};

enum LoadStoreExtension { ZeroExtend = 0, SignExtend = 1 };
enum JumpKind { LongJump = 0, ShortJump = 1 };

class ScratchTagScope {
  UseScratchRegisterScope temps_;
  Register scratch_;
  bool owned_;
  mozilla::DebugOnly<bool> released_;

 public:
  ScratchTagScope(Assembler& masm, const ValueOperand&)
      : temps_(masm), owned_(true), released_(false) {
    scratch_ = temps_.Acquire();
  }

  operator Register() {
    MOZ_ASSERT(!released_);
    return scratch_;
  }

  void release() {
    MOZ_ASSERT(!released_);
    released_ = true;
    if (owned_) {
      temps_.Release(scratch_);
      owned_ = false;
    }
  }

  void reacquire() {
    MOZ_ASSERT(released_);
    released_ = false;
    if (!owned_) {
      scratch_ = temps_.Acquire();
      owned_ = true;
    }
  }
};

class ScratchTagScopeRelease {
  ScratchTagScope* ts_;

 public:
  explicit ScratchTagScopeRelease(ScratchTagScope* ts) : ts_(ts) {
    ts_->release();
  }
  ~ScratchTagScopeRelease() { ts_->reacquire(); }
};

struct ImmShiftedTag : public ImmWord {
  explicit ImmShiftedTag(JSValueType type)
      : ImmWord(uintptr_t(JSValueShiftedTag(JSVAL_TYPE_TO_SHIFTED_TAG(type)))) {
  }
};

// The negated shifted tag. Adding it to a Value unboxes the Value and
// subtracting it from a payload boxes the payload. Like xoring with the
// shifted tag, adding it clears the bits above the payload if and only if the
// tag matches, so a mistyped Value still unboxes to a pointer with high bits
// set.
struct ImmNegatedShiftedTag : public ImmWord {
  explicit ImmNegatedShiftedTag(JSValueType type)
      : ImmWord(
            -uintptr_t(JSValueShiftedTag(JSVAL_TYPE_TO_SHIFTED_TAG(type)))) {}
};

struct ImmTag : public Imm32 {
  explicit ImmTag(JSValueTag mask) : Imm32(int32_t(mask)) {}
};

struct ImmTagSignExt : public Imm32 {
  static constexpr int32_t signExtend(JSValueTag mask) {
    int64_t tag = (int64_t(mask) << JSVAL_TAG_SHIFT) >> JSVAL_TAG_SHIFT;
    MOZ_ASSERT(is_simm13(tag));
    return tag;
  }

  explicit ImmTagSignExt(JSValueTag mask) : Imm32(signExtend(mask)) {}
};

// The upper 32 bits of a Value whose payload fits in 32 bits are its tag
// shifted left by 15. Load that word with ldsw on big-endian SPARC.
struct ImmTagUpperWord : public Imm32 {
  static_assert(JSVAL_TAG_SHIFT - 32 >= 10);

  explicit ImmTagUpperWord(JSValueTag tag)
      : Imm32(int32_t(tag << (JSVAL_TAG_SHIFT - 32))) {}
};

class MacroAssemblerSparc64 : public Assembler {
 public:
  MacroAssemblerSparc64() {}

  // Perform a downcast. Should be removed by Bug 996602.
  MacroAssembler& asMasm();
  const MacroAssembler& asMasm() const;

  MoveResolver moveResolver_;

  static bool SupportsFloatingPoint() { return true; }
  static bool SupportsFastUnalignedFPAccesses() { return false; }
  static bool SupportsFloat64To16() { return false; }
  static bool SupportsFloat32To16() { return false; }
  static bool SupportsAndNot() { return true; }

  void haltingAlign(int alignment) {
    // An all-zero instruction is illtrap 0 on V9.
    while (!oom() && !m_buffer.isAligned(alignment)) {
      illegal_trap();
    }
  }

  std::pair<Register, int16_t> computeAddress(Address address,
                                              UseScratchRegisterScope& temps);

  // load
  FaultingCodeRange ma_load(Register dest, Address address,
                            LoadStoreSize size = SizeWord,
                            LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_load(Register dest, const BaseIndex& src,
                            LoadStoreSize size = SizeWord,
                            LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_loadDouble(FloatRegister dest, Address address);
  FaultingCodeRange ma_loadDouble(FloatRegister dest, const BaseIndex& src);
  FaultingCodeRange ma_loadFloat(FloatRegister dest, Address address);
  FaultingCodeRange ma_loadFloat(FloatRegister dest, const BaseIndex& src);
  FaultingCodeRange ma_loadFloat16(FloatRegister dest, Address address);
  FaultingCodeRange ma_loadFloat16(FloatRegister dest, const BaseIndex& src);

  // store
  FaultingCodeRange ma_store(Register data, Address address,
                             LoadStoreSize size = SizeWord,
                             LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_store(Register data, const BaseIndex& dest,
                             LoadStoreSize size = SizeWord,
                             LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_store(Imm32 imm, const BaseIndex& dest,
                             LoadStoreSize size = SizeWord,
                             LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_store(Imm32 imm, Address address,
                             LoadStoreSize size = SizeWord,
                             LoadStoreExtension extension = SignExtend);
  FaultingCodeRange ma_storeDouble(FloatRegister src, Address address);
  FaultingCodeRange ma_storeDouble(FloatRegister src, const BaseIndex& dest);
  FaultingCodeRange ma_storeFloat(FloatRegister src, Address address);
  FaultingCodeRange ma_storeFloat(FloatRegister src, const BaseIndex& dest);
  FaultingCodeRange ma_storeFloat16(FloatRegister src, Address address);
  FaultingCodeRange ma_storeFloat16(FloatRegister src, const BaseIndex& dest);

  void ma_mv(Register dest, Register src);

  // immediates
  BufferOffset ma_liPatchable(Register dest, Imm32 imm);
  BufferOffset ma_liPatchable(Register dest, ImmPtr imm) {
    return li_ptr(dest, uintptr_t(imm.value));
  }
  BufferOffset ma_liPatchable(Register dest, ImmWord imm) {
    return li_ptr(dest, imm.value);
  }
  void ma_li(Register dest, ImmGCPtr ptr);
  void ma_li(Register dest, Imm32 imm);
  void ma_li(Register dest, Imm64 imm);
  void ma_li(Register dest, intptr_t imm) { loadImmediate(dest, imm); }
  void ma_li(Register dest, CodeLabel* label);
  void ma_li(Register dest, ImmWord imm);

  void patchLi32(CodeOffset offset, Imm32 imm);

#define DEFINE_INSTRUCTION(instr)                     \
  void instr(Register rd, Register rs, Imm64 imm);    \
  void instr(Register rd, Register rs, Imm32 imm) {   \
    instr(rd, rs, Imm64(imm.value));                  \
  }                                                   \
  void instr(Register rd, Register rs, ImmWord imm) { \
    instr(rd, rs, Imm64(imm.value));                  \
  }

#define DEFINE_INSTRUCTION_I32(instr) \
  void instr(Register rd, Register rs, Imm32 imm);

  DEFINE_INSTRUCTION(ma_and)
  DEFINE_INSTRUCTION(ma_or)
  DEFINE_INSTRUCTION(ma_xor)
  DEFINE_INSTRUCTION_I32(ma_sub32)
  DEFINE_INSTRUCTION(ma_sub64)
  DEFINE_INSTRUCTION_I32(ma_add32)
  DEFINE_INSTRUCTION(ma_add64)
  DEFINE_INSTRUCTION_I32(ma_mul32)
  DEFINE_INSTRUCTION_I32(ma_mulhu32)
  DEFINE_INSTRUCTION(ma_mul64)

#undef DEFINE_INSTRUCTION
#undef DEFINE_INSTRUCTION_I32

  // ADDcc and SUBcc produce both %icc and %xcc. Sign extension does
  // not change those flags, even when the output aliases an input.
  template <typename T>
  void branchArithmetic(Condition cond, LoadStoreSize size, bool subtract,
                        Register dest, Register lhs, T rhs, Label* target) {
    MOZ_ASSERT(size == SizeWord || size == SizeDouble);
    unsigned arg;
    if constexpr (std::is_same_v<T, Register>) {
      arg = rhs.code();
    } else {
      int64_t value = int64_t(rhs.value);
      if (is_intn(value, 13)) {
        arg = simm13(value);
      } else {
        MOZ_ASSERT(lhs != g1);
        loadImmediate(g1, value);
        arg = g1.code();
      }
    }
    alu(subtract ? 0x14 : 0x10, dest, lhs, arg);
    if (size == SizeWord) {
      sext_w(dest, dest);
    }
    branchCC(cond, target, size == SizeDouble);
  }

  void ma_mulPtrTestOverflow(Register rd, Register rj, Register rk,
                             Label* overflow);

  // branches when done from within la-specific code
  void ma_b(Register lhs, Register rhs, Label* l, Condition c,
            JumpKind jumpKind);
  void ma_b(Register lhs, Imm32 imm, Label* l, Condition c, JumpKind jumpKind);
  void ma_b(Register lhs, ImmWord imm, Label* l, Condition c,
            JumpKind jumpKind);
  void ma_b(Register lhs, ImmPtr imm, Label* l, Condition c,
            JumpKind jumpKind) {
    ma_b(lhs, ImmWord(uintptr_t(imm.value)), l, c, jumpKind);
  }
  void ma_b(Register lhs, ImmGCPtr imm, Label* l, Condition c,
            JumpKind jumpKind) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, imm);
    ma_b(lhs, scratch, l, c, jumpKind);
  }

 private:
  void ma_branch(Label* target, Condition cond, Register r1, const Operand& r2,
                 JumpKind jumpKind);

  void ma_branch(Label* target, JumpKind jumpKind) {
    ma_branch(target, Always, zero, Operand(zero), jumpKind);
  }

 public:
  // FramePointer instructions
  void ma_lid(FloatRegister dest, double value);
  void ma_lis(FloatRegister dest, float value);

  void ma_fmv_d(FloatRegister src, ValueOperand dest);
  void ma_fmv_d(ValueOperand src, FloatRegister dest);

  void ma_fmv_w(FloatRegister src, ValueOperand dest);
  void ma_fmv_w(ValueOperand src, FloatRegister dest);

  // stack
  void ma_pop(Register r);
  void ma_push(Register r);
  void ma_pop(FloatRegister f);
  void ma_push(FloatRegister f);

  void ma_cmp_set(Register dst, Register lhs, ImmWord imm, Condition c);
  void ma_cmp_set(Register dst, Register lhs, ImmPtr imm, Condition c);
  void ma_cmp_set(Register dst, Register lhs, ImmGCPtr imm, Condition c);
  void ma_cmp_set(Register dst, Address address, Register rhs, Condition c);
  void ma_cmp_set(Register dst, Address address, Imm32 imm, Condition c);
  void ma_cmp_set(Register dst, Address address, ImmWord imm, Condition c);

  void ma_mul32TestOverflow(Register rd, Register rj, Register rk,
                            Label* overflow);
  void ma_mul32TestOverflow(Register rd, Register rj, Imm32 imm,
                            Label* overflow);

  // FP branches
  void ma_compareF32(Register rd, DoubleCondition cc, FloatRegister cmp1,
                     FloatRegister cmp2);
  void ma_compareF64(Register rd, DoubleCondition cc, FloatRegister cmp1,
                     FloatRegister cmp2);

  void CompareIsNotNanF32(Register rd, FloatRegister cmp1, FloatRegister cmp2);
  void CompareIsNotNanF64(Register rd, FloatRegister cmp1, FloatRegister cmp2);
  void CompareIsNanF32(Register rd, FloatRegister cmp1, FloatRegister cmp2);
  void CompareIsNanF64(Register rd, FloatRegister cmp1, FloatRegister cmp2);

  BufferOffset ma_call(ImmPtr dest);
  BufferOffset ma_call(Register rd, void* target, Register scratch);

  BufferOffset ma_jump(ImmPtr dest);

  void jump(Label* label) { ma_branch(label, ShortJump); }
  void jump(Register reg) { jr(reg); }

  void ma_cmp_set(Register dst, Register lhs, Register rhs, Condition c);
  void ma_cmp_set(Register dst, Register lhs, Imm32 imm, Condition c);

  // Conditional moves.
  void ma_cmp_mv(Register dst, Register lhs, Register rhs, Register src,
                 Condition c);
  void ma_cmp_mv(Register dst, Register lhs, Imm32 rhs, Register src,
                 Condition c);

  // Conditional select.
  void ma_cselz(Register rd, Register rs1, Register rs2, Register rc,
                Register rtmp);
  void ma_cselnz(Register rd, Register rs1, Register rs2, Register rc,
                 Register rtmp);

  void computeScaledAddress(
      const BaseIndex& address, Register dest,
      wasm::ZeroExtendIndex zeroExtend = wasm::ZeroExtendIndex::No);
  void computeScaledAddress32(const BaseIndex& address, Register dest);

  Address computeScaledAddress(
      const BaseIndex& address, UseScratchRegisterScope& temps,
      wasm::ZeroExtendIndex zeroExtend = wasm::ZeroExtendIndex::No);

  // Load |address| without its low twelve bits into |scratch| and return an
  // Address through |scratch| whose offset holds them, so that the access
  // absorbs the ADDI which would otherwise end the materialization.
  Address computeAbsoluteAddress(AbsoluteAddress address, Register scratch);

 protected:
  CodeOffset BranchAndLink(Label* label);

 public:
  // Floating point branches
  void BranchFloat32(DoubleCondition cc, FloatRegister frs1, FloatRegister frs2,
                     Label* label, JumpKind jumpKind);
  void BranchFloat64(DoubleCondition cc, FloatRegister frs1, FloatRegister frs2,
                     Label* label, JumpKind jumpKind);

  void moveFromDoubleHi(FloatRegister src, Register dest) {
    fmv_x_d(dest, src);
    srli(dest, dest, 32);
  }

  // Bit field starts at bit pos and extending for size bits is extracted from
  // rs and stored zero-extended and right-justified in rd.
  void ExtractBits(Register rd, Register rs, uint16_t pos, uint16_t size);

  template <typename F_TYPE>
  void RoundHelper(FloatRegister dst, FloatRegister src, FPURoundingMode mode);

  void Clear_if_nan_d(Register rd, FloatRegister fs);
  void Clear_if_nan_s(Register rd, FloatRegister fs);

  // Convert double to unsigned word.
  void Trunc_uw_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                  bool Inexact = false);

  // Convert double to signed word.
  void Trunc_w_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Convert double to unsigned long.
  void Trunc_ul_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                  bool Inexact = false);

  // Convert single to signed long.
  void Trunc_l_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Convert single to signed word.
  void Trunc_w_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Convert single to unsigned word.
  void Trunc_uw_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                  bool Inexact = false);

  // Convert single to unsigned long.
  void Trunc_ul_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                  bool Inexact = false);

  // Convert single to signed long.
  void Trunc_l_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Round double functions
  void Trunc_d_d(FloatRegister fd, FloatRegister fs);
  void Round_d_d(FloatRegister fd, FloatRegister fs);
  void Floor_d_d(FloatRegister fd, FloatRegister fs);
  void Ceil_d_d(FloatRegister fd, FloatRegister fs);

  // Round float functions
  void Trunc_s_s(FloatRegister fd, FloatRegister fs);
  void Round_s_s(FloatRegister fd, FloatRegister fs);
  void Floor_s_s(FloatRegister fd, FloatRegister fs);
  void Ceil_s_s(FloatRegister fd, FloatRegister fs);

  // Round single to signed word.
  void Round_w_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Round double to signed word.
  void Round_w_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Ceil single to signed word.
  void Ceil_w_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                bool Inexact = false);

  // Ceil double to signed word.
  void Ceil_w_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                bool Inexact = false);

  // Ceil single to signed long.
  void Ceil_l_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                bool Inexact = false);

  // Ceil double to signed long.
  void Ceil_l_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                bool Inexact = false);

  // Floor single to signed word.
  void Floor_w_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Floor double to signed word.
  void Floor_w_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Floor single to signed long.
  void Floor_l_s(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Floor double to signed long.
  void Floor_l_d(Register rd, FloatRegister fs, Register result = InvalidReg,
                 bool Inexact = false);

  // Round single to signed long, ties to max magnitude (or away from zero).
  void RoundMaxMag_l_s(Register rd, FloatRegister fs,
                       Register result = InvalidReg, bool Inexact = false);

  // Round double to signed long, ties to max magnitude (or away from zero).
  void RoundMaxMag_l_d(Register rd, FloatRegister fs,
                       Register result = InvalidReg, bool Inexact = false);

  void Clz32(Register rd, Register rs);
  void Ctz32(Register rd, Register rs);
  void Popcnt32(Register rd, Register rs, Register scratch);

  void Popcnt64(Register rd, Register rs, Register scratch);
  void Ctz64(Register rd, Register rs);
  void Clz64(Register rd, Register rs);

  // Change endianness
  void ByteSwap(Register dest, Register src, int operand_size,
                bool zeroExtend = false);

  void Rol(Register rd, Register rs, Imm32 rt);
  void Rol(Register rd, Register rs, Register rt);

  void Drol(Register rd, Register rs, Imm32 rt);
  void Drol(Register rd, Register rs, Register rt);

  void Ror(Register rd, Register rs, Imm32 rt);
  void Ror(Register rd, Register rs, Register rt);

  void Dror(Register rd, Register rs, Imm32 rt);
  void Dror(Register rd, Register rs, Register rt);

  void Float32Max(FloatRegister dst, FloatRegister src1, FloatRegister src2,
                  bool handleNaN);
  void Float32Min(FloatRegister dst, FloatRegister src1, FloatRegister src2,
                  bool handleNaN);
  void Float64Max(FloatRegister dst, FloatRegister src1, FloatRegister src2,
                  bool handleNaN);
  void Float64Min(FloatRegister dst, FloatRegister src1, FloatRegister src2,
                  bool handleNaN);

  template <typename F>
  void FloatMinMaxHelper(FloatRegister dst, FloatRegister src1,
                         FloatRegister src2, MaxMinKind kind, bool handleNaN);

  inline void NegateBool(Register rd, Register rs) { xori(rd, rs, 1); }

  // The complete address is in `address`, and `access` is used for its type
  // attributes only; its `offset` is ignored.
  void wasmLoadAbsolute(const wasm::MemoryAccessDesc& access,
                        Register memoryBase, uint64_t address,
                        AnyRegister output) {
    wasmLoadAbsoluteImpl(access, memoryBase, address, output);
  }
  void wasmLoadAbsoluteI64(const wasm::MemoryAccessDesc& access,
                           Register memoryBase, uint64_t address,
                           Register64 output) {
    wasmLoadAbsoluteImpl(access, memoryBase, address, AnyRegister(output.reg));
  }
  void wasmStoreAbsolute(const wasm::MemoryAccessDesc& access,
                         AnyRegister value, Register memoryBase,
                         uint64_t address) {
    wasmStoreAbsoluteImpl(access, value, memoryBase, address);
  }
  void wasmStoreAbsoluteI64(const wasm::MemoryAccessDesc& access,
                            Register64 value, Register memoryBase,
                            uint64_t address) {
    wasmStoreAbsoluteImpl(access, AnyRegister(value.reg), memoryBase, address);
  }

 protected:
  BaseIndex toBaseIndex(Register base, uint64_t address,
                        UseScratchRegisterScope& temps);

  void wasmLoadAbsoluteImpl(const wasm::MemoryAccessDesc& access,
                            Register memoryBase, uint64_t offset,
                            AnyRegister output);
  void wasmStoreAbsoluteImpl(const wasm::MemoryAccessDesc& access,
                             AnyRegister value, Register memoryBase,
                             uint64_t offset);

 public:
  // The baseline compiler needs a stack map for each possible fault PC.
  wasm::FaultingCodeRangePair wasmLoadWithAlignment(const wasm::MemoryAccessDesc& access,
                                 Register memoryBase, Register ptr,
                                 AnyRegister output,
                                 wasm::ZeroExtendIndex zeroExtend);
  wasm::FaultingCodeRangePair wasmStoreWithAlignment(const wasm::MemoryAccessDesc& access,
                                  AnyRegister value, Register memoryBase,
                                  Register ptr,
                                  wasm::ZeroExtendIndex zeroExtend);

 protected:
  wasm::FaultingCodeRangePair wasmLoadImpl(const wasm::MemoryAccessDesc& access,
                                 const BaseIndex& address, AnyRegister output,
                                 wasm::ZeroExtendIndex zeroExtend);
  wasm::FaultingCodeRangePair wasmStoreImpl(const wasm::MemoryAccessDesc& access,
                                  AnyRegister value, const BaseIndex& address,
                                  wasm::ZeroExtendIndex zeroExtend);
};

class MacroAssemblerSparc64Compat : public MacroAssemblerSparc64 {
 public:
  MacroAssemblerSparc64Compat() {}

  void convertBoolToInt32(Register src, Register dest) { zext_b(dest, src); };
  void convertInt32ToDouble(Register src, FloatRegister dest) {
    fcvt_d_w(dest, src);
  };
  void convertInt32ToDouble(const Address& src, FloatRegister dest) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    // The address refers to a boxed Value or a spilled register.
    unboxInt32(src, scratch);
    fcvt_d_w(dest, scratch);
  };
  void convertInt32ToDouble(const BaseIndex& src, FloatRegister dest) {
    UseScratchRegisterScope temps(this);
    Address address = computeScaledAddress(src, temps);
    convertInt32ToDouble(address, dest);
  };
  void convertUInt32ToDouble(Register src, FloatRegister dest);
  void convertUInt32ToFloat32(Register src, FloatRegister dest);
  void convertDoubleToFloat32(FloatRegister src, FloatRegister dest);
  void convertDoubleToInt32(FloatRegister src, Register dest, Label* fail,
                            bool negativeZeroCheck = true);
  void convertDoubleToPtr(FloatRegister src, Register dest, Label* fail,
                          bool negativeZeroCheck = true);
  void convertFloat32ToInt32(FloatRegister src, Register dest, Label* fail,
                             bool negativeZeroCheck = true);

  void convertFloat32ToDouble(FloatRegister src, FloatRegister dest);
  void convertInt32ToFloat32(Register src, FloatRegister dest);
  void convertInt32ToFloat32(const Address& src, FloatRegister dest);

  // Float16 conversions are lowered through the shared software helpers.
  void convertDoubleToFloat16(FloatRegister, FloatRegister) {
    MOZ_CRASH("no native Float16");
  }
  void convertFloat16ToDouble(FloatRegister, FloatRegister) {
    MOZ_CRASH("no native Float16");
  }
  void convertFloat32ToFloat16(FloatRegister, FloatRegister) {
    MOZ_CRASH("no native Float16");
  }
  void convertFloat16ToFloat32(FloatRegister, FloatRegister) {
    MOZ_CRASH("no native Float16");
  }
  void convertInt32ToFloat16(Register, FloatRegister) {
    MOZ_CRASH("no native Float16");
  }

  void truncateFloat32ModUint32(FloatRegister src, Register dest);

  void computeEffectiveAddress(const Address& address, Register dest) {
    ma_add64(dest, address.base, Imm32(address.offset));
  }

  void computeEffectiveAddress(
      const BaseIndex& address, Register dest,
      wasm::ZeroExtendIndex zeroExtend = wasm::ZeroExtendIndex::No) {
    computeScaledAddress(address, dest, zeroExtend);
    if (address.offset) {
      ma_add64(dest, dest, Imm32(address.offset));
    }
  }

  void computeEffectiveAddress32(const Address& address, Register dest) {
    ma_add32(dest, address.base, Imm32(address.offset));
  }

  void computeEffectiveAddress32(const BaseIndex& address, Register dest) {
    computeScaledAddress32(address, dest);
    if (address.offset) {
      ma_add32(dest, dest, Imm32(address.offset));
    }
  }

  void j(Label* dest) { jump(dest); }

  void mov(Register src, Register dest) { ma_mv(dest, src); }
  void mov(ImmWord imm, Register dest) { ma_li(dest, imm); }
  void mov(ImmPtr imm, Register dest) {
    mov(ImmWord(uintptr_t(imm.value)), dest);
  }
  void mov(CodeLabel* label, Register dest) { ma_li(dest, label); }
  void mov(Register src, Address dest) { ma_store(src, dest, SizeDouble); }
  void mov(Address src, Register dest) { ma_load(dest, src, SizeDouble); }

  void writeDataRelocation(const Value& val, CodeOffset offset) {
    MOZ_ASSERT(val.isGCThing(), "only called for gc-things");

    // Raw GC pointer relocations and Value relocations both end up in
    // TraceOneDataRelocation.
    gc::Cell* cell = val.toGCThing();
    if (cell && gc::IsInsideNursery(cell)) {
      embedsNurseryPointers_ = true;
    }
    dataRelocations_.writeUnsigned(offset.offset());
  }

  void branch(JitCode* c) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    BufferOffset bo = ma_call(zero, c->raw(), scratch);
    addPendingJump(bo, ImmPtr(c->raw()), RelocationKind::JITCODE);
  }
  void branch(const Register reg) { jr(reg); }
  BufferOffset ret() {
    ma_pop(LinkRegister);
    return jalr(zero, LinkRegister, 0);
  }
  inline void retn(Imm32 n);
  void push(Imm32 imm) {
    if (imm.value == 0) {
      ma_push(zero);
    } else {
      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();
      ma_li(scratch, imm);
      ma_push(scratch);
    }
  }
  void push(ImmWord imm) {
    if (imm.value == 0) {
      ma_push(zero);
    } else {
      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();
      ma_li(scratch, imm);
      ma_push(scratch);
    }
  }
  void push(ImmGCPtr imm) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, imm);
    ma_push(scratch);
  }
  void push(const Address& address) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    loadPtr(address, scratch);
    ma_push(scratch);
  }
  void push(Register reg) { ma_push(reg); }
  void push(FloatRegister reg) { ma_push(reg); }
  void pop(Register reg) { ma_pop(reg); }
  void pop(FloatRegister reg) { ma_pop(reg); }

  template <typename... Regs>
  void pushRegs(const Regs&... regs) {
    static_assert((std::is_convertible_v<Regs, Register> && ...));
    static_assert(sizeof...(Regs) > 0);

    if (((static_cast<Register>(regs) == StackPointer) || ...)) {
      (ma_push(regs), ...);
      return;
    }

    int32_t offset = int32_t(sizeof...(Regs) * sizeof(intptr_t));
    ma_sub64(StackPointer, StackPointer, Imm32(offset));
    (storePtr(regs, Address(StackPointer, offset -= int32_t(sizeof(intptr_t)))),
     ...);
  }

  template <typename... Regs>
  void popRegs(const Regs&... regs) {
    static_assert((std::is_convertible_v<Regs, Register> && ...));
    static_assert(sizeof...(Regs) > 0);

    if (((static_cast<Register>(regs) == StackPointer) || ...)) {
      (ma_pop(regs), ...);
      return;
    }

    int32_t offset = -int32_t(sizeof(intptr_t));
    (loadPtr(Address(StackPointer, offset += int32_t(sizeof(intptr_t))), regs),
     ...);
    ma_add64(StackPointer, StackPointer,
             Imm32(int32_t(sizeof...(Regs) * sizeof(intptr_t))));
  }

  // Toggle between ba and bn without changing the branch displacement.
  CodeOffset toggledJump(Label* label);

  // A fixed-width pointer load followed by a patchable delayed call.
  CodeOffset toggledCall(JitCode* target, bool enabled);

  static size_t ToggledCallSize(uint8_t* code) {
    return PointerSize + 2 * kInstrSize;
  }

  CodeOffset pushWithPatch(ImmWord imm) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    CodeOffset offset = movWithPatch(imm, scratch);
    ma_push(scratch);
    return offset;
  }

  CodeOffset movWithPatch(ImmWord imm, Register dest) {
    BufferOffset offset = ma_liPatchable(dest, imm);
    return CodeOffset(offset.getOffset());
  }
  CodeOffset movWithPatch(ImmPtr imm, Register dest) {
    BufferOffset offset = ma_liPatchable(dest, imm);
    return CodeOffset(offset.getOffset());
  }

  void writeCodePointer(CodeLabel* label) {
    label->patchAt()->bind(currentOffset());
    label->setLinkMode(CodeLabel::RawPointer);
    comment(".space 64bit [0xffff'ffff, 0xffff'ffff]");
    emit(uint32_t(-1));
    emit(uint32_t(-1));
  }

  void jump(Label* label) { MacroAssemblerSparc64::jump(label); }
  void jump(Register reg) { MacroAssemblerSparc64::jump(reg); }
  void jump(const Address& address) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    loadPtr(address, scratch);
    jr(scratch);
  }

  void jump(JitCode* code) { branch(code); }

  void jump(ImmPtr ptr) {
    BufferOffset bo = ma_jump(ptr);
    addPendingJump(bo, ptr, RelocationKind::HARDCODED);
  }

  void jump(TrampolinePtr code) { jump(ImmPtr(code.value)); }

  void splitSignExtTag(Register src, Register dest) {
    // Sign-extended tags fit the simm13 operand of subcc.
    srai(dest, src, JSVAL_TAG_SHIFT);
  }

  void splitSignExtTag(const ValueOperand& operand, Register dest) {
    splitSignExtTag(operand.valueReg(), dest);
  }

  void splitTagForTest(const ValueOperand& value, ScratchTagScope& tag) {
    splitSignExtTag(value, tag);
  }

  // unboxing code
  void unboxNonDouble(const ValueOperand& operand, Register dest,
                      JSValueType type) {
    unboxNonDouble(operand.valueReg(), dest, type);
  }

  template <typename T>
  void unboxNonDouble(T src, Register dest, JSValueType type) {
    MOZ_ASSERT(type != JSVAL_TYPE_DOUBLE);
    if (type == JSVAL_TYPE_INT32 || type == JSVAL_TYPE_BOOLEAN) {
      src.offset += 4;
      load32(src, dest);
      return;
    }
    loadPtr(src, dest);
    unboxNonDouble(dest, dest, type);
  }

  void unboxNonDouble(Register src, Register dest, JSValueType type) {
    MOZ_ASSERT(type != JSVAL_TYPE_DOUBLE);
    if (type == JSVAL_TYPE_INT32 || type == JSVAL_TYPE_BOOLEAN) {
      SignExtendWord(dest, src);
      return;
    }
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    MOZ_ASSERT(scratch != src);
    mov(ImmNegatedShiftedTag(type), scratch);
    add(dest, src, scratch);
  }

  void unboxGCThingForGCBarrier(const Address& src, Register dest) {
    loadPtr(src, dest);
    ExtractBits(dest, dest, 0, JSVAL_TAG_SHIFT);
  }
  void unboxGCThingForGCBarrier(const ValueOperand& src, Register dest) {
    ExtractBits(dest, src.valueReg(), 0, JSVAL_TAG_SHIFT);
  }

  void unboxWasmAnyRefGCThingForGCBarrier(const Address& src, Register dest) {
    static_assert(is_simm13(wasm::AnyRef::GCThingMask), "fits into andi");

    loadPtr(src, dest);
    andi(dest, dest, int16_t(wasm::AnyRef::GCThingMask));
  }

  void getWasmAnyRefGCThingChunk(Register src, Register dest) {
    MOZ_ASSERT(src != dest);
    movePtr(ImmWord(wasm::AnyRef::GCThingChunkMask), dest);
    and_(dest, dest, src);
  }

  // Like unboxGCThingForGCBarrier, but loads the GC thing's chunk base.
  void getGCThingValueChunk(const Address& src, Register dest) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    MOZ_ASSERT(scratch != dest);
    loadPtr(src, dest);
    andValueGCThingPayloadChunkMask(dest, scratch, dest);
  }
  void getGCThingValueChunk(const ValueOperand& src, Register dest) {
    MOZ_ASSERT(src.valueReg() != dest);
    andValueGCThingPayloadChunkMask(src.valueReg(), dest, dest);
  }
  // Ands src with ValueGCThingPayloadChunkMask into dest, using temp, which
  // may be dest but not src, for the mask.
  void andValueGCThingPayloadChunkMask(Register src, Register temp,
                                       Register dest) {
    MOZ_ASSERT(temp != src);

    movePtr(ImmWord(JS::detail::ValueGCThingPayloadChunkMask), temp);
    and_(dest, src, temp);
  }

  void unboxInt32(const ValueOperand& operand, Register dest);
  void unboxInt32(Register src, Register dest);
  void unboxInt32(const Address& src, Register dest);
  void unboxInt32(const BaseIndex& src, Register dest);
  void unboxBoolean(const ValueOperand& operand, Register dest);
  void unboxBoolean(Register src, Register dest);
  void unboxBoolean(const Address& src, Register dest);
  void unboxBoolean(const BaseIndex& src, Register dest);
  void unboxDouble(const ValueOperand& operand, FloatRegister dest);
  void unboxDouble(Register src, Register dest);
  void unboxDouble(const Address& src, FloatRegister dest);
  void unboxDouble(const BaseIndex& src, FloatRegister dest);
  void unboxString(const ValueOperand& operand, Register dest);
  void unboxString(Register src, Register dest);
  void unboxString(const Address& src, Register dest);
  void unboxSymbol(const ValueOperand& operand, Register dest);
  void unboxSymbol(Register src, Register dest);
  void unboxSymbol(const Address& src, Register dest);
  void unboxBigInt(const ValueOperand& operand, Register dest);
  void unboxBigInt(Register src, Register dest);
  void unboxBigInt(const Address& src, Register dest);
  void unboxObject(const ValueOperand& operand, Register dest);
  void unboxObject(Register src, Register dest);
  void unboxObject(const Address& src, Register dest);
  void unboxObject(const BaseIndex& src, Register dest) {
    unboxNonDouble(src, dest, JSVAL_TYPE_OBJECT);
  }
  void unboxValue(const ValueOperand& operand, AnyRegister dest,
                  JSValueType type);

  void notBoolean(const ValueOperand& val) {
    NegateBool(val.valueReg(), val.valueReg());
  }

  // boxing code
  void boxDouble(FloatRegister src, const ValueOperand& dest, FloatRegister);
  void boxNonDouble(JSValueType type, Register src, const ValueOperand& dest) {
    boxValue(type, src, dest.valueReg());
  }
  void boxNonDouble(Register type, Register src, const ValueOperand& dest) {
    boxValue(type, src, dest.valueReg());
  }

  // Extended unboxing API. If the payload is already in a register, returns
  // that register. Otherwise, provides a move to the given scratch register,
  // and returns that.
  [[nodiscard]] Register extractObject(const Address& address,
                                       Register scratch);
  [[nodiscard]] Register extractObject(const ValueOperand& value,
                                       Register scratch) {
    unboxObject(value, scratch);
    return scratch;
  }
  [[nodiscard]] Register extractString(const ValueOperand& value,
                                       Register scratch) {
    unboxString(value, scratch);
    return scratch;
  }
  [[nodiscard]] Register extractSymbol(const ValueOperand& value,
                                       Register scratch) {
    unboxSymbol(value, scratch);
    return scratch;
  }
  [[nodiscard]] Register extractInt32(const ValueOperand& value,
                                      Register scratch) {
    unboxInt32(value, scratch);
    return scratch;
  }
  [[nodiscard]] Register extractBoolean(const ValueOperand& value,
                                        Register scratch) {
    unboxBoolean(value, scratch);
    return scratch;
  }
  [[nodiscard]] Register extractTag(const Address& address, Register scratch);
  [[nodiscard]] Register extractTag(const BaseIndex& address, Register scratch);
  [[nodiscard]] Register extractTag(const ValueOperand& value,
                                    Register scratch) {
    splitSignExtTag(value, scratch);
    return scratch;
  }

  // Branch on the tag of a Value in memory by comparing its upper word with
  // ImmTagUpperWord(tag), which takes one instruction fewer than loading the
  // Value and extracting the sign-extended tag. The upper word equals
  // ImmTagUpperWord(tag) for the types whose payload fits in 32 bits, and for
  // all types it compares unsigned in the same order as the tag, because the
  // payload bits below the shifted tag are less than 1 << 15. The equality
  // tests of the pointer types extract the tag because their payload reaches
  // into the upper word.
  template <typename T>
  void branchTestTagUpperWord(Condition cond, const T& address, JSValueTag tag,
                              Label* label) {
    T upperWord = address;
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    load32(upperWord, scratch);
    ma_b(scratch, ImmTagUpperWord(tag), label, cond, ShortJump);
  }

  void loadInt32OrDouble(const Address& src, FloatRegister dest);
  void loadInt32OrDouble(const BaseIndex& src, FloatRegister dest);
  void loadConstantDouble(double dp, FloatRegister dest);
  void loadConstantFloat32(float f, FloatRegister dest);

  void testNullSet(Condition cond, const ValueOperand& value, Register dest);

  void testObjectSet(Condition cond, const ValueOperand& value, Register dest);

  void testUndefinedSet(Condition cond, const ValueOperand& value,
                        Register dest);

  // higher level tag testing code
  Address ToPayload(Address value) {
    value.offset += 4;
    return value;
  }

  template <typename T>
  void loadUnboxedValue(const T& address, MIRType type, AnyRegister dest) {
    if (dest.isFloat()) {
      loadInt32OrDouble(address, dest.fpu());
    } else {
      unboxNonDouble(address, dest.gpr(), ValueTypeFromMIRType(type));
    }
  }

  void boxValue(JSValueType type, Register src, Register dest);
  void boxValue(Register type, Register src, Register dest);

  void storeValue(ValueOperand val, const Address& dest);
  void storeValue(ValueOperand val, const BaseIndex& dest);
  void storeValue(JSValueType type, Register reg, Address dest);
  void storeValue(JSValueType type, Register reg, BaseIndex dest);
  void storeValue(const Value& val, Address dest);
  void storeValue(const Value& val, BaseIndex dest);
  void storeValue(const Address& src, const Address& dest, Register temp) {
    loadPtr(src, temp);
    storePtr(temp, dest);
  }

  void storePrivateValue(Register src, const Address& dest) {
    storePtr(src, dest);
  }
  void storePrivateValue(ImmGCPtr imm, const Address& dest) {
    storePtr(imm, dest);
  }

  void loadValue(Address src, ValueOperand val);
  void loadValue(const BaseIndex& src, ValueOperand val);

  // Use ASI_PRIMARY_LITTLE for aligned bytecode and packed Latin-1
  // operands. Never read beyond the requested range at a page boundary.
  template <typename T>
  FaultingCodeRange loadUnaligned(const T& src, Register dest, unsigned width,
                                  bool sign, bool littleEndian = false,
                                  FaultingCodeRange* unaligned = nullptr) {
    MOZ_ASSERT(dest != g1 && dest != l7);
    MOZ_ASSERT(width == 2 || width == 4 || width == 8);
    computeEffectiveAddress(src, l7);
    Label slow, done;
    andi(g1, l7, width - 1);
    cmp(g1, 0);
    branchCC(NotEqual, &slow);
    FaultingCodeRange access(currentOffset());
    if (littleEndian) {
      unsigned op = width == 8   ? 0x1b
                    : width == 4 ? (sign ? 0x18 : 0x10)
                                 : (sign ? 0x1a : 0x12);
      emit(format3(3, op, dest.code(), l7.code(),
                   uint32_t(sparc64::ASI::PrimaryLittle) << 5));
    } else if (width == 8) {
      ld(dest, l7, 0);
    } else if (width == 4) {
      lw(dest, l7, 0);
    } else if (sign) {
      lh(dest, l7, 0);
    } else {
      lhu(dest, l7, 0);
    }
    branchAlways(&done);
    bind(&slow);
    if (unaligned) {
      // The highest addressed byte is the only one that can fault. Linear
      // memory grows upwards and the base and index were bounds checked.
      MOZ_ASSERT(littleEndian);
      *unaligned = FaultingCodeRange(currentOffset());
    }
    auto byte = [&](unsigned i) { return littleEndian ? width - 1 - i : i; };
    if (sign) {
      lb(dest, l7, byte(0));
    } else {
      lbu(dest, l7, byte(0));
    }
    for (unsigned i = 1; i < width; ++i) {
      lbu(g1, l7, byte(i));
      slli(dest, dest, 8);
      or_(dest, dest, g1);
    }
    bind(&done);
    return access;
  }

  template <typename T>
  void loadLittleEndian(const T& src, Register dest, unsigned width) {
    loadUnaligned(src, dest, width, width == 4, true);
  }

  template <typename T>
  FaultingCodeRange storeUnaligned(Register src, const T& dest, unsigned width,
                                   bool littleEndian = false,
                                   FaultingCodeRange* unaligned = nullptr) {
    MOZ_ASSERT(src != g1 && src != l7);
    MOZ_ASSERT(width == 2 || width == 4 || width == 8);
    computeEffectiveAddress(dest, l7);
    Label slow, done;
    andi(g1, l7, width - 1);
    cmp(g1, 0);
    branchCC(NotEqual, &slow);
    FaultingCodeRange access(currentOffset());
    if (littleEndian) {
      // stxa, stwa and stha with a fixed ASI and a zero index.
      unsigned op = width == 8 ? 0x1e : width == 4 ? 0x14 : 0x16;
      emit(format3(3, op, src.code(), l7.code(),
                   uint32_t(sparc64::ASI::PrimaryLittle) << 5));
    } else if (width == 8) {
      sd(src, l7, 0);
    } else if (width == 4) {
      sw(src, l7, 0);
    } else {
      sh(src, l7, 0);
    }
    branchAlways(&done);
    bind(&slow);
    if (unaligned) {
      // Fault on the last byte before committing any lower bytes. A
      // trapping Wasm store must leave the entire memory unchanged.
      MOZ_ASSERT(littleEndian);
      for (unsigned i = width - 1; i; --i) {
        srli(g1, src, i * 8);
        if (i == width - 1) {
          *unaligned = FaultingCodeRange(currentOffset());
        }
        sb(g1, l7, i);
      }
      sb(src, l7, 0);
    } else {
      auto byte = [&](unsigned i) { return littleEndian ? i : width - 1 - i; };
      sb(src, l7, byte(0));
      for (unsigned i = 1; i < width; ++i) {
        srli(g1, src, i * 8);
        sb(g1, l7, byte(i));
      }
    }
    bind(&done);
    return access;
  }

  void loadUnalignedValue(const Address& src, ValueOperand dest) {
    loadUnaligned(src, dest.valueReg(), 8, false);
  }

  void tagValue(JSValueType type, Register payload, ValueOperand dest);

  void pushValue(ValueOperand val);
  void popValue(ValueOperand val);
  void pushValue(const Value& val) {
    if (val.isGCThing()) {
      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();
      CodeOffset offset = movWithPatch(ImmWord(val.asRawBits()), scratch);
      writeDataRelocation(val, offset);
      push(scratch);
    } else {
      push(ImmWord(val.asRawBits()));
    }
  }
  void pushValue(JSValueType type, Register reg) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    boxValue(type, reg, scratch);
    push(scratch);
  }
  void pushValue(const Address& addr);
  void pushValue(const BaseIndex& addr, Register scratch) {
    loadValue(addr, ValueOperand(scratch));
    pushValue(ValueOperand(scratch));
  }

  void handleFailureWithHandlerTail(Label* profilerExitTail, Label* bailoutTail,
                                    uint32_t* returnValueCheckOffset);

  /////////////////////////////////////////////////////////////////
  // Common interface.
  /////////////////////////////////////////////////////////////////
 public:
  // The following functions are exposed for use in platform-shared code.

  inline void incrementInt32Value(const Address& addr);

  void move32(Imm32 imm, Register dest);
  void move32(Register src, Register dest);

  void movePtr(Register src, Register dest);
  void movePtr(ImmWord imm, Register dest);
  void movePtr(ImmPtr imm, Register dest);
  void movePtr(wasm::SymbolicAddress imm, Register dest);
  void movePtr(ImmGCPtr imm, Register dest);

  FaultingCodeRange load8SignExtend(const Address& address, Register dest);
  FaultingCodeRange load8SignExtend(const BaseIndex& src, Register dest);

  FaultingCodeRange load8ZeroExtend(const Address& address, Register dest);
  FaultingCodeRange load8ZeroExtend(const BaseIndex& src, Register dest);

  FaultingCodeRange load16SignExtend(const Address& address, Register dest);
  FaultingCodeRange load16SignExtend(const BaseIndex& src, Register dest);

  template <typename S>
  void load16UnalignedSignExtend(const S& src, Register dest) {
    loadUnaligned(src, dest, 2, true);
  }

  FaultingCodeRange load16ZeroExtend(const Address& address, Register dest);
  FaultingCodeRange load16ZeroExtend(const BaseIndex& src, Register dest);

  template <typename S>
  void load16UnalignedZeroExtend(const S& src, Register dest) {
    loadUnaligned(src, dest, 2, false);
  }

  FaultingCodeRange load32(const Address& address, Register dest);
  FaultingCodeRange load32(const BaseIndex& address, Register dest);
  FaultingCodeRange load32(AbsoluteAddress address, Register dest);
  FaultingCodeRange load32(wasm::SymbolicAddress address, Register dest);

  template <typename S>
  void load32Unaligned(const S& src, Register dest) {
    loadUnaligned(src, dest, 4, true);
  }

  FaultingCodeRange load64(const Address& address, Register64 dest) {
    return loadPtr(address, dest.reg);
  }
  FaultingCodeRange load64(const BaseIndex& address, Register64 dest) {
    return loadPtr(address, dest.reg);
  }

  FaultingCodeRange loadDouble(const Address& addr, FloatRegister dest) {
    return ma_loadDouble(dest, addr);
  }
  FaultingCodeRange loadDouble(const BaseIndex& src, FloatRegister dest) {
    return ma_loadDouble(dest, src);
  }

  FaultingCodeRange loadFloat32(const Address& addr, FloatRegister dest) {
    return ma_loadFloat(dest, addr);
  }
  FaultingCodeRange loadFloat32(const BaseIndex& src, FloatRegister dest) {
    return ma_loadFloat(dest, src);
  }

  FaultingCodeRange loadFloat16(const Address& addr, FloatRegister dest,
                                Register) {
    return ma_loadFloat16(dest, addr);
  }
  FaultingCodeRange loadFloat16(const BaseIndex& src, FloatRegister dest,
                                Register) {
    return ma_loadFloat16(dest, src);
  }

  template <typename S>
  FaultingCodeRange load64Unaligned(const S& src, Register64 dest) {
    return loadUnaligned(src, dest.reg, 8, false);
  }

  FaultingCodeRange loadPtr(const Address& address, Register dest);
  FaultingCodeRange loadPtr(const BaseIndex& src, Register dest);
  FaultingCodeRange loadPtr(AbsoluteAddress address, Register dest);
  FaultingCodeRange loadPtr(wasm::SymbolicAddress address, Register dest);

  FaultingCodeRange loadPrivate(const Address& address, Register dest);

  FaultingCodeRange store8(Register src, const Address& address);
  FaultingCodeRange store8(Imm32 imm, const Address& address);
  FaultingCodeRange store8(Register src, const BaseIndex& address);
  FaultingCodeRange store8(Imm32 imm, const BaseIndex& address);

  FaultingCodeRange store16(Register src, const Address& address);
  FaultingCodeRange store16(Imm32 imm, const Address& address);
  FaultingCodeRange store16(Register src, const BaseIndex& address);
  FaultingCodeRange store16(Imm32 imm, const BaseIndex& address);

  template <typename T>
  FaultingCodeRange store16Unaligned(Register src, const T& dest) {
    return storeUnaligned(src, dest, 2);
  }

  FaultingCodeRange store32(Register src, AbsoluteAddress address);
  FaultingCodeRange store32(Register src, const Address& address);
  FaultingCodeRange store32(Register src, const BaseIndex& address);
  FaultingCodeRange store32(Imm32 src, const Address& address);
  FaultingCodeRange store32(Imm32 src, const BaseIndex& address);

  void store32_NoSecondScratch(Imm32 src, const Address& address) {
    store32(src, address);
  }

  template <typename T>
  void store32Unaligned(Register src, const T& dest) {
    storeUnaligned(src, dest, 4);
  }

  FaultingCodeRange store64(Imm64 imm, Address address) {
    return storePtr(ImmWord(imm.value), address);
  }
  FaultingCodeRange store64(Imm64 imm, const BaseIndex& address) {
    return storePtr(ImmWord(imm.value), address);
  }

  FaultingCodeRange store64(Register64 src, Address address) {
    return storePtr(src.reg, address);
  }
  FaultingCodeRange store64(Register64 src, const BaseIndex& address) {
    return storePtr(src.reg, address);
  }

  template <typename T>
  FaultingCodeRange store64Unaligned(Register64 src, const T& dest) {
    return storeUnaligned(src.reg, dest, 8);
  }

  template <typename T>
  FaultingCodeRange storePtr(ImmWord imm, T address);
  template <typename T>
  FaultingCodeRange storePtr(ImmPtr imm, T address);
  template <typename T>
  FaultingCodeRange storePtr(ImmGCPtr imm, T address);
  FaultingCodeRange storePtr(Register src, const Address& address);
  FaultingCodeRange storePtr(Register src, const BaseIndex& address);
  FaultingCodeRange storePtr(Register src, AbsoluteAddress dest);

  void moveDouble(FloatRegister src, FloatRegister dest) { fmv_d(dest, src); }

  void zeroDouble(FloatRegister reg) { fmv_d_x(reg, zero); }

  void convertUInt64ToDouble(Register src, FloatRegister dest);

  void resumableBreakpoint(uint32_t value = 0);
  void crash();

  void checkStackAlignment() {
#ifdef DEBUG
    Label aligned;
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    andi(scratch, StackPointer, ABIStackAlignment - 1);
    ma_b(scratch, zero, &aligned, Equal, ShortJump);
    crash();
    bind(&aligned);
#endif
  };

  static void calculateAlignedStackPointer(void** stackPointer);

  void minMax32(Register lhs, Register rhs, Register dest, bool isMax);
  void minMax32(Register lhs, Imm32 rhs, Register dest, bool isMax);

  void minMaxPtr(Register lhs, Register rhs, Register dest, bool isMax);
  void minMaxPtr(Register lhs, ImmWord rhs, Register dest, bool isMax);

  void cmpPtrSet(Assembler::Condition cond, Address lhs, ImmPtr rhs,
                 Register dest);
  void cmpPtrSet(Assembler::Condition cond, Register lhs, Address rhs,
                 Register dest);
  void cmpPtrSet(Assembler::Condition cond, Address lhs, Register rhs,
                 Register dest);

  void cmp32Set(Assembler::Condition cond, Register lhs, Address rhs,
                Register dest);

 protected:
  bool buildOOLFakeExitFrame(void* fakeReturnAddr);

 public:
  void abiret() { jr(LinkRegister); }

  void moveFloat32(FloatRegister src, FloatRegister dest) { fmv_s(dest, src); }

  // Instrumentation for entering and leaving the profiler.
  void profilerEnterFrame(Register framePtr, Register scratch);
  void profilerExitFrame();
};

typedef MacroAssemblerSparc64Compat MacroAssemblerSpecific;

}  // namespace jit
}  // namespace js

#endif /* jit_sparc64_MacroAssembler_sparc64_h */
