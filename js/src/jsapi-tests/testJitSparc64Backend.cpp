/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "mozilla/ScopeExit.h"

#include "jit/JitContext.h"
#include "jit/MacroAssembler.h"
#include "jit/ProcessExecutableMemory.h"
#include "jsapi-tests/tests.h"
#include "jsapi-tests/testsJit.h"

#include "jit/MacroAssembler-inl.h"

using namespace js;
using namespace js::jit;

BEGIN_TEST(testJitSparc64_PatchPointer) {
  // Moving a GC thing must change only the immediate fields.
  Instruction insns[Assembler::PointerSize / sizeof(Instruction)];
  for (auto dest : {o0, l1, l7, g1}) {
    Assembler::WriteLiPtrInstructions(insns, dest, 0);
    for (uint64_t value : {UINT64_C(0), UINT64_C(0x0123456789abcdef),
                           UINT64_C(0xfedcba9876543210), UINT64_MAX}) {
      Assembler::UpdateLoad64Value(insns, value);
      CHECK(Assembler::ExtractLoad64Value(insns) == value);
      Instruction reference[std::size(insns)];
      Assembler::WriteLiPtrInstructions(reference, dest, value);
      CHECK(!memcmp(insns, reference, sizeof(insns)));

      // wasm::StaticallyUnlink operates on an unaligned byte buffer.
      alignas(4) uint8_t bytes[sizeof(insns) + 4] = {};
      for (size_t i = 0; i < alignof(Instruction); ++i) {
        memcpy(bytes + i, insns, sizeof(insns));
        Assembler::PatchDataWithValueCheck(
            CodeLocationLabel(bytes + i), PatchedImmPtr(nullptr),
            PatchedImmPtr(reinterpret_cast<void*>(value)));
        Assembler::WriteLiPtrInstructions(reference, dest, 0);
        CHECK(!memcmp(bytes + i, reference, sizeof(insns)));
      }
    }
  }
  return true;
}
END_TEST(testJitSparc64_PatchPointer)

BEGIN_TEST(testJitSparc64_Endianness) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);

  alignas(8) uint8_t bytes[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
  uintptr_t result[8] = {};
  masm.movePtr(ImmPtr(bytes), l0);
  masm.movePtr(ImmPtr(result), l1);
  // Aligned loads use ASI_PRIMARY_LITTLE. Unaligned loads read individual
  // bytes, including an eight-byte access that ends exactly at the boundary.
  unsigned index = 0;
  for (unsigned width : {2, 4, 8}) {
    for (int32_t offset : {0, 1}) {
      masm.loadLittleEndian(Address(l0, offset), l2, width);
      masm.storePtr(l2, Address(l1, sizeof(uintptr_t) * index++));
    }
  }

  // The VIS and baseline V9 implementations must produce positive zero.
  masm.loadImmediate(l2, -1);
  masm.fmv_d_x(fa0, l2);
  masm.fmv_w_x(fa1.asSingle(), l2);
  uint32_t start = masm.currentOffset();
  masm.fmv_d_x(fa0, zero);
  masm.fmv_w_x(fa1.asSingle(), zero);
  CHECK(masm.currentOffset() - start ==
        (sparc64::HasVIS() ? 2 : 4) * sizeof(Instruction));
  masm.fmv_x_d(l2, fa0);
  masm.storePtr(l2, Address(l1, sizeof(uintptr_t) * index++));
  masm.fmv_x_w(l2, fa1.asSingle());
  masm.storePtr(l2, Address(l1, sizeof(uintptr_t) * index++));
  CHECK(ExecuteJit(cx, masm));
  const uintptr_t expected[] = {0x0201,
                                0x0302,
                                0x04030201,
                                0x05040302,
                                0x0807060504030201,
                                0x0908070605040302,
                                0,
                                0};
  CHECK(!memcmp(result, expected, sizeof(expected)));
  return true;
}
END_TEST(testJitSparc64_Endianness)

BEGIN_TEST(testJitSparc64_LongBranches) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);

  uintptr_t result = 0;
  masm.movePtr(ImmPtr(&result), l0);
  Label top, far, done;
  masm.loadImmediate(l1, 0);
  masm.bind(&top);
  masm.branchPtr(Assembler::Equal, l1, Imm32(0), &far);
  masm.branchAlways(&done);

  // Exceed the signed 19-bit word displacement in both directions.
  for (size_t i = 0; i < (1 << 18); ++i) {
    masm.loadPtr(Address(l0, 0), l2);
  }
  masm.bind(&far);
  masm.loadImmediate(l1, 1);
  masm.branchPtr(Assembler::NotEqual, l1, Imm32(0), &top);
  masm.loadImmediate(l1, 2);
  masm.bind(&done);
  masm.storePtr(l1, Address(l0, 0));
  CHECK(ExecuteJit(cx, masm));
  CHECK(result == 1);
  return true;
}
END_TEST(testJitSparc64_LongBranches)

BEGIN_TEST(testJitSparc64_Immediates) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);

  static constexpr int32_t constants[] = {
      INT32_MIN, -8193, -8192, -4097, -4096, -4095, -1,       0,
      1,         4095,  4096,  4097,  8190,  8191,  INT32_MAX};
  static constexpr uintptr_t input = UINT64_C(0xfedcba9887654321);
  uintptr_t result[std::size(constants)][4] = {};
  masm.loadImmediate(l0, input);
  masm.movePtr(ImmPtr(result), l1);
  for (int32_t c : constants) {
    masm.ma_add64(l2, l0, Imm32(c));
    masm.storePtr(l2, Address(l1, 0));
    masm.ma_sub64(l2, l0, Imm32(c));
    masm.storePtr(l2, Address(l1, 8));
    masm.ma_mul64(l2, l0, Imm32(c));
    masm.storePtr(l2, Address(l1, 16));
    masm.movePtr(l0, l2);
    masm.mulHighUnsigned32(Imm32(c), l2, l2);
    masm.storePtr(l2, Address(l1, 24));
    masm.addPtr(Imm32(sizeof(result[0])), l1);
  }
  CHECK(ExecuteJit(cx, masm));
  for (size_t i = 0; i < std::size(constants); ++i) {
    int32_t c = constants[i];
    CHECK(result[i][0] == input + c);
    CHECK(result[i][1] == input - c);
    CHECK(result[i][2] == input * c);
    CHECK(result[i][3] == (uint64_t(uint32_t(input)) * uint32_t(c) >> 32));
  }
  return true;
}
END_TEST(testJitSparc64_Immediates)

BEGIN_TEST(testJitSparc64_FloatingPointBits) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);

  // The result may overwrite either input. Check sign bits as well as
  // magnitudes, including equal values with different representations.
  struct Case {
    double lhs;
    double rhs;
    double min;
    double max;
    double copySign;
  };
  static constexpr Case cases[] = {{0., -0., -0., 0., -0.},
                                   {-0., 0., -0., 0., 0.},
                                   {2., -3., -3., 2., -2.},
                                   {-2., 3., -2., 3., 2.},
                                   {-4., -4., -4., -4., -4.}};
  struct Results {
    double d[3];
    float f[3];
  };
  Results results[std::size(cases)][3] = {};
  masm.movePtr(ImmPtr(results), l0);
  for (const auto& c : cases) {
    for (FloatRegister out : {fa0, fa1, fa2}) {
      for (int op = 0; op < 3; ++op) {
        masm.ma_lid(fa0, c.lhs);
        masm.ma_lid(fa1, c.rhs);
        if (op == 0) masm.Float64Min(out, fa0, fa1, true);
        if (op == 1) masm.Float64Max(out, fa0, fa1, true);
        if (op == 2) masm.copySignDouble(fa0, fa1, out);
        masm.fsd(out, l0, offsetof(Results, d) + sizeof(double) * op);
        FloatRegister lhs = fa0.asSingle(), rhs = fa1.asSingle();
        masm.ma_lis(lhs, float(c.lhs));
        masm.ma_lis(rhs, float(c.rhs));
        if (op == 0) masm.Float32Min(out.asSingle(), lhs, rhs, true);
        if (op == 1) masm.Float32Max(out.asSingle(), lhs, rhs, true);
        if (op == 2) masm.copySignFloat32(lhs, rhs, out.asSingle());
        masm.fsw(out.asSingle(), l0, offsetof(Results, f) + sizeof(float) * op);
      }
      masm.addPtr(Imm32(sizeof(Results)), l0);
    }
  }
  CHECK(ExecuteJit(cx, masm));
  for (size_t i = 0; i < std::size(cases); ++i) {
    const auto& c = cases[i];
    double d[] = {c.min, c.max, c.copySign};
    float f[] = {float(c.min), float(c.max), float(c.copySign)};
    for (const auto& row : results[i]) {
      CHECK(!memcmp(row.d, d, sizeof(d)));
      CHECK(!memcmp(row.f, f, sizeof(f)));
    }
  }
  return true;
}
END_TEST(testJitSparc64_FloatingPointBits)

BEGIN_TEST(testJitSparc64_AlternateStores) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);
  alignas(8) uint8_t bytes[6][16];
  memset(bytes, 0x5a, sizeof(bytes));
  masm.loadImmediate(l0, 0x0807060504030201);
  masm.movePtr(ImmPtr(bytes), l1);
  for (unsigned width : {2, 4, 8}) {
    for (unsigned i : {0, 1}) {
      masm.storeUnaligned(l0, Address(l1, i), width, true);
      masm.addPtr(Imm32(sizeof(bytes[0])), l1);
    }
  }
  CHECK(ExecuteJit(cx, masm));
  unsigned row = 0;
  for (unsigned width : {2, 4, 8}) {
    for (unsigned i : {0, 1}) {
      for (unsigned j = 0; j < sizeof(bytes[row]); ++j) {
        CHECK(bytes[row][j] == (j >= i && j < width + i ? j - i + 1 : 0x5a));
      }
      ++row;
    }
  }
  return true;
}
END_TEST(testJitSparc64_AlternateStores)

BEGIN_TEST(testJitSparc64_SingleRegisterSpill) {
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  PrepareJit(masm);
  float result[4] = {};
  masm.movePtr(ImmPtr(result), l0);
  for (int i = 0; i != 2; ++i) {
    auto saved = FloatRegister::FromCode(i);
    auto other = FloatRegister::FromCode(1 - i);
    LiveRegisterSet live;
    live.add(saved);
    masm.ma_lis(saved, 1.0f);
    masm.ma_lis(other, 2.0f);
    masm.PushRegsInMask(live);
    masm.ma_lis(saved, 3.0f);
    masm.ma_lis(other, 4.0f);
    masm.PopRegsInMask(live);
    masm.fsw(saved, l0, 8 * i);
    masm.fsw(other, l0, 8 * i + 4);
  }
  CHECK(ExecuteJit(cx, masm));
  CHECK(result[0] == 1 && result[1] == 4);
  CHECK(result[2] == 1 && result[3] == 4);
  return true;
}
END_TEST(testJitSparc64_SingleRegisterSpill)

BEGIN_TEST(testJitSparc64_CodePublication) {
  // Alternate a taken branch with a fall-through and switch the destination
  // of a local call. On real hardware this also checks I-cache publication.
  TempAllocator tempAlloc(&cx->tempLifoAlloc());
  JitContext jcx(cx);
  StackMacroAssembler masm(cx, tempAlloc);
  AutoCreatedBy acb(masm, __func__);
  Label target, first, second;
  masm.enterJitWindow();
  masm.loadImmediate(l0, 1);
  CodeOffset jump = masm.toggledJump(&target);
  masm.addi(l0, l0, 2);
  masm.bind(&target);
  BufferOffset call = masm.callLabel(&first);
  masm.leaveWindow(l0);
  masm.bind(&first);
  masm.addi(l0, l0, 4);
  masm.jr(LinkRegister);
  masm.bind(&second);
  masm.addi(l0, l0, 8);
  masm.jr(LinkRegister);
  CHECK(!masm.oom());
  CHECK(masm.size() <= ExecutableCodePageSize);

  auto* code = static_cast<uint8_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  static_cast<Assembler&>(masm).executableCopy(code);
  auto run = reinterpret_cast<uintptr_t (*)()>(code);
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  CHECK(run() == 5);
  for (int i = 0; i < 100; ++i) {
    CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Writable,
                          MustFlushICache::No));
    CodeLocationLabel branch(code + jump.offset());
    if (i & 1) {
      Assembler::ToggleToJmp(branch);
    } else {
      Assembler::ToggleToCmp(branch);
    }
    Assembler::PatchWrite_NearCall(
        CodeLocationLabel(code + call.getOffset()),
        CodeLocationLabel(code + ((i & 2) ? first.offset() : second.offset())));
    CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                          MustFlushICache::Yes));
    CHECK(run() == uintptr_t(((i & 1) ? 1 : 3) + ((i & 2) ? 4 : 8)));
  }
  return true;
}
END_TEST(testJitSparc64_CodePublication)
