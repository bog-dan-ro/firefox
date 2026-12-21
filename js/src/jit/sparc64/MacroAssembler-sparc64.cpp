/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Copyright 2021 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
#include "jit/sparc64/MacroAssembler-sparc64.h"

#include "mozilla/Casting.h"
#include "mozilla/DebugOnly.h"

#include <bit>
#include <cstdint>

#include "jit/Bailouts.h"
#include "jit/BaselineFrame.h"
#include "jit/JitFrames.h"
#include "jit/JitRuntime.h"
#include "jit/MacroAssembler.h"
#include "jit/MoveEmitter.h"
#include "jit/ProcessExecutableMemory.h"
#include "util/Memory.h"
#include "util/PortableMath.h"
#include "vm/JitActivation.h"  // jit::JitActivation
#include "vm/JSContext.h"
#include "wasm/WasmStubs.h"

#include "jit/MacroAssembler-inl.h"

namespace js {
namespace jit {

MacroAssembler& MacroAssemblerSparc64::asMasm() {
  return *static_cast<MacroAssembler*>(this);
}

const MacroAssembler& MacroAssemblerSparc64::asMasm() const {
  return *static_cast<const MacroAssembler*>(this);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Register lhs, ImmWord imm,
                                       Condition c) {
  if (is_int32(imm.value)) {
    ma_cmp_set(dst, lhs, Imm32(int32_t(imm.value)), c);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, imm);
    ma_cmp_set(dst, lhs, scratch, c);
  }
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Register lhs, ImmPtr imm,
                                       Condition c) {
  ma_cmp_set(dst, lhs, ImmWord(uintptr_t(imm.value)), c);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Register lhs, ImmGCPtr imm,
                                       Condition c) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  ma_li(scratch, imm);
  ma_cmp_set(dst, lhs, scratch, c);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Address address,
                                       Register rhs, Condition c) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  ma_load(scratch2, address, SizeDouble);
  ma_cmp_set(dst, scratch2, rhs, c);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Address address, Imm32 imm,
                                       Condition c) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  ma_load(scratch2, address, SizeWord);
  ma_cmp_set(dst, scratch2, imm, c);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Address address,
                                       ImmWord imm, Condition c) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  ma_load(scratch2, address, SizeDouble);
  ma_cmp_set(dst, scratch2, imm, c);
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Register lhs, Imm32 imm,
                                       Condition c) {
  if (is_intn(imm.value, 13)) {
    compareSetImm(dst, lhs, imm.value, c);
  } else {
    loadImmediate(g1, imm.value);
    compareSet(dst, lhs, g1, c);
  }
}

void MacroAssemblerSparc64::ma_cmp_set(Register dst, Register lhs, Register rhs,
                                       Condition c) {
  if (c == Zero || c == NonZero || c == Signed || c == NotSigned) {
    MOZ_ASSERT(lhs == rhs);
    rhs = zero;
  }
  compareSet(dst, lhs, rhs, c);
}

void MacroAssemblerSparc64::ma_cmp_mv(Register dst, Register lhs, Register rhs,
                                      Register src, Condition c) {
  cmp(lhs, rhs);
  moveOnCondition(dst, src, c);
}

void MacroAssemblerSparc64::ma_cmp_mv(Register dst, Register lhs, Imm32 rhs,
                                      Register src, Condition c) {
  if (is_intn(rhs.value, 13)) {
    cmp(lhs, rhs.value);
  } else {
    loadImmediate(g1, rhs.value);
    cmp(lhs, g1);
  }
  moveOnCondition(dst, src, c);
}

void MacroAssemblerSparc64::ma_cselz(Register rd, Register rs1, Register rs2,
                                     Register rc, Register rtmp) {
  cmp(rc, 0);
  if (rd == rs1) {
    moveOnCondition(rd, rs2, NotEqual);
  } else {
    ma_mv(rd, rs2);
    moveOnCondition(rd, rs1, Equal);
  }
}

void MacroAssemblerSparc64::ma_cselnz(Register rd, Register rs1, Register rs2,
                                      Register rc, Register rtmp) {
  ma_cselz(rd, rs2, rs1, rc, rtmp);
}

void MacroAssemblerSparc64::ma_compareF32(Register rd, DoubleCondition cc,
                                          FloatRegister a, FloatRegister b) {
  compareFloatSet(rd, a, b, cc, true);
}

void MacroAssemblerSparc64::ma_compareF64(Register rd, DoubleCondition cc,
                                          FloatRegister a, FloatRegister b) {
  compareFloatSet(rd, a, b, cc, false);
}

void MacroAssemblerSparc64Compat::movePtr(Register src, Register dest) {
  ma_mv(dest, src);
}
void MacroAssemblerSparc64Compat::movePtr(ImmWord imm, Register dest) {
  ma_li(dest, imm);
}

void MacroAssemblerSparc64Compat::movePtr(ImmGCPtr imm, Register dest) {
  ma_li(dest, imm);
}

void MacroAssemblerSparc64Compat::movePtr(ImmPtr imm, Register dest) {
  movePtr(ImmWord(uintptr_t(imm.value)), dest);
}
void MacroAssemblerSparc64Compat::movePtr(wasm::SymbolicAddress imm,
                                          Register dest) {
  BufferOffset offset = ma_liPatchable(dest, ImmWord(-1));
  append(wasm::SymbolicAccess(CodeOffset(offset.getOffset()), imm));
}

bool MacroAssemblerSparc64Compat::buildOOLFakeExitFrame(void* fakeReturnAddr) {
  asMasm().Push(FrameDescriptor(FrameType::IonJS));  // descriptor_
  asMasm().Push(ImmPtr(fakeReturnAddr));
  asMasm().Push(FramePointer);
  return true;
}

void MacroAssemblerSparc64Compat::convertUInt32ToDouble(Register src,
                                                        FloatRegister dest) {
  fcvt_d_wu(dest, src);
}

void MacroAssemblerSparc64Compat::convertUInt64ToDouble(Register src,
                                                        FloatRegister dest) {
  fcvt_d_lu(dest, src);
}

void MacroAssemblerSparc64Compat::convertUInt32ToFloat32(Register src,
                                                         FloatRegister dest) {
  fcvt_s_wu(dest, src);
}

void MacroAssemblerSparc64Compat::convertDoubleToFloat32(FloatRegister src,
                                                         FloatRegister dest) {
  fcvt_s_d(dest, src);
}

void MacroAssemblerSparc64Compat::minMax32(Register lhs, Register rhs,
                                           Register dest, bool isMax) {
  if (rhs == dest) {
    std::swap(lhs, rhs);
  }

  auto cond = isMax ? Assembler::GreaterThan : Assembler::LessThan;
  if (lhs != dest) {
    move32(lhs, dest);
  }
  asMasm().cmp32Move32(cond, rhs, lhs, rhs, dest);
}

void MacroAssemblerSparc64Compat::minMax32(Register lhs, Imm32 rhs,
                                           Register dest, bool isMax) {
  if (rhs.value == 0) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    if (isMax) {
      // dest = -(lhs > 0 ? 1 : 0) & lhs
      sgtz(scratch, lhs);
      neg(scratch, scratch);
      and_(dest, lhs, scratch);
    } else {
      // dest = (lhs >> 31) & lhs
      sraiw(scratch, lhs, 31);
      and_(dest, lhs, scratch);
    }
    return;
  }

  auto cond =
      isMax ? Assembler::GreaterThanOrEqual : Assembler::LessThanOrEqual;
  if (lhs != dest) {
    move32(lhs, dest);
  }
  Label done;
  asMasm().branch32(cond, lhs, rhs, &done);
  move32(rhs, dest);
  bind(&done);
}

void MacroAssemblerSparc64Compat::minMaxPtr(Register lhs, Register rhs,
                                            Register dest, bool isMax) {
  if (rhs == dest) {
    std::swap(lhs, rhs);
  }

  auto cond = isMax ? Assembler::GreaterThan : Assembler::LessThan;
  if (lhs != dest) {
    movePtr(lhs, dest);
  }
  asMasm().cmpPtrMovePtr(cond, rhs, lhs, rhs, dest);
}

void MacroAssemblerSparc64Compat::minMaxPtr(Register lhs, ImmWord rhs,
                                            Register dest, bool isMax) {
  if (rhs.value == 0) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    if (isMax) {
      // dest = -(lhs > 0 ? 1 : 0) & lhs
      sgtz(scratch, lhs);
      neg(scratch, scratch);
      and_(dest, lhs, scratch);
    } else {
      // dest = (lhs >> 63) & lhs
      srai(scratch, lhs, 63);
      and_(dest, lhs, scratch);
    }
    return;
  }

  auto cond =
      isMax ? Assembler::GreaterThanOrEqual : Assembler::LessThanOrEqual;
  if (lhs != dest) {
    movePtr(lhs, dest);
  }
  Label done;
  asMasm().branchPtr(cond, lhs, rhs, &done);
  movePtr(rhs, dest);
  bind(&done);
}

template <typename F>
void MacroAssemblerSparc64::RoundHelper(FloatRegister dst, FloatRegister src,
                                        FPURoundingMode mode) {
  roundFloating(dst, src, std::is_same_v<F, float>, mode);
}

void MacroAssemblerSparc64::Trunc_uw_d(Register rd, FloatRegister fs,
                                       Register result, bool Inexact) {
  convertFloating(rd, fs, false, false, true, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_w_d(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, false, false, false, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_uw_s(Register rd, FloatRegister fs,
                                       Register result, bool Inexact) {
  convertFloating(rd, fs, true, false, true, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_w_s(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, true, false, false, RTZ, result, Inexact);
}
void MacroAssemblerSparc64::Trunc_ul_d(Register rd, FloatRegister fs,
                                       Register result, bool Inexact) {
  convertFloating(rd, fs, false, true, true, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_l_d(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, false, true, false, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_ul_s(Register rd, FloatRegister fs,
                                       Register result, bool Inexact) {
  convertFloating(rd, fs, true, true, true, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Trunc_l_s(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, true, true, false, RTZ, result, Inexact);
}

void MacroAssemblerSparc64::Floor_d_d(FloatRegister fd, FloatRegister fs) {
  RoundHelper<double>(fd, fs, RDN);
}

void MacroAssemblerSparc64::Ceil_d_d(FloatRegister fd, FloatRegister fs) {
  RoundHelper<double>(fd, fs, RUP);
}

void MacroAssemblerSparc64::Trunc_d_d(FloatRegister fd, FloatRegister fs) {
  RoundHelper<double>(fd, fs, RTZ);
}

void MacroAssemblerSparc64::Round_d_d(FloatRegister fd, FloatRegister fs) {
  RoundHelper<double>(fd, fs, RNE);
}

void MacroAssemblerSparc64::Floor_s_s(FloatRegister fd, FloatRegister fs) {
  RoundHelper<float>(fd, fs, RDN);
}

void MacroAssemblerSparc64::Ceil_s_s(FloatRegister fd, FloatRegister fs) {
  RoundHelper<float>(fd, fs, RUP);
}

void MacroAssemblerSparc64::Trunc_s_s(FloatRegister fd, FloatRegister fs) {
  RoundHelper<float>(fd, fs, RTZ);
}

void MacroAssemblerSparc64::Round_s_s(FloatRegister fd, FloatRegister fs) {
  RoundHelper<float>(fd, fs, RNE);
}

void MacroAssemblerSparc64::Round_w_s(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, true, false, false, RNE, result, Inexact);
}

void MacroAssemblerSparc64::Round_w_d(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, false, false, false, RNE, result, Inexact);
}

void MacroAssemblerSparc64::Ceil_w_s(Register rd, FloatRegister fs,
                                     Register result, bool Inexact) {
  convertFloating(rd, fs, true, false, false, RUP, result, Inexact);
}

void MacroAssemblerSparc64::Ceil_l_d(Register rd, FloatRegister fs,
                                     Register result, bool Inexact) {
  convertFloating(rd, fs, false, true, false, RUP, result, Inexact);
}

void MacroAssemblerSparc64::Ceil_l_s(Register rd, FloatRegister fs,
                                     Register result, bool Inexact) {
  convertFloating(rd, fs, true, true, false, RUP, result, Inexact);
}

void MacroAssemblerSparc64::Ceil_w_d(Register rd, FloatRegister fs,
                                     Register result, bool Inexact) {
  convertFloating(rd, fs, false, false, false, RUP, result, Inexact);
}

void MacroAssemblerSparc64::Floor_w_s(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, true, false, false, RDN, result, Inexact);
}

void MacroAssemblerSparc64::Floor_w_d(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, false, false, false, RDN, result, Inexact);
}

void MacroAssemblerSparc64::Floor_l_s(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, true, true, false, RDN, result, Inexact);
}

void MacroAssemblerSparc64::Floor_l_d(Register rd, FloatRegister fs,
                                      Register result, bool Inexact) {
  convertFloating(rd, fs, false, true, false, RDN, result, Inexact);
}

void MacroAssemblerSparc64::RoundMaxMag_l_s(Register rd, FloatRegister fs,
                                            Register result, bool Inexact) {
  convertFloating(rd, fs, true, true, false, RMM, result, Inexact);
}

void MacroAssemblerSparc64::RoundMaxMag_l_d(Register rd, FloatRegister fs,
                                            Register result, bool Inexact) {
  convertFloating(rd, fs, false, true, false, RMM, result, Inexact);
}

// Checks whether a double is representable as a 32-bit integer. If so, the
// integer is written to the output register. Otherwise, a bailout is taken to
// the given snapshot. This function overwrites the scratch float register.
void MacroAssemblerSparc64Compat::convertDoubleToInt32(FloatRegister src,
                                                       Register dest,
                                                       Label* fail,
                                                       bool negativeZeroCheck) {
  if (negativeZeroCheck) {
    fmv_x_d(dest, src);
    ma_b(dest, ImmWord(uintptr_t(1) << 63), fail, Equal, ShortJump);
  }
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  Trunc_w_d(dest, src, scratch, true);
  ma_b(scratch, Imm32(0), fail, Equal, ShortJump);
}

void MacroAssemblerSparc64Compat::convertDoubleToPtr(FloatRegister src,
                                                     Register dest, Label* fail,
                                                     bool negativeZeroCheck) {
  if (negativeZeroCheck) {
    fmv_x_d(dest, src);
    ma_b(dest, ImmWord(uintptr_t(1) << 63), fail, Equal, ShortJump);
  }
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  Trunc_l_d(dest, src, scratch, true);
  ma_b(scratch, Imm32(0), fail, Equal, ShortJump);
}

// Checks whether a float32 is representable as a 32-bit integer. If so, the
// integer is written to the output register. Otherwise, a bailout is taken to
// the given snapshot. This function overwrites the scratch float register.
void MacroAssemblerSparc64Compat::convertFloat32ToInt32(
    FloatRegister src, Register dest, Label* fail, bool negativeZeroCheck) {
  if (negativeZeroCheck) {
    fmv_x_w(dest, src);
    ma_b(dest, Imm32(INT32_MIN), fail, Equal, ShortJump);
  }
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  Trunc_w_s(dest, src, scratch, true);
  ma_b(scratch, Imm32(0), fail, Equal, ShortJump);
}

void MacroAssemblerSparc64Compat::convertFloat32ToDouble(FloatRegister src,
                                                         FloatRegister dest) {
  fcvt_d_s(dest, src);
}

void MacroAssemblerSparc64Compat::convertInt32ToFloat32(Register src,
                                                        FloatRegister dest) {
  fcvt_s_w(dest, src);
}

void MacroAssemblerSparc64Compat::convertInt32ToFloat32(const Address& src,
                                                        FloatRegister dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  load32(src, scratch);
  fcvt_s_w(dest, scratch);
}

void MacroAssemblerSparc64Compat::truncateFloat32ModUint32(FloatRegister src,
                                                           Register dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Convert scalar to signed 64-bit fixed-point, rounding toward zero.
  // In the case of overflow or NaN, the output is saturated.
  // In the case of -0, the output is zero.
  Trunc_l_s(dest, src);

  // Unsigned subtraction of INT64_MAX returns 1 resp. 0 for INT64_{MIN,MAX}.
  ma_li(scratch, Imm64(0x7fff'ffff'ffff'ffff));
  sub(scratch, dest, scratch);

  // If scratch u< 2, then scratch = 0; else scratch = -1.
  sltiu(scratch, scratch, 2);
  addiw(scratch, scratch, -1);

  // Clear |dest| if the truncation result was saturated.
  and_(dest, dest, scratch);

  // Clear upper 32 bits.
  SignExtendWord(dest, dest);
}

// Memory.
std::pair<Register, int16_t> MacroAssemblerSparc64::computeAddress(
    Address address, UseScratchRegisterScope& temps) {
  if (is_intn(address.offset, 13)) {
    return {address.base, int16_t(address.offset)};
  }
  Register base = temps.Acquire();
  loadImmediate(base, address.offset);
  add(base, address.base, base);
  return {base, 0};
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadDouble(FloatRegister dest,
                                                       Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  fld(dest, base, encodedOffset);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadDouble(FloatRegister dest,
                                                       const BaseIndex& src) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  return ma_loadDouble(dest, address);
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadFloat(FloatRegister dest,
                                                      Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  flw(dest, base, encodedOffset);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadFloat(FloatRegister dest,
                                                      const BaseIndex& src) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  return ma_loadFloat(dest, address);
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadFloat16(FloatRegister dest,
                                                        Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  lhu(g1, base, encodedOffset);
  fmv_w_x(dest, g1);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_loadFloat16(FloatRegister dest,
                                                        const BaseIndex& src) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  return ma_loadFloat16(dest, address);
}

FaultingCodeRange MacroAssemblerSparc64::ma_load(Register dest, Address address,
                                                 LoadStoreSize size,
                                                 LoadStoreExtension extension) {
  // A capture copy in a large regular expression can emit more than
  // a megabyte of straight-line loads and stores between two branches.
  if (currentOffset() >= nextBranchPool_) {
    maybeEmitBranchPool();
  }
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  switch (size) {
    case SizeByte:
      if (ZeroExtend == extension) {
        lbu(dest, base, encodedOffset);
      } else {
        lb(dest, base, encodedOffset);
      }
      break;
    case SizeHalfWord:
      if (ZeroExtend == extension) {
        lhu(dest, base, encodedOffset);
      } else {
        lh(dest, base, encodedOffset);
      }
      break;
    case SizeWord:
      if (ZeroExtend == extension) {
        lwu(dest, base, encodedOffset);
      } else {
        lw(dest, base, encodedOffset);
      }
      break;
    case SizeDouble:
      ld(dest, base, encodedOffset);
      break;
    default:
      MOZ_CRASH("Invalid argument for ma_load");
  }
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_store(
    Register data, const BaseIndex& dest, LoadStoreSize size,
    LoadStoreExtension extension) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  return ma_store(data, address, size, extension);
}

FaultingCodeRange MacroAssemblerSparc64::ma_store(
    Imm32 imm, const BaseIndex& dest, LoadStoreSize size,
    LoadStoreExtension extension) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  return ma_store(imm, address, size, extension);
}

FaultingCodeRange MacroAssemblerSparc64::ma_store(
    Imm32 imm, Address address, LoadStoreSize size,
    LoadStoreExtension extension) {
  UseScratchRegisterScope temps(this);
  Register src;
  if (imm.value == 0) {
    src = zero;
  } else {
    src = temps.Acquire();
    ma_li(src, imm);
  }
  return ma_store(src, address, size, extension);
}

FaultingCodeRange MacroAssemblerSparc64::ma_store(
    Register data, Address address, LoadStoreSize size,
    LoadStoreExtension extension) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  switch (size) {
    case SizeByte:
      sb(data, base, encodedOffset);
      break;
    case SizeHalfWord:
      sh(data, base, encodedOffset);
      break;
    case SizeWord:
      sw(data, base, encodedOffset);
      break;
    case SizeDouble:
      sd(data, base, encodedOffset);
      break;
    default:
      MOZ_CRASH("Invalid argument for ma_store");
  }
  return fcr;
}

// Memory.
FaultingCodeRange MacroAssemblerSparc64::ma_storeDouble(FloatRegister src,
                                                        Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  fsd(src, base, encodedOffset);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_storeDouble(FloatRegister src,
                                                        const BaseIndex& dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  return ma_storeDouble(src, address);
}

FaultingCodeRange MacroAssemblerSparc64::ma_storeFloat(FloatRegister src,
                                                       Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  fsw(src, base, encodedOffset);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_storeFloat(FloatRegister src,
                                                       const BaseIndex& dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  return ma_storeFloat(src, address);
}

FaultingCodeRange MacroAssemblerSparc64::ma_storeFloat16(FloatRegister src,
                                                         Address address) {
  UseScratchRegisterScope temps(this);
  auto [base, encodedOffset] = computeAddress(address, temps);

  FaultingCodeRange fcr = FaultingCodeRange(currentOffset());
  fmv_x_w(g1, src);
  sh(g1, base, encodedOffset);
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::ma_storeFloat16(
    FloatRegister src, const BaseIndex& dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  return ma_storeFloat16(src, address);
}

Address MacroAssemblerSparc64::computeScaledAddress(
    const BaseIndex& address, UseScratchRegisterScope& temps,
    wasm::ZeroExtendIndex zeroExtend) {
  if (address.index == zero) {
    return Address(address.base, address.offset);
  }

  Register scratch = temps.Acquire();
  MOZ_ASSERT(scratch != address.base);
  MOZ_ASSERT(scratch != address.index);

  computeScaledAddress(address, scratch, zeroExtend);

  if (is_intn(address.offset, 13)) {
    return Address(scratch, address.offset);
  }
  loadImmediate(g1, address.offset);
  add(scratch, scratch, g1);
  return Address(scratch, 0);
}

void MacroAssemblerSparc64::computeScaledAddress(
    const BaseIndex& address, Register dest, wasm::ZeroExtendIndex zeroExtend) {
  Register base = address.base;
  Register index = address.index;
  int32_t shift = Imm32::ShiftOf(address.scale).value;
  MOZ_ASSERT(shift <= 3);

  if (index == zero) {
    if (dest != base) {
      ma_mv(dest, base);
    }
  } else if (shift && base == zero) {
    if (zeroExtend == wasm::ZeroExtendIndex::No) {
      slli(dest, index, shift);
    } else {
      slli(dest, index, 32);
      srli(dest, dest, 32 - shift);
    }
  } else if (shift) {
    UseScratchRegisterScope temps(this);
    Register tmp = dest == base ? temps.Acquire() : dest;
    if (zeroExtend == wasm::ZeroExtendIndex::No) {
      slli(tmp, index, shift);
    } else {
      slli(tmp, index, 32);
      srli(tmp, tmp, 32 - shift);
    }
    add(dest, base, tmp);
  } else {
    if (zeroExtend == wasm::ZeroExtendIndex::No) {
      add(dest, base, index);
    } else {
      UseScratchRegisterScope temps(this);
      Register tmp = dest == base ? temps.Acquire() : dest;

      ZeroExtendWord(tmp, index);
      add(dest, base, tmp);
    }
  }
}

Address MacroAssemblerSparc64::computeAbsoluteAddress(AbsoluteAddress address,
                                                      Register scratch) {
  int64_t value = int64_t(address.addr);
  int64_t low12 = int64_t(uint64_t(value) << 52) >> 52;
  ma_li(scratch, ImmWord(uint64_t(value - low12)));
  return Address(scratch, int32_t(low12));
}

void MacroAssemblerSparc64::computeScaledAddress32(const BaseIndex& address,
                                                   Register dest) {
  Register base = address.base;
  Register index = address.index;
  int32_t shift = Imm32::ShiftOf(address.scale).value;
  MOZ_ASSERT(shift <= 4);

  if (index == zero) {
    SignExtendWord(dest, base);
  } else if (shift && base == zero) {
    slliw(dest, index, shift);
  } else if (shift) {
    UseScratchRegisterScope temps(this);
    Register tmp = dest == base ? temps.Acquire() : dest;
    slliw(tmp, index, shift);
    addw(dest, base, tmp);
  } else {
    addw(dest, base, index);
  }
}

void MacroAssemblerSparc64Compat::profilerEnterFrame(Register framePtr,
                                                     Register scratch) {
  asMasm().loadJSContext(scratch);
  loadPtr(Address(scratch, offsetof(JSContext, profilingActivation_)), scratch);
  storePtr(framePtr,
           Address(scratch, JitActivation::offsetOfLastProfilingFrame()));
  storePtr(ImmPtr(nullptr),
           Address(scratch, JitActivation::offsetOfLastProfilingCallSite()));
}

void MacroAssemblerSparc64Compat::profilerExitFrame() {
  jump(asMasm().runtime()->jitRuntime()->getProfilerExitFrameTail());
}

void MacroAssemblerSparc64Compat::move32(Imm32 imm, Register dest) {
  ma_li(dest, imm);
}

void MacroAssemblerSparc64Compat::move32(Register src, Register dest) {
  SignExtendWord(dest, src);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load8ZeroExtend(
    const Address& address, Register dest) {
  return ma_load(dest, address, SizeByte, ZeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load8ZeroExtend(
    const BaseIndex& src, Register dest) {
  return ma_load(dest, src, SizeByte, ZeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load8SignExtend(
    const Address& address, Register dest) {
  return ma_load(dest, address, SizeByte, SignExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load8SignExtend(
    const BaseIndex& src, Register dest) {
  return ma_load(dest, src, SizeByte, SignExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load16ZeroExtend(
    const Address& address, Register dest) {
  return ma_load(dest, address, SizeHalfWord, ZeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load16ZeroExtend(
    const BaseIndex& src, Register dest) {
  return ma_load(dest, src, SizeHalfWord, ZeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load16SignExtend(
    const Address& address, Register dest) {
  return ma_load(dest, address, SizeHalfWord, SignExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load16SignExtend(
    const BaseIndex& src, Register dest) {
  return ma_load(dest, src, SizeHalfWord, SignExtend);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load32(const Address& address,
                                                      Register dest) {
  return ma_load(dest, address, SizeWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load32(const BaseIndex& address,
                                                      Register dest) {
  return ma_load(dest, address, SizeWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load32(AbsoluteAddress address,
                                                      Register dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  return load32(computeAbsoluteAddress(address, scratch), dest);
}

FaultingCodeRange MacroAssemblerSparc64Compat::load32(
    wasm::SymbolicAddress address, Register dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  movePtr(address, scratch);
  return load32(Address(scratch, 0), dest);
}

FaultingCodeRange MacroAssemblerSparc64Compat::loadPtr(const Address& address,
                                                       Register dest) {
  return ma_load(dest, address, SizeDouble);
}

FaultingCodeRange MacroAssemblerSparc64Compat::loadPtr(const BaseIndex& src,
                                                       Register dest) {
  return ma_load(dest, src, SizeDouble);
}

FaultingCodeRange MacroAssemblerSparc64Compat::loadPtr(AbsoluteAddress address,
                                                       Register dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  return loadPtr(computeAbsoluteAddress(address, scratch), dest);
}

FaultingCodeRange MacroAssemblerSparc64Compat::loadPtr(
    wasm::SymbolicAddress address, Register dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  movePtr(address, scratch);
  return loadPtr(Address(scratch, 0), dest);
}

FaultingCodeRange MacroAssemblerSparc64Compat::loadPrivate(
    const Address& address, Register dest) {
  return loadPtr(address, dest);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store8(Imm32 imm,
                                                      const Address& address) {
  return ma_store(imm, address, SizeByte);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store8(Register src,
                                                      const Address& address) {
  return ma_store(src, address, SizeByte);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store8(
    Imm32 imm, const BaseIndex& address) {
  return ma_store(imm, address, SizeByte);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store8(
    Register src, const BaseIndex& address) {
  return ma_store(src, address, SizeByte);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store16(Imm32 imm,
                                                       const Address& address) {
  return ma_store(imm, address, SizeHalfWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store16(Register src,
                                                       const Address& address) {
  return ma_store(src, address, SizeHalfWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store16(
    Imm32 imm, const BaseIndex& address) {
  return ma_store(imm, address, SizeHalfWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store16(
    Register src, const BaseIndex& address) {
  return ma_store(src, address, SizeHalfWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store32(
    Register src, AbsoluteAddress address) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  return store32(src, computeAbsoluteAddress(address, scratch));
}

FaultingCodeRange MacroAssemblerSparc64Compat::store32(Register src,
                                                       const Address& address) {
  return ma_store(src, address, SizeWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store32(Imm32 src,
                                                       const Address& address) {
  return ma_store(src, address, SizeWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store32(
    Imm32 src, const BaseIndex& address) {
  return ma_store(src, address, SizeWord);
}

FaultingCodeRange MacroAssemblerSparc64Compat::store32(
    Register src, const BaseIndex& address) {
  return ma_store(src, address, SizeWord);
}

template <typename T>
FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(ImmWord imm,
                                                        T address) {
  UseScratchRegisterScope temps(this);
  Register src;
  if (imm.value == 0) {
    src = zero;
  } else {
    src = temps.Acquire();
    ma_li(src, imm);
  }
  return ma_store(src, address, SizeDouble);
}

template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<Address>(
    ImmWord imm, Address address);
template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<BaseIndex>(
    ImmWord imm, BaseIndex address);

template <typename T>
FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(ImmPtr imm, T address) {
  return storePtr(ImmWord(uintptr_t(imm.value)), address);
}

template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<Address>(
    ImmPtr imm, Address address);
template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<BaseIndex>(
    ImmPtr imm, BaseIndex address);

template <typename T>
FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(ImmGCPtr imm,
                                                        T address) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  movePtr(imm, scratch);
  return storePtr(scratch, address);
}

template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<Address>(
    ImmGCPtr imm, Address address);
template FaultingCodeRange MacroAssemblerSparc64Compat::storePtr<BaseIndex>(
    ImmGCPtr imm, BaseIndex address);

FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(
    Register src, const Address& address) {
  return ma_store(src, address, SizeDouble);
}

FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(
    Register src, const BaseIndex& address) {
  return ma_store(src, address, SizeDouble);
}

FaultingCodeRange MacroAssemblerSparc64Compat::storePtr(Register src,
                                                        AbsoluteAddress dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  return storePtr(src, computeAbsoluteAddress(dest, scratch));
}

void MacroAssemblerSparc64Compat::testNullSet(Condition cond,
                                              const ValueOperand& value,
                                              Register dest) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  splitSignExtTag(value, dest);
  ma_cmp_set(dest, dest, ImmTagSignExt(JSVAL_TAG_NULL), cond);
}

void MacroAssemblerSparc64Compat::testObjectSet(Condition cond,
                                                const ValueOperand& value,
                                                Register dest) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  splitSignExtTag(value, dest);
  ma_cmp_set(dest, dest, ImmTagSignExt(JSVAL_TAG_OBJECT), cond);
}

void MacroAssemblerSparc64Compat::testUndefinedSet(Condition cond,
                                                   const ValueOperand& value,
                                                   Register dest) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  splitSignExtTag(value, dest);
  ma_cmp_set(dest, dest, ImmTagSignExt(JSVAL_TAG_UNDEFINED), cond);
}

void MacroAssemblerSparc64Compat::unboxInt32(const ValueOperand& operand,
                                             Register dest) {
  SignExtendWord(dest, operand.valueReg());
}

void MacroAssemblerSparc64Compat::unboxInt32(Register src, Register dest) {
  SignExtendWord(dest, src);
}

void MacroAssemblerSparc64Compat::unboxInt32(const Address& src,
                                             Register dest) {
  load32(ToPayload(src), dest);
}

void MacroAssemblerSparc64Compat::unboxInt32(const BaseIndex& src,
                                             Register dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  load32(ToPayload(address), dest);
}

void MacroAssemblerSparc64Compat::unboxBoolean(const ValueOperand& operand,
                                               Register dest) {
  SignExtendWord(dest, operand.valueReg());
}

void MacroAssemblerSparc64Compat::unboxBoolean(Register src, Register dest) {
  SignExtendWord(dest, src);
}

void MacroAssemblerSparc64Compat::unboxBoolean(const Address& src,
                                               Register dest) {
  load32(ToPayload(src), dest);
}

void MacroAssemblerSparc64Compat::unboxBoolean(const BaseIndex& src,
                                               Register dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  load32(ToPayload(address), dest);
}

void MacroAssemblerSparc64Compat::unboxDouble(const ValueOperand& operand,
                                              FloatRegister dest) {
  fmv_d_x(dest, operand.valueReg());
}

void MacroAssemblerSparc64Compat::unboxDouble(const Address& src,
                                              FloatRegister dest) {
  ma_loadDouble(dest, Address(src.base, src.offset));
}

void MacroAssemblerSparc64Compat::unboxDouble(const BaseIndex& src,
                                              FloatRegister dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  loadPtr(src, scratch);
  unboxDouble(ValueOperand(scratch), dest);
}

void MacroAssemblerSparc64Compat::unboxString(const ValueOperand& operand,
                                              Register dest) {
  unboxNonDouble(operand, dest, JSVAL_TYPE_STRING);
}

void MacroAssemblerSparc64Compat::unboxString(Register src, Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_STRING);
}

void MacroAssemblerSparc64Compat::unboxString(const Address& src,
                                              Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_STRING);
}

void MacroAssemblerSparc64Compat::unboxSymbol(const ValueOperand& operand,
                                              Register dest) {
  unboxNonDouble(operand, dest, JSVAL_TYPE_SYMBOL);
}

void MacroAssemblerSparc64Compat::unboxSymbol(Register src, Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_SYMBOL);
}

void MacroAssemblerSparc64Compat::unboxSymbol(const Address& src,
                                              Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_SYMBOL);
}

void MacroAssemblerSparc64Compat::unboxBigInt(const ValueOperand& operand,
                                              Register dest) {
  unboxNonDouble(operand, dest, JSVAL_TYPE_BIGINT);
}

void MacroAssemblerSparc64Compat::unboxBigInt(Register src, Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_BIGINT);
}

void MacroAssemblerSparc64Compat::unboxBigInt(const Address& src,
                                              Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_BIGINT);
}

void MacroAssemblerSparc64Compat::unboxObject(const ValueOperand& operand,
                                              Register dest) {
  unboxNonDouble(operand, dest, JSVAL_TYPE_OBJECT);
}

void MacroAssemblerSparc64Compat::unboxObject(Register src, Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_OBJECT);
}

void MacroAssemblerSparc64Compat::unboxObject(const Address& src,
                                              Register dest) {
  unboxNonDouble(src, dest, JSVAL_TYPE_OBJECT);
}

void MacroAssemblerSparc64Compat::unboxValue(const ValueOperand& operand,
                                             AnyRegister dest,
                                             JSValueType type) {
  if (dest.isFloat()) {
    Label notInt32, end;
    asMasm().branchTestInt32(Assembler::NotEqual, operand, &notInt32);
    convertInt32ToDouble(operand.valueReg(), dest.fpu());
    jump(&end);
    bind(&notInt32);
    unboxDouble(operand, dest.fpu());
    bind(&end);
  } else {
    unboxNonDouble(operand, dest.gpr(), type);
  }
}

void MacroAssemblerSparc64Compat::boxDouble(FloatRegister src,
                                            const ValueOperand& dest,
                                            FloatRegister) {
  // SPARC invalid operations can produce 0x7fff...ffff, which collides
  // with punboxed tags. Only canonicalize when creating a JS::Value.
  Label ordered;
  fmv_x_d(dest.valueReg(), src);
  fpCompare(src, src, false);
  branchFP(DoubleOrdered, &ordered);
  loadImmediate(dest.valueReg(), JS::detail::CanonicalizedNaNBits);
  bind(&ordered);
}

#ifdef DEBUG
static constexpr int32_t PayloadSize(JSValueType type) {
  switch (type) {
    case JSVAL_TYPE_UNDEFINED:
    case JSVAL_TYPE_NULL:
      return 0;
    case JSVAL_TYPE_BOOLEAN:
      return 1;
    case JSVAL_TYPE_INT32:
    case JSVAL_TYPE_MAGIC:
      return 32;
    case JSVAL_TYPE_STRING:
    case JSVAL_TYPE_SYMBOL:
    case JSVAL_TYPE_PRIVATE_GCTHING:
    case JSVAL_TYPE_BIGINT:
    case JSVAL_TYPE_OBJECT:
      return JSVAL_TAG_SHIFT;
    case JSVAL_TYPE_DOUBLE:
    case JSVAL_TYPE_UNKNOWN:
      break;
  }
  MOZ_CRASH("bad value type");
}
#endif

static void AssertValidPayload(MacroAssemblerSparc64Compat& masm,
                               JSValueType type, Register payload,
                               Register scratch) {
#ifdef DEBUG
  if (type == JSVAL_TYPE_INT32) {
    // Ensure the payload is a properly sign-extended int32.
    Label signExtended;
    masm.SignExtendWord(scratch, payload);
    masm.ma_b(payload, scratch, &signExtended, Assembler::Equal, ShortJump);
    masm.crash();
    masm.bind(&signExtended);
  } else {
    // All bits above the payload must be zeroed.
    Label zeroed;
    masm.srli(scratch, payload, PayloadSize(type));
    masm.ma_b(scratch, Imm32(0), &zeroed, Assembler::Equal, ShortJump);
    masm.crash();
    masm.bind(&zeroed);
  }
#endif
}

void MacroAssemblerSparc64Compat::boxValue(JSValueType type, Register src,
                                           Register dest) {
  MOZ_ASSERT(type != JSVAL_TYPE_UNDEFINED && type != JSVAL_TYPE_NULL);
  MOZ_ASSERT(src != dest);

  AssertValidPayload(*this, type, src, dest);

  switch (type) {
    case JSVAL_TYPE_INT32: {
      // Loading the shifted tag requires only two instructions.
      ma_li(dest, ImmShiftedTag(type));

      // Insert low 32 bits as payload, removing all high bits from |src|.

      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();

      ZeroExtendWord(scratch, src);
      or_(dest, dest, scratch);

      return;
    }
    case JSVAL_TYPE_BOOLEAN:
    case JSVAL_TYPE_MAGIC:
    case JSVAL_TYPE_STRING:
    case JSVAL_TYPE_SYMBOL:
    case JSVAL_TYPE_PRIVATE_GCTHING:
    case JSVAL_TYPE_BIGINT:
    case JSVAL_TYPE_OBJECT: {
      // Loading the negated shifted tag requires at most two instructions.
      ma_li(dest, ImmNegatedShiftedTag(type));

      // Insert payload.
      sub(dest, src, dest);
      return;
    }
    case JSVAL_TYPE_DOUBLE:
    case JSVAL_TYPE_UNDEFINED:
    case JSVAL_TYPE_NULL:
    case JSVAL_TYPE_UNKNOWN:
      break;
  }
  MOZ_CRASH("bad value type");
}

void MacroAssemblerSparc64Compat::boxValue(Register type, Register src,
                                           Register dest) {
  MOZ_ASSERT(src != dest);

#ifdef DEBUG
  Label done, isNullOrUndefined, isBoolean, isInt32OrMagic, isPointerSized;

  asMasm().branch32(Assembler::Equal, type, Imm32(JSVAL_TYPE_NULL),
                    &isNullOrUndefined);
  asMasm().branch32(Assembler::Equal, type, Imm32(JSVAL_TYPE_UNDEFINED),
                    &isNullOrUndefined);
  asMasm().branch32(Assembler::Equal, type, Imm32(JSVAL_TYPE_BOOLEAN),
                    &isBoolean);
  asMasm().branch32(Assembler::Equal, type, Imm32(JSVAL_TYPE_INT32),
                    &isInt32OrMagic);
  asMasm().branch32(Assembler::Equal, type, Imm32(JSVAL_TYPE_MAGIC),
                    &isInt32OrMagic);
  // GCThing types aren't currently supported, because SignExtendWord truncates
  // payloads above UINT32_MAX.
  crash();
  {
    bind(&isNullOrUndefined);

    // Ensure no payload for null and undefined.
    ma_b(src, src, &done, Assembler::Zero, ShortJump);
    crash();
  }
  {
    bind(&isBoolean);

    // Ensure boolean values are either 0 or 1.
    ma_b(src, Imm32(1), &done, Assembler::BelowOrEqual, ShortJump);
    crash();
  }
  {
    bind(&isInt32OrMagic);

    // Ensure |src| is sign-extended.
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    SignExtendWord(scratch, src);
    ma_b(src, scratch, &done, Assembler::Equal, ShortJump);
    crash();
  }
  bind(&done);
#endif

  // JSVAL_TAG_MAX_DOUBLE can't be directly encoded in a single `ori`
  // instruction. Sign-extend the tag, taking the bits into account which will
  // later be shifted out, into a shorter immediate which fits into `ori`.
  constexpr int64_t tag =
      int64_t(uint64_t(JSVAL_TAG_MAX_DOUBLE) << JSVAL_TAG_SHIFT) >>
      JSVAL_TAG_SHIFT;
  static_assert(is_simm13(tag), "or requires a simm13");

  ori(dest, type, tag);
  slli(dest, dest, JSVAL_TAG_SHIFT);

  // Insert low 32 bits as payload, removing all high bits from |src|.

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  ZeroExtendWord(scratch, src);

  or_(dest, dest, scratch);
}

void MacroAssemblerSparc64Compat::loadConstantFloat32(float f,
                                                      FloatRegister dest) {
  ma_lis(dest, f);
}

void MacroAssemblerSparc64Compat::loadInt32OrDouble(const Address& src,
                                                    FloatRegister dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  Label notInt32, end;
  {
    // Inlined |branchTestInt32| to use a short-jump.
    Register tag = extractTag(src, scratch);
    ma_b(tag, ImmTagSignExt(JSVAL_TAG_INT32), &notInt32, Assembler::NotEqual,
         ShortJump);
  }
  {
    // If it's an int, convert it to double.
    unboxInt32(src, scratch);
    convertInt32ToDouble(scratch, dest);
    jump(&end);
  }
  bind(&notInt32);
  {
    // Not an int, just load as double.
    unboxDouble(src, dest);
  }
  bind(&end);
}

void MacroAssemblerSparc64Compat::loadInt32OrDouble(const BaseIndex& src,
                                                    FloatRegister dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  loadInt32OrDouble(address, dest);
}

void MacroAssemblerSparc64Compat::loadConstantDouble(double dp,
                                                     FloatRegister dest) {
  ma_lid(dest, dp);
}

Register MacroAssemblerSparc64Compat::extractObject(const Address& address,
                                                    Register scratch) {
  loadPtr(address, scratch);
  ExtractBits(scratch, scratch, 0, JSVAL_TAG_SHIFT);
  return scratch;
}

Register MacroAssemblerSparc64Compat::extractTag(const Address& address,
                                                 Register scratch) {
  loadPtr(address, scratch);
  splitSignExtTag(scratch, scratch);
  return scratch;
}

Register MacroAssemblerSparc64Compat::extractTag(const BaseIndex& address,
                                                 Register scratch) {
  UseScratchRegisterScope temps(this);
  Address addr = computeScaledAddress(address, temps);
  return extractTag(addr, scratch);
}

/////////////////////////////////////////////////////////////////
// Shared MacroAssembler interface.

/////////////////////////////////////////////////////////////////
void MacroAssemblerSparc64Compat::storeValue(ValueOperand val,
                                             const BaseIndex& dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  storeValue(val, address);
}

void MacroAssemblerSparc64Compat::storeValue(JSValueType type, Register reg,
                                             BaseIndex dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  storeValue(type, reg, address);
}

void MacroAssemblerSparc64Compat::storeValue(ValueOperand val,
                                             const Address& dest) {
  storePtr(val.valueReg(), Address(dest.base, dest.offset));
}

void MacroAssemblerSparc64Compat::storeValue(JSValueType type, Register reg,
                                             Address dest) {
  if (type == JSVAL_TYPE_INT32 || type == JSVAL_TYPE_BOOLEAN) {
#ifdef DEBUG
    {
      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();

      AssertValidPayload(*this, type, reg, scratch);
    }
#endif

    store32(reg, ToPayload(dest));
    JSValueShiftedTag tag = (JSValueShiftedTag)JSVAL_TYPE_TO_SHIFTED_TAG(type);
    store32(Imm64(tag).hi(), dest);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    MOZ_ASSERT(dest.base != scratch);
    boxValue(type, reg, scratch);
    storePtr(scratch, Address(dest.base, dest.offset));
  }
}

void MacroAssemblerSparc64Compat::storeValue(const Value& val, Address dest) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  if (val.isGCThing()) {
    CodeOffset offset = movWithPatch(ImmWord(val.asRawBits()), scratch2);
    writeDataRelocation(val, offset);
  } else {
    ma_li(scratch2, ImmWord(val.asRawBits()));
  }
  storePtr(scratch2, Address(dest.base, dest.offset));
}

void MacroAssemblerSparc64Compat::storeValue(const Value& val, BaseIndex dest) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(dest, temps);
  storeValue(val, address);
}

void MacroAssemblerSparc64Compat::loadValue(const BaseIndex& src,
                                            ValueOperand val) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  loadValue(address, val);
}

void MacroAssemblerSparc64Compat::loadValue(Address src, ValueOperand val) {
  loadPtr(Address(src.base, src.offset), val.valueReg());
}

void MacroAssemblerSparc64Compat::tagValue(JSValueType type, Register payload,
                                           ValueOperand dest) {
  MOZ_ASSERT(type != JSVAL_TYPE_UNDEFINED && type != JSVAL_TYPE_NULL);

  comment("[ tagValue");

  if (payload == dest.valueReg()) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    MOZ_ASSERT(dest.valueReg() != scratch);

    AssertValidPayload(*this, type, payload, scratch);

    switch (type) {
      case JSVAL_TYPE_INT32: {
        // Loading the shifted tag requires only two instructions.
        ma_li(scratch, ImmShiftedTag(type));

        // Insert low 32 bits as payload, removing all high bits from |payload|.

        ZeroExtendWord(payload, payload);
        or_(dest.valueReg(), payload, scratch);

        break;
      }
      case JSVAL_TYPE_BOOLEAN:
      case JSVAL_TYPE_MAGIC:
      case JSVAL_TYPE_STRING:
      case JSVAL_TYPE_SYMBOL:
      case JSVAL_TYPE_PRIVATE_GCTHING:
      case JSVAL_TYPE_BIGINT:
      case JSVAL_TYPE_OBJECT: {
        // Loading the negated shifted tag requires at most two instructions.
        ma_li(scratch, ImmNegatedShiftedTag(type));

        // Insert payload.
        sub(dest.valueReg(), payload, scratch);
        break;
      }
      case JSVAL_TYPE_DOUBLE:
      case JSVAL_TYPE_UNDEFINED:
      case JSVAL_TYPE_NULL:
      case JSVAL_TYPE_UNKNOWN:
        MOZ_CRASH("bad value type");
    }
  } else {
    boxNonDouble(type, payload, dest);
  }

  comment("]");
}

void MacroAssemblerSparc64Compat::pushValue(ValueOperand val) {
  // Allocate stack slots for Value. One for each.
  asMasm().subPtr(Imm32(sizeof(Value)), StackPointer);
  // Store Value
  storeValue(val, Address(StackPointer, 0));
}

void MacroAssemblerSparc64Compat::pushValue(const Address& addr) {
  // Load value before allocate stack, addr.base may be is StackPointer.
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  loadPtr(Address(addr.base, addr.offset), scratch);
  ma_sub64(StackPointer, StackPointer, Imm32(sizeof(Value)));
  storePtr(scratch, Address(StackPointer, 0));
}

void MacroAssemblerSparc64Compat::popValue(ValueOperand val) {
  ld(val.valueReg(), StackPointer, 0);
  ma_add64(StackPointer, StackPointer, Imm32(sizeof(Value)));
}

void MacroAssemblerSparc64Compat::resumableBreakpoint(uint32_t value) {
  break_(value);
}

void MacroAssemblerSparc64Compat::crash() { break_(0); }

void MacroAssemblerSparc64Compat::handleFailureWithHandlerTail(
    Label* profilerExitTail, Label* bailoutTail,
    uint32_t* returnValueCheckOffset) {
  // Reserve space for exception information.
  int size = (sizeof(ResumeFromException) + ABIStackAlignment) &
             ~(ABIStackAlignment - 1);
  asMasm().subPtr(Imm32(size), StackPointer);
  ma_mv(o0, StackPointer);  // Use o0 since it is a first function argument

  // Call the handler.
  using Fn = void (*)(ResumeFromException* rfe);
  asMasm().setupUnalignedABICall(o1);
  asMasm().passABIArg(o0);
  asMasm().callWithABI<Fn, HandleException>(
      ABIType::General, CheckUnsafeCallWithABI::DontCheckHasExitFrame);

  *returnValueCheckOffset = currentOffset();

  Label entryFrame;
  Label catch_;
  Label finally;
  Label returnBaseline;
  Label returnIon;
  Label bailout;
  Label wasmInterpEntry;
  Label wasmCatch;

  // Already clobbered o0, so use it...
  load32(Address(StackPointer, ResumeFromException::offsetOfKind()), o0);
  asMasm().branch32(Assembler::Equal, o0,
                    Imm32(ExceptionResumeKind::EntryFrame), &entryFrame);
  asMasm().branch32(Assembler::Equal, o0, Imm32(ExceptionResumeKind::Catch),
                    &catch_);
  asMasm().branch32(Assembler::Equal, o0, Imm32(ExceptionResumeKind::Finally),
                    &finally);
  asMasm().branch32(Assembler::Equal, o0,
                    Imm32(ExceptionResumeKind::ForcedReturnBaseline),
                    &returnBaseline);
  asMasm().branch32(Assembler::Equal, o0,
                    Imm32(ExceptionResumeKind::ForcedReturnIon), &returnIon);
  asMasm().branch32(Assembler::Equal, o0, Imm32(ExceptionResumeKind::Bailout),
                    &bailout);
  asMasm().branch32(Assembler::Equal, o0,
                    Imm32(ExceptionResumeKind::WasmInterpEntry),
                    &wasmInterpEntry);
  asMasm().branch32(Assembler::Equal, o0, Imm32(ExceptionResumeKind::WasmCatch),
                    &wasmCatch);

  crash();  // Invalid kind.

  // No exception handler. Load the error value, restore state and return from
  // the entry frame.
  bind(&entryFrame);
  asMasm().moveValue(MagicValue(JS_ION_ERROR), JSReturnOperand);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);

  // We're going to be returning by the ion calling convention
  ma_pop(LinkRegister);
  jump(LinkRegister);
  nop();

  // If we found a catch handler, this must be a baseline frame. Restore
  // state and jump to the catch block.
  bind(&catch_);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfTarget()), o0);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);
  jump(o0);

  // If we found a finally block, this must be a baseline frame. Push three
  // values expected by the finally block: the exception, the exception stack,
  // and BooleanValue(true).
  bind(&finally);
  ValueOperand exception = ValueOperand(o1);
  loadValue(Address(StackPointer, ResumeFromException::offsetOfException()),
            exception);

  ValueOperand exceptionStack = ValueOperand(o2);
  loadValue(
      Address(StackPointer, ResumeFromException::offsetOfExceptionStack()),
      exceptionStack);

  loadPtr(Address(StackPointer, ResumeFromException::offsetOfTarget()), o0);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);

  pushValue(exception);
  pushValue(exceptionStack);
  pushValue(BooleanValue(true));
  jump(o0);

  // Return BaselineFrame->returnValue() to the caller.
  // Used in debug mode and for GeneratorReturn.
  Label profilingInstrumentation;
  bind(&returnBaseline);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);
  loadValue(Address(FramePointer, BaselineFrame::reverseOffsetOfReturnValue()),
            JSReturnOperand);
  jump(&profilingInstrumentation);

  // Return the given value to the caller.
  bind(&returnIon);
  loadValue(Address(StackPointer, ResumeFromException::offsetOfException()),
            JSReturnOperand);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);

  // If profiling is enabled, then update the lastProfilingFrame to refer to
  // caller frame before returning. This code is shared by ForcedReturnIon
  // and ForcedReturnBaseline.
  bind(&profilingInstrumentation);
  {
    Label skipProfilingInstrumentation;
    // Test if profiler enabled.
    AbsoluteAddress addressOfEnabled(
        asMasm().runtime()->geckoProfiler().addressOfEnabled());
    asMasm().branch32(Assembler::Equal, addressOfEnabled, Imm32(0),
                      &skipProfilingInstrumentation);
    jump(profilerExitTail);
    bind(&skipProfilingInstrumentation);
  }

  ma_mv(StackPointer, FramePointer);
  pop(FramePointer);
  ret();

  // If we are bailing out to baseline to handle an exception, jump to
  // the bailout tail stub. Load 1 (true) in ReturnReg to indicate success.
  bind(&bailout);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfBailoutInfo()),
          o2);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);
  ma_li(ReturnReg, Imm32(1));
  jump(bailoutTail);

  // Reset SP and FP; SP is pointing to the unwound return address to the wasm
  // interpreter entry, so we can just ret().
  bind(&wasmInterpEntry);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfFramePointer()),
          FramePointer);
  loadPtr(Address(StackPointer, ResumeFromException::offsetOfStackPointer()),
          StackPointer);
  ma_li(InstanceReg, ImmWord(wasm::InterpFailInstanceReg));
  ret();

  // Found a wasm catch handler, restore state and jump to it.
  bind(&wasmCatch);
  wasm::GenerateJumpToCatchHandler(asMasm(), StackPointer, o1, o2, o3);
}

CodeOffset MacroAssemblerSparc64Compat::toggledJump(Label* label) {
  BufferOffset offset = branchAlways(label);
  return CodeOffset(offset.getOffset());
}

CodeOffset MacroAssemblerSparc64Compat::toggledCall(JitCode* target,
                                                    bool enabled) {
  BufferOffset bo = li_ptr(CallReg, uintptr_t(target->raw()));
  addPendingJump(bo, ImmPtr(target->raw()), RelocationKind::JITCODE);
  if (enabled) {
    jalr(LinkRegister, CallReg, 0);
  } else {
    emit(0x30800002);  // ba,a .+8
    emit(0x9e03e008);  // add %o7, 8, %o7
  }
  MOZ_ASSERT_IF(!oom(),
                currentOffset() - bo.getOffset() == ToggledCallSize(nullptr));
  return CodeOffset(bo.getOffset());
}

void MacroAssembler::subFromStackPtr(Imm32 imm32) {
  if (imm32.value) {
    asMasm().subPtr(imm32, StackPointer);
  }
}

void MacroAssembler::clampDoubleToUint8(FloatRegister input, Register output) {
  Round_w_d(output, input);
  Clear_if_nan_d(output, input);
  clampIntToUint8(output);
}

//{{{ check_macroassembler_style
// ===============================================================
// MacroAssembler high-level usage.
bool MacroAssembler::convertUInt64ToDoubleNeedsTemp() { return false; }

CodeOffset MacroAssembler::call(Label* label) { return BranchAndLink(label); }

CodeOffset MacroAssembler::call(Register reg) {
  jalr(LinkRegister, reg, 0);
  return CodeOffset(currentOffset());
}

CodeOffset MacroAssembler::call(wasm::SymbolicAddress imm) {
  UseScratchRegisterScope temps(this);
  movePtr(imm, CallReg);
  return call(CallReg);
}

CodeOffset MacroAssembler::farJumpWithPatch() {
  CodeOffset here(currentOffset());
  emit(0xaf414000);  // rd %pc, %l7
  lw(g1, l7, 4 * kInstrSize);
  emit(0x81c5c001);  // jmp %l7 + %g1
  nop();
  emit(UINT32_MAX);
  return here;
}

CodeOffset MacroAssembler::moveNearAddressWithPatch(Register dest) {
  return movWithPatch(ImmPtr(nullptr), dest);
}

CodeOffset MacroAssembler::nopPatchableToCall() {
  for (size_t i = 0; i < ToggledCallSize(nullptr) / kInstrSize; i++) {
    nop();
  }
  return CodeOffset(currentOffset());
}

FaultingCodeRange MacroAssembler::wasmTrapInstruction() {
  FaultingCodeRange fcr(currentOffset());
  illegal_trap();
  return fcr;
}

size_t MacroAssembler::PushRegsInMaskSizeInBytes(LiveRegisterSet set) {
  return set.gprs().size() * sizeof(intptr_t) + set.fpus().getPushSizeInBytes();
}

template <typename T>
void MacroAssembler::branchValueIsNurseryCellImpl(Condition cond,
                                                  const T& value, Register temp,
                                                  Label* label) {
  MOZ_ASSERT(cond == Assembler::Equal || cond == Assembler::NotEqual);
  Label done;
  branchTestGCThing(Assembler::NotEqual, value,
                    cond == Assembler::Equal ? &done : label);

  // temp may be InvalidReg, use scratch2 instead.
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();

  getGCThingValueChunk(value, scratch2);
  loadPtr(Address(scratch2, gc::ChunkStoreBufferOffset), scratch2);
  branchPtr(InvertCondition(cond), scratch2, ImmWord(0), label);

  bind(&done);
}

template <typename T>
void MacroAssembler::storeUnboxedValue(const ConstantOrRegister& value,
                                       MIRType valueType, const T& dest) {
  MOZ_ASSERT(valueType < MIRType::Value);

  if (valueType == MIRType::Double) {
    boxDouble(value.reg().typedReg().fpu(), dest);
    return;
  }

  if (value.constant()) {
    storeValue(value.value(), dest);
  } else {
    storeValue(ValueTypeFromMIRType(valueType), value.reg().typedReg().gpr(),
               dest);
  }
}

template void MacroAssembler::storeUnboxedValue(const ConstantOrRegister& value,
                                                MIRType valueType,
                                                const Address& dest);
template void MacroAssembler::storeUnboxedValue(
    const ConstantOrRegister& value, MIRType valueType,
    const BaseObjectElementIndex& dest);

// ===============================================================
// Jit Frames.

uint32_t MacroAssembler::pushFakeReturnAddress(Register scratch) {
  CodeLabel cl;

  ma_li(scratch, &cl);
  Push(scratch);
  bind(&cl);
  uint32_t retAddr = currentOffset();

  addCodeLabel(cl);
  return retAddr;
}

//===============================
// AtomicOp

static void AtomicExtendResult(MacroAssembler& masm, Scalar::Type type,
                               Register output, Register offsetTemp) {
  bool signExtend = Scalar::isSignedIntType(type);
  unsigned nbytes = Scalar::byteSize(type);
  MOZ_ASSERT(nbytes == 1 || nbytes == 2);

  // Shift |output| into its correct position.
  masm.srlw(output, output, offsetTemp);

  // Sign- or zero-extend to the format of |type|.
  switch (nbytes) {
    case 1:
      if (signExtend) {
        masm.SignExtendByte(output, output);
      } else {
        masm.ZeroExtendByte(output, output);
      }
      break;
    case 2:
      if (signExtend) {
        masm.SignExtendShort(output, output);
      } else {
        masm.ZeroExtendShort(output, output);
      }
      break;
  }
}

// CASA returns the word observed at the address. Reuse it as the next
// comparison operand on contention. Starting with a guess avoids a separate
// load and leaves a single faulting instruction for a Wasm trap site.
static FaultingCodeRange AtomicUpdate(
    MacroAssembler& m, const wasm::MemoryAccessDesc* access,
    Synchronization sync, unsigned width, Scalar::Type type, Register address,
    Register value, Register output, Register expect,
    mozilla::Maybe<AtomicOp> op, Register shift = InvalidReg,
    Register mask = InvalidReg) {
  const bool little = access != nullptr;
  const bool compare = expect != InvalidReg;
  const bool part = width < 4;
  UseScratchRegisterScope temps(m);
  Register old = g1;
  Register desired = l7;
  MOZ_ASSERT(width == 1 || width == 2 || width == 4 || width == 8);
  if (part) {
    if (shift == InvalidReg) shift = temps.Acquire();
    if (mask == InvalidReg) mask = temps.Acquire();
    m.andi(shift, address, 3);
    if (!little) m.xori(shift, shift, 4 - width);
    m.slli(shift, shift, 3);
    m.andi(address, address, -4);
    m.loadImmediate(mask, (1 << (8 * width)) - 1);
    m.sll(mask, mask, shift);
  }
  m.memoryBarrierBefore(sync);
  if (compare && part) {
    m.sll(old, expect, shift);
    m.and_(old, old, mask);
  } else {
    m.mv(old, compare ? expect : zero);
  }

  Label retry, done;
  m.bind(&retry);
  if (part) {
    if (compare) {
      m.sll(desired, expect, shift);
      m.xor_(desired, desired, old);
      m.and_(desired, desired, mask);
      m.cmp(desired, 0);
      m.branchCC(Assembler::NotEqual, &done);
    }
    m.srl(desired, old, shift);
  }
  Register lhs = part ? desired : old;
  if (op) {
    switch (*op) {
      case AtomicOp::Add:
        m.add(desired, lhs, value);
        break;
      case AtomicOp::Sub:
        m.sub(desired, lhs, value);
        break;
      case AtomicOp::And:
        m.and_(desired, lhs, value);
        break;
      case AtomicOp::Or:
        m.or_(desired, lhs, value);
        break;
      case AtomicOp::Xor:
        m.xor_(desired, lhs, value);
        break;
      default:
        MOZ_CRASH("invalid atomic operation");
    }
  } else {
    m.mv(desired, value);
  }
  if (part) {
    // Merge the selected lane without changing its neighbours.
    m.sll(desired, desired, shift);
    m.xor_(desired, desired, old);
    m.and_(desired, desired, mask);
    m.xor_(desired, desired, old);
  }
  FaultingCodeRange site(m.currentOffset());
  m.emit(Assembler::format3(3, width == 8 ? 0x3e : 0x3c, desired.code(),
                            address.code(),
                            ((little ? 0x88 : 0x80) << 5) | old.code()));
  if (access) {
    m.appendAndVerify(*access, wasm::TrapMachineInsn::Atomic, site);
  }
  if (part || !compare) {
    m.cmp(old, desired);
    m.mv(old, desired);
    m.branchCC(Assembler::NotEqual, &retry, width == 8);
  } else {
    m.mv(old, desired);
  }
  m.bind(&done);
  m.memoryBarrierAfter(sync);
  if (output != zero) {
    if (part) {
      m.mv(output, old);
      AtomicExtendResult(m, type, output, shift);
    } else if (width == 4) {
      m.sext_w(output, old);
    } else {
      m.mv(output, old);
    }
  }
  return site;
}

static FaultingCodeRange AtomicExchange(MacroAssembler& masm,
                                        const wasm::MemoryAccessDesc* access,
                                        Scalar::Type type, Synchronization sync,
                                        Register address, Register value,
                                        Register valueTemp, Register offsetTemp,
                                        Register maskTemp, Register output) {
  return AtomicUpdate(masm, access, sync, Scalar::byteSize(type), type, address,
                      value, output, InvalidReg, mozilla::Nothing(), offsetTemp,
                      maskTemp);
}

template <typename T>
static FaultingCodeRange AtomicExchange(MacroAssembler& masm,
                                        const wasm::MemoryAccessDesc* access,
                                        Scalar::Type type, Synchronization sync,
                                        const T& mem, Register value,
                                        Register valueTemp, Register offsetTemp,
                                        Register maskTemp, Register output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return AtomicExchange(masm, access, type, sync, scratch, value, valueTemp,
                        offsetTemp, maskTemp, output);
}

static FaultingCodeRange AtomicExchange64(MacroAssembler& masm,
                                          const wasm::MemoryAccessDesc* access,
                                          Synchronization sync,
                                          Register address, Register64 value,
                                          Register64 output) {
  return AtomicUpdate(masm, access, sync, 8, Scalar::Int64, address, value.reg,
                      output.reg, InvalidReg, mozilla::Nothing());
}

template <typename T>
static FaultingCodeRange AtomicExchange64(MacroAssembler& masm,
                                          const wasm::MemoryAccessDesc* access,
                                          Synchronization sync, const T& mem,
                                          Register64 value, Register64 output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return AtomicExchange64(masm, access, sync, scratch, value, output);
}

static FaultingCodeRange AtomicFetchOp64(MacroAssembler& masm,
                                         const wasm::MemoryAccessDesc* access,
                                         Synchronization sync, AtomicOp op,
                                         Register64 value, Register address,
                                         Register64 output) {
  return AtomicUpdate(masm, access, sync, 8, Scalar::Int64, address, value.reg,
                      output.reg, InvalidReg, mozilla::Some(op));
}

template <typename T>
static FaultingCodeRange AtomicFetchOp64(MacroAssembler& masm,
                                         const wasm::MemoryAccessDesc* access,
                                         Synchronization sync, AtomicOp op,
                                         Register64 value, const T& mem,
                                         Register64 output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return AtomicFetchOp64(masm, access, sync, op, value, scratch, output);
}

static FaultingCodeRange AtomicFetchOrEffectOp(
    MacroAssembler& masm, const wasm::MemoryAccessDesc* access,
    Scalar::Type type, Synchronization sync, AtomicOp op, Register address,
    Register value, Register valueTemp, Register offsetTemp, Register maskTemp,
    Register output) {
  return AtomicUpdate(masm, access, sync, Scalar::byteSize(type), type, address,
                      value, output, InvalidReg, mozilla::Some(op), offsetTemp,
                      maskTemp);
}

static FaultingCodeRange AtomicFetchOp(MacroAssembler& masm,
                                       const wasm::MemoryAccessDesc* access,
                                       Scalar::Type type, Synchronization sync,
                                       AtomicOp op, Register address,
                                       Register value, Register valueTemp,
                                       Register offsetTemp, Register maskTemp,
                                       Register output) {
  return AtomicFetchOrEffectOp(masm, access, type, sync, op, address, value,
                               valueTemp, offsetTemp, maskTemp, output);
}

template <typename T>
static FaultingCodeRange AtomicFetchOp(MacroAssembler& masm,
                                       const wasm::MemoryAccessDesc* access,
                                       Scalar::Type type, Synchronization sync,
                                       AtomicOp op, const T& mem,
                                       Register value, Register valueTemp,
                                       Register offsetTemp, Register maskTemp,
                                       Register output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return AtomicFetchOp(masm, access, type, sync, op, scratch, value, valueTemp,
                       offsetTemp, maskTemp, output);
}

static FaultingCodeRange AtomicEffectOp(MacroAssembler& masm,
                                        const wasm::MemoryAccessDesc* access,
                                        Scalar::Type type, Synchronization sync,
                                        AtomicOp op, Register address,
                                        Register value, Register valueTemp,
                                        Register offsetTemp,
                                        Register maskTemp) {
  return AtomicFetchOrEffectOp(masm, access, type, sync, op, address, value,
                               valueTemp, offsetTemp, maskTemp, zero);
}

template <typename T>
static FaultingCodeRange AtomicEffectOp(MacroAssembler& masm,
                                        const wasm::MemoryAccessDesc* access,
                                        Scalar::Type type, Synchronization sync,
                                        AtomicOp op, const T& mem,
                                        Register value, Register valueTemp,
                                        Register offsetTemp,
                                        Register maskTemp) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return AtomicEffectOp(masm, access, type, sync, op, scratch, value, valueTemp,
                        offsetTemp, maskTemp);
}

void MacroAssembler::atomicEffectOp(Scalar::Type arrayType,
                                    Synchronization sync, AtomicOp op,
                                    Register value, const BaseIndex& mem,
                                    Register valueTemp, Register offsetTemp,
                                    Register maskTemp) {
  AtomicEffectOp(*this, nullptr, arrayType, sync, op, mem, value, valueTemp,
                 offsetTemp, maskTemp);
}

void MacroAssembler::atomicEffectOp(Scalar::Type arrayType,
                                    Synchronization sync, AtomicOp op,
                                    Register value, const Address& mem,
                                    Register valueTemp, Register offsetTemp,
                                    Register maskTemp) {
  AtomicEffectOp(*this, nullptr, arrayType, sync, op, mem, value, valueTemp,
                 offsetTemp, maskTemp);
}

void MacroAssembler::atomicExchange64(Synchronization sync, const Address& mem,
                                      Register64 value, Register64 output) {
  AtomicExchange64(*this, nullptr, sync, mem, value, output);
}

void MacroAssembler::atomicExchange64(Synchronization sync,
                                      const BaseIndex& mem, Register64 value,
                                      Register64 output) {
  AtomicExchange64(*this, nullptr, sync, mem, value, output);
}

void MacroAssembler::atomicExchange(Scalar::Type type, Synchronization sync,
                                    const Address& mem, Register value,
                                    Register valueTemp, Register offsetTemp,
                                    Register maskTemp, Register output) {
  AtomicExchange(*this, nullptr, type, sync, mem, value, valueTemp, offsetTemp,
                 maskTemp, output);
}

void MacroAssembler::atomicExchange(Scalar::Type type, Synchronization sync,
                                    const BaseIndex& mem, Register value,
                                    Register valueTemp, Register offsetTemp,
                                    Register maskTemp, Register output) {
  AtomicExchange(*this, nullptr, type, sync, mem, value, valueTemp, offsetTemp,
                 maskTemp, output);
}

void MacroAssembler::atomicFetchOp(Scalar::Type type, Synchronization sync,
                                   AtomicOp op, Register value,
                                   const Address& mem, Register valueTemp,
                                   Register offsetTemp, Register maskTemp,
                                   Register output) {
  AtomicFetchOp(*this, nullptr, type, sync, op, mem, value, valueTemp,
                offsetTemp, maskTemp, output);
}

void MacroAssembler::atomicFetchOp(Scalar::Type type, Synchronization sync,
                                   AtomicOp op, Register value,
                                   const BaseIndex& mem, Register valueTemp,
                                   Register offsetTemp, Register maskTemp,
                                   Register output) {
  AtomicFetchOp(*this, nullptr, type, sync, op, mem, value, valueTemp,
                offsetTemp, maskTemp, output);
}

// ========================================================================
// JS atomic operations.

void MacroAssembler::atomicPause() { pause(); }

// ===============================================================
// Branch functions

void MacroAssembler::branchPtrInNurseryChunk(Condition cond, Register ptr,
                                             Register temp, Label* label) {
  MOZ_ASSERT(cond == Assembler::Equal || cond == Assembler::NotEqual);
  MOZ_ASSERT(ptr != temp);
  MOZ_ASSERT(temp != InvalidReg);

  ma_and(temp, ptr, Imm32(int32_t(~gc::ChunkMask)));
  branchPtr(InvertCondition(cond), Address(temp, gc::ChunkStoreBufferOffset),
            zero, label);
}
void MacroAssembler::branchTestValue(Condition cond, const ValueOperand& lhs,
                                     const Value& rhs, Label* label) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  MOZ_ASSERT(!rhs.isNaN());

  if (!rhs.isGCThing()) {
    ma_b(lhs.valueReg(), ImmWord(rhs.asRawBits()), label, cond, ShortJump);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    MOZ_ASSERT(lhs.valueReg() != scratch);
    moveValue(rhs, ValueOperand(scratch));
    ma_b(lhs.valueReg(), scratch, label, cond, ShortJump);
  }
}

void MacroAssembler::branchTestNaNValue(Condition cond, const ValueOperand& val,
                                        Register temp, Label* label) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  MOZ_ASSERT(val.valueReg() != scratch);

  // When testing for NaN, we want to ignore the sign bit.

  // Clear the top bit by shifting left and then right.
  slli(temp, val.valueReg(), 1);
  srli(temp, temp, 1);

  // Compare against a NaN with sign bit 0.
  static_assert(JS::detail::CanonicalizedNaNSignBit == 0);
  moveValue(DoubleValue(JS::GenericNaN()), ValueOperand(scratch));
  ma_b(temp, scratch, label, cond, ShortJump);
}

void MacroAssembler::testValueSet(Condition cond, const ValueOperand& lhs,
                                  const Value& rhs, Register dest) {
  MOZ_ASSERT(cond == Equal || cond == NotEqual);
  MOZ_ASSERT(!rhs.isNaN());

  if (!rhs.isGCThing()) {
    cmpPtrSet(cond, lhs.valueReg(), ImmWord(rhs.asRawBits()), dest);
  } else {
    UseScratchRegisterScope temps(asMasm());
    Register scratch = temps.Acquire();
    MOZ_ASSERT(lhs.valueReg() != scratch);
    moveValue(rhs, ValueOperand(scratch));
    cmpPtrSet(cond, lhs.valueReg(), scratch, dest);
  }
}

void MacroAssembler::branchValueIsNurseryCell(Condition cond,
                                              const Address& address,
                                              Register temp, Label* label) {
  branchValueIsNurseryCellImpl(cond, address, temp, label);
}

void MacroAssembler::branchValueIsNurseryCell(Condition cond,
                                              ValueOperand value, Register temp,
                                              Label* label) {
  branchValueIsNurseryCellImpl(cond, value, temp, label);
}

CodeOffset MacroAssembler::call(const Address& addr) {
  UseScratchRegisterScope temps(this);
  loadPtr(addr, CallReg);
  return call(CallReg);
}

void MacroAssembler::call(ImmPtr imm) {
  BufferOffset bo = ma_call(imm);
  addPendingJump(bo, imm, RelocationKind::HARDCODED);
}

void MacroAssembler::call(ImmWord imm) { call(ImmPtr((void*)imm.value)); }

void MacroAssembler::call(JitCode* c) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  BufferOffset bo = ma_call(LinkRegister, c->raw(), scratch);
  addPendingJump(bo, ImmPtr(c->raw()), RelocationKind::JITCODE);
}

void MacroAssembler::tailJump(Register reg) { jump(reg); }

void MacroAssembler::tailJump(const Address& addr) { jump(addr); }

void MacroAssembler::tailJump(TrampolinePtr code) { jump(code); }

void MacroAssembler::tailJump(JitCode* code) { jump(code); }

void MacroAssembler::callWithABIPre(uint32_t* stackAdjust, bool callFromWasm) {
  MOZ_ASSERT(inCall_);
  uint32_t stackForCall = abiArgs_.stackBytesConsumedSoFar();

  // Reserve place for $LinkRegister.
  stackForCall += sizeof(intptr_t);

  if (dynamicAlignment_) {
    stackForCall += ComputeByteAlignment(stackForCall, ABIStackAlignment);
  } else {
    uint32_t alignmentAtPrologue = callFromWasm ? sizeof(wasm::Frame) : 0;
    stackForCall += ComputeByteAlignment(
        stackForCall + framePushed() + alignmentAtPrologue, ABIStackAlignment);
  }

  *stackAdjust = stackForCall;
  reserveStack(stackForCall);

  // Save $LinkRegister because call is going to clobber it. Restore it in
  // callWithABIPost. NOTE: This is needed for calls from SharedIC.
  // Maybe we can do this differently.
  storePtr(LinkRegister,
           Address(StackPointer, stackForCall - sizeof(intptr_t)));

  // Position all arguments.
  {
    enoughMemory_ &= moveResolver_.resolve();
    if (!enoughMemory_) {
      return;
    }

    MoveEmitter emitter(asMasm());
    emitter.emit(moveResolver_);
    emitter.finish();
  }

  assertStackAlignment(ABIStackAlignment);
  MOZ_ASSERT(!pendingNativeCall_);
  pendingNativeCall_ = true;
}

void MacroAssembler::callWithABIPost(uint32_t stackAdjust, ABIType result) {
  MOZ_ASSERT(!pendingNativeCall_);
  // Restore LinkRegister value (as stored in callWithABIPre()).
  loadPtr(Address(StackPointer, stackAdjust - sizeof(intptr_t)), LinkRegister);

  if (dynamicAlignment_) {
    // Restore StackPointer value from stack (as stored in
    // setupUnalignedABICall()).
    loadPtr(Address(StackPointer, stackAdjust), StackPointer);
    // Use adjustFrame instead of freeStack because we already restored
    // StackPointer.
    adjustFrame(-stackAdjust);
  } else {
    freeStack(stackAdjust);
  }

#ifdef DEBUG
  MOZ_ASSERT(inCall_);
  inCall_ = false;
#endif
}

void MacroAssembler::callWithABINoProfiler(Register fun, ABIType result) {
  // Load the callee in scratch2, no instruction between the movePtr and
  // call should clobber it. Note that we can't use fun because it may be
  // one of the IntArg registers clobbered before the call.
  UseScratchRegisterScope temps(this);
  movePtr(fun, CallReg);

  uint32_t stackAdjust;
  callWithABIPre(&stackAdjust);
  call(CallReg);
  callWithABIPost(stackAdjust, result);
}

void MacroAssembler::callWithABINoProfiler(const Address& fun, ABIType result) {
  // Load the callee in scratch2, as above.
  UseScratchRegisterScope temps(this);
  loadPtr(fun, CallReg);

  uint32_t stackAdjust;
  callWithABIPre(&stackAdjust);
  call(CallReg);
  callWithABIPost(stackAdjust, result);
}

void MacroAssembler::ceilDoubleToInt32(FloatRegister src, Register dest,
                                       Label* fail) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Round toward positive infinity.
  Ceil_l_d(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // We have to check for (-1, -0] when the result is zero.
  Label notZero;
  ma_b(dest, zero, &notZero, Assembler::NotEqual, ShortJump);
  {
    fmv_x_d(scratch, src);
    ma_b(scratch, scratch, fail, Assembler::Signed, ShortJump);
  }
  bind(&notZero);
}

void MacroAssembler::ceilFloat32ToInt32(FloatRegister src, Register dest,
                                        Label* fail) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Round toward positive infinity.
  Ceil_l_s(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // We have to check for (-1, -0] when the result is zero.
  Label notZero;
  ma_b(dest, zero, &notZero, Assembler::NotEqual, ShortJump);
  {
    fmv_x_w(scratch, src);
    ma_b(scratch, scratch, fail, Assembler::Signed, ShortJump);
  }
  bind(&notZero);
}

void MacroAssembler::comment(const char* msg) { Assembler::comment(msg); }

static FaultingCodeRange CompareExchange64(MacroAssembler& masm,
                                           const wasm::MemoryAccessDesc* access,
                                           Synchronization sync,
                                           Register address, Register64 expect,
                                           Register64 replace,
                                           Register64 output) {
  return AtomicUpdate(masm, access, sync, 8, Scalar::Int64, address,
                      replace.reg, output.reg, expect.reg, mozilla::Nothing());
}

template <typename T>
static FaultingCodeRange CompareExchange64(MacroAssembler& masm,
                                           const wasm::MemoryAccessDesc* access,
                                           Synchronization sync, const T& mem,
                                           Register64 expect,
                                           Register64 replace,
                                           Register64 output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return CompareExchange64(masm, access, sync, scratch, expect, replace,
                           output);
}

void MacroAssembler::compareExchange64(Synchronization sync, const Address& mem,
                                       Register64 expect, Register64 replace,
                                       Register64 output) {
  CompareExchange64(*this, nullptr, sync, mem, expect, replace, output);
}

void MacroAssembler::compareExchange64(Synchronization sync,
                                       const BaseIndex& mem, Register64 expect,
                                       Register64 replace, Register64 output) {
  CompareExchange64(*this, nullptr, sync, mem, expect, replace, output);
}

void MacroAssembler::convertInt64ToDouble(Register64 src, FloatRegister dest) {
  fcvt_d_l(dest, src.scratchReg());
}

void MacroAssembler::convertInt64ToFloat32(Register64 src, FloatRegister dest) {
  fcvt_s_l(dest, src.scratchReg());
}

void MacroAssembler::convertIntPtrToDouble(Register src, FloatRegister dest) {
  fcvt_d_l(dest, src);
}

void MacroAssembler::convertUInt64ToDouble(Register64 src, FloatRegister dest,
                                           Register temp) {
  fcvt_d_lu(dest, src.scratchReg());
}

void MacroAssembler::convertUInt64ToFloat32(Register64 src, FloatRegister dest,
                                            Register temp) {
  fcvt_s_lu(dest, src.scratchReg());
}

// VIS 1 bitwise operations stay in the floating-point register file.
// The low bit of opf selects the single-precision form.
enum class VisOp : uint32_t { Xor = 0x6c, And = 0x70, Or = 0x7c };

static void VisLogic(Assembler& masm, VisOp op, bool single, FloatRegister dst,
                     FloatRegister lhs, FloatRegister rhs) {
  MOZ_ASSERT(sparc64::HasVIS());
  uint32_t opf = uint32_t(op) | uint32_t(single);
  masm.emit(Assembler::format3(2, 0x36, dst.encoding(), lhs.encoding(),
                               (opf << 5) | rhs.encoding()));
}

static bool VisCopySign(Assembler& masm, bool single, FloatRegister lhs,
                        FloatRegister rhs, FloatRegister dest) {
  if (!sparc64::HasVIS()) {
    return false;
  }
  // Compute rhs ^ abs(rhs) to extract just the sign. The double
  // encoding 31 names %f62 in V9's upper bank. Singles use a lower pair,
  // saved in %f62 in case another scratch scope has a live value there.
  constexpr auto upper = FloatRegister::FromCode(31);
  FloatRegister temp = upper;
  if (single) {
    auto unavailable = [&](FloatRegister pair) {
      return pair.aliases(lhs) || pair.aliases(rhs) || pair.aliases(dest);
    };
    FloatRegister pair = ScratchDoubleReg;
    if (unavailable(pair)) {
      pair = ScratchDoubleReg2;
      if (unavailable(pair)) {
        return false;
      }
    }
    masm.fmv_d(upper, pair);
    temp = pair.asSingle();
    masm.fabs_s(temp, rhs);
  } else {
    masm.fabs_d(temp, rhs);
  }
  VisLogic(masm, VisOp::Xor, single, temp, temp, rhs);
  if (single) {
    masm.fabs_s(dest, lhs);
  } else {
    masm.fabs_d(dest, lhs);
  }
  VisLogic(masm, VisOp::Or, single, dest, dest, temp);
  if (single) {
    masm.fmv_d(temp.asDouble(), upper);
  }
  return true;
}

void MacroAssembler::copySignDouble(FloatRegister lhs, FloatRegister rhs,
                                    FloatRegister output) {
  if (VisCopySign(*this, false, lhs, rhs, output)) {
    return;
  }
  fmv_x_d(g1, lhs);
  fmv_x_d(l7, rhs);
  slli(g1, g1, 1);
  srli(g1, g1, 1);
  srli(l7, l7, 63);
  slli(l7, l7, 63);
  or_(g1, g1, l7);
  fmv_d_x(output, g1);
}

void MacroAssembler::copySignFloat32(FloatRegister lhs, FloatRegister rhs,
                                     FloatRegister output) {
  if (VisCopySign(*this, true, lhs, rhs, output)) {
    return;
  }
  fmv_x_w(g1, lhs);
  fmv_x_w(l7, rhs);
  slli(g1, g1, 33);
  srli(g1, g1, 33);
  srli(l7, l7, 31);
  slli(l7, l7, 31);
  or_(g1, g1, l7);
  fmv_w_x(output, g1);
}

void MacroAssembler::enterFakeExitFrameForWasm(Register cxreg, Register scratch,
                                               ExitFrameType type) {
  enterFakeExitFrame(cxreg, scratch, type);
}

CodeOffset MacroAssembler::sub32FromMemAndBranchIfNegativeWithPatch(
    Address address, Label* label) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  MOZ_ASSERT(scratch != address.base);
  ma_load(scratch, address);
  // 128 is arbitrary, but makes `*address` count upwards, which may help to
  // identify cases where the subsequent ::patch..() call was forgotten.
  addi(scratch, scratch, 128);
  // Points immediately after the instruction to patch.
  CodeOffset patchPoint = CodeOffset(currentOffset());
  sext_w(scratch, scratch);
  ma_store(scratch, address);
  ma_b(scratch, scratch, label, Assembler::Signed, LongJump);
  return patchPoint;
}

void MacroAssembler::patchSub32FromMemAndBranchIfNegative(CodeOffset offset,
                                                          Imm32 imm) {
  int32_t val = imm.value;

  // Patching it to zero would make the instruction pointless.
  MOZ_RELEASE_ASSERT(val >= 1 && val <= 127);

  if (oom()) return;
  auto* inst = getInstructionAt(BufferOffset(offset.offset() - kInstrSize));
  MOZ_ASSERT((*inst & 0xc1f82000) == 0x80002000);
  *inst = (*inst & ~0x1fffu) | (uint32_t(-val) & 0x1fff);
}

void MacroAssembler::flexibleDivMod32(Register lhs, Register rhs,
                                      Register divOutput, Register remOutput,
                                      bool isUnsigned, const LiveRegisterSet&) {
  MOZ_ASSERT(lhs != divOutput && lhs != remOutput, "lhs is preserved");
  MOZ_ASSERT(rhs != divOutput && rhs != remOutput, "rhs is preserved");

  // The recommended code sequence to obtain both the quotient and remainder
  // is div[u] followed by mod[u].
  if (isUnsigned) {
    divuw(divOutput, lhs, rhs);
    remuw(remOutput, lhs, rhs);
  } else {
    divw(divOutput, lhs, rhs);
    remw(remOutput, lhs, rhs);
  }
}

void MacroAssembler::flexibleQuotient32(Register lhs, Register rhs,
                                        Register dest, bool isUnsigned,
                                        const LiveRegisterSet&) {
  quotient32(lhs, rhs, dest, isUnsigned);
}

void MacroAssembler::flexibleQuotientPtr(Register lhs, Register rhs,
                                         Register dest, bool isUnsigned,
                                         const LiveRegisterSet&) {
  quotient64(lhs, rhs, dest, isUnsigned);
}

void MacroAssembler::flexibleRemainder32(Register lhs, Register rhs,
                                         Register dest, bool isUnsigned,
                                         const LiveRegisterSet&) {
  remainder32(lhs, rhs, dest, isUnsigned);
}

void MacroAssembler::flexibleRemainderPtr(Register lhs, Register rhs,
                                          Register dest, bool isUnsigned,
                                          const LiveRegisterSet&) {
  remainder64(lhs, rhs, dest, isUnsigned);
}

void MacroAssembler::floorDoubleToInt32(FloatRegister src, Register dest,
                                        Label* fail) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Round toward negative infinity.
  Floor_l_d(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // Fail if the input is negative zero.
  {
    fmv_x_d(scratch, src);
    ma_b(scratch, ImmWord(uintptr_t(1) << 63), fail, Equal, ShortJump);
  }
}

void MacroAssembler::floorFloat32ToInt32(FloatRegister src, Register dest,
                                         Label* fail) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Round toward negative infinity.
  Floor_l_s(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // Fail if the input is negative zero.
  {
    fmv_x_w(scratch, src);
    ma_b(scratch, Imm32(INT32_MIN), fail, Equal, ShortJump);
  }
}

void MacroAssembler::flush() { Assembler::flush(); }

void MacroAssembler::loadStoreBuffer(Register ptr, Register buffer) {
  ma_and(buffer, ptr, Imm32(int32_t(~gc::ChunkMask)));
  loadPtr(Address(buffer, gc::ChunkStoreBufferOffset), buffer);
}

void MacroAssembler::moveValue(const ValueOperand& src,
                               const ValueOperand& dest) {
  if (src == dest) {
    return;
  }
  movePtr(src.valueReg(), dest.valueReg());
}

void MacroAssembler::moveValue(const Value& src, const ValueOperand& dest) {
  if (!src.isGCThing()) {
    ma_li(dest.valueReg(), ImmWord(src.asRawBits()));
    return;
  }

  CodeOffset offset = movWithPatch(ImmWord(src.asRawBits()), dest.valueReg());
  writeDataRelocation(src, offset);
}

void MacroAssembler::nearbyIntDouble(RoundingMode mode, FloatRegister src,
                                     FloatRegister dest) {
  MOZ_ASSERT(HasRoundInstruction(mode));

  switch (mode) {
    case RoundingMode::Down:
      Floor_d_d(dest, src);
      break;
    case RoundingMode::Up:
      Ceil_d_d(dest, src);
      break;
    case RoundingMode::NearestTiesToEven:
      Round_d_d(dest, src);
      break;
    case RoundingMode::TowardsZero:
      Trunc_d_d(dest, src);
      break;
  }
}

void MacroAssembler::nearbyIntFloat32(RoundingMode mode, FloatRegister src,
                                      FloatRegister dest) {
  MOZ_ASSERT(HasRoundInstruction(mode));

  switch (mode) {
    case RoundingMode::Down:
      Floor_s_s(dest, src);
      break;
    case RoundingMode::Up:
      Ceil_s_s(dest, src);
      break;
    case RoundingMode::NearestTiesToEven:
      Round_s_s(dest, src);
      break;
    case RoundingMode::TowardsZero:
      Trunc_s_s(dest, src);
      break;
  }
}

void MacroAssembler::oolWasmTruncateCheckF32ToI32(
    FloatRegister input, Register output, TruncFlags flags,
    const wasm::TrapSiteDesc& trapSiteDesc, Label* rejoin,
    wasm::StackMap* stackMapForTraps,
    wasm::StackMapRegistry* stackMapRegistry) {
  MOZ_ASSERT(!(flags & TRUNC_SATURATING));

  Label notNaN;
  BranchFloat32(Assembler::DoubleOrdered, input, input, &notNaN, ShortJump);
  FaultingCodeRange fcr1 =
      wasmTrap(wasm::Trap::InvalidConversionToInteger, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr1));
  }
  bind(&notNaN);

  FaultingCodeRange fcr2 = wasmTrap(wasm::Trap::IntegerOverflow, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr2));
  }
}

void MacroAssembler::oolWasmTruncateCheckF64ToI32(
    FloatRegister input, Register output, TruncFlags flags,
    const wasm::TrapSiteDesc& trapSiteDesc, Label* rejoin,
    wasm::StackMap* stackMapForTraps,
    wasm::StackMapRegistry* stackMapRegistry) {
  MOZ_ASSERT(!(flags & TRUNC_SATURATING));

  Label notNaN;
  BranchFloat64(Assembler::DoubleOrdered, input, input, &notNaN, ShortJump);
  FaultingCodeRange fcr1 =
      wasmTrap(wasm::Trap::InvalidConversionToInteger, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr1));
  }
  bind(&notNaN);

  FaultingCodeRange fcr2 = wasmTrap(wasm::Trap::IntegerOverflow, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr2));
  }
}

void MacroAssembler::oolWasmTruncateCheckF32ToI64(
    FloatRegister input, Register64 output, TruncFlags flags,
    const wasm::TrapSiteDesc& trapSiteDesc, Label* rejoin,
    wasm::StackMap* stackMapForTraps,
    wasm::StackMapRegistry* stackMapRegistry) {
  MOZ_ASSERT(!(flags & TRUNC_SATURATING));

  Label notNaN;
  BranchFloat32(Assembler::DoubleOrdered, input, input, &notNaN, ShortJump);
  FaultingCodeRange fcr1 =
      wasmTrap(wasm::Trap::InvalidConversionToInteger, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr1));
  }
  bind(&notNaN);

  FaultingCodeRange fcr2 = wasmTrap(wasm::Trap::IntegerOverflow, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr2));
  }
}

void MacroAssembler::oolWasmTruncateCheckF64ToI64(
    FloatRegister input, Register64 output, TruncFlags flags,
    const wasm::TrapSiteDesc& trapSiteDesc, Label* rejoin,
    wasm::StackMap* stackMapForTraps,
    wasm::StackMapRegistry* stackMapRegistry) {
  MOZ_ASSERT(!(flags & TRUNC_SATURATING));

  Label notNaN;
  BranchFloat64(Assembler::DoubleOrdered, input, input, &notNaN, ShortJump);
  FaultingCodeRange fcr1 =
      wasmTrap(wasm::Trap::InvalidConversionToInteger, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr1));
  }
  bind(&notNaN);

  FaultingCodeRange fcr2 = wasmTrap(wasm::Trap::IntegerOverflow, trapSiteDesc);
  if (stackMapRegistry) {
    propagateOOM(stackMapRegistry->addMap(stackMapForTraps, fcr2));
  }
}

void MacroAssembler::patchCallToNop(uint8_t* call) {
  size_t len = ToggledCallSize(nullptr);
  std::fill_n(reinterpret_cast<Instruction*>(call - len), len / 4, kNop);
}

CodeOffset MacroAssembler::callWithPatch() {
  emit(1 << 30);
  emit(0x9e03e008);  // add %o7, 8, %o7
  return CodeOffset(currentOffset());
}

void MacroAssembler::patchCall(uint32_t callerOffset, uint32_t calleeOffset) {
  if (oom()) return;
  uint32_t at = callerOffset - PatchWrite_NearCallSize();
  MOZ_ASSERT(((calleeOffset - at) & 3) == 0);
  *getInstructionAt(BufferOffset(at)) = (1 << 30) | ((calleeOffset - at) >> 2);
}

void MacroAssembler::patchFarJump(CodeOffset farJump, uint32_t targetOffset) {
  if (oom()) return;
  *getInstructionAt(BufferOffset(farJump.offset() + 4 * kInstrSize)) =
      targetOffset - uint32_t(farJump.offset());
}

void MacroAssembler::patchFarJump(uint8_t* farJump, uint8_t* target) {
  intptr_t distance = intptr_t(target) - intptr_t(farJump);
  MOZ_RELEASE_ASSERT(is_int32(distance));
  reinterpret_cast<Instruction*>(farJump)[4] = int32_t(distance);
}

void MacroAssembler::patchNearAddressMove(CodeLocationLabel loc,
                                          CodeLocationLabel target) {
  PatchDataWithValueCheck(loc, ImmPtr(target.raw()), ImmPtr(nullptr));
}

void MacroAssembler::patchNopToCall(uint8_t* call, uint8_t* target) {
  auto* words = reinterpret_cast<Instruction*>(call - ToggledCallSize(nullptr));
  WriteLiPtrInstructions(words, CallReg, uintptr_t(target));
  words[6] = format3(2, 0x38, LinkRegister.code(), CallReg.code(), simm13(0));
  words[7] = 0x9e03e008;  // add %o7, 8, %o7
}

void MacroAssembler::Pop(Register reg) {
  pop(reg);
  adjustFrame(-int32_t(sizeof(intptr_t)));
}

void MacroAssembler::Pop(FloatRegister t) {
  pop(t);
  // See MacroAssemblerSparc64::ma_pop(FloatRegister) for why we use
  // sizeof(double).
  adjustFrame(-int32_t(sizeof(double)));
}

void MacroAssembler::Pop(const ValueOperand& val) {
  popValue(val);
  adjustFrame(-int32_t(sizeof(Value)));
}

void MacroAssembler::PopRegsInMaskIgnore(LiveRegisterSet set,
                                         LiveRegisterSet ignore) {
  int32_t diff =
      set.gprs().size() * sizeof(intptr_t) + set.fpus().getPushSizeInBytes();
  const int32_t reserved = diff;

  for (GeneralRegisterBackwardIterator iter(set.gprs()); iter.more(); ++iter) {
    diff -= sizeof(intptr_t);
    if (!ignore.has(*iter)) {
      loadPtr(Address(StackPointer, diff), *iter);
    }
  }

#ifdef ENABLE_JIT_SIMD
#  error "Needs more careful logic if SIMD is enabled"
#endif

  for (FloatRegisterBackwardIterator iter(set.fpus().reduceSetForPush());
       iter.more(); ++iter) {
    diff -= sizeof(double);
    if (ignore.has(*iter)) continue;
    FloatRegister high = (*iter).asSingle();
    FloatRegister low = FloatRegister::FromCode(high.code() + 1);
    // A single takes a whole double slot for stack alignment. Restore
    // only the requested lanes. The other lane may hold an ABI result.
    bool restoreHigh = (set.has(*iter) || set.has(high)) && !ignore.has(high);
    bool restoreLow = (set.has(*iter) || set.has(low)) && !ignore.has(low);
    if (restoreHigh && restoreLow) {
      loadDouble(Address(StackPointer, diff), *iter);
    } else if (restoreHigh) {
      loadFloat32(Address(StackPointer, diff), high);
    } else if (restoreLow) {
      loadFloat32(Address(StackPointer, diff + 4), low);
    }
  }
  MOZ_ASSERT(diff == 0);
  freeStack(reserved);
}

CodeOffset MacroAssembler::move32WithPatch(Register dest) {
  BufferOffset offset = ma_liPatchable(dest, Imm32(0));
  return CodeOffset(offset.getOffset());
}

void MacroAssembler::patchMove32(CodeOffset offset, Imm32 n) {
  patchLi32(offset, n);
}

void MacroAssembler::pushReturnAddress() { push(LinkRegister); }

void MacroAssembler::popReturnAddress() { pop(LinkRegister); }
void MacroAssembler::PopStackPtr() {
  loadPtr(Address(StackPointer, 0), StackPointer);
  adjustFrame(-int32_t(sizeof(intptr_t)));
}
void MacroAssembler::freeStackTo(uint32_t framePushed) {
  MOZ_ASSERT(framePushed <= framePushed_);
  ma_sub64(StackPointer, FramePointer, Imm32(framePushed));
  framePushed_ = framePushed;
}
void MacroAssembler::PushBoxed(FloatRegister reg) {
  subFromStackPtr(Imm32(sizeof(double)));
  boxDouble(reg, Address(getStackPointer(), 0));
  adjustFrame(sizeof(double));
}

void MacroAssembler::Push(Register reg) {
  push(reg);
  adjustFrame(int32_t(sizeof(intptr_t)));
}

void MacroAssembler::Push(const Imm32 imm) {
  push(imm);
  adjustFrame(int32_t(sizeof(intptr_t)));
}

void MacroAssembler::Push(const ImmWord imm) {
  push(imm);
  adjustFrame(int32_t(sizeof(intptr_t)));
}

void MacroAssembler::Push(const ImmPtr imm) {
  Push(ImmWord(uintptr_t(imm.value)));
}

void MacroAssembler::Push(const ImmGCPtr ptr) {
  push(ptr);
  adjustFrame(int32_t(sizeof(intptr_t)));
}

void MacroAssembler::Push(FloatRegister reg) {
  push(reg);
  // See MacroAssemblerSparc64::ma_push(FloatRegister) for why we use
  // sizeof(double).
  adjustFrame(int32_t(sizeof(double)));
}

void MacroAssembler::PushRegsInMask(LiveRegisterSet set) {
  int32_t diff =
      set.gprs().size() * sizeof(intptr_t) + set.fpus().getPushSizeInBytes();
  const int32_t reserved = diff;

  reserveStack(reserved);
  for (GeneralRegisterBackwardIterator iter(set.gprs()); iter.more(); ++iter) {
    diff -= sizeof(intptr_t);
    storePtr(*iter, Address(StackPointer, diff));
  }

#ifdef ENABLE_JIT_SIMD
#  error "Needs more careful logic if SIMD is enabled"
#endif

  for (FloatRegisterBackwardIterator iter(set.fpus().reduceSetForPush());
       iter.more(); ++iter) {
    diff -= sizeof(double);
    storeDouble(*iter, Address(StackPointer, diff));
  }
  MOZ_ASSERT(diff == 0);
}

void MacroAssembler::roundFloat32ToInt32(FloatRegister src, Register dest,
                                         FloatRegister temp, Label* fail) {
  Label negative, done;

  // Branch to a slow path if input < 0.0 due to complicated rounding rules.
  {
    loadConstantFloat32(0.0f, temp);
    BranchFloat32(Assembler::DoubleLessThan, src, temp, &negative, ShortJump);
  }

  // Fail if the input is negative zero.
  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    fmv_x_w(scratch, src);
    ma_b(scratch, Imm32(INT32_MIN), fail, Equal, ShortJump);
  }

  // Handle the simple case of a positive input and NaN.
  // Rounding proceeds with consideration of the fractional part of the input:
  // 1. If > 0.5, round to integer with higher absolute value (so, up).
  // 2. If < 0.5, round to integer with lower absolute value (so, down).
  // 3. If = 0.5, round to +Infinity (so, up).
  {
    // Round, ties away from zero.
    RoundMaxMag_l_s(dest, src);
    jump(&done);
  }

  // Handle the complicated case of a negative input.
  // Rounding proceeds with consideration of the fractional part of the input:
  // 1. If > 0.5, round to integer with higher absolute value (so, down).
  // 2. If < 0.5, round to integer with lower absolute value (so, up).
  // 3. If = 0.5, round to +Infinity (so, up).
  bind(&negative);
  {
    // Inputs in [-0.5, 0) are rounded to -0. Fail.
    loadConstantFloat32(-0.5f, temp);
    branchFloat(Assembler::DoubleGreaterThanOrEqual, src, temp, fail);

    // Other negative inputs need the biggest float less than 0.5 added.
    loadConstantFloat32(GetBiggestNumberLessThan(0.5f), temp);
    fadd_s(temp, src, temp);

    // Round toward negative infinity.
    Floor_l_s(dest, temp);
  }

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  bind(&done);
  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }
}

void MacroAssembler::roundDoubleToInt32(FloatRegister src, Register dest,
                                        FloatRegister temp, Label* fail) {
  Label negative, done;

  // Branch to a slow path if input < 0.0 due to complicated rounding rules.
  {
    loadConstantDouble(0.0, temp);
    BranchFloat64(Assembler::DoubleLessThan, src, temp, &negative, ShortJump);
  }

  // Fail if the input is negative zero.
  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    fmv_x_d(scratch, src);
    ma_b(scratch, ImmWord(uintptr_t(1) << 63), fail, Equal, ShortJump);
  }

  // Handle the simple case of a positive input and NaN.
  // Rounding proceeds with consideration of the fractional part of the input:
  // 1. If > 0.5, round to integer with higher absolute value (so, up).
  // 2. If < 0.5, round to integer with lower absolute value (so, down).
  // 3. If = 0.5, round to +Infinity (so, up).
  {
    // Round, ties away from zero.
    RoundMaxMag_l_d(dest, src);
    jump(&done);
  }

  // Handle the complicated case of a negative input.
  // Rounding proceeds with consideration of the fractional part of the input:
  // 1. If > 0.5, round to integer with higher absolute value (so, down).
  // 2. If < 0.5, round to integer with lower absolute value (so, up).
  // 3. If = 0.5, round to +Infinity (so, up).
  bind(&negative);
  {
    // Inputs in [-0.5, 0) are rounded to -0. Fail.
    loadConstantDouble(-0.5, temp);
    branchDouble(Assembler::DoubleGreaterThanOrEqual, src, temp, fail);

    // Other negative inputs need the biggest double less than 0.5 added.
    loadConstantDouble(GetBiggestNumberLessThan(0.5), temp);
    fadd_d(temp, src, temp);

    // Round toward negative infinity.
    Floor_l_d(dest, temp);
  }

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  bind(&done);
  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }
}

void MacroAssembler::setupUnalignedABICall(Register scratch) {
  MOZ_ASSERT(!IsCompilingWasm(), "wasm should only use aligned ABI calls");
  setupNativeABICall();
  dynamicAlignment_ = true;

  ma_mv(scratch, StackPointer);

  // Force StackPointer to be aligned
  asMasm().subPtr(Imm32(sizeof(uintptr_t)), StackPointer);
  ma_and(StackPointer, StackPointer, Imm32(~(ABIStackAlignment - 1)));
  storePtr(scratch, Address(StackPointer, 0));
}
void MacroAssembler::shiftIndex32AndAdd(Register indexTemp32, int shift,
                                        Register pointer) {
  if (IsShiftInScaleRange(shift)) {
    computeEffectiveAddress(
        BaseIndex(pointer, indexTemp32, ShiftToScale(shift)), pointer);
    return;
  }
  lshift32(Imm32(shift), indexTemp32);
  addPtr(indexTemp32, pointer);
}
void MacroAssembler::speculationBarrier() { membar(0x40); }
void MacroAssembler::storeRegsInMask(LiveRegisterSet set, Address dest,
                                     Register) {
  FloatRegisterSet fpuSet(set.fpus().reduceSetForPush());
  mozilla::DebugOnly<unsigned> numFpu = fpuSet.size();
  int32_t diffF = fpuSet.getPushSizeInBytes();
  mozilla::DebugOnly<int32_t> diffG = set.gprs().size() * sizeof(intptr_t);

  MOZ_ASSERT(dest.offset >= diffG + diffF);

  for (GeneralRegisterBackwardIterator iter(set.gprs()); iter.more(); ++iter) {
    diffG -= sizeof(intptr_t);
    dest.offset -= sizeof(intptr_t);
    storePtr(*iter, dest);
  }
  MOZ_ASSERT(diffG == 0);

#ifdef ENABLE_JIT_SIMD
#  error "Needs more careful logic if SIMD is enabled"
#endif

  for (FloatRegisterBackwardIterator iter(fpuSet); iter.more(); ++iter) {
    FloatRegister reg = *iter;
    diffF -= reg.size();
    numFpu -= 1;
    dest.offset -= reg.size();
    if (reg.isDouble()) {
      storeDouble(reg, dest);
    } else if (reg.isSingle()) {
      storeFloat32(reg, dest);
    } else {
      MOZ_CRASH("Unknown register type.");
    }
  }
  MOZ_ASSERT(numFpu == 0);

  diffF -= diffF % sizeof(uintptr_t);
  MOZ_ASSERT(diffF == 0);
}
void MacroAssembler::truncDoubleToInt32(FloatRegister src, Register dest,
                                        Label* fail) {
  UseScratchRegisterScope temps(*this);
  Register scratch = temps.Acquire();

  // Round toward zero.
  Trunc_l_d(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // We have to check for (-1, -0] when the result is zero.
  Label notZero;
  ma_b(dest, zero, &notZero, Assembler::NotEqual, ShortJump);
  {
    fmv_x_d(scratch, src);
    ma_b(scratch, scratch, fail, Assembler::Signed, ShortJump);
  }
  bind(&notZero);
}
void MacroAssembler::truncFloat32ToInt32(FloatRegister src, Register dest,
                                         Label* fail) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  // Round toward zero.
  Trunc_l_s(dest, src);

  // Sign extend lower 32 bits to test if the result isn't an Int32.
  {
    move32SignExtendToPtr(dest, scratch);
    branchPtr(Assembler::NotEqual, dest, scratch, fail);
  }

  // We have to check for (-1, -0] when the result is zero.
  Label notZero;
  ma_b(dest, zero, &notZero, Assembler::NotEqual, ShortJump);
  {
    fmv_x_w(scratch, src);
    ma_b(scratch, scratch, fail, Assembler::Signed, ShortJump);
  }
  bind(&notZero);
}

void MacroAssembler::wasmAtomicEffectOp(const wasm::MemoryAccessDesc& access,
                                        AtomicOp op, Register value,
                                        const Address& mem, Register valueTemp,
                                        Register offsetTemp,
                                        Register maskTemp) {
  AtomicEffectOp(*this, &access, access.type(), access.sync(), op, mem, value,
                 valueTemp, offsetTemp, maskTemp);
}

void MacroAssembler::wasmAtomicEffectOp(const wasm::MemoryAccessDesc& access,
                                        AtomicOp op, Register value,
                                        const BaseIndex& mem,
                                        Register valueTemp, Register offsetTemp,
                                        Register maskTemp) {
  AtomicEffectOp(*this, &access, access.type(), access.sync(), op, mem, value,
                 valueTemp, offsetTemp, maskTemp);
}

void MacroAssembler::wasmAtomicEffectOp(const wasm::MemoryAccessDesc& access,
                                        AtomicOp op, Register value,
                                        const BaseIndex& mem,
                                        Register valueTemp, Register offsetTemp,
                                        Register maskTemp,
                                        wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  AtomicEffectOp(*this, &access, access.type(), access.sync(), op, scratch,
                 value, valueTemp, offsetTemp, maskTemp);
}

FaultingCodeRange MacroAssembler::wasmAtomicExchange64(
    const wasm::MemoryAccessDesc& access, const Address& mem, Register64 value,
    Register64 output) {
  return AtomicExchange64(*this, &access, access.sync(), mem, value, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicExchange64(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem,
    Register64 value, Register64 output) {
  return AtomicExchange64(*this, &access, access.sync(), mem, value, output);
}

void MacroAssembler::wasmAtomicExchange64(const wasm::MemoryAccessDesc& access,
                                          const BaseIndex& mem,
                                          Register64 value, Register64 output,
                                          wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  AtomicExchange64(*this, &access, access.sync(), scratch, value, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicExchange(
    const wasm::MemoryAccessDesc& access, const Address& mem, Register value,
    Register valueTemp, Register offsetTemp, Register maskTemp,
    Register output) {
  return AtomicExchange(*this, &access, access.type(), access.sync(), mem,
                        value, valueTemp, offsetTemp, maskTemp, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicExchange(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem, Register value,
    Register valueTemp, Register offsetTemp, Register maskTemp,
    Register output) {
  return AtomicExchange(*this, &access, access.type(), access.sync(), mem,
                        value, valueTemp, offsetTemp, maskTemp, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicExchange(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem, Register value,
    Register valueTemp, Register offsetTemp, Register maskTemp, Register output,
    wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  return AtomicExchange(*this, &access, access.type(), access.sync(), scratch,
                        value, valueTemp, offsetTemp, maskTemp, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicFetchOp64(
    const wasm::MemoryAccessDesc& access, AtomicOp op, Register64 value,
    const Address& mem, Register64 temp, Register64 output) {
  MOZ_ASSERT(temp == Register64::Invalid());
  return AtomicFetchOp64(*this, &access, access.sync(), op, value, mem, output);
}

FaultingCodeRange MacroAssembler::wasmAtomicFetchOp64(
    const wasm::MemoryAccessDesc& access, AtomicOp op, Register64 value,
    const BaseIndex& mem, Register64 temp, Register64 output) {
  MOZ_ASSERT(temp == Register64::Invalid());
  return AtomicFetchOp64(*this, &access, access.sync(), op, value, mem, output);
}

void MacroAssembler::wasmAtomicFetchOp64(const wasm::MemoryAccessDesc& access,
                                         AtomicOp op, Register64 value,
                                         const BaseIndex& mem, Register64 temp,
                                         Register64 output,
                                         wasm::ZeroExtendIndex zeroExtend) {
  MOZ_ASSERT(temp == Register64::Invalid());

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  AtomicFetchOp64(*this, &access, access.sync(), op, value, scratch, output);
}

void MacroAssembler::atomicFetchOp64(Synchronization sync, AtomicOp op,
                                     Register64 value, const Address& mem,
                                     Register64 temp, Register64 output) {
  MOZ_ASSERT(temp == Register64::Invalid());
  AtomicFetchOp64(*this, nullptr, sync, op, value, mem, output);
}

void MacroAssembler::atomicFetchOp64(Synchronization sync, AtomicOp op,
                                     Register64 value, const BaseIndex& mem,
                                     Register64 temp, Register64 output) {
  MOZ_ASSERT(temp == Register64::Invalid());
  AtomicFetchOp64(*this, nullptr, sync, op, value, mem, output);
}

void MacroAssembler::atomicEffectOp64(Synchronization sync, AtomicOp op,
                                      Register64 value, const Address& mem,
                                      Register64 temp) {
  MOZ_ASSERT(temp == Register64::Invalid());
  AtomicFetchOp64(*this, nullptr, sync, op, value, mem, Register64(zero));
}

void MacroAssembler::atomicEffectOp64(Synchronization sync, AtomicOp op,
                                      Register64 value, const BaseIndex& mem,
                                      Register64 temp) {
  MOZ_ASSERT(temp == Register64::Invalid());
  AtomicFetchOp64(*this, nullptr, sync, op, value, mem, Register64(zero));
}

FaultingCodeRange MacroAssembler::wasmAtomicFetchOp(
    const wasm::MemoryAccessDesc& access, AtomicOp op, Register value,
    const Address& mem, Register valueTemp, Register offsetTemp,
    Register maskTemp, Register output) {
  return AtomicFetchOp(*this, &access, access.type(), access.sync(), op, mem,
                       value, valueTemp, offsetTemp, maskTemp, output);
}

void MacroAssembler::wasmAtomicFetchOp(const wasm::MemoryAccessDesc& access,
                                       AtomicOp op, Register value,
                                       const BaseIndex& mem, Register valueTemp,
                                       Register offsetTemp, Register maskTemp,
                                       Register output) {
  AtomicFetchOp(*this, &access, access.type(), access.sync(), op, mem, value,
                valueTemp, offsetTemp, maskTemp, output);
}

void MacroAssembler::wasmAtomicFetchOp(const wasm::MemoryAccessDesc& access,
                                       AtomicOp op, Register value,
                                       const BaseIndex& mem, Register valueTemp,
                                       Register offsetTemp, Register maskTemp,
                                       Register output,
                                       wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  AtomicFetchOp(*this, &access, access.type(), access.sync(), op, scratch,
                value, valueTemp, offsetTemp, maskTemp, output);
}

void MacroAssembler::wasmBoundsCheck32(Condition cond, Register index,
                                       Register boundsCheckLimit,
                                       Label* label) {
  ma_b(index, boundsCheckLimit, label, cond, ShortJump);
}

void MacroAssembler::wasmBoundsCheck32(Condition cond, Register index,
                                       Address boundsCheckLimit, Label* label) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  load32(boundsCheckLimit, scratch2);
  ma_b(index, scratch2, label, cond, ShortJump);
}

void MacroAssembler::wasmBoundsCheck64(Condition cond, Register64 index,
                                       Register64 boundsCheckLimit,
                                       Label* label) {
  ma_b(index.reg, boundsCheckLimit.reg, label, cond, ShortJump);
}

void MacroAssembler::wasmBoundsCheck64(Condition cond, Register64 index,
                                       Address boundsCheckLimit, Label* label) {
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  loadPtr(boundsCheckLimit, scratch2);
  ma_b(index.reg, scratch2, label, cond, ShortJump);
}

FaultingCodeRange MacroAssembler::wasmCompareExchange64(
    const wasm::MemoryAccessDesc& access, const Address& mem, Register64 expect,
    Register64 replace, Register64 output) {
  return CompareExchange64(*this, &access, access.sync(), mem, expect, replace,
                           output);
}

FaultingCodeRange MacroAssembler::wasmCompareExchange64(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem,
    Register64 expect, Register64 replace, Register64 output) {
  return CompareExchange64(*this, &access, access.sync(), mem, expect, replace,
                           output);
}

void MacroAssembler::wasmCompareExchange64(const wasm::MemoryAccessDesc& access,
                                           const BaseIndex& mem,
                                           Register64 expect,
                                           Register64 replace,
                                           Register64 output,
                                           wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  CompareExchange64(*this, &access, access.sync(), scratch, expect, replace,
                    output);
}

static FaultingCodeRange CompareExchange(
    MacroAssembler& masm, const wasm::MemoryAccessDesc* access,
    Scalar::Type type, Synchronization sync, Register address, Register oldval,
    Register newval, Register valueTemp, Register offsetTemp, Register maskTemp,
    Register output) {
  return AtomicUpdate(masm, access, sync, Scalar::byteSize(type), type, address,
                      newval, output, oldval, mozilla::Nothing(), offsetTemp,
                      maskTemp);
}

template <typename T>
static FaultingCodeRange CompareExchange(
    MacroAssembler& masm, const wasm::MemoryAccessDesc* access,
    Scalar::Type type, Synchronization sync, const T& mem, Register oldval,
    Register newval, Register valueTemp, Register offsetTemp, Register maskTemp,
    Register output) {
  UseScratchRegisterScope temps(&masm);
  Register scratch = temps.Acquire();
  masm.computeEffectiveAddress(mem, scratch);

  return CompareExchange(masm, access, type, sync, scratch, oldval, newval,
                         valueTemp, offsetTemp, maskTemp, output);
}

void MacroAssembler::compareExchange(Scalar::Type type, Synchronization sync,
                                     const Address& mem, Register expected,
                                     Register replacement, Register valueTemp,
                                     Register offsetTemp, Register maskTemp,
                                     Register output) {
  CompareExchange(*this, nullptr, type, sync, mem, expected, replacement,
                  valueTemp, offsetTemp, maskTemp, output);
}

void MacroAssembler::compareExchange(Scalar::Type type, Synchronization sync,
                                     const BaseIndex& mem, Register expected,
                                     Register replacement, Register valueTemp,
                                     Register offsetTemp, Register maskTemp,
                                     Register output) {
  CompareExchange(*this, nullptr, type, sync, mem, expected, replacement,
                  valueTemp, offsetTemp, maskTemp, output);
}

FaultingCodeRange MacroAssembler::wasmCompareExchange(
    const wasm::MemoryAccessDesc& access, const Address& mem, Register expected,
    Register replacement, Register valueTemp, Register offsetTemp,
    Register maskTemp, Register output) {
  return CompareExchange(*this, &access, access.type(), access.sync(), mem,
                         expected, replacement, valueTemp, offsetTemp, maskTemp,
                         output);
}

FaultingCodeRange MacroAssembler::wasmCompareExchange(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem,
    Register expected, Register replacement, Register valueTemp,
    Register offsetTemp, Register maskTemp, Register output) {
  return CompareExchange(*this, &access, access.type(), access.sync(), mem,
                         expected, replacement, valueTemp, offsetTemp, maskTemp,
                         output);
}

FaultingCodeRange MacroAssembler::wasmCompareExchange(
    const wasm::MemoryAccessDesc& access, const BaseIndex& mem,
    Register expected, Register replacement, Register valueTemp,
    Register offsetTemp, Register maskTemp, Register output,
    wasm::ZeroExtendIndex zeroExtend) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  computeEffectiveAddress(mem, scratch, zeroExtend);

  return CompareExchange(*this, &access, access.type(), access.sync(), scratch,
                         expected, replacement, valueTemp, offsetTemp, maskTemp,
                         output);
}

FaultingCodeRange MacroAssembler::wasmLoad(const wasm::MemoryAccessDesc& access,
                                           Register memoryBase, Register ptr,
                                           AnyRegister output,
                                           wasm::ZeroExtendIndex zeroExtend) {
  return wasmLoadImpl(access, memoryBase, ptr, output, zeroExtend);
}

FaultingCodeRange MacroAssembler::wasmLoadI64(
    const wasm::MemoryAccessDesc& access, Register memoryBase, Register ptr,
    Register64 output, wasm::ZeroExtendIndex zeroExtend) {
  return wasmLoadImpl(access, memoryBase, ptr, AnyRegister(output.reg),
                      zeroExtend);
}

FaultingCodeRange MacroAssembler::wasmStore(
    const wasm::MemoryAccessDesc& access, AnyRegister value,
    Register memoryBase, Register ptr, wasm::ZeroExtendIndex zeroExtend) {
  return wasmStoreImpl(access, value, memoryBase, ptr, zeroExtend);
}

FaultingCodeRange MacroAssembler::wasmStoreI64(
    const wasm::MemoryAccessDesc& access, Register64 value, Register memoryBase,
    Register ptr, wasm::ZeroExtendIndex zeroExtend) {
  return wasmStoreImpl(access, AnyRegister(value.reg), memoryBase, ptr,
                       zeroExtend);
}

void MacroAssemblerSparc64::Clear_if_nan_d(Register rd, FloatRegister fs) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  feq_d(scratch, fs, fs);

  neg(scratch, scratch);
  and_(rd, rd, scratch);
}

void MacroAssemblerSparc64::Clear_if_nan_s(Register rd, FloatRegister fs) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  feq_s(scratch, fs, fs);

  neg(scratch, scratch);
  and_(rd, rd, scratch);
}

void MacroAssembler::wasmTruncateDoubleToInt32(FloatRegister input,
                                               Register output,
                                               bool isSaturating,
                                               Label* oolEntry) {
  if (isSaturating) {
    Trunc_w_d(output, input);
    Clear_if_nan_d(output, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    Trunc_l_d(output, input);

    // Sign extend lower 32 bits to test if the result isn't an Int32.
    move32SignExtendToPtr(output, scratch);
    branchPtr(Assembler::NotEqual, output, scratch, oolEntry);
  }
}

void MacroAssembler::wasmTruncateDoubleToInt64(
    FloatRegister input, Register64 output, bool isSaturating, Label* oolEntry,
    Label* oolRejoin, FloatRegister tempDouble) {
  if (isSaturating) {
    Trunc_l_d(output.reg, input);
    Clear_if_nan_d(output.reg, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_l_d(output.reg, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::wasmTruncateDoubleToUInt32(FloatRegister input,
                                                Register output,
                                                bool isSaturating,
                                                Label* oolEntry) {
  if (isSaturating) {
    Trunc_uw_d(output, input);
    Clear_if_nan_d(output, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_uw_d(output, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::wasmTruncateDoubleToUInt64(
    FloatRegister input, Register64 output, bool isSaturating, Label* oolEntry,
    Label* oolRejoin, FloatRegister tempDouble) {
  if (isSaturating) {
    Trunc_ul_d(output.reg, input);
    Clear_if_nan_d(output.reg, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_ul_d(output.reg, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::wasmTruncateFloat32ToInt32(FloatRegister input,
                                                Register output,
                                                bool isSaturating,
                                                Label* oolEntry) {
  if (isSaturating) {
    Trunc_w_s(output, input);
    Clear_if_nan_s(output, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    Trunc_l_s(output, input, scratch);

    // Sign extend lower 32 bits to test if the result isn't an Int32.
    move32SignExtendToPtr(output, scratch);
    branchPtr(Assembler::NotEqual, output, scratch, oolEntry);
  }
}

void MacroAssembler::wasmTruncateFloat32ToInt64(
    FloatRegister input, Register64 output, bool isSaturating, Label* oolEntry,
    Label* oolRejoin, FloatRegister tempDouble) {
  if (isSaturating) {
    Trunc_l_s(output.reg, input);
    Clear_if_nan_s(output.reg, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_l_s(output.reg, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::wasmTruncateFloat32ToUInt32(FloatRegister input,
                                                 Register output,
                                                 bool isSaturating,
                                                 Label* oolEntry) {
  if (isSaturating) {
    Trunc_uw_s(output, input);
    Clear_if_nan_s(output, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_uw_s(output, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::wasmTruncateFloat32ToUInt64(
    FloatRegister input, Register64 output, bool isSaturating, Label* oolEntry,
    Label* oolRejoin, FloatRegister tempDouble) {
  if (isSaturating) {
    Trunc_ul_s(output.reg, input);
    Clear_if_nan_s(output.reg, input);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    Trunc_ul_s(output.reg, input, scratch);
    ma_b(scratch, Imm32(0), oolEntry, Assembler::Equal, ShortJump);
  }
}

void MacroAssembler::widenInt32(Register r) {
  move32To64SignExtend(r, Register64(r));
}

void MacroAssembler::wasmMarkCallAsSlow() {
  addi(LinkRegister, LinkRegister, 0);
}

const int32_t SlowCallMarker = int32_t(0x9e03e000);  // add %o7, 0, %o7

void MacroAssembler::wasmCheckSlowCallsite(Register ra_, Label* notSlow,
                                           Register temp1, Register temp2) {
  MOZ_ASSERT(ra_ != temp2);

  UseScratchRegisterScope temps(*this);
  // temp1 aliases ra_, so allocating a new register.
  const Register scratchMarker = temps.Acquire();
  move32(Imm32(SlowCallMarker), scratchMarker);

  load32(Address(ra_, 0), temp2);
  branch32(Assembler::NotEqual, temp2, scratchMarker, notSlow);
}

CodeOffset MacroAssembler::wasmMarkedSlowCall(const wasm::CallSiteDesc& desc,
                                              const Register reg) {
  CodeOffset offset = call(desc, reg);
  wasmMarkCallAsSlow();
  return offset;
}
//}}} check_macroassembler_style

void MacroAssemblerSparc64::ma_mv(Register dest, Register src) {
  if (dest == src) {
    return;
  }
  mv(dest, src);
}

// A fixed pair for a signed int32. Negative values use xor's sign extension.
static void ImmediatePair(Instruction* inst, Register rd, int32_t value) {
  inst[0] = Assembler::sethiWord(rd, value < 0 ? ~value : value);
  int32_t low = (value & 1023) | (value < 0 ? -1024 : 0);
  inst[1] = Assembler::format3(2, value < 0 ? 3 : 2, rd.code(), rd.code(),
                               Assembler::simm13(low));
}

BufferOffset MacroAssemblerSparc64::ma_liPatchable(Register dest, Imm32 imm) {
  Instruction words[2];
  ImmediatePair(words, dest, imm.value);
  return m_buffer.putBytes(sizeof(words), words);
}

void MacroAssemblerSparc64::patchLi32(CodeOffset offset, Imm32 imm) {
  if (oom()) return;
  Instruction* inst = getInstructionAt(BufferOffset(offset.offset()));
  ImmediatePair(inst, Register::FromCode(inst[0] >> 25), imm.value);
}

void MacroAssemblerSparc64::ma_li(Register dest, ImmGCPtr ptr) {
  BufferOffset offset = ma_liPatchable(dest, ImmPtr(ptr.value));
  writeDataRelocation(ptr, offset);
}
void MacroAssemblerSparc64::ma_li(Register dest, Imm32 imm) {
  loadImmediate(dest, imm.value);
}
void MacroAssemblerSparc64::ma_li(Register dest, Imm64 imm) {
  loadImmediate(dest, imm.value);
}
void MacroAssemblerSparc64::ma_li(Register dest, CodeLabel* label) {
  comment("load CodeLabel");
  BufferOffset bo = ma_liPatchable(dest, ImmPtr(/* placeholder */ nullptr));
  label->patchAt()->bind(bo.getOffset());
  label->setLinkMode(CodeLabel::MoveImmediate);
}
void MacroAssemblerSparc64::ma_li(Register dest, ImmWord imm) {
  loadImmediate(dest, imm.value);
}

void MacroAssemblerSparc64::ma_pop(Register r) {
  ld(r, StackPointer, 0);
  addi(StackPointer, StackPointer, sizeof(intptr_t));
}

void MacroAssemblerSparc64::ma_push(Register r) {
  UseScratchRegisterScope temps(this);
  if (r == StackPointer) {
    Register scratch = temps.Acquire();
    // Pushing StackPointer requires one more instruction.
    ma_mv(scratch, StackPointer);
    r = scratch;
  }

  addi(StackPointer, StackPointer, (int32_t)-sizeof(intptr_t));
  sd(r, StackPointer, 0);
}

void MacroAssemblerSparc64::ma_mul32TestOverflow(Register rd, Register rj,
                                                 Register rk, Label* overflow) {
  // Perform a 64-bit multiplication.
  mul(rd, rj, rk);

  // Ensure the 64-bit result is identical to its 32-bit value.
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  MOZ_ASSERT(rd != scratch);

  sext_w(scratch, rd);
  ma_b(scratch, rd, overflow, Assembler::NotEqual, ShortJump);
}
void MacroAssemblerSparc64::ma_mul32TestOverflow(Register rd, Register rj,
                                                 Imm32 imm, Label* overflow) {
  // Perform a 64-bit multiplication.
  ma_mul64(rd, rj, imm);

  // Ensure the 64-bit result is identical to its 32-bit value.
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  MOZ_ASSERT(rd != scratch);

  sext_w(scratch, rd);
  ma_b(scratch, rd, overflow, Assembler::NotEqual, ShortJump);
}

void MacroAssemblerSparc64::ma_mulPtrTestOverflow(Register rd, Register rj,
                                                  Register rk,
                                                  Label* overflow) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  Register scratch2 = temps.Acquire();
  MOZ_ASSERT(rd != scratch);

  if (rd == rj) {
    ma_mv(scratch, rj);
    rj = scratch;
    rk = (rd == rk) ? rj : rk;
  } else if (rd == rk) {
    ma_mv(scratch, rk);
    rk = scratch;
  }

  mul(rd, rj, rk);
  mulh(scratch, rj, rk);
  srai(scratch2, rd, 63);
  ma_b(scratch, scratch2, overflow, Assembler::NotEqual, ShortJump);
}

CodeOffset MacroAssemblerSparc64::BranchAndLink(Label* target) {
  callLabel(target);
  return CodeOffset(currentOffset());
}

void MacroAssemblerSparc64::ma_branch(Label* target, Condition cond,
                                      Register lhs, const Operand& rhs,
                                      JumpKind kind) {
  if (cond == Always) {
    branchAlways(target);
    return;
  }
  if (rhs.is_reg()) {
    cmp(lhs, rhs.rm());
  } else if (is_intn(rhs.immediate(), 13)) {
    cmp(lhs, int32_t(rhs.immediate()));
  } else {
    loadImmediate(g1, rhs.immediate());
    cmp(lhs, g1);
  }
  if (kind == LongJump ||
      (target->bound() &&
       !is_intn(int64_t(target->offset()) - currentOffset(), 21))) {
    Label skip;
    branchCC(InvertCondition(cond), &skip);
    branchAlways(target);
    bind(&skip);
  } else {
    branchCC(cond, target);
  }
}

void MacroAssemblerSparc64::ma_b(Register lhs, ImmWord imm, Label* label,
                                 Condition c, JumpKind jumpKind) {
  switch (c) {
    case Always:
      ma_branch(label, c, zero, Operand(zero), jumpKind);
      break;
    case Zero:
    case NonZero:
    case Signed:
    case NotSigned:
      MOZ_ASSERT(imm.value == 0);
      ma_b(lhs, lhs, label, c, jumpKind);
      break;
    default:
      ma_branch(label, c, lhs, Operand(imm.value), jumpKind);
      break;
  }
}

void MacroAssemblerSparc64::ma_b(Register lhs, Imm32 imm, Label* label,
                                 Condition c, JumpKind jumpKind) {
  switch (c) {
    case Always:
      ma_branch(label, c, zero, Operand(zero), jumpKind);
      break;
    case Zero:
    case NonZero:
    case Signed:
    case NotSigned:
      MOZ_ASSERT(imm.value == 0);
      ma_b(lhs, lhs, label, c, jumpKind);
      break;
    default:
      ma_branch(label, c, lhs, Operand(imm.value), jumpKind);
      break;
  }
}

void MacroAssemblerSparc64::ma_b(Register lhs, Register rhs, Label* label,
                                 Condition c, JumpKind jumpKind) {
  switch (c) {
    case Always:
      ma_branch(label, c, zero, Operand(zero), jumpKind);
      break;
    case Zero:
      MOZ_ASSERT(lhs == rhs);
      ma_branch(label, Equal, lhs, Operand(zero), jumpKind);
      break;
    case NonZero:
      MOZ_ASSERT(lhs == rhs);
      ma_branch(label, NotEqual, lhs, Operand(zero), jumpKind);
      break;
    case Signed:
      MOZ_ASSERT(lhs == rhs);
      ma_branch(label, LessThan, lhs, Operand(zero), jumpKind);
      break;
    case NotSigned:
      MOZ_ASSERT(lhs == rhs);
      ma_branch(label, GreaterThanOrEqual, lhs, Operand(zero), jumpKind);
      break;
    default:
      ma_branch(label, c, lhs, Operand(rhs), jumpKind);
      break;
  }
}

void MacroAssemblerSparc64::ExtractBits(Register rd, Register rs, uint16_t pos,
                                        uint16_t size) {
  constexpr uint16_t MaxBits = 64;

  MOZ_ASSERT(pos < MaxBits);
  MOZ_ASSERT(size > 0);
  MOZ_ASSERT(size <= MaxBits);
  MOZ_ASSERT((pos + size) > 0);
  MOZ_ASSERT((pos + size) <= MaxBits);

  Register src;
  if (uint16_t shift = MaxBits - (pos + size)) {
    slli(rd, rs, shift);
    src = rd;
  } else {
    src = rs;
  }

  srli(rd, src, MaxBits - size);
}

void MacroAssemblerSparc64::ma_add32(Register rd, Register rs, Imm32 rt) {
  ma_add64(rd, rs, rt);
  SignExtendWord(rd, rd);
}

void MacroAssemblerSparc64::ma_add64(Register rd, Register rs, Imm64 rt) {
  if (rt.value == 0) {
    ma_mv(rd, rs);
  } else if (is_simm13(rt.value)) {
    addi(rd, rs, rt.value);
  } else if (rt.value == 4096) {
    subi(rd, rs, -4096);
  } else if (-8192 <= rt.value && rt.value <= 8190 && rd != StackPointer) {
    // Split a signed displacement without a scratch register. Only update
    // the stack pointer once, even when reserving a large frame.
    int32_t first = rt.value / 2;
    addi(rd, rs, first);
    addi(rd, rd, rt.value - first);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, rt);
    add(rd, rs, scratch);
  }
}

void MacroAssemblerSparc64::ma_sub32(Register rd, Register rs, Imm32 rt) {
  ma_sub64(rd, rs, rt);
  SignExtendWord(rd, rd);
}

void MacroAssemblerSparc64::ma_sub64(Register rd, Register rs, Imm64 rt) {
  if (rt.value && is_simm13(rt.value)) {
    subi(rd, rs, rt.value);
  } else {
    ma_add64(rd, rs, Imm64(int64_t(-uint64_t(rt.value))));
  }
}

void MacroAssemblerSparc64::ma_and(Register rd, Register rs, Imm64 rt) {
  if (is_simm13(rt.value)) {
    andi(rd, rs, rt.value);
  } else {
    int shift = std::bit_width(uint64_t(rt.value));
    if (shift < 64 && (uint64_t(1) << shift) - 1 == uint64_t(rt.value)) {
      // `x & ((1 << shift) - 1)` can be expressed as two shifts.
      //  For example: `x & 0xffff` is `slli rd, rs, 48; srli rd, rd, 48`.
      slli(rd, rs, 64 - shift);
      srli(rd, rd, 64 - shift);
    } else if (rt.value == 0x8000'0000) {
      // Int32 sign extraction can be expressed as two shifts.
      srliw(rd, rs, 31);
      slli(rd, rd, 31);
    } else if (rt.value == int64_t(0x8000'0000'0000'0000)) {
      // Int64 sign extraction can be expressed as two shifts.
      srli(rd, rs, 63);
      slli(rd, rd, 63);
    } else {
      UseScratchRegisterScope temps(this);
      Register scratch = temps.Acquire();
      ma_li(scratch, rt);
      and_(rd, rs, scratch);
    }
  }
}

void MacroAssemblerSparc64::ma_or(Register rd, Register rs, Imm64 rt) {
  if (rt.value == 0) {
    ma_mv(rd, rs);
  } else if (is_simm13(rt.value)) {
    ori(rd, rs, rt.value);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, rt);
    or_(rd, rs, scratch);
  }
}

void MacroAssemblerSparc64::ma_xor(Register rd, Register rs, Imm64 rt) {
  if (is_simm13(rt.value)) {
    xori(rd, rs, rt.value);
  } else {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, rt);
    xor_(rd, rs, scratch);
  }
}

void MacroAssemblerSparc64::ma_mul32(Register rd, Register rs, Imm32 rt) {
  switch (rt.value) {
    case -1:
      negw(rd, rs);
      return;
    case 0:
      ma_mv(rd, zero);
      return;
    case 1:
      SignExtendWord(rd, rs);
      return;
    case 2:
      addw(rd, rs, rs);
      return;
    default:
      break;
  }

  if (rt.value > 0) {
    const uint32_t uvalue = static_cast<uint32_t>(rt.value);

    const uint8_t shift = mozilla::FloorLog2(uvalue);
    // Use shift if constant is power of 2.
    if (std::has_single_bit(uvalue)) {
      slliw(rd, rs, shift);
      return;
    }

    if (is_simm13(rt.value)) {
      muli(rd, rs, rt.value);
      SignExtendWord(rd, rd);
      return;
    }

    if (std::has_single_bit(uvalue + 1)) {
      const int shift_plus_one = std::countr_zero(uvalue + 1);

      UseScratchRegisterScope temps(this);
      Register shifted = rd;
      if (rd == rs) {
        shifted = temps.Acquire();
      }
      slliw(shifted, rs, shift_plus_one);
      subw(rd, shifted, rs);
      return;
    }

    // If the constant cannot be encoded as (1<<C1), see if it can be encoded
    // as (1<<C1) | (1<<C2), which can be computed using an add and a shift.
    const uint32_t rest = uvalue - (UINT32_C(1) << shift);
    if (std::has_single_bit(rest)) {
      const int shift_rest = std::countr_zero(rest);

      UseScratchRegisterScope temps(this);
      Register shifted = rd;
      if (rd == rs) {
        shifted = temps.Acquire();
      }

      slliw(shifted, rs, (shift - shift_rest));
      addw(rd, shifted, rs);
      if (shift_rest != 0) {
        slliw(rd, rd, shift_rest);
      }
      return;
    }
  }

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  ma_li(scratch, rt);
  mulw(rd, rs, scratch);
}

void MacroAssemblerSparc64::ma_mulhu32(Register rd, Register rs, Imm32 rt) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  // Both operands must be unsigned, including a sign-extended int32 in rs.
  ma_li(scratch, ImmWord(uint32_t(rt.value)));
  ZeroExtendWord(rd, rs);
  mul(rd, rd, scratch);
  srli(rd, rd, 32);
}

void MacroAssemblerSparc64::ma_mul64(Register rd, Register rs, Imm64 rt) {
  switch (rt.value) {
    case -1:
      neg(rd, rs);
      return;
    case 0:
      ma_mv(rd, zero);
      return;
    case 1:
      ma_mv(rd, rs);
      return;
    case 2:
      add(rd, rs, rs);
      return;
    default:
      break;
  }

  if (rt.value > 0) {
    const uint64_t uvalue = static_cast<uint64_t>(rt.value);

    const uint8_t shift = mozilla::FloorLog2(uvalue);
    // Use shift if constant is power of 2.
    if (std::has_single_bit(uvalue)) {
      slli(rd, rs, shift);
      return;
    }

    if (is_simm13(rt.value)) {
      muli(rd, rs, rt.value);
      return;
    }

    if (std::has_single_bit(uvalue + 1)) {
      const int shift_plus_one = std::countr_zero(uvalue + 1);

      UseScratchRegisterScope temps(this);
      Register shifted = rd;
      if (rd == rs) {
        shifted = temps.Acquire();
      }
      slli(shifted, rs, shift_plus_one);
      sub(rd, shifted, rs);
      return;
    }

    // If the constant cannot be encoded as (1<<C1), see if it can be encoded
    // as (1<<C1) | (1<<C2), which can be computed using an add and a shift.
    const uint64_t rest = uvalue - (UINT64_C(1) << shift);
    if (std::has_single_bit(rest)) {
      const int shift_rest = std::countr_zero(rest);

      UseScratchRegisterScope temps(this);
      Register shifted = rd;
      if (rd == rs) {
        shifted = temps.Acquire();
      }

      slli(shifted, rs, (shift - shift_rest));
      add(rd, shifted, rs);
      if (shift_rest != 0) {
        slli(rd, rd, shift_rest);
      }
      return;
    }
  }

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  ma_li(scratch, rt);
  mul(rd, rs, scratch);
}

BufferOffset MacroAssemblerSparc64::ma_jump(ImmPtr dest) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();
  if (AddressIsInExecutableMemory(dest.value)) {
    return ma_call(zero, dest.value, scratch);
  }

  // The target never changes, so a fixed-width sequence is unnecessary.

  BufferOffset offset = nextOffset();
  ma_li(scratch, ImmWord(uintptr_t(dest.value)));
  jr(scratch);
  return offset;
}

void MacroAssemblerSparc64::ma_lid(FloatRegister dest, double value) {
  ImmWord imm(mozilla::BitwiseCast<uint64_t>(value));

  if (imm.value != 0) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, imm);
    fmv_d_x(dest, scratch);
  } else {
    fmv_d_x(dest, zero);
  }
}
void MacroAssemblerSparc64::ma_lis(FloatRegister dest, float value) {
  Imm32 imm(mozilla::BitwiseCast<uint32_t>(value));

  if (imm.value != 0) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, imm);
    fmv_w_x(dest, scratch);
  } else {
    fmv_w_x(dest, zero);
  }
}

FaultingCodeRange MacroAssemblerSparc64::ma_load(Register dest,
                                                 const BaseIndex& src,
                                                 LoadStoreSize size,
                                                 LoadStoreExtension extension) {
  UseScratchRegisterScope temps(this);
  Address address = computeScaledAddress(src, temps);
  return ma_load(dest, address, size, extension);
}
void MacroAssemblerSparc64::ma_pop(FloatRegister f) {
  if (f.isDouble()) {
    fld(f, StackPointer, 0);
  } else {
    MOZ_ASSERT(f.isSingle(), "simd128 is not supported");
    flw(f, StackPointer, 0);
  }
  // See also MacroAssemblerSparc64::ma_push -- Free space for double even when
  // storing a float.
  addi(StackPointer, StackPointer, sizeof(double));
}

void MacroAssemblerSparc64::ma_push(FloatRegister f) {
  // We allocate space for double even when storing a float.
  addi(StackPointer, StackPointer, (int32_t)-sizeof(double));
  if (f.isDouble()) {
    fsd(f, StackPointer, 0);
  } else {
    MOZ_ASSERT(f.isSingle(), "simd128 is not supported");
    fsw(f, StackPointer, 0);
  }
}

BufferOffset MacroAssemblerSparc64::ma_call(Register rd, void* target,
                                            Register scratch) {
  BufferOffset at = li_ptr(scratch, uintptr_t(target));
  jalr(rd, scratch, 0);
  return at;
}

BufferOffset MacroAssemblerSparc64::ma_call(ImmPtr dest) {
  return ma_call(LinkRegister, const_cast<void*>(dest.value), CallReg);
}

void MacroAssemblerSparc64::CompareIsNotNanF32(Register rd, FloatRegister cmp1,
                                               FloatRegister cmp2) {
  feq_s(rd, cmp1, cmp1);  // rd <- !isNan(cmp1)
  if (cmp1 != cmp2) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    feq_s(scratch, cmp2, cmp2);  // scratch <- !isNaN(cmp2)
    and_(rd, rd, scratch);       // rd <- !isNan(cmp1) && !isNan(cmp2)
  }
}

void MacroAssemblerSparc64::CompareIsNotNanF64(Register rd, FloatRegister cmp1,
                                               FloatRegister cmp2) {
  feq_d(rd, cmp1, cmp1);  // rd <- !isNan(cmp1)
  if (cmp1 != cmp2) {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();

    feq_d(scratch, cmp2, cmp2);  // scratch <- !isNaN(cmp2)
    and_(rd, rd, scratch);       // rd <- !isNan(cmp1) && !isNan(cmp2)
  }
}

void MacroAssemblerSparc64::CompareIsNanF32(Register rd, FloatRegister cmp1,
                                            FloatRegister cmp2) {
  CompareIsNotNanF32(rd, cmp1, cmp2);  // rd <- !isNan(cmp1) && !isNan(cmp2)
  NegateBool(rd, rd);                  // rd <- isNan(cmp1) || isNan(cmp2)
}

void MacroAssemblerSparc64::CompareIsNanF64(Register rd, FloatRegister cmp1,
                                            FloatRegister cmp2) {
  CompareIsNotNanF64(rd, cmp1, cmp2);  // rd <- !isNan(cmp1) && !isNan(cmp2)
  NegateBool(rd, rd);                  // rd <- isNan(cmp1) || isNan(cmp2)
}

void MacroAssemblerSparc64::BranchFloat32(DoubleCondition cc, FloatRegister a,
                                          FloatRegister b, Label* target,
                                          JumpKind kind) {
  fpCompare(a, b, true);
  branchFP(cc, target);
}

void MacroAssemblerSparc64::BranchFloat64(DoubleCondition cc, FloatRegister a,
                                          FloatRegister b, Label* target,
                                          JumpKind kind) {
  fpCompare(a, b, false);
  branchFP(cc, target);
}

void MacroAssemblerSparc64::Clz32(Register rd, Register rs) {
  // 32 bit unsigned in lower word: count number of leading zeros.
  //  int n = 32;
  //  unsigned y;

  //  y = x >>16; if (y != 0) { n = n -16; x = y; }
  //  y = x >> 8; if (y != 0) { n = n - 8; x = y; }
  //  y = x >> 4; if (y != 0) { n = n - 4; x = y; }
  //  y = x >> 2; if (y != 0) { n = n - 2; x = y; }
  //  y = x >> 1; if (y != 0) {rd = n - 2; return;}
  //  rd = n - x;

  Label L0, L1, L2, L3, L4;
  UseScratchRegisterScope temps(this);
  Register x = rd;
  Register y = temps.Acquire();
  Register n = temps.Acquire();
  MOZ_ASSERT(rs != y && rs != n);
  ma_mv(x, rs);
  ma_li(n, Imm32(32));
  srliw(y, x, 16);
  ma_b(y, y, &L0, Zero, ShortJump);
  ma_mv(x, y);
  addiw(n, n, -16);
  bind(&L0);
  srliw(y, x, 8);
  ma_b(y, y, &L1, Zero, ShortJump);
  addiw(n, n, -8);
  ma_mv(x, y);
  bind(&L1);
  srliw(y, x, 4);
  ma_b(y, y, &L2, Zero, ShortJump);
  addiw(n, n, -4);
  ma_mv(x, y);
  bind(&L2);
  srliw(y, x, 2);
  ma_b(y, y, &L3, Zero, ShortJump);
  addiw(n, n, -2);
  ma_mv(x, y);
  bind(&L3);
  srliw(y, x, 1);
  subw(rd, n, x);
  ma_b(y, y, &L4, Zero, ShortJump);
  addiw(rd, n, -2);
  bind(&L4);
}

void MacroAssemblerSparc64::Clz64(Register rd, Register rs) {
  // 64 bit: count number of leading zeros.
  //  int n = 64;
  //  unsigned y;

  //  y = x >>32; if (y != 0) { n = n - 32; x = y; }
  //  y = x >>16; if (y != 0) { n = n - 16; x = y; }
  //  y = x >> 8; if (y != 0) { n = n - 8; x = y; }
  //  y = x >> 4; if (y != 0) { n = n - 4; x = y; }
  //  y = x >> 2; if (y != 0) { n = n - 2; x = y; }
  //  y = x >> 1; if (y != 0) {rd = n - 2; return;}
  //  rd = n - x;

  Label L0, L1, L2, L3, L4, L5;
  UseScratchRegisterScope temps(this);
  Register x = rd;
  Register y = temps.Acquire();
  Register n = temps.Acquire();
  MOZ_ASSERT(rs != y && rs != n);
  ma_mv(x, rs);
  ma_li(n, Imm32(64));
  srli(y, x, 32);
  ma_b(y, y, &L0, Zero, ShortJump);
  addiw(n, n, -32);
  ma_mv(x, y);
  bind(&L0);
  srli(y, x, 16);
  ma_b(y, y, &L1, Zero, ShortJump);
  addiw(n, n, -16);
  ma_mv(x, y);
  bind(&L1);
  srli(y, x, 8);
  ma_b(y, y, &L2, Zero, ShortJump);
  addiw(n, n, -8);
  ma_mv(x, y);
  bind(&L2);
  srli(y, x, 4);
  ma_b(y, y, &L3, Zero, ShortJump);
  addiw(n, n, -4);
  ma_mv(x, y);
  bind(&L3);
  srli(y, x, 2);
  ma_b(y, y, &L4, Zero, ShortJump);
  addiw(n, n, -2);
  ma_mv(x, y);
  bind(&L4);
  srli(y, x, 1);
  subw(rd, n, x);
  ma_b(y, y, &L5, Zero, ShortJump);
  addiw(rd, n, -2);
  bind(&L5);
}

void MacroAssemblerSparc64::Ctz32(Register rd, Register rs) {
  // Convert trailing zeroes to trailing ones, and bits to their left
  // to zeroes.

  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    addi(scratch, rs, -1);
    xor_(rd, scratch, rs);
    and_(rd, rd, scratch);
    // Count number of leading zeroes.
  }
  Clz32(rd, rd);
  {
    // Subtract number of leading zeroes from 32 to get number of trailing
    // ones. Remember that the trailing ones were formerly trailing zeroes.
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, Imm32(32));
    subw(rd, scratch, rd);
  }
}

void MacroAssemblerSparc64::Ctz64(Register rd, Register rs) {
  // Convert trailing zeroes to trailing ones, and bits to their left
  // to zeroes.
  {
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    addi(scratch, rs, -1);
    xor_(rd, scratch, rs);
    and_(rd, rd, scratch);
    // Count number of leading zeroes.
  }
  Clz64(rd, rd);
  {
    // Subtract number of leading zeroes from 64 to get number of trailing
    // ones. Remember that the trailing ones were formerly trailing zeroes.
    UseScratchRegisterScope temps(this);
    Register scratch = temps.Acquire();
    ma_li(scratch, 64);
    sub(rd, scratch, rd);
  }
}

void MacroAssemblerSparc64::Popcnt32(Register rd, Register rs,
                                     Register scratch) {
  MOZ_ASSERT(scratch != rs);
  MOZ_ASSERT(scratch != rd);
  // https://graphics.stanford.edu/~seander/bithacks.html#CountBitsSetParallel
  //
  // A generalization of the best bit counting method to integers of
  // bit-widths up to 128 (parameterized by type T) is this:
  //
  // v = v - ((v >> 1) & (T)~(T)0/3);                           // temp
  // v = (v & (T)~(T)0/15*3) + ((v >> 2) & (T)~(T)0/15*3);      // temp
  // v = (v + (v >> 4)) & (T)~(T)0/255*15;                      // temp
  // c = (T)(v * ((T)~(T)0/255)) >> (sizeof(T) - 1) * BITS_PER_BYTE; //count
  //
  // There are algorithms which are faster in the cases where very few
  // bits are set but the algorithm here attempts to minimize the total
  // number of instructions executed even when a large number of bits
  // are set.
  // The number of instruction is 20.
  // uint32_t B0 = 0x55555555;     // (T)~(T)0/3
  // uint32_t B1 = 0x33333333;     // (T)~(T)0/15*3
  // uint32_t B2 = 0x0F0F0F0F;     // (T)~(T)0/255*15
  // uint32_t value = 0x01010101;  // (T)~(T)0/255

  uint32_t shift = 24;
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  Register value = temps.Acquire();
  MOZ_ASSERT((rd != value) && (rs != value));
  ma_li(value, 0x01010101);     // value = 0x01010101;
  ma_li(scratch2, 0x55555555);  // B0 = 0x55555555;
  srliw(scratch, rs, 1);
  and_(scratch, scratch, scratch2);
  subw(scratch, rs, scratch);
  ma_li(scratch2, 0x33333333);  // B1 = 0x33333333;
  slli(rd, scratch2, 4);
  or_(scratch2, scratch2, rd);
  and_(rd, scratch, scratch2);
  srliw(scratch, scratch, 2);
  and_(scratch, scratch, scratch2);
  addw(scratch, rd, scratch);
  srliw(rd, scratch, 4);
  addw(rd, rd, scratch);
  ma_li(scratch2, 0xF);
  mulw(scratch2, value, scratch2);  // B2 = 0x0F0F0F0F;
  and_(rd, rd, scratch2);
  mulw(rd, rd, value);
  srliw(rd, rd, shift);
}

void MacroAssemblerSparc64::Popcnt64(Register rd, Register rs,
                                     Register scratch) {
  MOZ_ASSERT(scratch != rs);
  MOZ_ASSERT(scratch != rd);
  // uint64_t B0 = 0x5555555555555555l;     // (T)~(T)0/3
  // uint64_t B1 = 0x3333333333333333l;     // (T)~(T)0/15*3
  // uint64_t B2 = 0x0F0F0F0F0F0F0F0Fl;     // (T)~(T)0/255*15
  // uint64_t value = 0x0101010101010101l;  // (T)~(T)0/255
  // uint64_t shift = 24;                   // (sizeof(T) - 1) * BITS_PER_BYTE
  uint64_t shift = 24;
  UseScratchRegisterScope temps(this);
  Register scratch2 = temps.Acquire();
  Register value = temps.Acquire();
  MOZ_ASSERT((rd != value) && (rs != value));
  ma_li(value, 0x1111111111111111l);  // value = 0x1111111111111111l;
  ma_li(scratch2, 5);
  mul(scratch2, value, scratch2);  // B0 = 0x5555555555555555l;
  srli(scratch, rs, 1);
  and_(scratch, scratch, scratch2);
  sub(scratch, rs, scratch);
  ma_li(scratch2, 3);
  mul(scratch2, value, scratch2);  // B1 = 0x3333333333333333l;
  and_(rd, scratch, scratch2);
  srli(scratch, scratch, 2);
  and_(scratch, scratch, scratch2);
  add(scratch, rd, scratch);
  srli(rd, scratch, 4);
  add(rd, rd, scratch);
  ma_li(scratch2, 0xF);
  ma_li(value, 0x0101010101010101l);  // value = 0x0101010101010101l;
  mul(scratch2, value, scratch2);     // B2 = 0x0F0F0F0F0F0F0F0Fl;
  and_(rd, rd, scratch2);
  mul(rd, rd, value);
  srli(rd, rd, 32 + shift);
}

void MacroAssemblerSparc64::ByteSwap(Register dest, Register src,
                                     int operand_size, bool zeroExtend) {
  MOZ_ASSERT(operand_size == 2 || operand_size == 4 || operand_size == 8);
  // Aligned primary-little loads perform the byte reversal in hardware.
  unsigned op;
  if (operand_size == 2) {
    sh(src, NativeSP, IntTransferSlot);
    op = zeroExtend ? 0x12 : 0x1a;
  } else if (operand_size == 4) {
    sw(src, NativeSP, IntTransferSlot);
    op = 0x18;
  } else {
    sd(src, NativeSP, IntTransferSlot);
    op = 0x1b;
  }
  addi(g1, NativeSP, IntTransferSlot);
  emit(format3(3, op, dest.code(), g1.code(), 0x88 << 5));
}

template <typename F_TYPE>
void MacroAssemblerSparc64::FloatMinMaxHelper(FloatRegister dst,
                                              FloatRegister src1,
                                              FloatRegister src2,
                                              MaxMinKind kind, bool handleNaN) {
  constexpr bool single = std::is_same_v<F_TYPE, float>;
  bool max = kind == MaxMinKind::kMax;
  // Make src2 safe to read after writing dst.
  if (dst == src2) {
    std::swap(src1, src2);
  }
  Label nan, ordered, done;
  fpCompare(src1, src2, single);
  if (handleNaN) {
    branchFP(DoubleUnordered, &nan);
  }
  // Equal numbers have the same encoding except for the sign of zero.
  // Max takes the AND of their signs, min takes the OR. With disjoint
  // registers compute this default unconditionally and select the winner
  // using fmov{s,d}cc without a branch on the ordering of the operands.
  bool vis = sparc64::HasVIS();
  if (dst == src1 || !vis) {
    branchFP(DoubleNotEqual, &ordered);
  }
  if (vis) {
    VisLogic(*this, max ? VisOp::And : VisOp::Or, single, dst, src1, src2);
  } else {
    if (single) {
      fmv_x_w(g1, src1);
      fmv_x_w(l7, src2);
    } else {
      fmv_x_d(g1, src1);
      fmv_x_d(l7, src2);
    }
    if (max) {
      and_(g1, g1, l7);
    } else {
      or_(g1, g1, l7);
    }
    if (single) {
      fmv_w_x(dst, g1);
    } else {
      fmv_d_x(dst, g1);
    }
  }
  bind(&ordered);
  auto select = [&](DoubleCondition cond, FloatRegister input) {
    if (dst != input) {
      emit(format3(2, 0x35, dst.encoding(), uint32_t(cond),
                   (single ? 0x20 : 0x40) | input.encoding()));
    }
  };
  select(max ? DoubleGreaterThan : DoubleLessThan, src1);
  select(max ? DoubleLessThan : DoubleGreaterThan, src2);
  if (handleNaN) {
    jump(&done);
    bind(&nan);
    if (single) {
      fadd_s(dst, src1, src2);
    } else {
      fadd_d(dst, src1, src2);
    }
    bind(&done);
  }
}

void MacroAssemblerSparc64::Float32Max(FloatRegister dst, FloatRegister src1,
                                       FloatRegister src2, bool handleNaN) {
  FloatMinMaxHelper<float>(dst, src1, src2, MaxMinKind::kMax, handleNaN);
}

void MacroAssemblerSparc64::Float32Min(FloatRegister dst, FloatRegister src1,
                                       FloatRegister src2, bool handleNaN) {
  FloatMinMaxHelper<float>(dst, src1, src2, MaxMinKind::kMin, handleNaN);
}

void MacroAssemblerSparc64::Float64Max(FloatRegister dst, FloatRegister src1,
                                       FloatRegister src2, bool handleNaN) {
  FloatMinMaxHelper<double>(dst, src1, src2, MaxMinKind::kMax, handleNaN);
}

void MacroAssemblerSparc64::Float64Min(FloatRegister dst, FloatRegister src1,
                                       FloatRegister src2, bool handleNaN) {
  FloatMinMaxHelper<double>(dst, src1, src2, MaxMinKind::kMin, handleNaN);
}

void MacroAssemblerSparc64::Rol(Register rd, Register rs, Imm32 rt) {
  Ror(rd, rs, Imm32(32 - (rt.value & 0x1f)));
}

void MacroAssemblerSparc64::Rol(Register rd, Register rs, Register rt) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  negw(scratch, rt);
  srlw(scratch, rs, scratch);
  sllw(rd, rs, rt);
  or_(rd, scratch, rd);
  sext_w(rd, rd);
}

void MacroAssemblerSparc64::Ror(Register rd, Register rs, Imm32 rt) {
  int32_t ror_value = rt.value & 0x1f;
  if (ror_value == 0) {
    ma_mv(rd, rs);
    return;
  }

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  srliw(scratch, rs, ror_value);
  slliw(rd, rs, 32 - ror_value);
  or_(rd, scratch, rd);
  sext_w(rd, rd);
}

void MacroAssemblerSparc64::Ror(Register rd, Register rs, Register rt) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  negw(scratch, rt);
  sllw(scratch, rs, scratch);
  srlw(rd, rs, rt);
  or_(rd, scratch, rd);
  sext_w(rd, rd);
}

void MacroAssemblerSparc64::Drol(Register rd, Register rs, Imm32 rt) {
  Dror(rd, rs, Imm32(64 - (rt.value & 0x3f)));
}

void MacroAssemblerSparc64::Drol(Register rd, Register rs, Register rt) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  negw(scratch, rt);
  srl(scratch, rs, scratch);
  sll(rd, rs, rt);
  or_(rd, scratch, rd);
}

void MacroAssemblerSparc64::Dror(Register rd, Register rs, Imm32 rt) {
  int32_t dror_value = rt.value & 0x3f;
  if (dror_value == 0) {
    ma_mv(rd, rs);
    return;
  }

  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  srli(scratch, rs, dror_value);
  slli(rd, rs, 64 - dror_value);
  or_(rd, scratch, rd);
}

void MacroAssemblerSparc64::Dror(Register rd, Register rs, Register rt) {
  UseScratchRegisterScope temps(this);
  Register scratch = temps.Acquire();

  negw(scratch, rt);
  sll(scratch, rs, scratch);
  srl(rd, rs, rt);
  or_(rd, scratch, rd);
}

FaultingCodeRange MacroAssemblerSparc64::wasmLoadImpl(
    const wasm::MemoryAccessDesc& access, Register memoryBase, Register ptr,
    AnyRegister output, wasm::ZeroExtendIndex zeroExtend) {
  BaseIndex address(memoryBase, ptr, TimesOne, access.offset32());
  return wasmLoadImpl(access, address, output, zeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64::wasmLoadImpl(
    const wasm::MemoryAccessDesc& access, const BaseIndex& address,
    AnyRegister output, wasm::ZeroExtendIndex zeroExtend) {
  access.assertOffsetInGuardPages();

  UseScratchRegisterScope temps(this);
  Address addr = computeScaledAddress(address, temps, zeroExtend);

  asMasm().memoryBarrierBefore(access.sync());

  FaultingCodeRange fcr;
  switch (access.type()) {
    case Scalar::Int8:
      fcr = ma_load(output.gpr(), addr, SizeByte, SignExtend);
      break;
    case Scalar::Uint8:
      fcr = ma_load(output.gpr(), addr, SizeByte, ZeroExtend);
      break;
    case Scalar::Int16:
      fcr = ma_load(output.gpr(), addr, SizeHalfWord, SignExtend);
      break;
    case Scalar::Uint16:
      fcr = ma_load(output.gpr(), addr, SizeHalfWord, ZeroExtend);
      break;
    case Scalar::Int32:
      fcr = ma_load(output.gpr(), addr, SizeWord, SignExtend);
      break;
    case Scalar::Uint32:
      fcr = ma_load(output.gpr(), addr, SizeWord, ZeroExtend);
      break;
    case Scalar::Int64:
      fcr = ma_load(output.gpr(), addr, SizeDouble, SignExtend);
      break;
    case Scalar::Float32:
      fcr = ma_loadFloat(output.fpu(), addr);
      break;
    case Scalar::Float64:
      fcr = ma_loadDouble(output.fpu(), addr);
      break;
    default:
      MOZ_CRASH("unexpected array type");
  }

  asMasm().appendAndVerify(
      access, js::wasm::TrapMachineInsnForLoad(access.byteSize()), fcr);
  asMasm().memoryBarrierAfter(access.sync());
  return fcr;
}

FaultingCodeRange MacroAssemblerSparc64::wasmStoreImpl(
    const wasm::MemoryAccessDesc& access, AnyRegister value,
    Register memoryBase, Register ptr, wasm::ZeroExtendIndex zeroExtend) {
  BaseIndex address(memoryBase, ptr, TimesOne, access.offset32());
  return wasmStoreImpl(access, value, address, zeroExtend);
}

FaultingCodeRange MacroAssemblerSparc64::wasmStoreImpl(
    const wasm::MemoryAccessDesc& access, AnyRegister value,
    const BaseIndex& address, wasm::ZeroExtendIndex zeroExtend) {
  access.assertOffsetInGuardPages();

  UseScratchRegisterScope temps(this);
  Address addr = computeScaledAddress(address, temps, zeroExtend);

  asMasm().memoryBarrierBefore(access.sync());

  FaultingCodeRange fcr;
  switch (access.type()) {
    case Scalar::Int8:
      fcr = ma_store(value.gpr(), addr, SizeByte, SignExtend);
      break;
    case Scalar::Uint8:
      fcr = ma_store(value.gpr(), addr, SizeByte, ZeroExtend);
      break;
    case Scalar::Int16:
      fcr = ma_store(value.gpr(), addr, SizeHalfWord, SignExtend);
      break;
    case Scalar::Uint16:
      fcr = ma_store(value.gpr(), addr, SizeHalfWord, ZeroExtend);
      break;
    case Scalar::Int32:
      fcr = ma_store(value.gpr(), addr, SizeWord, SignExtend);
      break;
    case Scalar::Uint32:
      fcr = ma_store(value.gpr(), addr, SizeWord, ZeroExtend);
      break;
    case Scalar::Int64:
      fcr = ma_store(value.gpr(), addr, SizeDouble, SignExtend);
      break;
    case Scalar::Float32:
      fcr = ma_storeFloat(value.fpu(), addr);
      break;
    case Scalar::Float64:
      fcr = ma_storeDouble(value.fpu(), addr);
      break;
    default:
      MOZ_CRASH("unexpected array type");
  }

  // Only the last emitted instruction is a memory access.
  asMasm().appendAndVerify(
      access, js::wasm::TrapMachineInsnForStore(access.byteSize()), fcr);
  asMasm().memoryBarrierAfter(access.sync());
  return fcr;
}

BaseIndex MacroAssemblerSparc64::toBaseIndex(Register base, uint64_t address,
                                             UseScratchRegisterScope& temps) {
  Register index;
  int32_t offset;
  if (is_int32(address)) {
    index = zero;
    offset = int32_t(address);
  } else {
    Register scratch = temps.Acquire();
    ma_li(scratch, Imm64(address));
    index = scratch;
    offset = 0;
  }
  return BaseIndex{base, index, TimesOne, offset};
}

void MacroAssemblerSparc64::wasmLoadAbsoluteImpl(
    const wasm::MemoryAccessDesc& access, Register memoryBase, uint64_t offset,
    AnyRegister output) {
  UseScratchRegisterScope temps(this);
  BaseIndex address = toBaseIndex(memoryBase, offset, temps);
  wasmLoadImpl(access, address, output, wasm::ZeroExtendIndex::No);
}

void MacroAssemblerSparc64::wasmStoreAbsoluteImpl(
    const wasm::MemoryAccessDesc& access, AnyRegister value,
    Register memoryBase, uint64_t offset) {
  UseScratchRegisterScope temps(this);
  BaseIndex address = toBaseIndex(memoryBase, offset, temps);
  wasmStoreImpl(access, value, address, wasm::ZeroExtendIndex::No);
}

void MacroAssemblerSparc64::ma_fmv_d(FloatRegister src, ValueOperand dest) {
  fmv_x_d(dest.valueReg(), src);
}

void MacroAssemblerSparc64::ma_fmv_d(ValueOperand src, FloatRegister dest) {
  fmv_d_x(dest, src.valueReg());
}

void MacroAssemblerSparc64::ma_fmv_w(FloatRegister src, ValueOperand dest) {
  fmv_x_w(dest.valueReg(), src);
}

void MacroAssemblerSparc64::ma_fmv_w(ValueOperand src, FloatRegister dest) {
  fmv_w_x(dest, src.valueReg());
}

}  // namespace jit
}  // namespace js
