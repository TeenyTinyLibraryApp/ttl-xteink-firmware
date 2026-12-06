add_executable(ClickCounterTest
  ClickCounterTest.cpp
)

target_include_directories(ClickCounterTest PRIVATE
  ${REPO_ROOT}/src
)

target_compile_options(ClickCounterTest PRIVATE
  -Wall
  -Wextra
  -pedantic
  -Werror
)

target_link_libraries(ClickCounterTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ClickCounterTest)
