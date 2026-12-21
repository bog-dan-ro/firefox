/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/CallIC-sparc64.h"

#include <bit>
#include <cmath>

#include "builtin/DataViewObject.h"
#include "jit/InlinableNatives.h"
#include "jit/ProcessExecutableMemory.h"
#include "jit/sparc64/V9MacroAssembler.h"
#include "js/experimental/JitInfo.h"

#include "vm/JSFunction-inl.h"
#include "vm/JSObject-inl.h"

namespace js::jit::sparc64 {

// The receiver is a fixed, non-shared view. Detaching zeroes its length.
// A misaligned view offset can cancel out a misaligned index.
static void EmitDataView(MacroAssembler& masm, bool store, unsigned bytes) {
  Label miss;
  masm.enterFrame();
  masm.ldx(i0, DataViewObject::lengthOffset(), o0);
  masm.addcc(i1, bytes, o1);
  masm.subcc(o0, o1, g0);
  masm.branch(Condition::Below, miss, CC::Xcc);
  masm.ldx(i0, DataViewObject::dataOffset(), o0);
  masm.addcc(o0, i1, o0);
  masm.andcc(o0, bytes - 1, g0);
  masm.branch(Condition::NotEqual, miss);

  constexpr auto little = ASI::PrimaryLittle;
  if (store) {
    masm.ldx(i2, 0, o1);
    if (bytes == 2) {
      masm.stha(o1, o0, g0, little);
    } else if (bytes == 4) {
      masm.stwa(o1, o0, g0, little);
    } else {
      masm.stxa(o1, o0, g0, little);
    }
  } else {
    if (bytes == 2) {
      masm.lduha(o0, g0, little, o1);
    } else if (bytes == 4) {
      masm.lduwa(o0, g0, little, o1);
    } else {
      masm.ldxa(o0, g0, little, o1);
    }
    masm.stx(o1, i2, 0);
  }
  masm.move32(1, o0);
  masm.ret(o0);
  masm.bind(miss);
  masm.ret(g0);
}

CallCache::~CallCache() {
  if (page_) {
    DeallocateExecutableMemory(page_, ExecutableCodePageSize);
  }
}

bool CallCache::compile() {
  auto* page = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  if (!page) {
    return false;
  }
  MacroAssembler masm(page, ExecutableCodePageSize / sizeof(uint32_t));
  for (unsigned store = 0; store < 2; store++) {
    for (unsigned index = 0; index < 3; index++) {
      stubs_[store][index] =
          reinterpret_cast<Stub>(page + masm.size() / sizeof(uint32_t));
      EmitDataView(masm, store, 2u << index);
    }
  }
  for (unsigned i = 0; i < 3; i++) {
    unary_[i] = reinterpret_cast<Unary>(page + masm.size() / sizeof(uint32_t));
    masm.enterFrame();
    constexpr auto arg = FloatRegister::f0;
    if (i == 0) {
      masm.fabsd(arg, arg);
    } else if (i == 1) {
      masm.fsqrtd(arg, arg);
    } else {
      masm.fdtos(arg, arg);
      masm.fstod(arg, arg);
    }
    masm.ret(g0);
  }
  if (!masm.complete() ||
      !ReprotectRegion(page, masm.size(), ProtectionSetting::Executable,
                       MustFlushICache::Yes)) {
    DeallocateExecutableMemory(page, ExecutableCodePageSize);
    return false;
  }
  page_ = page;
  return true;
}

bool CallCache::ready() {
  constexpr unsigned Threshold = 32;
  return page_ || (hits_ < Threshold && ++hits_ == Threshold && compile());
}

bool CallCache::call(JSFunction* fun, const JS::CallArgs& args) {
  if (args.length() != 1) {
    return callDataView(fun->native(), args);
  }
  if (!args[0].isNumber() || !fun->hasJitInfo() ||
      fun->jitInfo()->type() != JSJitInfo::InlinableNative) {
    return false;
  }
  unsigned index;
  switch (fun->jitInfo()->inlinableNative) {
    case InlinableNative::MathAbs:
      index = 0;
      break;
    case InlinableNative::MathSqrt:
      index = 1;
      break;
    case InlinableNative::MathFRound:
      index = 2;
      break;
    default:
      return false;
  }
  if (!ready()) {
    return false;
  }
  double result = unary_[index](args[0].toNumber());
  args.rval().setNumber(JS::CanonicalizeNaN(result));
  return true;
}

bool CallCache::callDataView(JSNative native, const JS::CallArgs& args) {
  if ((args.length() != 2 && args.length() != 3) || !args.thisv().isObject() ||
      !args.thisv().toObject().is<FixedLengthDataViewObject>() ||
      !args[0].isInt32() || args[0].toInt32() < 0 ||
      !args[args.length() - 1].isTrue()) {
    return false;
  }
  auto* view = &args.thisv().toObject().as<FixedLengthDataViewObject>();
  if (view->isSharedMemory() || view->hasDetachedBuffer()) {
    return false;
  }
  bool store = args.length() == 3;
  unsigned index;
  uint64_t bits = 0;
  using DV = DataViewObject;
  if (store) {
    if (native == DV::fun_setFloat64 && args[1].isNumber()) {
      double value = args[1].toNumber();
      if (std::isnan(value)) {
        return false;
      }
      index = 2;
      bits = std::bit_cast<uint64_t>(value);
    } else if (args[1].isInt32()) {
      if (native == DV::fun_setInt16 || native == DV::fun_setUint16) {
        index = 0;
      } else if (native == DV::fun_setInt32 || native == DV::fun_setUint32) {
        index = 1;
      } else {
        return false;
      }
      bits = uint32_t(args[1].toInt32());
    } else {
      return false;
    }
  } else if (native == DV::fun_getInt16 || native == DV::fun_getUint16) {
    index = 0;
  } else if (native == DV::fun_getInt32 || native == DV::fun_getUint32) {
    index = 1;
  } else if (native == DV::fun_getFloat64) {
    index = 2;
  } else {
    return false;
  }
  if (!ready() ||
      !stubs_[store][index](view, uintptr_t(args[0].toInt32()), &bits)) {
    return false;
  }
  if (store) {
    args.rval().setUndefined();
  } else if (index == 2) {
    args.rval().setDouble(JS::CanonicalizeNaN(std::bit_cast<double>(bits)));
  } else if (native == DV::fun_getInt16) {
    args.rval().setInt32(int16_t(bits));
  } else if (native == DV::fun_getInt32) {
    args.rval().setInt32(int32_t(bits));
  } else {
    args.rval().setNumber(uint32_t(bits));
  }
  return true;
}

}  // namespace js::jit::sparc64
