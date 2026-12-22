/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_Assembler_sparc64_h
#define jit_sparc64_Assembler_sparc64_h

#include "jit/CompactBuffer.h"
#include "jit/JitCode.h"
#include "jit/JitSpewer.h"
#include "jit/shared/Assembler-shared.h"
#include "jit/shared/IonAssemblerBuffer.h"
#include "jit/sparc64/ABI-sparc64.h"
#include "jit/sparc64/Register-sparc64.h"
#include "wasm/WasmTypeDecls.h"

namespace js::jit {

class MacroAssembler;
constexpr uint32_t ABIStackAlignment = 16;
constexpr uint32_t CodeAlignment = 16;
constexpr uint32_t JitStackAlignment = 16;
constexpr uint32_t JitStackValueAlignment = JitStackAlignment / sizeof(Value);
constexpr Scale ScalePointer = TimesEight;
constexpr uint32_t kInstrSize = 4;
constexpr uint32_t kNop = 0x01000000;
constexpr int32_t StackBias = 2047;
constexpr int32_t JitStackReserve = 256;
constexpr int32_t FpTransferSlot = StackBias + 176;
constexpr int32_t IntTransferSlot = StackBias + 184;
using Instruction = uint32_t;

constexpr bool is_intn(int64_t v, unsigned bits) {
  return uint64_t(v) + (uint64_t(1) << (bits - 1)) < (uint64_t(1) << bits);
}
constexpr bool is_simm13(int64_t v) { return is_intn(v, 13); }
constexpr bool is_int32(int64_t v) { return int32_t(v) == v; }

enum class MaxMinKind { kMin, kMax };
constexpr uint32_t SpillSlotSize = 8;
enum FPURoundingMode { RNE, RTZ, RDN, RUP, RMM, DYN };
struct ScratchFloat32Scope : public AutoFloatRegisterScope {
  explicit ScratchFloat32Scope(MacroAssembler& masm)
      : AutoFloatRegisterScope(masm, ScratchFloat32Reg) {}
};
struct ScratchDoubleScope : public AutoFloatRegisterScope {
  explicit ScratchDoubleScope(MacroAssembler& masm)
      : AutoFloatRegisterScope(masm, ScratchDoubleReg) {}
};
struct ScratchFloat32Scope2 : public AutoFloatRegisterScope {
  explicit ScratchFloat32Scope2(MacroAssembler& masm)
      : AutoFloatRegisterScope(masm, ScratchFloat32Reg2) {}
};
struct ScratchDoubleScope2 : public AutoFloatRegisterScope {
  explicit ScratchDoubleScope2(MacroAssembler& masm)
      : AutoFloatRegisterScope(masm, ScratchDoubleReg2) {}
};

class Assembler : public AssemblerShared {
  GeneralRegisterSet scratch_{(1u << i2.code()) | (1u << i3.code()) |
                              (1u << i4.code())};

 protected:
  bool pendingNativeCall_ = false;
  AssemblerBuffer<Instruction> m_buffer;
  struct BranchPool {
    static constexpr size_t Capacity = 256;
    int32_t start;
    uint32_t used;
    int32_t destinations[Capacity];
  };
  Vector<BranchPool, 0, SystemAllocPolicy> branchPools_;
  uint32_t nextBranchPool_ = 512 * 1024;
  void maybeEmitBranchPool();
  bool patchBranch(Instruction* branch, int32_t source, int32_t target);

  CompactBufferWriter jumpRelocations_;
  CompactBufferWriter dataRelocations_;
  struct PendingJump {
    BufferOffset src;
    void* target;
    RelocationKind kind;
  };
  Vector<PendingJump, 8, SystemAllocPolicy> jumps_;
  void addPendingJump(BufferOffset src, ImmPtr target, RelocationKind kind) {
    enoughMemory_ &= jumps_.append(PendingJump{src, target.value, kind});
    if (kind == RelocationKind::JITCODE) {
      jumpRelocations_.writeUnsigned(src.getOffset());
    }
  }

 public:
  enum Condition {
    Equal = 1,
    LessThanOrEqual,
    LessThan,
    BelowOrEqual,
    Below,
    Signed,
    Overflow,
    Always,
    NotEqual,
    GreaterThan,
    GreaterThanOrEqual,
    Above,
    AboveOrEqual,
    NotSigned,
    NoOverflow,
    Zero,
    NonZero,
    CarrySet,
    CarryClear
  };
  enum DoubleCondition {
    DoubleNotEqualOrUnordered = 1,
    DoubleNotEqual = 2,
    DoubleLessThanOrUnordered = 3,
    DoubleLessThan = 4,
    DoubleGreaterThanOrUnordered = 5,
    DoubleGreaterThan = 6,
    DoubleUnordered = 7,
    DoubleEqual = 9,
    DoubleEqualOrUnordered = 10,
    DoubleGreaterThanOrEqual = 11,
    DoubleGreaterThanOrEqualOrUnordered = 12,
    DoubleLessThanOrEqual = 13,
    DoubleLessThanOrEqualOrUnordered = 14,
    DoubleOrdered = 15
  };
  static Condition InvertCondition(Condition cond);
  static DoubleCondition InvertCondition(DoubleCondition cond) {
    return DoubleCondition(uint32_t(cond) ^ 8);
  }
  static uint32_t conditionBits(Condition cond) {
    switch (cond) {
      case Zero:
        return Equal;
      case NonZero:
        return NotEqual;
      case CarrySet:
        return Below;
      case CarryClear:
        return AboveOrEqual;
      default:
        return cond;
    }
  }

  // MOVcc with the extended integer condition codes (%xcc).
  void moveOnCondition(Register dst, Register src, Condition cond) {
    emit(0x81641000 | (dst.code() << 25) | (conditionBits(cond) << 14) |
         src.code());
  }

  Register getStackPointer() const { return StackPointer; }
  GeneralRegisterSet* GetScratchRegisterList() { return &scratch_; }
  bool reserve(size_t bytes) { return m_buffer.ensureSpace(bytes); }
  bool oom() const {
    return AssemblerShared::oom() || m_buffer.oom() || jumpRelocations_.oom() ||
           dataRelocations_.oom();
  }
  void setPrinter(Sprinter*) {}
  void comment(const char*) {}
  void finish() {}
  void flush() {}
  void flushBuffer() {}
  void flushBufferIfDue() {}
  void setUnlimitedBuffer() { m_buffer.setUnlimited(); }
  size_t size() const { return m_buffer.size(); }
  size_t readableSize() const { return size(); }
  size_t jumpRelocationTableBytes() const { return jumpRelocations_.length(); }
  size_t dataRelocationTableBytes() const { return dataRelocations_.length(); }
  size_t bytesNeeded() const {
    return size() + jumpRelocationTableBytes() + dataRelocationTableBytes();
  }
  void copyJumpRelocationTable(uint8_t* dest);
  void copyDataRelocationTable(uint8_t* dest);
  void executableCopy(uint8_t* buffer);
  bool swapBuffer(wasm::Bytes& bytes);
  bool appendRawCode(const uint8_t* code, size_t numBytes);
  void processCodeLabels(uint8_t* rawCode);
  void writeDataRelocation(ImmGCPtr ptr, BufferOffset offset) {
    if (ptr.value) {
      if (gc::IsInsideNursery(ptr.value)) {
        embedsNurseryPointers_ = true;
      }
      dataRelocations_.writeUnsigned(offset.getOffset());
    }
  }
  void assertNoGCThings() const {
#ifdef DEBUG
    MOZ_ASSERT(dataRelocations_.length() == 0);
    for (const auto& j : jumps_) {
      MOZ_ASSERT(j.kind == RelocationKind::HARDCODED);
    }
#endif
  }
  static void TraceJumpRelocations(JSTracer*, JitCode*, CompactBufferReader&);
  static void TraceDataRelocations(JSTracer*, JitCode*, CompactBufferReader&);
  BufferOffset nextOffset() const { return m_buffer.nextOffset(); }
  BufferOffset nextInstrOffset(unsigned, unsigned) { return nextOffset(); }
  uint32_t currentOffset() const { return m_buffer.size(); }
  Instruction* getInstructionAt(BufferOffset pos) {
    return m_buffer.getInst(pos);
  }
  BufferOffset emit(uint32_t word) { return m_buffer.putInt(word); }
  void nopAlign(int alignment) {
    while (!oom() && !m_buffer.isAligned(alignment)) {
      nop();
    }
  }
  static constexpr uint32_t NopSize() { return 4; }
  static constexpr uint32_t PointerSize = 6 * kInstrSize;
  static constexpr uint32_t PatchWrite_NearCallSize() { return 2 * kInstrSize; }
  static void PatchWrite_NearCall(CodeLocationLabel, CodeLocationLabel);
  static void PatchWrite_Imm32(CodeLocationLabel, Imm32);
  static void PatchDataWithValueCheck(CodeLocationLabel, ImmPtr, ImmPtr);
  static void PatchDataWithValueCheck(CodeLocationLabel, PatchedImmPtr,
                                      PatchedImmPtr);
  static void ToggleCall(CodeLocationLabel, bool enabled);
  static void ToggleToJmp(CodeLocationLabel);
  static void ToggleToCmp(CodeLocationLabel);
  static void Bind(uint8_t* rawCode, const CodeLabel& label);
  void bind(Label* label, BufferOffset off = BufferOffset());
  void bind(CodeLabel* label) { label->target()->bind(currentOffset()); }
  void retarget(Label* label, Label* target);
  static uint64_t ExtractLoad64Value(const Instruction* words);
  static void UpdateLoad64Value(Instruction* words, uint64_t value);
  static void WriteLiPtrInstructions(Instruction* words, Register reg,
                                     uint64_t value);
  static uintptr_t GetPointer(uint8_t* code) {
    return ExtractLoad64Value(reinterpret_cast<Instruction*>(code));
  }
  static bool HasRoundInstruction(RoundingMode) { return false; }
  void verifyHeapAccessDisassembly(uint32_t, uint32_t,
                                   const Disassembler::HeapAccess&) {}

  static uint32_t format3(unsigned op, unsigned op3, unsigned rd, unsigned rs1,
                          unsigned arg) {
    return (op << 30) | (rd << 25) | (op3 << 19) | (rs1 << 14) | arg;
  }
  static uint32_t simm13(int32_t value) {
    MOZ_ASSERT(is_intn(value, 13));
    return 0x2000 | (uint32_t(value) & 0x1fff);
  }
  BufferOffset alu(unsigned op3, Register rd, Register rs1, unsigned arg) {
    BufferOffset pos = emit(format3(2, op3, rd.code(), rs1.code(), arg));
    if (rd == StackPointer) {
      syncStack();
    }
    return pos;
  }
  void syncStack() {
    // Change the real sp in one instruction, including on an 8-byte push.
    emit(format3(2, 0x05, g1.code(), StackPointer.code(), simm13(15)));
    emit(format3(2, 0x00, NativeSP.code(), g1.code(),
                 simm13(-StackBias - JitStackReserve)));
  }
  void prepareNativeCall() {
    MOZ_ASSERT(!pendingNativeCall_);
    pendingNativeCall_ = true;
  }
  // With no stack arguments the reserved space below the logical stack is
  // already a complete System V frame. Leave the call link unadjusted.
  void callNative(Register target) {
    MOZ_ASSERT(!pendingNativeCall_);
    emit(format3(2, 0x38, LinkRegister.code(), target.code(), simm13(0)));
    nop();
  }
  void callNative(ImmPtr address) {
    li_ptr(l7, uintptr_t(address.value));
    callNative(l7);
  }
  void enterWindow(int32_t size) {
    MOZ_ASSERT(size >= 176 && !(size & 15));
    emit(format3(2, 0x3c, NativeSP.code(), NativeSP.code(), simm13(-size)));
  }
  // At a C++ entry %o0-%o5 have become %i0-%i5. The caller's unbiased
  // stack pointer is the top of our logical stack.
  void enterJitWindow() {
    enterWindow(JitStackReserve);
    addi(StackPointer, NativeFP, StackBias);
    mv(FramePointer, StackPointer);
  }
  void leaveWindow(Register result) {
    emit(format3(2, 0x38, 0, NativeLink.code(), simm13(8)));
    emit(format3(2, 0x3d, o0.code(), 0, result.code()));
  }
  static uint32_t sethiWord(Register rd, uint32_t value) {
    return (rd.code() << 25) | 0x01000000 | (value >> 10);
  }
  void sethi(Register rd, uint32_t value) {
    emit(sethiWord(rd, value));
    if (rd == StackPointer) syncStack();
  }
  void loadImmediate(Register rd, int64_t value);
  BufferOffset li_ptr(Register rd, uint64_t value);
  BufferOffset nop() { return emit(kNop); }
  BufferOffset break_(uint32_t code, bool = false) {
    return emit(code & 0x003fffff);
  }
  BufferOffset illegal_trap() { return emit(0); }
  void pause() { nop(); }
  void membar(uint32_t mask) { emit(0x8143e000 | mask); }
  BufferOffset emitBranch(uint32_t prefix, Label* label);
  BufferOffset branchCC(Condition cond, Label* label, bool xcc = true);
  BufferOffset branchFP(DoubleCondition cond, Label* label);
  BufferOffset branchAlways(Label* label);
  BufferOffset callLabel(Label* label);
  BufferOffset jalr(Register dest, Register src, int32_t offset);
  BufferOffset jr(Register src) { return jalr(zero, src, 0); }
  void compareSet(Register dest, Register a, Register b, Condition cond);
  void compareSetImm(Register dest, Register a, int32_t imm, Condition cond);
  void compareFloatSet(Register dest, FloatRegister a, FloatRegister b,
                       DoubleCondition cond, bool single);

  void cmp(Register a, Register b) { alu(0x14, zero, a, b.code()); }
  void cmp(Register a, int32_t b) { alu(0x14, zero, a, simm13(b)); }
  void add(Register d, Register a, Register b) { alu(0x00, d, a, b.code()); }
  void sub(Register d, Register a, Register b) { alu(0x04, d, a, b.code()); }
  void or_(Register d, Register a, Register b) { alu(0x02, d, a, b.code()); }
  void and_(Register d, Register a, Register b) { alu(0x01, d, a, b.code()); }
  void xor_(Register d, Register a, Register b) { alu(0x03, d, a, b.code()); }
  void andn(Register d, Register a, Register b) { alu(0x05, d, a, b.code()); }
  void mul(Register d, Register a, Register b) { alu(0x09, d, a, b.code()); }
  void div(Register d, Register a, Register b) { alu(0x2d, d, a, b.code()); }
  void divu(Register d, Register a, Register b) { alu(0x0d, d, a, b.code()); }
  void addcc(Register d, Register a, Register b) { alu(0x10, d, a, b.code()); }
  void subcc(Register d, Register a, Register b) { alu(0x14, d, a, b.code()); }
  void addi(Register d, Register a, int32_t n) { alu(0x00, d, a, simm13(n)); }
  void subi(Register d, Register a, int32_t n) { alu(0x04, d, a, simm13(n)); }
  void muli(Register d, Register a, int32_t n) { alu(0x09, d, a, simm13(n)); }
  void ori(Register d, Register a, int32_t n) { alu(0x02, d, a, simm13(n)); }
  void andi(Register d, Register a, int32_t n) { alu(0x01, d, a, simm13(n)); }
  void xori(Register d, Register a, int32_t n) { alu(0x03, d, a, simm13(n)); }
  void sll(Register d, Register a, Register b) {
    alu(37, d, a, 0x1000 | b.code());
  }
  void slli(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 64);
    alu(37, d, a, 0x2000 | 0x1000 | shift);
  }
  void sllw(Register d, Register a, Register b) {
    alu(37, d, a, b.code());
    sext_w(d, d);
  }
  void slliw(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 32);
    alu(37, d, a, 0x2000 | shift);
    sext_w(d, d);
  }
  void srl(Register d, Register a, Register b) {
    alu(38, d, a, 0x1000 | b.code());
  }
  void srli(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 64);
    alu(38, d, a, 0x2000 | 0x1000 | shift);
  }
  void srlw(Register d, Register a, Register b) {
    alu(38, d, a, b.code());
    sext_w(d, d);
  }
  void srliw(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 32);
    alu(38, d, a, 0x2000 | shift);
    sext_w(d, d);
  }
  void sra(Register d, Register a, Register b) {
    alu(39, d, a, 0x1000 | b.code());
  }
  void srai(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 64);
    alu(39, d, a, 0x2000 | 0x1000 | shift);
  }
  void sraw(Register d, Register a, Register b) { alu(39, d, a, b.code()); }
  void sraiw(Register d, Register a, uint32_t shift) {
    MOZ_ASSERT(shift < 32);
    alu(39, d, a, 0x2000 | shift);
  }
  void addw(Register d, Register a, Register b) {
    add(d, a, b);
    sext_w(d, d);
  }
  void subw(Register d, Register a, Register b) {
    sub(d, a, b);
    sext_w(d, d);
  }
  void mulw(Register d, Register a, Register b) {
    mul(d, a, b);
    sext_w(d, d);
  }

  void addiw(Register d, Register a, int32_t imm) {
    addi(d, a, imm);
    sext_w(d, d);
  }
  void mv(Register d, Register a) {
    if (d != a) or_(d, zero, a);
  }
  void neg(Register d, Register a) { sub(d, zero, a); }
  void negw(Register d, Register a) { subw(d, zero, a); }
  void not_(Register d, Register a) { xori(d, a, -1); }
  void sext_w(Register d, Register a) { sraiw(d, a, 0); }
  void zext_b(Register d, Register a) { andi(d, a, 255); }
  void SignExtendByte(Register d, Register a) {
    slli(d, a, 56);
    srai(d, d, 56);
  }
  void SignExtendShort(Register d, Register a) {
    slli(d, a, 48);
    srai(d, d, 48);
  }
  void SignExtendWord(Register d, Register a) { sext_w(d, a); }
  void ZeroExtendByte(Register d, Register a) { zext_b(d, a); }
  void ZeroExtendShort(Register d, Register a) {
    slli(d, a, 48);
    srli(d, d, 48);
  }
  void ZeroExtendWord(Register d, Register a) { alu(38, d, a, 0x2000); }
  void divw(Register d, Register a, Register b);
  void divuw(Register d, Register a, Register b);
  void rem(Register d, Register a, Register b);
  void remu(Register d, Register a, Register b);
  void remw(Register d, Register a, Register b);
  void remuw(Register d, Register a, Register b);
  void mulh(Register d, Register a, Register b);
  void mulhu(Register d, Register a, Register b);

  void slt(Register d, Register a, Register b) {
    compareSet(d, a, b, LessThan);
  }
  void slti(Register d, Register a, int32_t n) {
    compareSetImm(d, a, n, LessThan);
  }
  void sltu(Register d, Register a, Register b) { compareSet(d, a, b, Below); }
  void sltiu(Register d, Register a, int32_t n) {
    compareSetImm(d, a, n, Below);
  }
  void seqz(Register d, Register a) { compareSet(d, a, zero, Equal); }
  void snez(Register d, Register a) { compareSet(d, a, zero, NotEqual); }
  void sltz(Register d, Register a) { compareSet(d, a, zero, LessThan); }
  void sgtz(Register d, Register a) { compareSet(d, a, zero, GreaterThan); }
  BufferOffset lb(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 9, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset lbu(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 1, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset lh(Register r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 10, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset lhu(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 2, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset lw(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 8, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset lwu(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 0, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset ld(Register r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 11, r.code(), base.code(), simm13(disp)));
    if (r == StackPointer) syncStack();
    return off;
  }
  BufferOffset sb(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 5, r.code(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset sh(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 6, r.code(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset sw(Register r, Register base, int32_t disp) {
    BufferOffset off = emit(format3(3, 4, r.code(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset sd(Register r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 14, r.code(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset flw(FloatRegister r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 32, r.encoding(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset fld(FloatRegister r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 35, r.encoding(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset fsw(FloatRegister r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 36, r.encoding(), base.code(), simm13(disp)));
    return off;
  }
  BufferOffset fsd(FloatRegister r, Register base, int32_t disp) {
    BufferOffset off =
        emit(format3(3, 39, r.encoding(), base.code(), simm13(disp)));
    return off;
  }

  void fpOp(uint32_t opf, FloatRegister d, FloatRegister a, FloatRegister b) {
    emit(0x81a00000 | (uint32_t(d.encoding()) << 25) |
         (uint32_t(a.encoding()) << 14) | (opf << 5) | b.encoding());
  }
  void fpCompare(FloatRegister a, FloatRegister b, bool single) {
    emit(0x81a80000 | (uint32_t(a.encoding()) << 14) |
         ((single ? 0x51 : 0x52) << 5) | b.encoding());
    nop();
  }

  void fadd_d(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x42, d, a, b);
  }
  void fadd_s(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x41, d, a, b);
  }
  void fsub_d(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x46, d, a, b);
  }
  void fsub_s(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x45, d, a, b);
  }
  void fmul_d(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x4a, d, a, b);
  }
  void fmul_s(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x49, d, a, b);
  }
  void fdiv_d(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x4e, d, a, b);
  }
  void fdiv_s(FloatRegister d, FloatRegister a, FloatRegister b) {
    fpOp(0x4d, d, a, b);
  }
  void fmv_d(FloatRegister d, FloatRegister a) { fpOp(0x2, d, fa0, a); }
  void fmv_s(FloatRegister d, FloatRegister a) { fpOp(0x1, d, fa0, a); }
  void fabs_d(FloatRegister d, FloatRegister a) { fpOp(0xa, d, fa0, a); }
  void fabs_s(FloatRegister d, FloatRegister a) { fpOp(0x9, d, fa0, a); }
  void fneg_d(FloatRegister d, FloatRegister a) { fpOp(0x6, d, fa0, a); }
  void fneg_s(FloatRegister d, FloatRegister a) { fpOp(0x5, d, fa0, a); }
  void fsqrt_d(FloatRegister d, FloatRegister a) { fpOp(0x2a, d, fa0, a); }
  void fsqrt_s(FloatRegister d, FloatRegister a) { fpOp(0x29, d, fa0, a); }
  void feq_d(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleEqual, false);
  }
  void feq_s(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleEqual, true);
  }
  void flt_d(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleLessThan, false);
  }
  void flt_s(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleLessThan, true);
  }
  void fle_d(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleLessThanOrEqual, false);
  }
  void fle_s(Register d, FloatRegister a, FloatRegister b) {
    compareFloatSet(d, a, b, DoubleLessThanOrEqual, true);
  }

  void fmv_d_x(FloatRegister d, Register a);
  void fmv_w_x(FloatRegister d, Register a);
  void fmv_x_d(Register d, FloatRegister a);
  void fmv_x_w(Register d, FloatRegister a);
  void fcvt_d_s(FloatRegister d, FloatRegister a) { fpOp(0xc9, d, fa0, a); }
  void fcvt_s_d(FloatRegister d, FloatRegister a) { fpOp(0xc6, d, fa0, a); }
  void convertInteger(FloatRegister d, Register a, bool single, bool wide,
                      bool uns);
  void convertFloating(Register d, FloatRegister a, bool single, bool wide,
                       bool uns, FPURoundingMode mode,
                       Register status = InvalidReg, bool exact = false);
  void convertFloatingExactInt32(FloatRegister src, Register dest,
                                 Register scratch, Label* fail, bool single,
                                 bool negativeZeroCheck);
  void roundFloating(FloatRegister, FloatRegister, bool, FPURoundingMode);

  void fcvt_d_w(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, false, false, false);
  }
  void fcvt_w_d(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, false, false, false, mode);
  }
  void fcvt_d_wu(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, false, false, true);
  }
  void fcvt_wu_d(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, false, false, true, mode);
  }
  void fcvt_d_l(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, false, true, false);
  }
  void fcvt_l_d(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, false, true, false, mode);
  }
  void fcvt_d_lu(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, false, true, true);
  }
  void fcvt_lu_d(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, false, true, true, mode);
  }
  void fcvt_s_w(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, true, false, false);
  }
  void fcvt_w_s(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, true, false, false, mode);
  }
  void fcvt_s_wu(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, true, false, true);
  }
  void fcvt_wu_s(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, true, false, true, mode);
  }
  void fcvt_s_l(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, true, true, false);
  }
  void fcvt_l_s(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, true, true, false, mode);
  }
  void fcvt_s_lu(FloatRegister d, Register a, FPURoundingMode = RNE) {
    convertInteger(d, a, true, true, true);
  }
  void fcvt_lu_s(Register d, FloatRegister a, FPURoundingMode mode = RTZ) {
    convertFloating(d, a, true, true, true, mode);
  }
};

class UseScratchRegisterScope {
  GeneralRegisterSet* available_;
  GeneralRegisterSet saved_;

 public:
  explicit UseScratchRegisterScope(Assembler* masm)
      : available_(masm->GetScratchRegisterList()), saved_(*available_) {}
  explicit UseScratchRegisterScope(Assembler& masm)
      : UseScratchRegisterScope(&masm) {}
  ~UseScratchRegisterScope() { *available_ = saved_; }
  Register Acquire() {
    MOZ_RELEASE_ASSERT(!available_->empty());
    Register reg = Register::FromCode(Register::FirstBit(available_->bits()));
    Acquire(reg);
    return reg;
  }
  void Acquire(Register reg) {
    MOZ_ASSERT(available_->hasRegisterIndex(reg));
    available_->takeRegisterIndex(reg);
  }
  void Release(Register reg) {
    MOZ_ASSERT(!available_->hasRegisterIndex(reg));
    available_->addRegisterIndex(reg);
  }
  bool hasAvailable() const { return !available_->empty(); }
  uint32_t countAvailable() const { return available_->size(); }
};

class Operand {
  Register reg_;
  int64_t imm_ = 0;

 public:
  explicit Operand(Register reg) : reg_(reg) {}
  explicit Operand(int64_t imm) : imm_(imm) {}
  bool is_reg() const { return reg_ != InvalidReg; }
  bool is_imm() const { return !is_reg(); }
  int64_t immediate() const {
    MOZ_ASSERT(is_imm());
    return imm_;
  }
  Register rm() const {
    MOZ_ASSERT(is_reg());
    return reg_;
  }
};

constexpr uint32_t NumIntArgRegs = 6;
constexpr uint32_t NumFloatArgRegs = 16;
inline bool GetIntArgReg(uint32_t index, Register* out) {
  if (index >= NumIntArgRegs) return false;
  *out = Register::FromCode(o0.code() + index);
  return true;
}
inline bool GetFloatArgReg(uint32_t index, FloatRegister* out) {
  if (index >= NumFloatArgRegs) return false;
  *out = FloatRegister::FromCode(FloatRegisters::TotalSingle + index);
  return true;
}
inline bool GetTempRegForIntArg(uint32_t ints, uint32_t fps, Register* out) {
  uint32_t index = ints + fps;
  if (GetIntArgReg(index, out)) return true;
  index -= NumIntArgRegs;
  if (index >= NumCallTempNonArgRegs) return false;
  *out = CallTempNonArgRegs[index];
  return true;
}
}  // namespace js::jit
#endif  // jit_sparc64_Assembler_sparc64_h
