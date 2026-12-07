# TTL-SIM: turns env:sim_native into a browser build. Same sources, same flags;
# only the toolchain (emcc) and the link options change.
# Needs EMSDK (source /workspace/tta-tools/emsdk/emsdk_env.sh) and OPENSSL_WASM
# (libcrypto built for wasm; the simulator HAL uses SHA1/SHA256/MD5 from it).
Import("env")
import os

emsdk = os.environ.get("EMSDK")
if not emsdk:
    raise SystemExit("sim_web: EMSDK not set; source emsdk_env.sh first")
ossl = os.environ.get("OPENSSL_WASM", "/workspace/tta-tools/openssl-wasm")

em = os.path.join(emsdk, "upstream", "emscripten")
# The native platform re-detects "gcc"/"g++" on PATH after pre: scripts run,
# so put emcc in front under those names (build-dir only, nothing global).
shim = os.path.join(env.subst("$PROJECT_BUILD_DIR"), "sim_web_toolchain")
os.makedirs(shim, exist_ok=True)
for name, tool in (("gcc", "emcc"), ("cc", "emcc"), ("g++", "em++"), ("c++", "em++"),
                   ("ar", "emar"), ("ranlib", "emranlib")):
    path = os.path.join(shim, name)
    with open(path, "w") as f:
        f.write('#!/bin/sh\nexec "%s" "$@"\n' % os.path.join(em, tool))
    os.chmod(path, 0o755)
env.PrependENVPath("PATH", em)
env.PrependENVPath("PATH", shim)
env.Replace(PROGSUFFIX=".js")

common = ["-pthread", "-sUSE_SDL=2", "-O2"]
prefix = os.path.join(env.subst("$PROJECT_DIR"), "sim", "web-include", "ttl_sim_web_prefix.h")
env.Append(CCFLAGS=["-include", prefix])
env.Append(CCFLAGS=common, CPPPATH=[os.path.join(ossl, "include")])
env.Append(
    LIBPATH=[os.path.join(ossl, "lib")],
    LIBS=["crypto", "idbfs.js"],
    LINKFLAGS=common + [
        "-sASYNCIFY",
        "-sASYNCIFY_STACK_SIZE=65536",
        "-sSTACK_SIZE=1048576",
        "-sDEFAULT_PTHREAD_STACK_SIZE=1048576",
        "-sINITIAL_MEMORY=256MB",
        "-sPTHREAD_POOL_SIZE=8",
        "-sFORCE_FILESYSTEM",
        "-sEXPORTED_RUNTIME_METHODS=FS,IDBFS,ENV,callMain",
        "-sEXIT_RUNTIME=0",
        "-sENVIRONMENT=web,worker",
    ],
)
