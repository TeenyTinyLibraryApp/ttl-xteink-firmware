add_executable(LibraryShelfTest
  LibraryShelfTest.cpp
  ${REPO_ROOT}/src/apps/LibraryShelfLayout.cpp
)

target_include_directories(LibraryShelfTest PRIVATE
  ${REPO_ROOT}/src
)

target_compile_options(LibraryShelfTest PRIVATE
  -Wall
  -Wextra
  -pedantic
  -Werror
)

target_link_libraries(LibraryShelfTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(LibraryShelfTest)
