//
//  m3_exec_defs.h
//
//  Created by Steven Massey on 5/1/19.
//  Copyright © 2019 Steven Massey. All rights reserved.
//

#ifndef m3_exec_defs_h
#define m3_exec_defs_h

#include "m3_core.h"

d_m3BeginExternC

# define m3MemData(mem)                 (u8*)(((M3MemoryHeader*)(mem))+1)
# define m3MemRuntime(mem)              (((M3MemoryHeader*)(mem))->runtime)
# define m3MemInfo(mem)                 (&(((M3MemoryHeader*)(mem))->runtime->memory))

# define d_m3BaseOpSig                  pc_t _pc, m3stack_t _sp, M3MemoryHeader * _mem, m3reg_t _r0
# define d_m3BaseOpArgs                 _sp, _mem, _r0
# define d_m3BaseOpAllArgs              _pc, _sp, _mem, _r0
# define d_m3BaseOpDefaultArgs          0
# define d_m3BaseClearRegisters         _r0 = 0;
# define d_m3BaseCstr                   ""

# define d_m3ExpOpSig(...)              d_m3BaseOpSig, __VA_ARGS__
# define d_m3ExpOpArgs(...)             d_m3BaseOpArgs, __VA_ARGS__
# define d_m3ExpOpAllArgs(...)          d_m3BaseOpAllArgs, __VA_ARGS__
# define d_m3ExpOpDefaultArgs(...)      d_m3BaseOpDefaultArgs, __VA_ARGS__
# define d_m3ExpClearRegisters(...)     d_m3BaseClearRegisters; __VA_ARGS__

# if d_m3HasFloat
#   define d_m3OpSig                d_m3ExpOpSig            (f64 _fp0)
#   define d_m3OpArgs               d_m3ExpOpArgs           (_fp0)
#   define d_m3OpAllArgs            d_m3ExpOpAllArgs        (_fp0)
#   define d_m3OpDefaultArgs        d_m3ExpOpDefaultArgs    (0.)
#   define d_m3ClearRegisters       d_m3ExpClearRegisters   (_fp0 = 0.;)
# else
#   define d_m3OpSig                d_m3BaseOpSig
#   define d_m3OpArgs               d_m3BaseOpArgs
#   define d_m3OpAllArgs            d_m3BaseOpAllArgs
#   define d_m3OpDefaultArgs        d_m3BaseOpDefaultArgs
#   define d_m3ClearRegisters       d_m3BaseClearRegisters
# endif


#define d_m3RetSig                  static inline m3ret_t vectorcall
# if d_m3TrampolineDispatch
#   if (d_m3EnableOpProfiling || d_m3EnableOpTracing)
#     error "d_m3TrampolineDispatch does not support op profiling or tracing"
#   endif
    typedef m3ret_t (vectorcall * IM3Operation) (d_m3OpSig);
#    define d_m3Op(NAME)                M3_NO_UBSAN d_m3RetSig op_##NAME (d_m3OpSig)

// TTL patch: trampoline dispatch (see d_m3TrampolineDispatch in m3_config.h).
// An op ends by parking the next pc and its live registers here and returning
// d_m3TrampolineNext; m3_TrampolineRun calls that op from its loop. _sp is not
// parked: no op changes it, a new frame always enters through Call/RunCode.
// One interpreter at a time (TTA runs one VM on one task), like m3_Yield.
typedef struct M3Trampoline
{
    pc_t                pc;
    M3MemoryHeader *    mem;
    m3reg_t             r0;
#   if d_m3HasFloat
    f64                 fp0;
#   endif
}
M3Trampoline;

extern M3Trampoline g_m3Trampoline;     // m3_exec.c

#   define d_m3TrampolineNext       ((m3ret_t) & g_m3Trampoline)
#   if d_m3HasFloat
#     define d_m3TrampolineParkFp   g_m3Trampoline.fp0 = _fp0;
#     define d_m3TrampolineLoadFp   _fp0 = g_m3Trampoline.fp0;
#   else
#     define d_m3TrampolineParkFp
#     define d_m3TrampolineLoadFp
#   endif

// Runs ops from PC until one returns anything but d_m3TrampolineNext (a trap,
// m3Err_none, or a loop id for op_Loop). Native depth: this frame plus one op.
static inline m3ret_t vectorcall m3_TrampolineRun (d_m3OpSig)
{
    m3ret_t r;
    while ((r = ((IM3Operation)(* _pc))(_pc + 1, d_m3OpArgs)) == d_m3TrampolineNext)
    {
        _pc  = g_m3Trampoline.pc;
        _mem = g_m3Trampoline.mem;
        _r0  = g_m3Trampoline.r0;
        d_m3TrampolineLoadFp
    }
    return r;
}

// Non-tail (nested) runs, as used by Loop, Entry with a kept frame, Call and RunCode.
#    define nextOpImpl()            m3_TrampolineRun (_pc, d_m3OpArgs)
#    define jumpOpImpl(PC)          m3_TrampolineRun ((pc_t)(PC), d_m3OpArgs)

#define jumpOpDirect(PC)                                                        \
    do {                                                                        \
        g_m3Trampoline.pc  = (pc_t)(PC);                                        \
        g_m3Trampoline.mem = _mem;                                              \
        g_m3Trampoline.r0  = _r0;                                               \
        d_m3TrampolineParkFp                                                    \
        return d_m3TrampolineNext;                                              \
    } while (0)
#define nextOpDirect()              jumpOpDirect (_pc)
// Entering a frame (Call, RunCode) must run the loop, not park.
#define nextOpEnter()               return nextOpImpl ()

# else
# if (d_m3EnableOpProfiling || d_m3EnableOpTracing)
    typedef m3ret_t (vectorcall * IM3Operation) (d_m3OpSig, cstr_t i_operationName);
#    define d_m3Op(NAME)                M3_NO_UBSAN d_m3RetSig op_##NAME (d_m3OpSig, cstr_t i_operationName)

#    define nextOpImpl()            ((IM3Operation)(* _pc))(_pc + 1, d_m3OpArgs, __FUNCTION__)
#    define jumpOpImpl(PC)          ((IM3Operation)(*  PC))( PC + 1, d_m3OpArgs, __FUNCTION__)
# else
    typedef m3ret_t (vectorcall * IM3Operation) (d_m3OpSig);
#    define d_m3Op(NAME)                M3_NO_UBSAN d_m3RetSig op_##NAME (d_m3OpSig)

#    define nextOpImpl()            ((IM3Operation)(* _pc))(_pc + 1, d_m3OpArgs)
#    define jumpOpImpl(PC)          ((IM3Operation)(*  PC))( PC + 1, d_m3OpArgs)
# endif

#define nextOpDirect()              M3_MUSTTAIL return nextOpImpl()
#define jumpOpDirect(PC)            M3_MUSTTAIL return jumpOpImpl((pc_t)(PC))
#define nextOpEnter()               nextOpDirect()
# endif // d_m3TrampolineDispatch

# if (d_m3EnableOpProfiling || d_m3EnableOpTracing)
d_m3RetSig  RunCode  (d_m3OpSig, cstr_t i_operationName)
# else
d_m3RetSig  RunCode  (d_m3OpSig)
# endif
{
    nextOpEnter();
}

d_m3EndExternC

#endif // m3_exec_defs_h
