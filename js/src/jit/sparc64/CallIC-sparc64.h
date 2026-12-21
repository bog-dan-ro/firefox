/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_CallIC_sparc64_h
#define jit_sparc64_CallIC_sparc64_h

#include "js/CallArgs.h"
#include "js/TypeDecls.h"

namespace js::jit::sparc64 {

class CallCache {
  using Unary = double (*)(double);
  Unary unary_[3] = {};
  using Stub = uintptr_t (*)(JSObject*, uintptr_t, uint64_t*);
  Stub stubs_[2][3] = {};
  void* page_ = nullptr;
  unsigned hits_ = 0;

  bool compile();
  bool ready();
  bool callDataView(JSNative native, const JS::CallArgs& args);

 public:
  CallCache() = default;
  CallCache(const CallCache&) = delete;
  ~CallCache();
  bool call(JSFunction* fun, const JS::CallArgs& args);
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_CallIC_sparc64_h
