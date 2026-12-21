/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/V9MoveEmitter.h"

#include "jit/MoveResolver.h"
#include "jit/sparc64/ABI-sparc64.h"

namespace js::jit::sparc64 {

namespace {

struct Address {
  Register base;
  int32_t offset;
};

class ParallelMoves {
  MacroAssembler& masm;
  int32_t adjustment;

  bool address(const MoveOperand& op, Address& addr) const {
    addr.base = op.base().encoding();
    int64_t offset = op.disp();
    if (addr.base == sp || addr.base == fp) {
      offset += MacroAssembler::StackBias;
    }
    if (addr.base == sp) {
      offset += adjustment;
    }
    if (addr.base == g1 || offset < -4096 || offset > 4095) {
      return false;
    }
    addr.offset = int32_t(offset);
    return true;
  }

  static FloatRegister fpReg(const MoveOperand& op) {
    return FloatRegister(op.floatReg().encoding());
  }

  bool move(const MoveOperand& from, const MoveOperand& to, MoveOp::Type type) {
    if (type == MoveOp::SIMD128 || to.isEffectiveAddress()) {
      return false;
    }
    Address src{}, dst{};
    if ((from.isMemoryOrEffectiveAddress() && !address(from, src)) ||
        (to.isMemory() && !address(to, dst))) {
      return false;
    }
    bool single = type == MoveOp::FLOAT32;
    bool narrow = single || type == MoveOp::INT32;
    if (from.isFloatReg()) {
      if (to.isFloatReg()) {
        if (single) {
          masm.fmovs(fpReg(from), fpReg(to));
        } else {
          masm.fmovd(fpReg(from), fpReg(to));
        }
      } else if (to.isMemory()) {
        if (single) {
          masm.stf(fpReg(from), dst.base, dst.offset);
        } else {
          masm.stdf(fpReg(from), dst.base, dst.offset);
        }
      } else {
        return false;
      }
      return true;
    }
    if (to.isFloatReg()) {
      if (!from.isMemory()) {
        return false;
      }
      if (single) {
        masm.ldf(src.base, src.offset, fpReg(to));
      } else {
        masm.ldd(src.base, src.offset, fpReg(to));
      }
      return true;
    }
    Register out = to.isGeneralReg() ? to.reg().encoding() : g1;
    if (out == sp || (out == g1 && !to.isMemory())) {
      return false;
    }
    if (from.isGeneralReg()) {
      Register in = from.reg().encoding();
      if (in == g1) {
        return false;
      }
      if (in == sp || in == fp) {
        masm.addcc(in, MacroAssembler::StackBias + (in == sp ? adjustment : 0),
                   out);
      } else if (narrow) {
        masm.sra(in, g0, out);
      } else {
        masm.move(in, out);
      }
    } else if (from.isEffectiveAddress()) {
      masm.addcc(src.base, src.offset, out);
    } else if (narrow) {
      masm.ldsw(src.base, src.offset, out);
    } else {
      masm.ldx(src.base, src.offset, out);
    }
    if (to.isMemory()) {
      if (narrow) {
        masm.stw(out, dst.base, dst.offset);
      } else {
        masm.stx(out, dst.base, dst.offset);
      }
    }
    return true;
  }

  MoveOperand saved(uint32_t slot) const {
    return MoveOperand(js::jit::Register(sp),
                       176 + int32_t(slot) * 8 - adjustment);
  }

 public:
  ParallelMoves(MacroAssembler& masm, int32_t adjustment)
      : masm(masm), adjustment(adjustment) {}

  bool emit(const MoveOp& op) {
    if (op.isCycleBegin() &&
        !move(op.to(), saved(op.cycleBeginSlot()), op.endCycleType())) {
      return false;
    }
    if (op.isCycleEnd()) {
      return move(saved(op.cycleEndSlot()), op.to(), op.type());
    }
    return move(op.from(), op.to(), op.type());
  }
};

}  // namespace

bool MoveEmitter::call(uintptr_t target,
                       std::initializer_list<CallInput> args) {
  if (args.size() > 32) {
    return false;
  }
  ABIArgGenerator gen(ABIKind::System);
  ABIArg locations[32];
  unsigned i = 0;
  for (auto arg : args) {
    if ((arg.kind == Kind::Word && arg.src == sp) ||
        (arg.kind == Kind::Double && (arg.src & 1)) || arg.src >= 32) {
      return false;
    }
    MIRType type = arg.kind == Kind::Word     ? MIRType::Pointer
                   : arg.kind == Kind::Double ? MIRType::Double
                                              : MIRType::Float32;
    locations[i++] = gen.next(type);
  }
  int32_t extra =
      (gen.stackBytesConsumedSoFar() - ABIArgGenerator::MinimumFrame + 15) &
      ~15;
  if (extra) {
    masm.addcc(sp, -extra, sp);
  }
  // Save all displaced inputs before changing any register. The C ABI
  // already reserves these homes, including the low word for a float.
  for (bool reload : {false, true}) {
    i = 0;
    for (auto arg : args) {
      const auto& loc = locations[i];
      int32_t offset = MacroAssembler::StackBias + ABIArgGenerator::Home(i++) +
                       (arg.kind == Kind::Single ? 4 : 0);
      if (loc.argInRegister()) {
        unsigned dest = arg.kind == Kind::Word ? unsigned(loc.gpr().encoding())
                                               : loc.fpu().encoding();
        if (arg.src == dest) {
          continue;
        }
      } else {
        MOZ_ASSERT(offset == int32_t(MacroAssembler::StackBias +
                                     loc.offsetFromArgBase()));
        if (reload) {
          continue;
        }
      }
      switch (arg.kind) {
        case Kind::Word:
          if (reload) {
            masm.ldx(sp, offset, loc.gpr().encoding());
          } else {
            masm.stx(Register(arg.src), sp, offset);
          }
          break;
        case Kind::Single:
          if (reload) {
            masm.ldf(sp, offset, FloatRegister(loc.fpu().encoding()));
          } else {
            masm.stf(FloatRegister(arg.src), sp, offset);
          }
          break;
        case Kind::Double:
          if (reload) {
            masm.ldd(sp, offset, FloatRegister(loc.fpu().encoding()));
          } else {
            masm.stdf(FloatRegister(arg.src), sp, offset);
          }
          break;
      }
    }
  }
  masm.callWithPatch(target);
  if (extra) {
    masm.addcc(sp, extra, sp);
  }
  return true;
}

bool MoveEmitter::emit(const MoveResolver& moves) {
  if (moves.numCycles() > 128) {
    return false;
  }
  int32_t bytes =
      moves.numCycles() ? (176 + moves.numCycles() * 8 + 15) & ~15 : 0;
  if (bytes) {
    masm.addcc(sp, -bytes, sp);
  }
  ParallelMoves emitter(masm, bytes);
  for (size_t i = 0; i < moves.numMoves(); i++) {
    if (!emitter.emit(moves.getMove(i))) {
      return false;
    }
  }
  if (bytes) {
    masm.addcc(sp, bytes, sp);
  }
  return true;
}

}  // namespace js::jit::sparc64
