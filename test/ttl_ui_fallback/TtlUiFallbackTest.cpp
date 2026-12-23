#include <gtest/gtest.h>

#include "ttl/TtlUiFallback.h"

namespace {

SdCardFontFamilyInfo familyWith(std::initializer_list<uint8_t> sizes) {
  SdCardFontFamilyInfo family;
  family.name = "NotoSansTamil";
  for (const uint8_t size : sizes) {
    SdCardFontFileInfo file;
    file.pointSize = size;
    file.style = 0;
    family.files.push_back(std::move(file));
  }
  return family;
}

}  // namespace

TEST(TtlUiFallback, ExactSizesAreKept) {
  const auto family = familyWith({8, 10, 12, 14});
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 8), 8);
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 10), 10);
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 12), 12);
}

TEST(TtlUiFallback, MissingSmallSizesBorrowTheNearestShippedSize) {
  // NotoSansTamil .cpfont from 12 pt up: 8 pt and 10 pt UI text had no Tamil fallback.
  const auto family = familyWith({12, 14, 16});
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 8), 12);
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 10), 12);
  EXPECT_EQ(ttl::uiFallbackPointSize(family, 12), 12);
}

TEST(TtlUiFallback, SharedFontIsUnloadedOnlyOnceAndNeverTheReaderFont) {
  const int readerId = 7;
  const int ids[3] = {42, 42, 42};  // 8, 10 and 12 pt UI all borrow the 12 pt file
  int unloaded = 0;
  for (size_t i = 0; i < 3; ++i) {
    if (ids[i] != 0 && ids[i] != readerId && !ttl::cpfontUiIdSeenBefore(ids, i)) ++unloaded;
  }
  EXPECT_EQ(unloaded, 1);

  const int readerShared[3] = {7, 7, 9};
  unloaded = 0;
  for (size_t i = 0; i < 3; ++i) {
    if (readerShared[i] != 0 && readerShared[i] != readerId && !ttl::cpfontUiIdSeenBefore(readerShared, i)) ++unloaded;
  }
  EXPECT_EQ(unloaded, 1);
}
