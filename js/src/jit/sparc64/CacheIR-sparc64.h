/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_CacheIR_sparc64_h
#define jit_sparc64_CacheIR_sparc64_h

#include "js/RootingAPI.h"
#include "js/TypeDecls.h"
#include "js/ValueArray.h"
#include "vm/Shape.h"

namespace js::jit::sparc64 {

// The code is shared across shapes. Only the data contains GC pointers.
class MOZ_STACK_CLASS GetPropCache {
  using LoadSlot = uintptr_t (*)(JSObject*, Shape*, const uintptr_t*, Value*);

  struct MOZ_STACK_CLASS Entry {
    Rooted<PropertyName*> name;
    Rooted<Shape*> shape;
    uintptr_t offset = 0;
    LoadSlot code = nullptr;
    unsigned hits = 0;
    explicit Entry(JSContext* cx) : name(cx), shape(cx) {}
  };
  struct GlobalSlot {
    uintptr_t offset = 0;
    LoadSlot code = nullptr;
    bool lexical = false;
  };
  static constexpr size_t NameCount = 16;
  RootedObject global_;
  Rooted<Shape*> lexicalShape_;
  Rooted<Shape*> globalShape_;
  JS::RootedValueArray<NameCount> names_;
  GlobalSlot globals_[NameCount];
  uint32_t globalGeneration_ = 0;
  unsigned globalHits_ = 0;

  Entry entries_[4];
  size_t next_ = 0;
  uint64_t generation_ = 0;
  void* page_ = nullptr;
  LoadSlot fixed_ = nullptr;
  LoadSlot dynamic_ = nullptr;

  Entry& entryFor(PropertyName* name);
  bool compile();
  bool attach(JSContext* cx, HandleScript script, jsbytecode* pc,
              HandleValue value, Handle<PropertyName*> name, Entry& entry);

 public:
  explicit GetPropCache(JSContext* cx)
      : global_(cx),
        lexicalShape_(cx),
        globalShape_(cx),
        names_(cx),
        entries_{Entry(cx), Entry(cx), Entry(cx), Entry(cx)} {}
  ~GetPropCache();

  struct Slot {
    Shape* shape;
    uintptr_t offset;
  };

  uint64_t generation() const { return generation_; }
  void snapshot(Slot (&slots)[4]) const;
  bool lookup(JSScript* script, jsbytecode* pc, unsigned* index,
              bool* dynamic) const;

  bool getGlobal(JSContext* cx, Handle<PropertyName*> name,
                 MutableHandleValue result);
  bool get(JSContext* cx, HandleScript script, jsbytecode* pc,
           HandleValue value, Handle<PropertyName*> name,
           MutableHandleValue result);
};

}  // namespace js::jit::sparc64

#endif  // jit_sparc64_CacheIR_sparc64_h
