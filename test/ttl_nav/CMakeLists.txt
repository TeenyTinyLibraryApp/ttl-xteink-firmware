add_executable(TtlNavTest
  TtlNavTest.cpp
  ${REPO_ROOT}/src/apps/NavPath.cpp
  ${REPO_ROOT}/src/apps/FeedSources.cpp
  ${REPO_ROOT}/src/ttl/TtlSyncCore.cpp
)

target_include_directories(TtlNavTest PRIVATE
  ${REPO_ROOT}/src
)

target_compile_options(TtlNavTest PRIVATE
  -Wall
  -Wextra
  -pedantic
  -Werror
)

target_link_libraries(TtlNavTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(TtlNavTest)
