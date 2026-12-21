/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/ABI-sparc64.h"

namespace js::jit {

ABIArg ABIArgGenerator::next(MIRType type) {
  unsigned pos = slot_++;
  bool fp = type == MIRType::Double || type == MIRType::Float32;
  bool single = type == MIRType::Float32;
  MOZ_RELEASE_ASSERT(type != MIRType::Simd128);
  if (kind_ == ABIKind::System && pos >= 6) {
    stackOffset_ = Home(pos + 1);
  }
  // Wasm reserves its high FP pairs for scratch and out-of-line stubs.
  if (fp && pos < (kind_ == ABIKind::System ? 16u : 8u)) {
    uint32_t code = single ? 2 * pos + 1 : FloatRegisters::TotalSingle + pos;
    current_ = ABIArg(FloatRegister::FromCode(code));
  } else if (!fp && pos < 6) {
    current_ = ABIArg(Register::FromCode(sparc64::o0 + pos));
  } else if (kind_ == ABIKind::System) {
    current_ = ABIArg(Home(pos) + (single ? 4 : 0));
  } else {
    current_ = ABIArg(stackOffset_);
    stackOffset_ += sizeof(uintptr_t);
  }
  return current_;
}

}  // namespace js::jit
