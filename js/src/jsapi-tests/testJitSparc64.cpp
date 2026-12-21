/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "mozilla/ScopeExit.h"

#include "jit/JitContext.h"
#include "jit/MoveResolver.h"
#include "jit/ProcessExecutableMemory.h"
#include "jit/RegisterSets.h"
#include "jit/sparc64/ABI-sparc64.h"
#include "jit/sparc64/V9MacroAssembler.h"
#include "jit/sparc64/V9MoveEmitter.h"
#include "jsapi-tests/tests.h"

namespace v9 = js::jit::sparc64;

BEGIN_TEST(testJitSparc64_Assembler) {
  uint32_t words[16] = {};
  v9::MacroAssembler masm(words, 16);
  masm.enterFrame();
  masm.ldsw(v9::i0, 4, v9::l0);
  masm.lduw(v9::i0, 0, v9::l1);
  masm.ldx(v9::i0, 0, v9::l2);
  masm.stx(v9::o4, v9::i0, 8);
  masm.subcc(v9::o4, v9::l2, v9::g0);
  v9::Label done;
  masm.branch(v9::Condition::NotEqual, done);
  masm.branch(v9::Condition::Equal, done, v9::CC::Xcc);
  CHECK(!masm.complete());
  masm.bind(done);
  masm.ret(v9::i2);
  CHECK(masm.complete());
  static constexpr uint32_t expected[] = {
      0x9de3bf40, 0xe0462004, 0xe2062000, 0xe45e2000, 0xd8762008, 0x80a30012,
      0x12400004, 0x01000000, 0x02600002, 0x01000000, 0x81c7e008, 0x91e8001a,
  };
  CHECK(masm.size() == sizeof(expected));
  CHECK(!memcmp(words, expected, sizeof(expected)));

  v9::Assembler small(words, 1);
  v9::Label label;
  small.branch(v9::Condition::Always, label);
  small.bind(label);
  CHECK(!small.complete());
  CHECK(words[1] == expected[1]);
  CHECK(v9::Assembler::IsSimm13(-4096));
  CHECK(v9::Assembler::IsSimm13(4095));
  v9::Assembler bad(words, 2);
  bad.ldx(v9::i0, 4096, v9::l0);
  CHECK(!bad.complete());
  return true;
}
END_TEST(testJitSparc64_Assembler)

static uint64_t PlusOne(uint64_t n) { return n + 1; }
static uint64_t MinusOne(uint64_t n) { return n - 1; }

BEGIN_TEST(testJitSparc64_PatchCall) {
  using namespace js::jit;
  auto* code = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  v9::MacroAssembler masm(code, ExecutableCodePageSize / sizeof(uint32_t));
  masm.enterFrame();
  masm.movePtrWithPatch(0xfedcba9876543210ULL, v9::o0, v9::o1);
  auto* call = code + masm.size() / sizeof(uint32_t);
  masm.callWithPatch(uintptr_t(PlusOne));
  masm.moveToDouble(v9::o0, v9::FloatRegister::f0);
  masm.moveFromDouble(v9::FloatRegister::f0, v9::l1);
  masm.ret(v9::l1);
  CHECK(masm.complete());
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  auto run = reinterpret_cast<uint64_t (*)()>(code);
  CHECK(run() == 0xfedcba9876543211ULL);

  for (int i = 0; i < 100; i++) {
    size_t bytes = v9::MacroAssembler::PointerWords * sizeof(uint32_t);
    CHECK(ReprotectRegion(call, bytes, ProtectionSetting::Writable,
                          MustFlushICache::No));
    v9::MacroAssembler::PatchPointer(call,
                                     uintptr_t(i % 2 ? PlusOne : MinusOne));
    CHECK(ReprotectRegion(call, bytes, ProtectionSetting::Executable,
                          MustFlushICache::Yes));
    CHECK(run() == (i % 2 ? 0xfedcba9876543211ULL : 0xfedcba987654320fULL));
  }
  return true;
}
END_TEST(testJitSparc64_PatchCall)

BEGIN_TEST(testJitSparc64_AlternateSpace) {
  using namespace js::jit;
  auto* code = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  v9::MacroAssembler masm(code, ExecutableCodePageSize / sizeof(uint32_t));
  masm.enterFrame();
  constexpr auto little = v9::ASI::PrimaryLittle;
  masm.lduha(v9::i0, v9::g0, little, v9::o0);
  masm.stx(v9::o0, v9::i2, 0);
  masm.lduwa(v9::i0, v9::g0, little, v9::o1);
  masm.stx(v9::o1, v9::i2, 8);
  masm.ldxa(v9::i0, v9::g0, little, v9::o2);
  masm.stx(v9::o2, v9::i2, 16);
  masm.stha(v9::o0, v9::i1, v9::g0, little);
  masm.move32(4, v9::o3);
  masm.stwa(v9::o1, v9::i1, v9::o3, little);
  masm.move32(8, v9::o3);
  masm.stxa(v9::o2, v9::i1, v9::o3, little);
  masm.moveToDouble(v9::o2, v9::FloatRegister::f4);
  masm.zeroDouble(v9::FloatRegister::f4);
  masm.moveFromDouble(v9::FloatRegister::f4, v9::o0);
  masm.ret(v9::o0);
  CHECK(masm.complete());
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  using Entry = uint64_t (*)(const uint64_t*, uint64_t*, uint64_t*);
  auto run = reinterpret_cast<Entry>(code);
  uint64_t input = 0x0123456789abcdef;
  uint64_t stores[2] = {UINT64_MAX, 0};
  uint64_t loads[3] = {};
  CHECK(run(&input, stores, loads) == 0);
  CHECK(loads[0] == 0x2301);
  CHECK(loads[1] == 0x67452301);
  CHECK(loads[2] == 0xefcdab8967452301);
  CHECK(stores[0] == 0x0123ffff01234567);
  CHECK(stores[1] == input);
  return true;
}
END_TEST(testJitSparc64_AlternateSpace)

BEGIN_TEST(testJitSparc64_CompareExchange) {
  using namespace js::jit;
  auto* code = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  v9::MacroAssembler masm(code, ExecutableCodePageSize / sizeof(uint32_t));
  masm.enterFrame();
  masm.casa(v9::i0, v9::ASI::Primary, v9::i1, v9::i2);
  masm.membarStoreLoad();
  masm.srl(v9::i2, v9::g0, v9::o0);
  masm.ret(v9::o0);
  auto* second = code + masm.size() / sizeof(uint32_t);
  masm.enterFrame();
  masm.casxa(v9::i0, v9::ASI::Primary, v9::i1, v9::i2);
  masm.membarStoreLoad();
  masm.ret(v9::i2);
  CHECK(masm.complete());
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  using Entry = uint64_t (*)(uint64_t*, uint64_t, uint64_t);
  auto word = reinterpret_cast<Entry>(code);
  auto wide = reinterpret_cast<Entry>(second);
  uint64_t value = 0x89abcdef87654321;
  CHECK(word(&value, 1, 0) == 0x89abcdef);
  CHECK(value == 0x89abcdef87654321);
  CHECK(word(&value, 0x89abcdef, 1) == 0x89abcdef);
  CHECK(value == 0x187654321);
  CHECK(wide(&value, 0x87654321, 0) == 0x187654321);
  CHECK(wide(&value, 0x187654321, UINT64_MAX) == 0x187654321);
  CHECK(value == UINT64_MAX);
  return true;
}
END_TEST(testJitSparc64_CompareExchange)

static double MixedCall(uint64_t a, double b, uint64_t c, float d, uint64_t e,
                        uint64_t f, uint64_t g, double h, uint64_t i) {
  return a == 1 && b == 2.25 && c == 3 && d == 4.5f && e == 5 && f == 6 &&
                 g == 7 && h == 8.75 && i == 9
             ? b + d + h
             : -1;
}

BEGIN_TEST(testJitSparc64_MixedABI) {
  using namespace js::jit;
  using v9::CallInput;
  using F = v9::FloatRegister;
  auto* code = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  v9::MacroAssembler masm(code, ExecutableCodePageSize / sizeof(uint32_t));
  masm.enterFrame();
  masm.move32(1, v9::o2);
  masm.move32(3, v9::o0);
  masm.move32(5, v9::o5);
  masm.move32(6, v9::o4);
  masm.move32(7, v9::l6);
  masm.move32(9, v9::l7);
  masm.ldd(v9::i0, 0, F::f14);
  masm.ldf(v9::i1, 0, F::f6);
  masm.ldd(v9::i0, 8, F::f2);
  v9::MoveEmitter moves(masm);
  CHECK(moves.call(
      uintptr_t(MixedCall),
      {CallInput(v9::o2), CallInput(F::f14), CallInput(v9::o0),
       CallInput::Single(F::f6), CallInput(v9::o5), CallInput(v9::o4),
       CallInput(v9::l6), CallInput(F::f2), CallInput(v9::l7)}));
  masm.ret(v9::g0);
  CHECK(masm.complete());
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  auto run = reinterpret_cast<double (*)(const double*, const float*)>(code);
  const double values[] = {2.25, 8.75};
  const float single = 4.5f;
  CHECK(run(values, &single) == 15.5);
  return true;
}
END_TEST(testJitSparc64_MixedABI)

BEGIN_TEST(testJitSparc64_RegisterSets) {
  using namespace js::jit;
  CHECK(Register::FromName("%o6") == Register(v9::sp));
  CHECK(Register::FromName("fp") == Register(v9::fp));
  CHECK(Register::FromName("g1").volatile_());
  CHECK(!Register::FromName("l0").volatile_());
  auto available = GeneralRegisterSet::All();
  CHECK(available.size() == 20);
  CHECK(available.hasAllocatable(Register(v9::o5)));
  CHECK(!available.hasAllocatable(Register(v9::o7)));
  CHECK(!available.hasAllocatable(Register(v9::i7)));
  CHECK(!available.hasAllocatable(Register(v9::sp)));
  for (uint32_t i = 0; i < Registers::Total; i++) {
    CHECK(Registers::FromName(Registers::GetName(i)) == i);
  }
  for (uint32_t i = 0; i < FloatRegisters::TotalDouble; i++) {
    auto even = FloatRegister::FromCode(i * 2);
    auto odd = FloatRegister::FromCode(i * 2 + 1);
    auto pair = even.asDouble();
    CHECK(odd.asDouble() == pair);
    CHECK(pair.asSingle() == even);
    CHECK(pair.encoding() == i * 2);
    CHECK(pair.aliases(odd));
    CHECK(pair.aliases(even));
    CHECK(!even.aliases(odd));
    CHECK(pair.getRegisterDumpOffsetInBytes() == i * 8);
    CHECK(odd.getRegisterDumpOffsetInBytes() == i * 8 + 4);
    FloatRegisterSet live;
    live.addRegisterIndex(even);
    live.addRegisterIndex(odd);
    live.addRegisterIndex(pair);
    CHECK(FloatRegister::GetPushSizeInBytes(live) == 8);
    CHECK(live.reduceSetForPush().size() == 1);

    FloatRegisterSet free;
    free.addAllocatable(pair);
    CHECK(free.hasAllocatable(even));
    CHECK(free.hasAllocatable(odd));
    free.takeAllocatable(odd);
    CHECK(free.hasAllocatable(even));
    CHECK(!free.hasAllocatable(pair));
    CHECK(!free.allAllocatable<RegTypeName::Float64>());
    free.addAllocatable(odd);
    CHECK(free.hasAllocatable(pair));
    CHECK(free.allAllocatable<RegTypeName::Float64>() == 1ULL << pair.code());
    free.takeAllocatable(pair);
    CHECK(free.empty());
  }
  return true;
}
END_TEST(testJitSparc64_RegisterSets)

BEGIN_TEST(testJitSparc64_ResolvedMoves) {
  using namespace js::jit;
  js::LifoAlloc lifo(4096, js::MallocArena);
  TempAllocator alloc(&lifo);
  JitContext jc(cx);
  MoveResolver moves;
  moves.setAllocator(alloc);
  auto reg = [](v9::Register r) { return MoveOperand(Register(r)); };
  auto single = [](unsigned n) {
    return MoveOperand(FloatRegister::FromCode(n));
  };
  auto pair = [](unsigned n) {
    return MoveOperand(FloatRegister::FromCode(n).asDouble());
  };
  MoveOperand slot(Register(v9::sp), 176);
  MoveOperand a(Register(v9::i0), 40);
  MoveOperand b(Register(v9::i0), 48);
  CHECK(moves.addMove(reg(v9::o0), reg(v9::o1), MoveOp::GENERAL));
  CHECK(moves.addMove(reg(v9::o1), slot, MoveOp::GENERAL));
  CHECK(moves.addMove(slot, reg(v9::o0), MoveOp::GENERAL));
  CHECK(moves.addMove(pair(0), pair(2), MoveOp::DOUBLE));
  CHECK(moves.addMove(single(2), single(1), MoveOp::FLOAT32));
  CHECK(moves.addMove(single(3), single(0), MoveOp::FLOAT32));
  CHECK(moves.addMove(a, b, MoveOp::GENERAL));
  CHECK(moves.addMove(b, a, MoveOp::GENERAL));
  CHECK(moves.resolve());
  CHECK(moves.numCycles() > 0);

  auto* code = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  CHECK(code);
  auto release = mozilla::MakeScopeExit(
      [&] { DeallocateExecutableMemory(code, ExecutableCodePageSize); });
  v9::MacroAssembler masm(code, ExecutableCodePageSize / sizeof(uint32_t));
  masm.enterFrame();
  masm.ldx(v9::i0, 0, v9::o0);
  masm.ldx(v9::i0, 8, v9::o1);
  masm.ldx(v9::i0, 16, v9::o2);
  masm.stx(v9::o2, v9::sp, v9::MacroAssembler::ScratchSlot);
  masm.ldd(v9::i0, 24, v9::FloatRegister::f0);
  masm.ldd(v9::i0, 32, v9::FloatRegister::f2);
  v9::MoveEmitter emitter(masm);
  CHECK(emitter.emit(moves));
  masm.stx(v9::o0, v9::i0, 0);
  masm.stx(v9::o1, v9::i0, 8);
  masm.ldx(v9::sp, v9::MacroAssembler::ScratchSlot, v9::o2);
  masm.stx(v9::o2, v9::i0, 16);
  masm.stdf(v9::FloatRegister::f0, v9::i0, 24);
  masm.stdf(v9::FloatRegister::f2, v9::i0, 32);
  masm.ret(v9::g0);
  CHECK(masm.complete());
  CHECK(ReprotectRegion(code, masm.size(), ProtectionSetting::Executable,
                        MustFlushICache::Yes));
  uint64_t values[] = {1, 2, 3, 0x1122334455667788, 0x0123456789abcdef, 6, 7};
  reinterpret_cast<void (*)(uint64_t*)>(code)(values);
  CHECK(values[0] == 3 && values[1] == 1 && values[2] == 2);
  CHECK(values[3] == 0x89abcdef01234567);
  CHECK(values[4] == 0x1122334455667788);
  CHECK(values[5] == 7 && values[6] == 6);
  return true;
}
END_TEST(testJitSparc64_ResolvedMoves)

BEGIN_TEST(testJitSparc64_ArgumentLocations) {
  using namespace js::jit;
  for (auto type : {MIRType::Pointer, MIRType::Int32, MIRType::Int64,
                    MIRType::Double, MIRType::Float32}) {
    ABIArgGenerator gen(ABIKind::System);
    CHECK(gen.stackBytesConsumedSoFar() == 176);
    for (unsigned i = 0; i < 20; i++) {
      ABIArg arg = gen.next(type);
      CHECK(arg == gen.current());
      bool single = type == MIRType::Float32;
      bool floating = type == MIRType::Double || single;
      if (floating && i < 16) {
        CHECK(arg.kind() == ABIArg::FPU);
        CHECK(arg.fpu().encoding() == 2 * i + unsigned(single));
        CHECK(arg.fpu().isSingle() == single);
      } else if (!floating && i < 6) {
        CHECK(arg.kind() == ABIArg::GPR);
        CHECK(arg.gpr().code() == v9::o0 + i);
      } else {
        CHECK(arg.kind() == ABIArg::Stack);
        CHECK(arg.offsetFromArgBase() == 128 + i * 8 + (single ? 4 : 0));
      }
    }
    CHECK(gen.stackBytesConsumedSoFar() == 288);
  }
  return true;
}
END_TEST(testJitSparc64_ArgumentLocations)
