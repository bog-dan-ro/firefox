/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_LoopCompiler_sparc64_h
#define jit_sparc64_LoopCompiler_sparc64_h

#include "js/RootingAPI.h"
#include "js/TypeDecls.h"
#include "vm/Stack.h"

namespace js::jit::sparc64 {

class GetPropCache;

class MOZ_STACK_CLASS NativeCache {
  RootedScript script_;
  size_t offset_ = 0;
  size_t returnOffset_ = 0;
  size_t warmup_ = 0;
  void* code_ = nullptr;
  uint64_t generation_ = 0;
  bool hasProperties_ = false;
  uint8_t misses_ = 0;
  bool retried_ = false;

  void release();
  bool run(JSScript* script, const InterpreterRegs& regs,
           const GetPropCache& properties, bool function);

 public:
  explicit NativeCache(JSContext* cx) : script_(cx) {}
  ~NativeCache() { release(); }

  bool runLoop(JSScript* script, const InterpreterRegs& regs,
               const GetPropCache& properties) {
    return run(script, regs, properties, false);
  }
  bool runFunction(JSScript* script, InterpreterRegs& regs,
                   const GetPropCache& properties);
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_LoopCompiler_sparc64_h
