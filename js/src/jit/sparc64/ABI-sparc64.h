/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_ABI_sparc64_h
#define jit_sparc64_ABI_sparc64_h

#include "jit/Registers.h"
#include "jit/RegisterSets.h"
#include "jit/shared/Assembler-shared.h"

namespace js::jit {

class ABIArgGenerator : public ABIArgGeneratorShared {
  unsigned slot_ = 0;
  ABIArg current_;

 public:
  static constexpr uint32_t WindowBytes = 16 * sizeof(uintptr_t);
  static constexpr uint32_t MinimumFrame = WindowBytes + 6 * sizeof(uintptr_t);

  explicit ABIArgGenerator(ABIKind kind) : ABIArgGeneratorShared(kind) {
    if (kind == ABIKind::System) {
      stackOffset_ = MinimumFrame;
    }
  }

  static constexpr uint32_t Home(unsigned slot) {
    return WindowBytes + sizeof(uintptr_t) * slot;
  }
  ABIArg next(MIRType type);
  ABIArg& current() { return current_; }
};

}  // namespace js::jit

#endif  // jit_sparc64_ABI_sparc64_h
