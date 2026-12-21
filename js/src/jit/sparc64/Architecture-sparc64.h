/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_Architecture_sparc64_h
#define jit_sparc64_Architecture_sparc64_h

#include <bit>
#include <stdint.h>

#include "jit/JitSpewer.h"
#include "jit/shared/Architecture-shared.h"
#include "jit/sparc64/V9Registers.h"

namespace js::jit {

static constexpr uint32_t SimdMemoryAlignment = 16;
static constexpr uint32_t WasmStackAlignment = 16;
static constexpr uint32_t WasmTrapInstructionLength = 4;
static constexpr uint32_t WasmCheckedCallEntryOffset = 0;
static constexpr uint32_t ShadowStackSpace = 0;
static constexpr uint32_t JumpImmediateRange = (1u << 20) - 4;

class Registers {
 public:
  using Code = uint8_t;
  using Encoding = sparc64::Register;
  union RegisterContent {
    uintptr_t r;
  };
  using SetType = uint32_t;
  static constexpr uint32_t Total = 32;
  static constexpr uint32_t TotalPhys = Total;
#ifdef JS_CODEGEN_SPARC64
  static constexpr Encoding StackPointer = sparc64::l6;
  static constexpr Encoding Invalid = Encoding(Total);
  static constexpr Encoding invalid_reg = Invalid;
  static constexpr Encoding invalid_reg2 = Encoding(Total + 1);
  static constexpr SetType AllMask = UINT32_MAX;
  static constexpr SetType ArgRegMask = 0x3fu << sparc64::o0;
  static constexpr SetType VolatileMask =
      ArgRegMask | (1u << sparc64::o7) | (1u << sparc64::g1) |
      (0xfu << sparc64::l0) | (3u << sparc64::i0);
  static constexpr SetType NonVolatileMask = AllMask & ~VolatileMask;
  // l5/l6 hold the JIT frame and stack. i2-i4 are macro temporaries.
  // g1 and l7 are reserved by the instruction encoder and linker.
  static constexpr SetType AllocatableMask =
      ArgRegMask | (0x1fu << sparc64::l0) | (3u << sparc64::i0) |
      (1u << sparc64::i5);
#else
  static constexpr Encoding StackPointer = sparc64::sp;
  static constexpr Encoding Invalid = Encoding(Total);
  static constexpr Encoding invalid_reg = Invalid;
  static constexpr Encoding invalid_reg2 = Encoding(Total + 1);
  static constexpr SetType AllMask = UINT32_MAX;
  static constexpr SetType ArgRegMask = 0x3fu << sparc64::o0;
  static constexpr SetType VolatileMask =
      ArgRegMask | (1u << sparc64::o7) | (1u << sparc64::g1);
  static constexpr SetType NonVolatileMask = AllMask & ~VolatileMask;
  // Globals, stack/frame pointers and both return links are reserved.
  static constexpr SetType AllocatableMask =
      ArgRegMask | (0xffu << sparc64::l0) | (0x3fu << sparc64::i0);
#endif
  static constexpr SetType NonAllocatableMask = AllMask & ~AllocatableMask;
  static constexpr SetType WrapperMask = VolatileMask;
  static constexpr uint32_t Allocatable = std::popcount(AllocatableMask);
  static constexpr SetType CallMask = 1u << sparc64::o0;
  static constexpr SetType JSCallMask = 1u << sparc64::o2;

  static uint32_t SetSize(SetType x) { return std::popcount(x); }
  static uint32_t FirstBit(SetType x) { return std::countr_zero(x); }
  static uint32_t LastBit(SetType x) { return std::bit_width(x) - 1; }
  static const char* GetName(Code code);
  static Code FromName(const char* name);
};

using PackedRegisterMask = Registers::SetType;

class FloatRegisters {
 public:
  using Code = uint8_t;
  using Encoding = uint8_t;
  union RegisterContent {
    float s;
    double d;
  };
  using SetType = uint64_t;
  static constexpr uint32_t TotalSingle = 32;
  static constexpr uint32_t TotalDouble = 16;
  static constexpr uint32_t Total = TotalSingle + TotalDouble;
  // RegisterDump stores the 32 singles as 16 adjacent double slots.
  static constexpr uint32_t TotalPhys = TotalDouble;
  static constexpr Code Invalid = Total;
  static constexpr Code invalid_reg = Invalid;
  static constexpr SetType AllSingleMask = UINT32_MAX;
  static constexpr SetType AllDoubleMask = 0xffffULL << TotalSingle;
  static constexpr SetType AllMask = AllSingleMask | AllDoubleMask;
  static constexpr SetType NonVolatileMask = 0;
  static constexpr SetType VolatileMask = AllMask;
  static constexpr SetType NonAllocatableMask = (15ULL << 28) | (3ULL << 46);
  static constexpr SetType AllocatableMask = AllMask & ~NonAllocatableMask;
  static constexpr uint32_t Allocatable = 14;
  static const char* GetName(Code code);
  static Code FromName(const char* name);
};

template <typename T>
class TypedRegisterSet;

// Restrict the allocator to the lower FP bank. Double dN occupies the
// even/odd pair f(2N), f(2N+1), in high-word first order.
struct FloatRegister {
  using Codes = FloatRegisters;
  using Code = Codes::Code;
  using Encoding = Codes::Encoding;
  using SetType = Codes::SetType;

  Code code_ = Codes::Invalid;
  static constexpr FloatRegister FromCode(uint32_t code) {
    MOZ_ASSERT(code < Codes::Total);
    return {Code(code)};
  }
  static Code FromName(const char* name) { return Codes::FromName(name); }
  static uint32_t FirstBit(SetType x) { return std::countr_zero(x); }
  static uint32_t LastBit(SetType x) { return std::bit_width(x) - 1; }
  static uint32_t SetSize(SetType x) { return std::popcount(x); }
  constexpr Code code() const { return code_; }
  constexpr bool isSingle() const { return code_ < Codes::TotalSingle; }
  constexpr bool isDouble() const {
    return code_ >= Codes::TotalSingle && code_ < Codes::Total;
  }
  constexpr bool isSimd128() const { return false; }
  constexpr bool isInvalid() const { return code_ >= Codes::Total; }
  constexpr Encoding encoding() const {
    MOZ_ASSERT(!isInvalid());
    return isSingle() ? code_ : (code_ - Codes::TotalSingle) * 2;
  }
  constexpr FloatRegister asSingle() const { return FromCode(encoding()); }
  constexpr FloatRegister asDouble() const {
    return FromCode(Codes::TotalSingle + encoding() / 2);
  }
  FloatRegister asSimd128() const { MOZ_CRASH("No SIMD128 on V9"); }
  const char* name() const { return Codes::GetName(code_); }
  bool volatile_() const { return true; }
  constexpr bool operator==(const FloatRegister&) const = default;
  bool equiv(FloatRegister other) const {
    return isSingle() == other.isSingle();
  }
  bool aliases(FloatRegister other) const {
    return *this == other ||
           (isSingle() != other.isSingle() && asDouble() == other.asDouble());
  }
  uint32_t numAliased() const { return isDouble() ? 3 : 2; }
  FloatRegister aliased(uint32_t i) const {
    MOZ_ASSERT(i < numAliased());
    if (!i) {
      return *this;
    }
    return isSingle() ? asDouble() : FromCode(encoding() + i - 1);
  }
  uint32_t numAlignedAliased() const { return 2 - (encoding() & 1); }
  FloatRegister alignedAliased(uint32_t i) const {
    MOZ_ASSERT(i < numAlignedAliased());
    return aliased(i);
  }
  uint32_t size() const { return isDouble() ? 8 : 4; }
  uint32_t getRegisterDumpOffsetInBytes() const { return encoding() * 4; }
  SetType alignedOrDominatedAliasedSet() const {
    SetType mask = SetType(1) << code_;
    if (isDouble()) {
      return mask | (SetType(3) << encoding());
    }
    return (encoding() & 1) ? mask : mask | (SetType(1) << asDouble().code());
  }

  static constexpr RegTypeName DefaultType = RegTypeName::Float64;
  template <RegTypeName Name = DefaultType>
  static SetType LiveAsIndexableSet(SetType s) {
    if constexpr (Name == RegTypeName::Any) {
      return s;
    } else if constexpr (Name == RegTypeName::Float32) {
      return s & Codes::AllSingleMask;
    } else if constexpr (Name == RegTypeName::Float64) {
      return s & Codes::AllDoubleMask;
    }
    return 0;
  }

  template <RegTypeName Name = DefaultType>
  static SetType AllocatableAsIndexableSet(SetType s) {
    static_assert(Name != RegTypeName::Any);
    if constexpr (Name == RegTypeName::Float64) {
      // Taking an odd single leaves its aligned double bit in the set.
      SetType available = 0;
      for (uint32_t i = 0; i < Codes::TotalDouble; i++) {
        if (((s >> (2 * i)) & 3) == 3) {
          available |= SetType(1) << (Codes::TotalSingle + i);
        }
      }
      return available & s;
    }
    return LiveAsIndexableSet<Name>(s);
  }
  static TypedRegisterSet<FloatRegister> ReduceSetForPush(
      const TypedRegisterSet<FloatRegister>& set);
  static uint32_t GetPushSizeInBytes(
      const TypedRegisterSet<FloatRegister>& set);
};

inline bool hasMultiAlias() { return true; }

}  // namespace js::jit

#endif  // jit_sparc64_Architecture_sparc64_h
