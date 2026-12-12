add_executable(TtlSleepSyncTest
  TtlSleepSyncTest.cpp
  ${REPO_ROOT}/src/apps/TtlSleepSyncRules.cpp
)

target_include_directories(TtlSleepSyncTest PRIVATE
  ${REPO_ROOT}/src
)

target_compile_options(TtlSleepSyncTest PRIVATE
  -Wall
  -Wextra
  -pedantic
  -Werror
)

target_link_libraries(TtlSleepSyncTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(TtlSleepSyncTest)
