/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/LoopCompiler-sparc64.h"

#include <bit>

#include "jit/CacheIR.h"
#include "jit/ProcessExecutableMemory.h"
#include "jit/sparc64/CacheIR-sparc64.h"
#include "jit/sparc64/V9MacroAssembler.h"
#include "jit/sparc64/V9MoveEmitter.h"
#include "js/String.h"
#include "util/PortableMath.h"
#include "vm/ArrayObject.h"
#include "vm/BytecodeUtil.h"
#include "vm/JSScript.h"
#include "vm/NativeObject.h"

#include "vm/JSScript-inl.h"
#include "vm/TypedArrayObject-inl.h"

namespace js::jit::sparc64 {

namespace {

// The native frame has no GC edges and makes no calls. Keep all writes in
// registers until the backedge or Return so any guard can restart this
// iteration.
class LoopCompiler {
  static constexpr unsigned MaxDepth = 6;
  static constexpr unsigned MaxWrites = 8;
  static constexpr Register Locals = i0;
  static constexpr Register Args = i1;
  // The third argument is a loop budget or a pointer to the return slot.
  static constexpr Register Budget = i2;
  static constexpr Register Result = i2;
  static constexpr Register Slots = i3;
  static constexpr Register Temp = i4;
  static constexpr Register Tag = i5;

  struct Write {
    Register base;
    int32_t offset;
    bool isDouble;
  };

  MacroAssembler masm;
  Label loop, exit;
  Write writes[MaxWrites];
  const GetPropCache& properties;
  bool& hasProperties;
  const Value* locals;
  const Value* args;
  bool doubles[MaxDepth] = {};
  // Methods normally copy the receiver into a hidden .this local.
  uint32_t thisLocal = UINT32_MAX;
  unsigned numWrites = 0;
  unsigned depth = 0;

  Register top(unsigned fromTop = 0) const {
    MOZ_ASSERT(depth > fromTop);
    return Register(o0 + depth - 1 - fromTop);
  }

  static FloatRegister fpReg(unsigned slot) { return FloatRegister(2 * slot); }

  FloatRegister asDouble(unsigned slot) {
    FloatRegister dest = fpReg(slot);
    if (!doubles[slot]) {
      masm.convertInt32ToDouble(Register(o0 + slot), dest);
      doubles[slot] = true;
    }
    return dest;
  }

  unsigned lookup(Register base, int32_t offset) const {
    for (unsigned i = 0; i < numWrites; i++) {
      if (writes[i].base == base && writes[i].offset == offset) {
        return i;
      }
    }
    return numWrites;
  }

  bool slot(Register base, uint32_t index, bool store) {
    if (index >= 4096 / sizeof(Value)) {
      return false;
    }
    int32_t offset = index * sizeof(Value);
    unsigned i = lookup(base, offset);
    if (store) {
      if (!depth || i == MaxWrites) {
        return false;
      }
      if (i == numWrites) {
        numWrites++;
      }
      writes[i] = {base, offset, doubles[depth - 1]};
      if (writes[i].isDouble) {
        masm.fmovd(fpReg(depth - 1), fpReg(MaxDepth + i));
      } else {
        masm.move(top(), Register(l0 + i));
      }
      return true;
    }
    if (depth == MaxDepth) {
      return false;
    }
    depth++;
    if (i < numWrites) {
      doubles[depth - 1] = writes[i].isDouble;
      if (writes[i].isDouble) {
        masm.fmovd(fpReg(MaxDepth + i), fpReg(depth - 1));
      } else {
        masm.move(Register(l0 + i), top());
      }
    } else if ((base == Locals ? locals : args)[index].isDouble()) {
      doubles[depth - 1] = true;
      masm.lduw(base, offset, Temp);
      masm.move32(int32_t(JSVAL_SHIFTED_TAG_MAX_DOUBLE >> 32), o7);
      masm.subcc(Temp, o7, g0);
      masm.branch(Condition::Above, exit);
      masm.ldd(base, offset, fpReg(depth - 1));
    } else {
      doubles[depth - 1] = false;
      masm.lduw(base, offset, Temp);
      masm.subcc(Temp, Tag, g0);
      masm.branch(Condition::NotEqual, exit);
      masm.ldsw(base, offset + MacroAssembler::PayloadOffset, top());
    }
    return true;
  }

  bool constant(int32_t value) {
    if (depth == MaxDepth) {
      return false;
    }
    doubles[depth++] = false;
    masm.move32(value, top());
    return true;
  }

  bool callNumberMod(FloatRegister a, FloatRegister b) {
    // All FP registers and the operand stack in %o0-%o5 are volatile.
    unsigned live = depth - 1;
    unsigned spills = live;
    for (unsigned i = 0; i < numWrites; i++) {
      spills += writes[i].isDouble;
    }
    int32_t bytes = (spills * 8 + 15) & ~15;
    auto saveOrRestore = [&](bool save) {
      int32_t offset = MacroAssembler::ScratchSlot;
      for (unsigned i = 0; i < live + numWrites; i++) {
        if (i >= live && !writes[i - live].isDouble) {
          continue;
        }
        if (i < live && !doubles[i]) {
          Register reg = Register(o0 + i);
          if (save) {
            masm.stx(reg, sp, offset);
          } else {
            masm.ldx(sp, offset, reg);
          }
        } else {
          FloatRegister reg = fpReg(i < live ? i : MaxDepth + i - live);
          if (save) {
            masm.stdf(reg, sp, offset);
          } else {
            masm.ldd(sp, offset, reg);
          }
        }
        offset += 8;
      }
    };
    if (bytes) {
      masm.addcc(sp, -bytes, sp);
      saveOrRestore(true);
    }
    MoveEmitter moves(masm);
    if (!moves.call(uintptr_t(NumberMod), {CallInput(a), CallInput(b)})) {
      return false;
    }
    if (a != FloatRegister::f0) {
      masm.fmovd(FloatRegister::f0, a);
    }
    if (bytes) {
      saveOrRestore(false);
      masm.addcc(sp, bytes, sp);
    }
    return true;
  }

  bool doubleBinary(JSOp op) {
    FloatRegister a = asDouble(depth - 2);
    FloatRegister b = asDouble(depth - 1);
    depth--;
    switch (op) {
      case JSOp::Add:
        masm.faddd(a, b, a);
        break;
      case JSOp::Sub:
        masm.fsubd(a, b, a);
        break;
      case JSOp::Mul:
        masm.fmuld(a, b, a);
        break;
      case JSOp::Div:
        masm.fdivd(a, b, a);
        break;
      case JSOp::Mod:
        if (!callNumberMod(a, b)) {
          return false;
        }
        break;
      default:
        return false;
    }
    // SPARC hardware NaNs are not necessarily safe boxed Values.
    masm.fcmpd(a, a);
    masm.branch(FCondition::Unordered, exit);
    return true;
  }

  bool binary(JSOp op) {
    if (depth < 2) {
      return false;
    }
    if (doubles[depth - 1] || doubles[depth - 2] || op == JSOp::Div) {
      return doubleBinary(op);
    }
    Register a = top(1);
    Register b = top();
    depth--;
    switch (op) {
      case JSOp::Add:
        masm.addcc(a, b, a);
        masm.branch(Condition::Overflow, exit);
        break;
      case JSOp::Sub:
        masm.subcc(a, b, a);
        masm.branch(Condition::Overflow, exit);
        break;
      case JSOp::Mul:
        masm.sra(a, g0, a);
        masm.sra(b, g0, b);
        masm.mulx(a, b, Temp);
        masm.sra(Temp, g0, a);
        masm.subcc(a, Temp, g0);
        masm.branch(Condition::NotEqual, exit, CC::Xcc);
        // Zero could be -0. Let the interpreter decide.
        masm.subcc(a, g0, g0);
        masm.branch(Condition::Equal, exit);
        break;
      case JSOp::Mod: {
        masm.sra(a, g0, a);
        masm.sra(b, g0, b);
        masm.subcc(b, g0, g0);
        masm.branch(Condition::Equal, exit);
        masm.sdivx(a, b, Temp);
        masm.mulx(Temp, b, Temp);
        masm.subcc(a, Temp, Temp);
        Label nonzero;
        masm.branch(Condition::NotEqual, nonzero);
        masm.subcc(a, g0, g0);
        masm.branch(Condition::Negative, exit);
        masm.bind(nonzero);
        masm.move(Temp, a);
        break;
      }
      case JSOp::BitAnd:
        masm.andr(a, b, a);
        break;
      case JSOp::BitOr:
        masm.orr(a, b, a);
        break;
      case JSOp::BitXor:
        masm.xorr(a, b, a);
        break;
      case JSOp::Lsh:
        masm.sll(a, b, a);
        break;
      case JSOp::Rsh:
        masm.sra(a, b, a);
        break;
      case JSOp::Ursh:
        masm.srl(a, b, a);
        masm.subcc(a, g0, g0);
        masm.branch(Condition::Negative, exit);
        break;
      default:
        return false;
    }
    return true;
  }

  static Condition condition(JSOp op) {
    switch (op) {
      case JSOp::Lt:
        return Condition::Less;
      case JSOp::Le:
        return Condition::LessEqual;
      case JSOp::Gt:
        return Condition::Greater;
      case JSOp::Ge:
        return Condition::GreaterEqual;
      case JSOp::StrictEq:
      case JSOp::Eq:
        return Condition::Equal;
      case JSOp::StrictNe:
      case JSOp::Ne:
        return Condition::NotEqual;
      default:
        MOZ_CRASH("Not an integer comparison");
    }
  }

  bool compare(jsbytecode* pc, Condition cond) {
    if (!doubles[depth - 1] && !doubles[depth - 2]) {
      masm.subcc(top(1), top(), g0);
      return guard(pc, cond);
    }
    if (JSOp(*pc) == JSOp::JumpIfFalse) {
      cond = Condition(uint32_t(cond) ^ 8);
    } else if (JSOp(*pc) != JSOp::JumpIfTrue) {
      return false;
    }
    FloatRegister lhs = asDouble(depth - 2);
    FloatRegister rhs = asDouble(depth - 1);
    masm.fcmpd(lhs, rhs);
    masm.branch(FCondition::Unordered, exit);
    switch (cond) {
      case Condition::Equal:
        masm.branch(FCondition::Equal, exit);
        break;
      case Condition::NotEqual:
        masm.branch(FCondition::NotEqual, exit);
        break;
      case Condition::Less:
        masm.branch(FCondition::Less, exit);
        break;
      case Condition::LessEqual:
        masm.branch(FCondition::LessEqual, exit);
        break;
      case Condition::Greater:
        masm.branch(FCondition::Greater, exit);
        break;
      case Condition::GreaterEqual:
        masm.branch(FCondition::GreaterEqual, exit);
        break;
      default:
        MOZ_CRASH("Not an ordered comparison");
    }
    return true;
  }

  bool guard(jsbytecode* pc, Condition cond) {
    if (JSOp(*pc) == JSOp::JumpIfFalse) {
      cond = Condition(uint32_t(cond) ^ 8);
    } else if (JSOp(*pc) != JSOp::JumpIfTrue) {
      return false;
    }
    masm.branch(cond, exit);
    return true;
  }

  bool loadObject(Register base, int32_t index) {
    int32_t offset = index * int32_t(sizeof(Value));
    if (depth == MaxDepth || !Assembler::IsSimm13(offset) ||
        lookup(base, offset) < numWrites) {
      return false;
    }
    doubles[depth++] = false;
    Register obj = top();
    masm.ldx(base, offset, obj);
    masm.srlx(obj, JSVAL_TAG_SHIFT, Temp);
    masm.move32(JSVAL_TAG_OBJECT, o7);
    masm.subcc(Temp, o7, g0);
    masm.branch(Condition::NotEqual, exit);
    masm.sllx(obj, 64 - JSVAL_TAG_SHIFT, obj);
    masm.srlx(obj, 64 - JSVAL_TAG_SHIFT, obj);

    return true;
  }

  void guardClass(Register obj, const JSClass* clasp) {
    // Only embed static class pointers. Reload the shape after every GC.
    masm.movePtrWithPatch(uintptr_t(clasp), Temp, o7);
    masm.ldx(obj, offsetof(JS::shadow::Object, shape), o7);
    masm.ldx(o7, Shape::offsetOfBaseShape(), o7);
    masm.ldx(o7, BaseShape::offsetOfClasp(), o7);
    masm.subcc(Temp, o7, g0);
    masm.branch(Condition::NotEqual, exit, CC::Xcc);
  }

  bool loadProperty(JSScript* script, jsbytecode* pc, Register base,
                    int32_t index) {
    if (!loadObject(base, index)) {
      return false;
    }
    Register obj = top();
    const Value& value = (base == Locals ? locals : args)[index];
    if (value.isObject() && value.toObject().is<ArrayObject>() &&
        JS_LinearStringEqualsLiteral(script->getName(pc), "length")) {
      guardClass(obj, &ArrayObject::class_);
      masm.ldx(obj, NativeObject::offsetOfElements(), obj);
      masm.lduw(obj, ObjectElements::offsetOfLength(), obj);
      masm.subcc(obj, g0, g0);
      masm.branch(Condition::Negative, exit);
      return true;
    }
    unsigned slot;
    bool dynamic;
    if (!properties.lookup(script, pc, &slot, &dynamic)) {
      return false;
    }
    hasProperties = true;
    using Slot = GetPropCache::Slot;
    int32_t data = slot * sizeof(Slot);
    masm.ldx(obj, offsetof(JS::shadow::Object, shape), Temp);
    masm.ldx(Slots, data + offsetof(Slot, shape), o7);
    masm.subcc(Temp, o7, g0);
    masm.branch(Condition::NotEqual, exit, CC::Xcc);
    if (dynamic) {
      masm.ldx(obj, NativeObject::offsetOfSlots(), obj);
    }
    masm.lduw(Slots, data + offsetof(Slot, offset) + StubField::RawInt32Offset,
              Temp);
    masm.ldx(obj, Temp, obj);
    masm.srlx32(obj, Temp);
    masm.subcc(Temp, Tag, g0);
    masm.branch(Condition::NotEqual, exit);
    return true;
  }

  bool loadElement(Register base, uint32_t arrayIndex, jsbytecode* key) {
    if (!loadObject(base, arrayIndex)) {
      return false;
    }
    const Value& value = (base == Locals ? locals : args)[arrayIndex];
    if (!value.isObject()) {
      return false;
    }
    JSObject& sample = value.toObject();
    bool dense = sample.is<ArrayObject>();
    if (!dense && !sample.is<FixedLengthTypedArrayObject>()) {
      return false;
    }
    Register obj = top();
    guardClass(obj, sample.getClass());
    bool local = JSOp(*key) == JSOp::GetLocal;
    uint32_t index = local ? GET_LOCALNO(key) : GET_ARGNO(key);
    if ((local && index == thisLocal) ||
        !slot(local ? Locals : Args, index, false) || doubles[depth - 1]) {
      return false;
    }
    Register subscript = top();
    depth--;
    // Reject negative indices even for views with more than 2^31 elements.
    masm.sra(subscript, g0, subscript);
    if (dense) {
      masm.ldx(obj, NativeObject::offsetOfElements(), obj);
      masm.lduw(obj, ObjectElements::offsetOfInitializedLength(), Temp);
    } else {
      masm.ldx(obj, TypedArrayObject::lengthOffset(), Temp);
    }
    masm.subcc(subscript, Temp, g0);
    masm.branch(Condition::AboveEqual, exit, CC::Xcc);
    if (dense) {
      masm.sllx(subscript, 3, subscript);
      masm.ldx(obj, subscript, obj);
      // A dense hole requires a prototype lookup.
      masm.srlx32(obj, Temp);
      masm.subcc(Temp, Tag, g0);
      masm.branch(Condition::NotEqual, exit);
      return true;
    }
    Scalar::Type type = sample.as<TypedArrayObject>().type();
    masm.ldx(obj, TypedArrayObject::dataOffset(), obj);
    masm.sllx(subscript, std::bit_width(Scalar::byteSize(type)) - 1, subscript);
    masm.addcc(obj, subscript, obj);
    switch (type) {
      case Scalar::Int8:
        masm.ldsb(obj, 0, obj);
        break;
      case Scalar::Uint8:
      case Scalar::Uint8Clamped:
        masm.ldub(obj, 0, obj);
        break;
      case Scalar::Int16:
        masm.ldsh(obj, 0, obj);
        break;
      case Scalar::Uint16:
        masm.lduh(obj, 0, obj);
        break;
      case Scalar::Int32:
        masm.ldsw(obj, 0, obj);
        break;
      case Scalar::Uint32:
        masm.lduw(obj, 0, obj);
        masm.subcc(obj, g0, g0);
        masm.branch(Condition::Negative, exit);
        break;
      case Scalar::Float32:
      case Scalar::Float64: {
        FloatRegister dest = fpReg(depth - 1);
        doubles[depth - 1] = true;
        if (type == Scalar::Float32) {
          masm.ldf(obj, 0, dest);
          masm.fstod(dest, dest);
        } else {
          masm.ldd(obj, 0, dest);
        }
        masm.fcmpd(dest, dest);
        masm.branch(FCondition::Unordered, exit);
        break;
      }
      default:
        return false;
    }
    return true;
  }

  bool emitOp(JSScript* script, jsbytecode*& pc) {
    JSOp op = JSOp(*pc);
    if (op == JSOp::GetLocal || op == JSOp::GetArg ||
        op == JSOp::FunctionThis) {
      jsbytecode* next = GetNextPc(pc);
      if (op != JSOp::FunctionThis && next < script->codeEnd() &&
          (JSOp(*next) == JSOp::GetLocal || JSOp(*next) == JSOp::GetArg) &&
          GetNextPc(next) < script->codeEnd() &&
          JSOp(*GetNextPc(next)) == JSOp::GetElem) {
        if ((op == JSOp::GetArg || JSOp(*next) == JSOp::GetArg) &&
            (!script->isFunction() || script->argsObjAliasesFormals())) {
          return false;
        }
        bool local = op == JSOp::GetLocal;
        auto index = local ? GET_LOCALNO(pc) : GET_ARGNO(pc);
        if (local && index == thisLocal) {
          return false;
        }
        pc = GetNextPc(next);
        return loadElement(local ? Locals : Args, index, next);
      }
      if (next < script->codeEnd() && JSOp(*next) == JSOp::GetProp) {
        if (op == JSOp::FunctionThis) {
          // argv[-1] is this. The object guard excludes all boxing and
          // non-strict global substitution performed by GetFunctionThis.
          pc = next;
          return args && loadProperty(script, pc, Args, -1);
        }
        if (op == JSOp::GetArg &&
            (!script->isFunction() || script->argsObjAliasesFormals())) {
          return false;
        }
        bool local = op == JSOp::GetLocal;
        auto index = local ? GET_LOCALNO(pc) : GET_ARGNO(pc);
        pc = next;
        if (local && index == thisLocal) {
          return loadProperty(script, pc, Args, -1);
        }
        return loadProperty(script, pc, local ? Locals : Args, index);
      }
    }
    switch (op) {
      case JSOp::JumpTarget:
      case JSOp::Lineno:
      case JSOp::Nop:
      case JSOp::NopIsAssignOp:
        return true;
      case JSOp::Zero:
        return constant(0);
      case JSOp::One:
        return constant(1);
      case JSOp::Int8:
        return constant(GET_INT8(pc));
      case JSOp::Uint16:
        return constant(GET_UINT16(pc));
      case JSOp::Uint24:
        return constant(GET_UINT24(pc));
      case JSOp::Int32:
        return constant(GET_INT32(pc));
      case JSOp::Double:
        if (depth == MaxDepth || !GET_INLINE_VALUE(pc).isDouble()) {
          return false;
        }
        masm.movePtrWithPatch(GET_INLINE_VALUE(pc).asRawBits(), Temp, o7);
        masm.moveToDouble(Temp, fpReg(depth));
        doubles[depth++] = true;
        return true;
      case JSOp::GetLocal:
      case JSOp::SetLocal:
      case JSOp::InitLexical:
        return GET_LOCALNO(pc) != thisLocal &&
               slot(Locals, GET_LOCALNO(pc), op != JSOp::GetLocal);
      case JSOp::GetArg:
      case JSOp::SetArg:
        return script->isFunction() && !script->argsObjAliasesFormals() &&
               slot(Args, GET_ARGNO(pc), op == JSOp::SetArg);
      case JSOp::Pop:
        if (!depth) {
          return false;
        }
        depth--;
        return true;
      case JSOp::Dup:
        if (!depth || depth == MaxDepth) {
          return false;
        }
        doubles[depth] = doubles[depth - 1];
        depth++;
        if (doubles[depth - 1]) {
          masm.fmovd(fpReg(depth - 2), fpReg(depth - 1));
        } else {
          masm.move(top(1), top());
        }
        return true;
      case JSOp::Pos:
      case JSOp::CheckLexical:
      case JSOp::ToNumeric:
        return depth > 0;
      case JSOp::BitNot:
        if (!depth || doubles[depth - 1]) {
          return false;
        }
        masm.bitNot(top(), top());
        return true;
      case JSOp::Inc:
      case JSOp::Dec:
        if (!depth || doubles[depth - 1]) {
          return false;
        }
        masm.addcc(top(), op == JSOp::Inc ? 1 : -1, top());
        masm.branch(Condition::Overflow, exit);
        return true;
      case JSOp::Lt:
      case JSOp::Le:
      case JSOp::Gt:
      case JSOp::Ge:
      case JSOp::Eq:
      case JSOp::Ne:
      case JSOp::StrictEq:
      case JSOp::StrictNe:
        if (depth < 2) {
          return false;
        }
        pc = GetNextPc(pc);
        if (pc >= script->codeEnd() || !compare(pc, condition(op))) {
          return false;
        }
        depth -= 2;
        return true;
      case JSOp::JumpIfFalse:
      case JSOp::JumpIfTrue:
        if (!depth) {
          return false;
        }
        if (doubles[depth - 1]) {
          masm.zeroDouble(FloatRegister::f30);
          masm.fcmpd(fpReg(--depth), FloatRegister::f30);
          masm.branch(FCondition::Unordered, exit);
          masm.branch(
              op == JSOp::JumpIfTrue ? FCondition::NotEqual : FCondition::Equal,
              exit);
          return true;
        }
        masm.subcc(top(), g0, g0);
        depth--;
        return guard(pc, Condition::NotEqual);
      default:
        return binary(op);
    }
  }

 public:
  LoopCompiler(uint32_t* words, size_t capacity, const Value* locals,
               const Value* args, const GetPropCache& properties,
               bool& hasProperties)
      : masm(words, capacity),
        properties(properties),
        hasProperties(hasProperties),
        locals(locals),
        args(args) {}

  void storeNumber(Register src, FloatRegister fp, bool isDouble, Register base,
                   int32_t offset) {
    if (isDouble) {
      masm.stdf(fp, base, offset);
    } else {
      masm.srl(src, g0, Temp);
      masm.orr(Temp, o7, Temp);
      masm.stx(Temp, base, offset);
    }
  }

  size_t compile(JSScript* script, jsbytecode* head, bool function,
                 size_t& returnOffset) {
    masm.enterFrame();
    masm.move32(int32_t(JSVAL_SHIFTED_TAG_INT32 >> 32), Tag);
    masm.bind(loop);
    jsbytecode* pc = function ? head : GetNextPc(head);
    if (function && JSOp(*pc) == JSOp::FunctionThis &&
        JSOp(*GetNextPc(pc)) == JSOp::SetLocal) {
      pc = GetNextPc(pc);
      thisLocal = GET_LOCALNO(pc);
      pc = GetNextPc(pc);
      if (JSOp(*pc) != JSOp::Pop || thisLocal >= 4096 / sizeof(Value)) {
        return 0;
      }
      pc = GetNextPc(pc);
      // The receiver is boxed by the interpreter for some primitive
      // inputs. Restrict this path to an already boxed object.
      masm.ldx(Args, -int32_t(sizeof(Value)), Temp);
      masm.srlx(Temp, JSVAL_TAG_SHIFT, Temp);
      masm.move32(JSVAL_TAG_OBJECT, o7);
      masm.subcc(Temp, o7, g0);
      masm.branch(Condition::NotEqual, exit);
    }
    for (unsigned count = 0; count < 128 && pc < script->codeEnd(); count++) {
      if (function ? JSOp(*pc) == JSOp::Return
                   : IsBackedgeForLoopHead(pc, head)) {
        if (depth != (function ? 1u : 0u)) {
          return 0;
        }
        masm.sllx32(Tag, o7);
        for (unsigned i = 0; i < numWrites; i++) {
          storeNumber(Register(l0 + i), fpReg(MaxDepth + i), writes[i].isDouble,
                      writes[i].base, writes[i].offset);
        }
        if (function) {
          if (thisLocal != UINT32_MAX) {
            masm.ldx(Args, -int32_t(sizeof(Value)), Temp);
            masm.stx(Temp, Locals, thisLocal * sizeof(Value));
          }
          returnOffset = script->pcToOffset(pc);
          storeNumber(top(), fpReg(0), doubles[0], Result, 0);
          masm.move32(1, Temp);
          masm.ret(Temp);
          masm.bind(exit);
          masm.ret(g0);
        } else {
          masm.addcc(Budget, -1, Budget);
          masm.branch(Condition::NotEqual, loop);
          masm.bind(exit);
          masm.ret(Budget);
        }
        return masm.complete() ? masm.size() : 0;
      }
      if (!emitOp(script, pc)) {
        return 0;
      }
      pc = GetNextPc(pc);
    }
    return 0;
  }
};

static MOZ_NEVER_INLINE void* CompileRegion(JSScript* script, jsbytecode* head,
                                            bool function, size_t& returnOffset,
                                            const Value* locals,
                                            const Value* args,
                                            const GetPropCache& properties,
                                            bool& hasProperties) {
  uint32_t words[512];
  LoopCompiler compiler(words, 512, locals, args, properties, hasProperties);
  size_t size = compiler.compile(script, head, function, returnOffset);
  if (!size) {
    return nullptr;
  }
  void* code = AllocateExecutableMemory(ExecutableCodePageSize,
                                        ProtectionSetting::Writable,
                                        MemCheckKind::MakeUndefined);
  if (!code) {
    return nullptr;
  }
  memcpy(code, words, size);
  if (!ReprotectRegion(code, size, ProtectionSetting::Executable,
                       MustFlushICache::Yes)) {
    DeallocateExecutableMemory(code, ExecutableCodePageSize);
    return nullptr;
  }
  return code;
}

}  // namespace

void NativeCache::release() {
  if (code_) {
    DeallocateExecutableMemory(code_, ExecutableCodePageSize);
    code_ = nullptr;
  }
}

bool NativeCache::runFunction(JSScript* script, InterpreterRegs& regs,
                              const GetPropCache& properties) {
  if (regs.fp()->isConstructing() || !regs.fp()->hasArgs() ||
      !run(script, regs, properties, true)) {
    return false;
  }
  regs.pc = script->offsetToPC(returnOffset_);
  regs.sp++;
  return true;
}

bool NativeCache::run(JSScript* script, const InterpreterRegs& regs,
                      const GetPropCache& properties, bool function) {
  if (script->isDebuggee() || script->hasScriptCounts() || regs.stackDepth()) {
    return false;
  }
  size_t offset = script->pcToOffset(regs.pc);
  if (script_ != script || offset_ != offset ||
      (hasProperties_ && properties.generation() != generation_)) {
    release();
    script_ = script;
    offset_ = offset;
    warmup_ = 0;
    misses_ = 0;
    hasProperties_ = false;
    retried_ = false;
  }
  Value* locals = regs.spForStackDepth(0) - script->nfixed();
  auto* frame = regs.fp();
  Value* args = frame->hasArgs() ? frame->argv() : nullptr;
  constexpr size_t Threshold = 128;
  if (warmup_ < Threshold && ++warmup_ == Threshold) {
    generation_ = properties.generation();
    code_ = CompileRegion(script, regs.pc, function, returnOffset_, locals,
                          args, properties, hasProperties_);
  }
  if (!code_) {
    return false;
  }

  // Return to the regular backedge interrupt check even for infinite loops.
  constexpr uintptr_t Budget = 4096;
  // Snapshot rooted IC fields after each interrupt. No GC can run in native
  // code.
  GetPropCache::Slot slots[4];
  if (hasProperties_) {
    properties.snapshot(slots);
  }
  using Entry =
      uintptr_t (*)(Value*, Value*, uintptr_t, const GetPropCache::Slot*);
  auto entry = reinterpret_cast<Entry>(code_);
  uintptr_t result =
      entry(locals, args, function ? uintptr_t(regs.sp) : Budget, slots);
  if (function ? result != 0 : result != Budget) {
    misses_ = 0;
    retried_ = false;
    return true;
  }

  // The terminating condition of every loop is a guard miss. Keep the
  // compiled body across isolated exits, including the end of the loop.
  if (++misses_ == 8) {
    release();
    misses_ = 0;
    // Allow one new sample per successful specialization. Do not keep
    // compiling when the body cannot complete a single iteration.
    if (!retried_) {
      retried_ = true;
      hasProperties_ = false;
      warmup_ = Threshold - 1;
    }
  }
  return false;
}

}  // namespace js::jit::sparc64
