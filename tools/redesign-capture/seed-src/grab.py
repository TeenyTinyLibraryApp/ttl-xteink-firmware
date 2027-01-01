#!/usr/bin/env python3
"""grab.py <pid> <out.png>: dump the simulator's presented-pixel buffer (pixelBuf, physical 800x480 landscape
panel) from /proc/<pid>/mem and rotate it to the 480x800 portrait screenshot orientation."""
import ctypes, sys
from PIL import Image
pid, out = int(sys.argv[1]), sys.argv[2]
addr = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x83dac0
W, H = 800, 480
n = W * H * 4
libc = ctypes.CDLL("libc.so.6", use_errno=True)
buf = ctypes.create_string_buffer(n)
local = (ctypes.c_void_p * 1)(ctypes.addressof(buf))
remote = (ctypes.c_void_p * 1)(addr)
llen = (ctypes.c_size_t * 1)(n)
r = libc.process_vm_readv(pid, local, 1, remote, 1, 0)
if r != n:
    sys.exit(f"read {r} errno {ctypes.get_errno()}")
img = Image.frombuffer("RGBA", (W, H), buf.raw, "raw", "BGRA", 0, 1).convert("L")
img = img.transpose(Image.Transpose.ROTATE_270)
img.save(out)
