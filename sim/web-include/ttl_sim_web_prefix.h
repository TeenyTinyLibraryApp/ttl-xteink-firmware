// TTL-SIM: force-included into every sim_web translation unit.
// musl (Emscripten libc) defines PAGE_SIZE/PAGESIZE in <limits.h> under
// _GNU_SOURCE; firmware code uses PAGE_SIZE as its own constant name.
#pragma once
#include <limits.h>
#undef PAGE_SIZE
#undef PAGESIZE
// libc++ under Emscripten does not pull <stdlib.h> in transitively the way
// libstdc++ does; some host sim files rely on that.
#include <stdlib.h>
