add_executable(TtlUiFallbackTest
  TtlUiFallbackTest.cpp
  ${REPO_ROOT}/lib/EpdFont/SdCardFontRegistry.cpp
)
target_include_directories(TtlUiFallbackTest PRIVATE
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/EpdFont
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/test/library_builder/stubs
)
target_link_libraries(TtlUiFallbackTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(TtlUiFallbackTest)
