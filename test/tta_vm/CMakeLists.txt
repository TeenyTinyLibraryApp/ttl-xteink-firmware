# Teeny Tiny Apps: runner adapter (vendored wasm3) + pure TTA rules, host-side.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(arduinojson)
FetchContent_GetProperties(arduinojson)

file(GLOB TTA_WASM3_SOURCES ${REPO_ROOT}/lib/TtaWasm3/src/*.c)
add_library(tta_wasm3 STATIC ${TTA_WASM3_SOURCES})
target_include_directories(tta_wasm3 SYSTEM PUBLIC ${REPO_ROOT}/lib/TtaWasm3/src)
# Same feature flags as lib/TtaWasm3/library.json (M3_IN_IRAM only matters on ESP32).
target_compile_definitions(tta_wasm3 PUBLIC d_m3HasFloat=0 d_m3VerboseErrorMessages=0 d_m3LogOutput=0)
target_compile_options(tta_wasm3 PRIVATE -w)

add_executable(TtaVmTest
  TtaVmTest.cpp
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
target_include_directories(TtaVmTest PRIVATE ${REPO_ROOT}/src)
target_include_directories(TtaVmTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
target_compile_options(TtaVmTest PRIVATE -Wall -Wextra -pedantic -Werror)
target_link_libraries(TtaVmTest PRIVATE crosspoint_test_common tta_wasm3 GTest::gtest_main)
gtest_discover_tests(TtaVmTest)
