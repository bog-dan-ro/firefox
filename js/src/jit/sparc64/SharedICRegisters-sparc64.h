/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef jit_sparc64_SharedICRegisters_sparc64_h
#define jit_sparc64_SharedICRegisters_sparc64_h

#include "jit/Registers.h"
#include "jit/RegisterSets.h"
#include "jit/sparc64/MacroAssembler-sparc64.h"

namespace js {
namespace jit {

// ValueOperands R0, R1, and R2.
// R0 == JSReturnReg, and R2 uses registers not preserved across calls. R1 value
// should be preserved across calls.
static constexpr ValueOperand R0(o2);
static constexpr ValueOperand R1(l4);
static constexpr ValueOperand R2(o0);

// ICTailCallReg and ICStubReg
// These use registers that are not preserved across calls.
static constexpr Register ICTailCallReg = LinkRegister;
// l0 rather than l3, like CallTempReg0; see Register-sparc64.h.
static constexpr Register ICStubReg = l0;

// FloatReg0 must be equal to ReturnFloatReg.
static constexpr FloatRegister FloatReg0 = fa0;
static constexpr FloatRegister FloatReg1 = fa1;
static constexpr FloatRegister FloatReg2 = fa2;
static constexpr FloatRegister FloatReg3 = fa3;

}  // namespace jit
}  // namespace js

#endif /* jit_sparc64_SharedICRegisters_sparc64_h */
