# Teeny Tiny Apps: runner adapter (vendored wasm3) + pure TTA rules, host-side.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(arduinojson)
FetchContent_GetProperties(arduinojson)

file(GLOB TTA_WASM3_SOURCES ${REPO_ROOT}/lib/TtaWasm3/src/*.c)
set(TTA_VM_TEST_SOURCES
  TtaVmTest.cpp
  TtaTouchNavTest.cpp
  TtaInstallTest.cpp
  TtaSyncTest.cpp
  TtaViewTest.cpp
  TtaEngineTest.cpp
  TtaNewsAppTest.cpp
  TtaBlogsAppTest.cpp
  TtaAppPrefsTest.cpp
  ${REPO_ROOT}/src/tta/TtaVm.cpp
  ${REPO_ROOT}/src/tta/TtaHostView.cpp
  ${REPO_ROOT}/src/tta/TtaManifest.cpp
  ${REPO_ROOT}/src/tta/TtaSwap.cpp
  ${REPO_ROOT}/src/tta/TtaPackage.cpp
  ${REPO_ROOT}/src/tta/TtaSyncPlan.cpp
  ${REPO_ROOT}/src/tta/TtaFetchPlan.cpp
  ${REPO_ROOT}/src/tta/engine/EngineCore.cpp
  ${REPO_ROOT}/src/apps/AppPrefs.cpp
)

# One wasm3 build plus the whole TTA suite (real Click/Probe/News/Blogs wasm) per dispatch mode.
# Extra arguments are wasm3 compile definitions.
function(tta_vm_suite TARGET LIB)
  add_library(${LIB} STATIC ${TTA_WASM3_SOURCES})
  target_include_directories(${LIB} SYSTEM PUBLIC ${REPO_ROOT}/lib/TtaWasm3/src)
  # Same feature flags as lib/TtaWasm3/library.json (M3_IN_IRAM only matters on ESP32).
  target_compile_definitions(${LIB} PUBLIC d_m3HasFloat=0 d_m3VerboseErrorMessages=0 d_m3LogOutput=0 ${ARGN})
  target_compile_options(${LIB} PRIVATE -w)
  add_executable(${TARGET} ${TTA_VM_TEST_SOURCES})
  target_include_directories(${TARGET} PRIVATE ${REPO_ROOT}/src)
  target_include_directories(${TARGET} SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
  target_compile_options(${TARGET} PRIVATE -Wall -Wextra -pedantic -Werror)
  target_link_libraries(${TARGET} PRIVATE crosspoint_test_common ${LIB} GTest::gtest_main)
endfunction()

# Direct tail-call dispatch (ESP32-C3 and hosts).
tta_vm_suite(TtaVmTest tta_wasm3)
gtest_discover_tests(TtaVmTest)

# Trampoline dispatch, as on the ESP32-S3 (Xtensa) X4 Pro, with the device's 3 KB native-stack cap and no
# sibling calls: if an op still recursed into the next one, the real apps would trap "stack overflow" here.
tta_vm_suite(TtaVmTrampolineTest tta_wasm3_trampoline d_m3TrampolineDispatch=1 d_m3MaxNativeStack=3072)
target_compile_options(tta_wasm3_trampoline PRIVATE -fno-optimize-sibling-calls)
gtest_discover_tests(TtaVmTrampolineTest TEST_PREFIX "Trampoline.")
