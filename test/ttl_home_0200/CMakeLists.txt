add_executable(TtlHome0200Test
  TtlHome0200Test.cpp
  ${REPO_ROOT}/src/ttl/TtlRollbackList.cpp
)

target_include_directories(TtlHome0200Test PRIVATE
  ${REPO_ROOT}/src
)

target_compile_options(TtlHome0200Test PRIVATE
  -Wall
  -Wextra
  -pedantic
  -Werror
)

target_link_libraries(TtlHome0200Test PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(TtlHome0200Test)
