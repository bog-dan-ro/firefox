/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "jit/sparc64/CacheIR-sparc64.h"

#include <iterator>

#include "jit/CacheIRGenerator.h"
#include "jit/CacheIRReader.h"
#include "jit/ProcessExecutableMemory.h"
#include "jit/sparc64/V9MacroAssembler.h"
#include "vm/EnvironmentObject.h"
#include "vm/GlobalObject.h"
#include "vm/PlainObject.h"

#include "vm/JSObject-inl.h"
#include "vm/JSScript-inl.h"

namespace js::jit::sparc64 {

static void EmitLoadSlot(MacroAssembler& masm, bool dynamic) {
  Label miss;
  masm.enterFrame();
  masm.ldx(i0, offsetof(JS::shadow::Object, shape), o0);
  masm.subcc(o0, i1, g0);
  masm.branch(Condition::NotEqual, miss, CC::Xcc);
  masm.lduw(i2, StubField::RawInt32Offset, o1);
  if (dynamic) {
    masm.ldx(i0, NativeObject::offsetOfSlots(), i0);
  }
  masm.ldx(i0, o1, o2);
  masm.stx(o2, i3, 0);
  masm.move32(1, o0);
  masm.ret(o0);
  masm.bind(miss);
  masm.ret(g0);
}

GetPropCache::~GetPropCache() {
  if (page_) {
    DeallocateExecutableMemory(page_, ExecutableCodePageSize);
  }
}

bool GetPropCache::compile() {
  auto* page = static_cast<uint32_t*>(AllocateExecutableMemory(
      ExecutableCodePageSize, ProtectionSetting::Writable,
      MemCheckKind::MakeUndefined));
  if (!page) {
    return false;
  }
  MacroAssembler masm(page, ExecutableCodePageSize / sizeof(uint32_t));
  EmitLoadSlot(masm, false);
  auto* dynamic = page + masm.size() / sizeof(uint32_t);
  EmitLoadSlot(masm, true);
  if (!masm.complete() ||
      !ReprotectRegion(page, masm.size(), ProtectionSetting::Executable,
                       MustFlushICache::Yes)) {
    DeallocateExecutableMemory(page, ExecutableCodePageSize);
    return false;
  }
  page_ = page;
  fixed_ = reinterpret_cast<LoadSlot>(page);
  dynamic_ = reinterpret_cast<LoadSlot>(dynamic);
  return true;
}

bool GetPropCache::attach(JSContext* cx, HandleScript script, jsbytecode* pc,
                          HandleValue value, Handle<PropertyName*> name,
                          Entry& entry) {
  if (!value.toObject().is<PlainObject>()) {
    return false;
  }
  auto prop = value.toObject().as<PlainObject>().lookupPure(name);
  if (!prop || !prop->isDataProperty()) {
    return false;
  }

  RootedValue key(cx, StringValue(name));
  GetPropIRGenerator gen(cx, script, pc, ICState(), CacheKind::GetProp, value,
                         key, value);
  if (gen.tryAttachStub() != AttachDecision::Attach ||
      gen.writerRef().failed()) {
    return false;
  }

  const auto& writer = gen.writerRef();
  CacheIRReader reader(writer);
  if (!reader.more() || reader.readOp() != CacheOp::GuardToObject ||
      reader.valOperandId().id() != 0 || !reader.more() ||
      reader.readOp() != CacheOp::GuardShape ||
      reader.objOperandId().id() != 0) {
    return false;
  }
  uint32_t shapeOffset = reader.stubOffset();
  if (!reader.more()) {
    return false;
  }
  CacheOp load = reader.readOp();
  if ((load != CacheOp::LoadFixedSlotResult &&
       load != CacheOp::LoadDynamicSlotResult) ||
      reader.objOperandId().id() != 0) {
    return false;
  }
  uint32_t offsetOffset = reader.stubOffset();
  if (reader.more() || (!page_ && !compile())) {
    return false;
  }
  generation_++;
  entry.shape = reinterpret_cast<Shape*>(
      writer.readStubField(shapeOffset, StubField::Type::WeakShape).asWord());
  entry.offset =
      writer.readStubField(offsetOffset, StubField::Type::RawInt32).asWord();
  entry.code = load == CacheOp::LoadFixedSlotResult ? fixed_ : dynamic_;
  return true;
}

void GetPropCache::snapshot(Slot (&slots)[4]) const {
  for (size_t i = 0; i < 4; i++) {
    slots[i] = {entries_[i].shape.get(), entries_[i].offset};
  }
}

bool GetPropCache::lookup(JSScript* script, jsbytecode* pc, unsigned* index,
                          bool* dynamic) const {
  PropertyName* name = script->getName(pc);
  for (size_t i = 0; i < std::size(entries_); i++) {
    const auto& entry = entries_[i];
    if (entry.code && entry.name == name) {
      *index = i;
      *dynamic = entry.code == dynamic_;
      return true;
    }
  }
  return false;
}

// A name and a guarded shape uniquely identify the slot. Share a cache
// entry for repeated loads of the same name, even in different scripts.
GetPropCache::Entry& GetPropCache::entryFor(PropertyName* name) {
  for (auto& entry : entries_) {
    if (entry.name == name) {
      return entry;
    }
  }
  auto& entry = entries_[next_++ % std::size(entries_)];
  if (entry.code) {
    generation_++;
  }
  entry.name = name;
  entry.shape = nullptr;
  entry.code = nullptr;
  entry.hits = 0;
  return entry;
}

bool GetPropCache::getGlobal(JSContext* cx, Handle<PropertyName*> name,
                             MutableHandleValue result) {
  constexpr unsigned Threshold = 64;
  if (!page_ &&
      (globalHits_ >= Threshold || ++globalHits_ < Threshold || !compile())) {
    return false;
  }

  auto* global = cx->global().get();
  auto* lexical = &global->lexicalEnvironment();
  // Lexical declarations can shadow a global. Removals and accessor
  // conversions on a global invalidate its generation in Watchtower.
  if (global_ != global || globalGeneration_ != global->generationCount() ||
      lexicalShape_ != lexical->shape() || globalShape_ != global->shape()) {
    global_ = global;
    globalGeneration_ = global->generationCount();
    lexicalShape_ = lexical->shape();
    globalShape_ = global->shape();
    for (auto& entry : globals_) {
      entry.code = nullptr;
    }
  }

  size_t index = name->hash() % NameCount;
  auto& slot = globals_[index];
  if (!slot.code || names_[index].toString() != name) {
    NativeObject* holder = lexical;
    auto prop = holder->lookupPure(name);
    if (!prop) {
      holder = global;
      prop = holder->lookupPure(name);
    }
    if (!prop || !prop->isDataProperty() ||
        holder->getSlot(prop->slot()).isMagic()) {
      return false;
    }
    if (holder->isFixedSlot(prop->slot())) {
      slot.code = fixed_;
      slot.offset = NativeObject::getFixedSlotOffset(prop->slot());
    } else {
      slot.code = dynamic_;
      slot.offset = holder->dynamicSlotIndex(prop->slot()) * sizeof(Value);
    }
    slot.lexical = holder == lexical;
    names_[index].setString(name);
  }
  NativeObject* holder = slot.lexical ? static_cast<NativeObject*>(lexical)
                                      : static_cast<NativeObject*>(global);
  Shape* shape = slot.lexical ? lexicalShape_.get() : globalShape_.get();
  return slot.code(holder, shape, &slot.offset, result.address()) &&
         !result.isMagic();
}

bool GetPropCache::get(JSContext* cx, HandleScript script, jsbytecode* pc,
                       HandleValue value, Handle<PropertyName*> name,
                       MutableHandleValue result) {
  if (!value.isObject() || script->isDebuggee() || JitOptions.disableCacheIR) {
    return false;
  }
  Entry& entry = entryFor(name);
  constexpr unsigned Threshold = 32;
  if (!entry.code && (entry.hits >= Threshold || ++entry.hits < Threshold ||
                      !attach(cx, script, pc, value, name, entry))) {
    return false;
  }
  return entry.code(&value.toObject(), entry.shape, &entry.offset,
                    result.address());
}

}  // namespace js::jit::sparc64
