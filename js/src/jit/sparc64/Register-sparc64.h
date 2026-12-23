/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_Register_sparc64_h
#define jit_sparc64_Register_sparc64_h

#include "jit/Registers.h"
#include "jit/RegisterSets.h"

namespace js::jit {

static constexpr Register zero{sparc64::g0};
static constexpr Register g1{sparc64::g1};
static constexpr Register o0{sparc64::o0};
static constexpr Register o1{sparc64::o1};
static constexpr Register o2{sparc64::o2};
static constexpr Register o3{sparc64::o3};
static constexpr Register o4{sparc64::o4};
static constexpr Register o5{sparc64::o5};
static constexpr Register l0{sparc64::l0};
static constexpr Register l1{sparc64::l1};
static constexpr Register l2{sparc64::l2};
static constexpr Register l3{sparc64::l3};
static constexpr Register l4{sparc64::l4};
static constexpr Register l5{sparc64::l5};
static constexpr Register l6{sparc64::l6};
static constexpr Register l7{sparc64::l7};
static constexpr Register i0{sparc64::i0};
static constexpr Register i1{sparc64::i1};
static constexpr Register i2{sparc64::i2};
static constexpr Register i3{sparc64::i3};
static constexpr Register i4{sparc64::i4};
static constexpr Register i5{sparc64::i5};
static constexpr Register InvalidReg{};
static constexpr FloatRegister InvalidFloatReg{};

// The JIT stack grows down from l6. The hardware stack pointer stays
// biased and aligned below the JIT stack, with room for window spills.
static constexpr Register StackPointer = l6;
static constexpr Register FramePointer = l5;
static constexpr Register LinkRegister{sparc64::o7};
static constexpr Register lr = LinkRegister;
static constexpr Register NativeSP{sparc64::sp};
static constexpr Register NativeFP{sparc64::fp};
static constexpr Register NativeLink{sparc64::i7};
static constexpr Register SavedScratchRegister = l7;

static constexpr Register ReturnReg = o0;
static constexpr Register64 ReturnReg64(ReturnReg);
static constexpr Register JSReturnReg = o2;
static constexpr Register JSReturnReg_Type = JSReturnReg;
static constexpr Register JSReturnReg_Data = JSReturnReg;
static constexpr ValueOperand JSReturnOperand(JSReturnReg);

static constexpr FloatRegister fa0 = FloatRegister::FromCode(32);
static constexpr FloatRegister fa1 = FloatRegister::FromCode(33);
static constexpr FloatRegister fa2 = FloatRegister::FromCode(34);
static constexpr FloatRegister fa3 = FloatRegister::FromCode(35);
static constexpr FloatRegister ReturnFloat32Reg = FloatRegister::FromCode(0);
static constexpr FloatRegister ReturnDoubleReg = fa0;
static constexpr FloatRegister ReturnSimd128Reg = InvalidFloatReg;
static constexpr FloatRegister ScratchSimd128Reg = InvalidFloatReg;
static constexpr FloatRegister ScratchDoubleReg = FloatRegister::FromCode(47);
static constexpr FloatRegister ScratchFloat32Reg = ScratchDoubleReg.asSingle();
static constexpr FloatRegister ScratchDoubleReg2 = FloatRegister::FromCode(46);
static constexpr FloatRegister ScratchFloat32Reg2 =
    ScratchDoubleReg2.asSingle();

static constexpr Register OsrFrameReg = o3;
static constexpr Register PreBarrierReg = o1;
static constexpr Register InterpreterPCReg = l0;
static constexpr Register CallTempReg0 = l0;
static constexpr Register CallTempReg1 = l1;
static constexpr Register CallTempReg2 = l2;
static constexpr Register CallTempReg3 = l3;
static constexpr Register CallTempReg4 = i0;
static constexpr Register CallTempReg5 = i1;
static constexpr Register CallTempNonArgRegs[] = {l0, l1, l2, l3, i0, i1};
static constexpr uint32_t NumCallTempNonArgRegs = std::size(CallTempNonArgRegs);

static constexpr Register IntArgReg0 = o0;
static constexpr Register IntArgReg1 = o1;
static constexpr Register IntArgReg2 = o2;
static constexpr Register IntArgReg3 = o3;
static constexpr Register IntArgReg4 = o4;
static constexpr Register IntArgReg5 = o5;
static constexpr Register RegExpMatcherRegExpReg = CallTempReg0;
static constexpr Register RegExpMatcherStringReg = CallTempReg1;
static constexpr Register RegExpMatcherLastIndexReg = CallTempReg2;
static constexpr Register RegExpExecTestRegExpReg = CallTempReg0;
static constexpr Register RegExpExecTestStringReg = CallTempReg1;
static constexpr Register RegExpSearcherRegExpReg = CallTempReg0;
static constexpr Register RegExpSearcherStringReg = CallTempReg1;
static constexpr Register RegExpSearcherLastIndexReg = CallTempReg2;
static constexpr Register RegExpUseGlobalModeCacheReg = CallTempReg4;
static constexpr Register BailoutStubHandlerReg = CallTempReg0;

static constexpr Register ABINonArgReg0 = l0;
static constexpr Register ABINonArgReg1 = l1;
static constexpr Register ABINonArgReg2 = l2;
static constexpr Register ABINonArgReg3 = l3;
static constexpr Register ABINonArgReturnReg0 = l0;
static constexpr Register ABINonArgReturnReg1 = l1;
static constexpr Register ABINonVolatileReg = l4;
static constexpr Register ABINonArgReturnVolatileReg = l0;
static constexpr FloatRegister ABINonArgDoubleReg = FloatRegister::FromCode(45);

static constexpr Register InstanceReg = i5;
static constexpr Register HeapReg = l4;
static constexpr Register WasmTableCallScratchReg0 = ABINonArgReg0;
static constexpr Register WasmTableCallScratchReg1 = ABINonArgReg1;
static constexpr Register WasmTableCallSigReg = ABINonArgReg2;
static constexpr Register WasmTableCallIndexReg = ABINonArgReg3;
static constexpr Register WasmJitEntryReturnScratch = l1;
static constexpr Register WasmCallRefCallScratchReg0 = ABINonArgReg0;
static constexpr Register WasmCallRefCallScratchReg1 = ABINonArgReg1;
static constexpr Register WasmCallRefCallScratchReg2 = ABINonArgReg2;
static constexpr Register WasmCallRefReg = ABINonArgReg3;
static constexpr Register WasmTailCallInstanceScratchReg = ABINonArgReg1;
static constexpr Register WasmTailCallRAScratchReg = LinkRegister;
static constexpr Register WasmTailCallFPScratchReg = ABINonArgReg3;

}  // namespace js::jit
#endif  // jit_sparc64_Register_sparc64_h
