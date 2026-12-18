//
//  m3_exec.c
//
//  Created by Steven Massey on 4/17/19.
//  Copyright © 2019 Steven Massey. All rights reserved.
//

#include "m3_exec_defs.h"

#if d_m3TrampolineDispatch
// TTL patch: the parked next op for trampoline dispatch (m3_exec_defs.h).
M3Trampoline g_m3Trampoline;
#endif
