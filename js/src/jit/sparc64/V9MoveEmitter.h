/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_V9MoveEmitter_h
#define jit_sparc64_V9MoveEmitter_h

#include <initializer_list>

#include "jit/sparc64/V9MacroAssembler.h"

namespace js::jit {
class MoveResolver;
}

namespace js::jit::sparc64 {

// Each scalar consumes one eight-byte parameter slot, regardless of type.
// A float occupies the low word of its slot, including in the FP registers.
struct CallInput {
  enum class Kind { Word, Single, Double };
  Kind kind;
  uint32_t src;

  explicit CallInput(Register r) : kind(Kind::Word), src(r) {}
  explicit CallInput(FloatRegister r) : kind(Kind::Double), src(uint32_t(r)) {}
  static CallInput Single(FloatRegister r) {
    CallInput arg(r);
    arg.kind = Kind::Single;
    return arg;
  }
};

class MoveEmitter {
  using Kind = CallInput::Kind;
  MacroAssembler& masm;

 public:
  explicit MoveEmitter(MacroAssembler& masm) : masm(masm) {}

  bool emit(const MoveResolver& moves);

  bool call(uintptr_t target, std::initializer_list<CallInput> args);
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_V9MoveEmitter_h
