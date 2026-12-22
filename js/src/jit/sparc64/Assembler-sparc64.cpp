/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/Assembler-sparc64.h"

#include "jit/AutoWritableJitCode.h"
#include "jit/FlushICache.h"
#include "jit/JitCode.h"
#include "jit/MacroAssembler.h"

#include "gc/Marking-inl.h"

namespace js::jit {

void Assembler::executableCopy(uint8_t* dest) {
  MOZ_ASSERT(!oom());
  if (size()) {
    memcpy(dest, m_buffer.data(), size());
  }
}

bool Assembler::swapBuffer(wasm::Bytes& bytes) {
  MOZ_ASSERT(bytes.empty());
  assertNoGCThings();
  if (oom() || !bytes.resize(size())) {
    return false;
  }
  executableCopy(bytes.begin());
  return true;
}

bool Assembler::appendRawCode(const uint8_t* src, size_t len) {
  return m_buffer.putBytes(len, src).assigned();
}

void Assembler::copyJumpRelocationTable(uint8_t* dest) {
  if (jumpRelocations_.length()) {
    memcpy(dest, jumpRelocations_.buffer(), jumpRelocations_.length());
  }
}

void Assembler::copyDataRelocationTable(uint8_t* dest) {
  if (dataRelocations_.length()) {
    memcpy(dest, dataRelocations_.buffer(), dataRelocations_.length());
  }
}

void Assembler::WriteLiPtrInstructions(Instruction* words, Register rd,
                                       uint64_t value) {
  // Keep the entire sequence fixed width so code labels, GC and
  // toggled calls agree on the location of both immediate fields.
  static_assert(PointerSize == 6 * sizeof(Instruction));
  MOZ_ASSERT(rd != StackPointer);
  Register tmp = rd == g1 ? l7 : g1;
  auto writeHalf = [](Instruction* pair, Register dest, uint32_t bits) {
    pair[0] = sethiWord(dest, bits);
    pair[1] = format3(2, 0x02, dest.code(), dest.code(), simm13(bits & 1023));
  };
  writeHalf(words, rd, uint32_t(value >> 32));
  words[2] = format3(2, 0x25, rd.code(), rd.code(), 0x3000 | 32);  // sllx
  writeHalf(words + 3, tmp, uint32_t(value));
  words[5] = format3(2, 0x02, rd.code(), rd.code(), tmp.code());
}

uint64_t Assembler::ExtractLoad64Value(const Instruction* words) {
  auto half = [](const Instruction* pair) -> uint32_t {
    MOZ_ASSERT((pair[0] & 0xc1c00000) == 0x01000000);
    MOZ_ASSERT((pair[1] & 0xc1f82000) == 0x80102000);
    return (pair[0] << 10) | (pair[1] & 1023);
  };
  return (uint64_t(half(words)) << 32) | half(words + 3);
}

void Assembler::UpdateLoad64Value(Instruction* words, uint64_t value) {
  Register rd = Register::FromCode(words[0] >> 25);
  WriteLiPtrInstructions(words, rd, value);
  MOZ_ASSERT(ExtractLoad64Value(words) == value);
}

BufferOffset Assembler::li_ptr(Register rd, uint64_t value) {
  Instruction words[PointerSize / 4];
  WriteLiPtrInstructions(words, rd, value);
  return m_buffer.putBytes(sizeof(words), words);
}

void Assembler::loadImmediate(Register rd, int64_t value) {
  MOZ_ASSERT(rd != StackPointer);
  if (is_intn(value, 13)) {
    ori(rd, zero, int32_t(value));
  } else if (value >= 0 && value <= UINT32_MAX) {
    sethi(rd, uint32_t(value));
    if (value & 1023) {
      ori(rd, rd, value & 1023);
    }
  } else if (value < 0 && value >= -int64_t(UINT32_MAX) - 1) {
    // sethi zero extends. An xor with a negative simm13 sets the high half.
    sethi(rd, uint32_t(~value));
    xori(rd, rd, -1024 | (int32_t(value) & 1023));
  } else if (!(value & UINT32_MAX)) {
    loadImmediate(rd, uint32_t(uint64_t(value) >> 32));
    slli(rd, rd, 32);
  } else if (rd == g1) {
    // %l7 can contain the ABI call target.
    loadImmediate(rd, int64_t(value) >> 36);
    for (int shift = 24; shift >= 0; shift -= 12) {
      slli(rd, rd, 12);
      if ((value >> shift) & 4095) {
        ori(rd, rd, (value >> shift) & 4095);
      }
    }
  } else {
    li_ptr(rd, uint64_t(value));
  }
}

// Wasm also unlinks a copy of the code in the serialization stream.
// In that buffer the first instruction may start at any byte offset.
static void PatchPointer(uint8_t* dest, uintptr_t target,
                         const PatchedImmPtr* expected = nullptr) {
  Instruction words[Assembler::PointerSize / sizeof(Instruction)];
  memcpy(words, dest, sizeof(words));
  MOZ_ASSERT(!expected || Assembler::ExtractLoad64Value(words) ==
                              uintptr_t(expected->value));
  Assembler::UpdateLoad64Value(words, target);
  memcpy(dest, words, sizeof(words));
}

void Assembler::Bind(uint8_t* rawCode, const CodeLabel& label) {
  if (!label.patchAt().bound()) {
    return;
  }
  uint8_t* dest = rawCode + label.patchAt().offset();
  uint8_t* target = rawCode + label.target().offset();
  if (label.linkMode() == CodeLabel::RawPointer) {
    memcpy(dest, &target, sizeof(target));
  } else {
    MOZ_ASSERT(label.linkMode() == CodeLabel::MoveImmediate ||
               label.linkMode() == CodeLabel::JumpImmediate);
    PatchPointer(dest, uintptr_t(target));
  }
}

void Assembler::processCodeLabels(uint8_t* rawCode) {
  for (const CodeLabel& label : codeLabels_) {
    Bind(rawCode, label);
  }
}

void Assembler::TraceJumpRelocations(JSTracer* trc, JitCode* code,
                                     CompactBufferReader& reader) {
  while (reader.more()) {
    auto* entry = reinterpret_cast<uint8_t*>(
        GetPointer(code->raw() + reader.readUnsigned()));
    JitCode* child = JitCode::FromExecutable(entry);
    TraceManuallyBarrieredEdge(trc, &child, "sparc64-jump");
    MOZ_ASSERT(child->raw() == entry);
  }
}

void Assembler::TraceDataRelocations(JSTracer* trc, JitCode* code,
                                     CompactBufferReader& reader) {
  mozilla::Maybe<AutoWritableJitCode> writable;
  while (reader.more()) {
    auto* words =
        reinterpret_cast<Instruction*>(code->raw() + reader.readUnsigned());
    uintptr_t original = ExtractLoad64Value(words);
    uintptr_t updated;
    if (original >> JSVAL_TAG_SHIFT) {
      Value value = Value::fromRawBits(original);
      TraceManuallyBarrieredEdge(trc, &value, "sparc64-value");
      updated = uintptr_t(value.bitsAsPunboxPointer());
    } else {
      auto* cell = reinterpret_cast<gc::Cell*>(original);
      TraceManuallyBarrieredGenericPointerEdge(trc, &cell, "sparc64-pointer");
      updated = uintptr_t(cell);
    }
    if (updated != original) {
      if (!writable) {
        writable.emplace(code);
      }
      UpdateLoad64Value(words, updated);
    }
  }
}

void Assembler::PatchDataWithValueCheck(CodeLocationLabel at, ImmPtr value,
                                        ImmPtr expected) {
  PatchDataWithValueCheck(at, PatchedImmPtr(value.value),
                          PatchedImmPtr(expected.value));
}

void Assembler::PatchDataWithValueCheck(CodeLocationLabel at,
                                        PatchedImmPtr value,
                                        PatchedImmPtr expected) {
  PatchPointer(at.raw(), uintptr_t(value.value), &expected);
}

Assembler::Condition Assembler::InvertCondition(Condition cond) {
  // Zero tests and two-operand comparisons share the same machine flags,
  // but callers of ma_b and branchTest32 distinguish them.
  switch (cond) {
    case Zero:
      return NonZero;
    case NonZero:
      return Zero;
    case CarrySet:
      return CarryClear;
    case CarryClear:
      return CarrySet;
    case Always:
      MOZ_CRASH("no inverse for Always");
    default:
      return Condition(uint32_t(cond) ^ 8);
  }
}

// JS return addresses point after the delay slot. A native call keeps the
// unadjusted %o7 for retl or ret.
static constexpr uint32_t AdjustLink = 0x9e03e008;  // add %o7, 8, %o7
static constexpr uint32_t CallOp = 1u << 30;
static constexpr uint32_t BranchAlways = 0x10800000;
static constexpr uint32_t AnnulCall = 0x30800002;  // ba,a .+8

// A predicted branch reaches +/-1 MiB. Keep slots for out-of-range
// branches in large functions, including native regular expressions.
// Ordinary BA reaches +/-8 MiB and preserves registers and condition codes.
void Assembler::maybeEmitBranchPool() {
  if (currentOffset() < nextBranchPool_ || oom()) {
    return;
  }
  constexpr uint32_t words = 2 + 2 * BranchPool::Capacity;
  int32_t start = currentOffset() + 2 * sizeof(Instruction);
  if (!branchPools_.append(BranchPool{start, 0, {}})) {
    m_buffer.fail_oom();
    return;
  }
  emit(BranchAlways | words);
  for (uint32_t i = 1; i < words; ++i) {
    nop();
  }
  nextBranchPool_ = currentOffset() + 512 * 1024;
}

bool Assembler::patchBranch(Instruction* branch, int32_t source,
                            int32_t target) {
  bool call = (*branch >> 30) == 1;
  unsigned width = call ? 30 : ((*branch >> 22) & 7) == 2 ? 22 : 19;
  int32_t distance = target - source;
  MOZ_ASSERT(!(distance & 3));
  if (!is_intn(distance / 4, width)) {
    // Share an intermediate branch when multiple users have the same target.
    BranchPool* best = nullptr;
    int32_t slot = -1;
    for (auto& pool : branchPools_) {
      if (!is_intn((pool.start - source) / 4, width)) {
        continue;
      }
      uint32_t i = 0;
      while (i < pool.used && pool.destinations[i] != target) {
        ++i;
      }
      if (i == BranchPool::Capacity) {
        continue;
      }
      int32_t candidate = pool.start + i * 2 * sizeof(Instruction);
      if (!is_intn((candidate - source) / 4, width) ||
          (target > source ? candidate <= source : candidate >= source)) {
        continue;
      }
      if (i < pool.used) {
        best = nullptr;
        slot = candidate;
        break;
      }
      if (!best || (target > source ? candidate > slot : candidate < slot)) {
        best = &pool;
        slot = candidate;
      }
    }
    if (slot < 0) {
      return false;
    }
    if (best) {
      auto* jump = getInstructionAt(BufferOffset(slot));
      *jump = BranchAlways;
      if (!patchBranch(jump, slot, target)) {
        return false;
      }
      best->destinations[best->used++] = target;
    }
    distance = slot - source;
  }
  uint32_t mask = (1u << width) - 1;
  branch[0] = (branch[0] & ~mask) | (uint32_t(distance / 4) & mask);
  branch[1] = call ? AdjustLink : kNop;
  return true;
}

BufferOffset Assembler::emitBranch(uint32_t prefix, Label* label) {
  if (prefix != CallOp) {
    maybeEmitBranchPool();
  }
  // Before binding, the delay slot holds the next fixup in the chain.
  Instruction pair[2] = {prefix, label->used() ? uint32_t(label->offset())
                                               : Label::INVALID_OFFSET};
  BufferOffset here = nextOffset();
  if (label->bound()) {
    if (!patchBranch(pair, here.getOffset(), label->offset())) {
      m_buffer.fail_oom();
    }
  } else if (!oom()) {
    label->use(here.getOffset());
  }
  m_buffer.putBytes(sizeof(pair), pair);
  return here;
}

void Assembler::bind(Label* label, BufferOffset dest) {
  if (!dest.assigned()) {
    dest = nextOffset();
  }
  if (label->used()) {
    uint32_t off = label->offset();
    while (!oom() && off != Label::INVALID_OFFSET) {
      auto* branch = getInstructionAt(BufferOffset(off));
      uint32_t next = branch[1];
      if (!patchBranch(branch, off, dest.getOffset())) {
        m_buffer.fail_oom();
      }
      off = next;
    }
  }
  label->bind(dest.getOffset());
}

void Assembler::retarget(Label* label, Label* target) {
  if (!oom() && label->used()) {
    if (target->bound()) {
      bind(label, BufferOffset(target));
    } else {
      if (target->used()) {
        auto* branch = getInstructionAt(BufferOffset(label));
        while (branch[1] != Label::INVALID_OFFSET) {
          branch = getInstructionAt(BufferOffset(branch[1]));
        }
        branch[1] = target->offset();
      }
      target->use(label->offset());
    }
  }
  label->reset();
}

BufferOffset Assembler::branchCC(Condition cond, Label* label, bool xcc) {
  uint32_t predict = label->bound() ? 1 << 19 : 0;
  return emitBranch(
      (conditionBits(cond) << 25) | (1 << 22) | (xcc ? 2 << 20 : 0) | predict,
      label);
}

BufferOffset Assembler::branchFP(DoubleCondition cond, Label* label) {
  return emitBranch((uint32_t(cond) << 25) | (5 << 22), label);
}

BufferOffset Assembler::branchAlways(Label* label) {
  return emitBranch(BranchAlways, label);
}

BufferOffset Assembler::callLabel(Label* label) {
  return emitBranch(CallOp, label);
}

BufferOffset Assembler::jalr(Register dest, Register src, int32_t offset) {
  MOZ_ASSERT(dest == zero || dest == LinkRegister);
  if (pendingNativeCall_ && dest == LinkRegister) {
    // At a System V call the outgoing area becomes the hardware frame.
    // C++ may spill %l6 and the other window registers into its first 128
    // bytes, so it must remain live until the call has returned.
    pendingNativeCall_ = false;
    addi(NativeSP, StackPointer, -StackBias);
    BufferOffset call = alu(0x38, dest, src, simm13(offset));
    nop();
    syncStack();
    return call;
  }
  BufferOffset here = alu(0x38, dest, src, simm13(offset));
  emit(dest == LinkRegister ? AdjustLink : kNop);
  return here;
}

void Assembler::PatchWrite_NearCall(CodeLocationLabel at,
                                    CodeLocationLabel target) {
  intptr_t bytes = intptr_t(target.raw()) - intptr_t(at.raw());
  MOZ_RELEASE_ASSERT(is_int32(bytes) && !(bytes & 3));
  auto* words = reinterpret_cast<Instruction*>(at.raw());
  words[0] = CallOp | (uint32_t(bytes) >> 2);
  words[1] = AdjustLink;
  FlushICache(words, PatchWrite_NearCallSize());
}

void Assembler::PatchWrite_Imm32(CodeLocationLabel at, Imm32 value) {
  // Store metadata in the invalidated call's delay slot.
  reinterpret_cast<Instruction*>(at.raw())[-1] = value.value;
}

void Assembler::ToggleCall(CodeLocationLabel at, bool enabled) {
  auto* inst = reinterpret_cast<Instruction*>(at.raw() + PointerSize);
  *inst = enabled ? format3(2, 0x38, LinkRegister.code(), l7.code(), simm13(0))
                  : AnnulCall;
  FlushICache(inst, 4);
}

void Assembler::ToggleToJmp(CodeLocationLabel at) {
  auto* inst = reinterpret_cast<Instruction*>(at.raw());
  *inst |= 8 << 25;
  FlushICache(inst, 4);
}

void Assembler::ToggleToCmp(CodeLocationLabel at) {
  auto* inst = reinterpret_cast<Instruction*>(at.raw());
  *inst &= ~(8u << 25);
  FlushICache(inst, 4);
}

static uint32_t MoveOne(Register dest, unsigned cond, bool fp) {
  // movcc with simm11, %xcc or %fcc0.
  return 0x81602001 | (dest.code() << 25) | (cond << 14) | (fp ? 0 : 0x41000);
}

void Assembler::compareSet(Register dest, Register a, Register b,
                           Condition cond) {
  cmp(a, b);
  ori(dest, zero, 0);
  emit(MoveOne(dest, conditionBits(cond), false));
}

void Assembler::compareSetImm(Register dest, Register a, int32_t imm,
                              Condition cond) {
  cmp(a, imm);
  ori(dest, zero, 0);
  emit(MoveOne(dest, conditionBits(cond), false));
}

void Assembler::compareFloatSet(Register dest, FloatRegister a, FloatRegister b,
                                DoubleCondition cond, bool single) {
  fpCompare(a, b, single);
  ori(dest, zero, 0);
  emit(MoveOne(dest, cond, true));
}

void Assembler::divw(Register d, Register a, Register b) {
  div(d, a, b);
  sext_w(d, d);
}

void Assembler::divuw(Register d, Register a, Register b) {
  ZeroExtendWord(g1, b);
  ZeroExtendWord(d, a);
  divu(d, d, g1);
  sext_w(d, d);
}

void Assembler::rem(Register d, Register a, Register b) {
  div(g1, a, b);
  mul(g1, g1, b);
  sub(d, a, g1);
}

void Assembler::remu(Register d, Register a, Register b) {
  divu(g1, a, b);
  mul(g1, g1, b);
  sub(d, a, g1);
}

void Assembler::remw(Register d, Register a, Register b) {
  rem(d, a, b);
  sext_w(d, d);
}

void Assembler::remuw(Register d, Register a, Register b) {
  ZeroExtendWord(g1, b);
  ZeroExtendWord(l7, a);
  divu(l7, l7, g1);
  mul(l7, l7, g1);
  subw(d, a, l7);
}

// V9 mulx returns the low half. Form the high half from four 32-bit
// products. The inputs and output may overlap any of the scratch registers.
static void MultiplyHigh(Assembler& m, Register dest, Register a, Register b,
                         bool isSigned) {
  constexpr int slot = StackBias + 192;
  m.sd(i2, NativeSP, slot);
  m.sd(i3, NativeSP, slot + 8);
  m.sd(i4, NativeSP, slot + 16);
  m.sd(a, NativeSP, slot + 24);
  m.sd(b, NativeSP, slot + 32);
  m.lwu(i2, NativeSP, slot + 28);
  m.lwu(i3, NativeSP, slot + 36);
  m.lwu(i4, NativeSP, slot + 24);
  m.lwu(l7, NativeSP, slot + 32);
  m.mul(g1, i2, i3);
  m.srli(g1, g1, 32);
  m.mul(i3, i4, i3);
  m.add(i3, i3, g1);
  m.mul(i2, i2, l7);
  m.ZeroExtendWord(g1, i3);
  m.add(i2, i2, g1);
  m.mul(g1, i4, l7);
  m.srli(i2, i2, 32);
  m.srli(i3, i3, 32);
  m.add(g1, g1, i2);
  m.add(g1, g1, i3);
  if (isSigned) {
    m.ld(i2, NativeSP, slot + 24);
    m.ld(i3, NativeSP, slot + 32);
    m.srai(i4, i2, 63);
    m.and_(i4, i4, i3);
    m.sub(g1, g1, i4);
    m.srai(i4, i3, 63);
    m.and_(i4, i4, i2);
    m.sub(g1, g1, i4);
  }
  m.ld(i2, NativeSP, slot);
  m.ld(i3, NativeSP, slot + 8);
  m.ld(i4, NativeSP, slot + 16);
  m.mv(dest, g1);
}

void Assembler::mulh(Register d, Register a, Register b) {
  MultiplyHigh(*this, d, a, b, true);
}

void Assembler::mulhu(Register d, Register a, Register b) {
  MultiplyHigh(*this, d, a, b, false);
}

// Odd double operand encodings name the upper 16 pairs in V9. These registers
// never alias the allocator's singles and doubles. Use only in double-width
// operands, including the integer input to fxto{s,d}.
static constexpr FloatRegister D52 = FloatRegister::FromCode(21);
static constexpr FloatRegister D54 = FloatRegister::FromCode(23);
static constexpr FloatRegister D56 = FloatRegister::FromCode(25);
static constexpr FloatRegister D58 = FloatRegister::FromCode(27);
static constexpr FloatRegister D60 = FloatRegister::FromCode(29);
static constexpr FloatRegister D62 = FloatRegister::FromCode(31);

void Assembler::fmv_d_x(FloatRegister d, Register a) {
  if (a == zero && sparc64::HasVIS()) {
    emit(0x81b00c00 | (uint32_t(d.encoding()) << 25));  // fzero
    return;
  }
  sd(a, NativeSP, FpTransferSlot);
  fld(d, NativeSP, FpTransferSlot);
}

void Assembler::fmv_w_x(FloatRegister d, Register a) {
  if (a == zero && sparc64::HasVIS()) {
    emit(0x81b00c20 | (uint32_t(d.encoding()) << 25));  // fzeros
    return;
  }
  sw(a, NativeSP, FpTransferSlot);
  flw(d, NativeSP, FpTransferSlot);
}

void Assembler::fmv_x_d(Register d, FloatRegister a) {
  fsd(a, NativeSP, FpTransferSlot);
  ld(d, NativeSP, FpTransferSlot);
}

void Assembler::fmv_x_w(Register d, FloatRegister a) {
  fsw(a, NativeSP, FpTransferSlot);
  lw(d, NativeSP, FpTransferSlot);
}

void Assembler::convertInteger(FloatRegister d, Register a, bool single,
                               bool wide, bool uns) {
  if (!wide && !uns) {
    fmv_w_x(d, a);
    fpOp(single ? 0xc4 : 0xc8, d, fa0, d);  // fitos, fitod
    return;
  }
  Label done;
  if (!wide) {
    ZeroExtendWord(g1, a);
    a = g1;
  } else if (uns) {
    Label positive;
    cmp(a, 0);
    branchCC(NotSigned, &positive);
    // Round the discarded bit into a sticky bit before the final doubling.
    srli(g1, a, 1);
    andi(l7, a, 1);
    or_(g1, g1, l7);
    fmv_d_x(D62, g1);
    fpOp(single ? 0x84 : 0x88, d, fa0, D62);
    fpOp(single ? 0x41 : 0x42, d, d, d);
    branchAlways(&done);
    bind(&positive);
  }
  fmv_d_x(D62, a);
  fpOp(single ? 0x84 : 0x88, d, fa0, D62);
  bind(&done);
}

static void DoubleConstant(Assembler& m, FloatRegister dst, double value) {
  if (value == 0.0) {
    m.fmv_d_x(dst, zero);
    return;
  }
  m.loadImmediate(g1, mozilla::BitwiseCast<int64_t>(value));
  m.fmv_d_x(dst, g1);
}

// Compute a rounded floating-point value in D54. D52 retains the input. All
// operations on an original float input are exact in double precision.
static void RoundedDouble(Assembler& m, FloatRegister src, bool single,
                          FPURoundingMode mode) {
  if (single) {
    m.fcvt_d_s(D52, src);
  } else {
    m.fmv_d(D52, src);
  }
  Label done;
  m.fmv_d(D54, D52);
  m.fabs_d(D56, D52);
  DoubleConstant(m, D58, 0x1p52);
  m.fpCompare(D56, D58, false);
  m.branchFP(Assembler::DoubleGreaterThanOrEqualOrUnordered, &done);
  m.fmv_d_x(D58, zero);
  m.fpCompare(D52, D58, false);
  m.branchFP(Assembler::DoubleEqual, &done);  // preserve signed zero
  m.fpOp(0x82, D60, fa0, D52);                // fdtox
  m.fpOp(0x88, D54, fa0, D60);                // fxtod
  Label sign;
  if (mode != RTZ) {
    if (mode == RUP || mode == RDN) {
      m.fpCompare(D52, D54, false);
      m.branchFP(mode == RUP ? Assembler::DoubleLessThanOrEqual
                             : Assembler::DoubleGreaterThanOrEqual,
                 &sign);
    } else {
      Label adjust;
      m.fsub_d(D56, D52, D54);
      m.fabs_d(D56, D56);
      DoubleConstant(m, D62, 0.5);
      m.fpCompare(D56, D62, false);
      m.branchFP(Assembler::DoubleLessThan, &sign);
      if (mode == RNE) {
        m.branchFP(Assembler::DoubleGreaterThan, &adjust);
        m.fmv_x_d(g1, D60);
        m.andi(g1, g1, 1);
        m.cmp(g1, 0);
        m.branchCC(Assembler::Equal, &sign);
      }
      m.bind(&adjust);
    }
    DoubleConstant(m, D62, 1.0);
    Label positive;
    m.fpCompare(D52, D58, false);
    m.branchFP(Assembler::DoubleGreaterThan, &positive);
    m.fneg_d(D62, D62);
    m.bind(&positive);
    m.fadd_d(D54, D54, D62);
  }
  m.bind(&sign);
  m.fpCompare(D54, D58, false);
  m.branchFP(Assembler::DoubleNotEqual, &done);
  m.fpCompare(D52, D58, false);
  m.branchFP(Assembler::DoubleGreaterThan, &done);
  m.fneg_d(D54, D54);
  m.bind(&done);
}

void Assembler::roundFloating(FloatRegister dest, FloatRegister src,
                              bool single, FPURoundingMode mode) {
  RoundedDouble(*this, src, single, mode);
  if (single) {
    fcvt_s_d(dest, D54);
  } else {
    fmv_d(dest, D54);
  }
}

void Assembler::convertFloating(Register dest, FloatRegister src, bool single,
                                bool wide, bool uns, FPURoundingMode mode,
                                Register status, bool exact) {
  MOZ_ASSERT(dest != g1 && status != g1 && dest != status);
  if (mode != RTZ) {
    RoundedDouble(*this, src, single, mode);
    src = D54;
    single = false;
  }
  Label done, tooSmall, tooLarge;
  if (uns) {
    if (single) {
      fcvt_d_s(D52, src);
      src = D52;
      single = false;
    }
    DoubleConstant(*this, D56, -1.0);
    fpCompare(src, D56, false);
    branchFP(DoubleLessThanOrEqualOrUnordered, &tooSmall);
    DoubleConstant(*this, D56, wide ? 0x1p64 : 0x1p32);
    fpCompare(src, D56, false);
    branchFP(DoubleGreaterThanOrEqual, &tooLarge);
    if (wide) {
      Label small;
      DoubleConstant(*this, D56, 0x1p63);
      fpCompare(src, D56, false);
      branchFP(DoubleLessThan, &small);
      fsub_d(D56, src, D56);
      fpOp(0x82, D60, fa0, D56);
      fmv_x_d(dest, D60);
      loadImmediate(g1, INT64_MIN);
      or_(dest, dest, g1);
      if (status != InvalidReg) {
        ori(status, zero, 1);
      }
      branchAlways(&done);
      bind(&small);
    }
  }

  if (wide || uns) {
    fpOp(single ? 0x81 : 0x82, D60, fa0, src);
  } else {
    // fdtoi writes a single register. Preserve its pair, which may contain
    // the source, until the current-exception field has been read.
    fmv_d(D56, ScratchDoubleReg);
    fpOp(single ? 0xd1 : 0xd2, ScratchDoubleReg, fa0, src);
  }
  if (!uns || status != InvalidReg) {
    emit(format3(3, 0x25, 0, NativeSP.code(),
                 simm13(IntTransferSlot)));  // st %fsr
    lwu(g1, NativeSP, IntTransferSlot);
  }
  if (wide || uns) {
    fmv_x_d(dest, D60);
    if (!wide) {
      sext_w(dest, dest);
    }
  } else {
    fmv_x_w(dest, ScratchDoubleReg);
    fmv_d(ScratchDoubleReg, D56);
  }
  if (status != InvalidReg) {
    andi(status, g1, exact ? 0x11 : 0x10);  // NV and optionally NX
    seqz(status, status);
  }
  if (!uns) {
    andi(g1, g1, 0x10);
    cmp(g1, 0);
    branchCC(Equal, &done);
    fmv_d_x(D58, zero);
    if (single) {
      fcvt_d_s(D52, src);
      src = D52;
    }
    fpCompare(src, D58, false);
    branchFP(DoubleLessThan, &tooSmall);
  } else {
    branchAlways(&done);
  }
  bind(&tooLarge);
  loadImmediate(dest, uns ? -1 : (wide ? INT64_MAX : INT32_MAX));
  if (uns && status != InvalidReg) {
    ori(status, zero, 0);
  }
  branchAlways(&done);
  bind(&tooSmall);
  loadImmediate(dest, uns ? 0 : (wide ? INT64_MIN : INT32_MIN));
  if (uns && status != InvalidReg) {
    ori(status, zero, 0);
  }
  bind(&done);
}

void Assembler::convertFloatingExactInt32(FloatRegister src, Register dest,
                                          Register scratch, Label* fail,
                                          bool single, bool negativeZeroCheck) {
  MOZ_ASSERT(dest != scratch);
  fpOp(single ? 0x81 : 0x82, D60, fa0, src);
  fpOp(single ? 0x84 : 0x88, D62, fa0, D60);
  fpCompare(src, D62, single);
  branchFP(DoubleNotEqualOrUnordered, fail);
  fmv_x_d(dest, D60);
  sext_w(scratch, dest);
  cmp(dest, scratch);
  branchCC(NotEqual, fail);
  if (negativeZeroCheck) {
    Label done;
    cmp(dest, 0);
    branchCC(NotEqual, &done);
    if (single) {
      fmv_x_w(scratch, src);
    } else {
      fmv_x_d(scratch, src);
    }
    cmp(scratch, 0);
    branchCC(Signed, fail);
    bind(&done);
  }
}

}  // namespace js::jit
