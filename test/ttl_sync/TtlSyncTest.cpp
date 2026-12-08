#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

#include "ttl/TtlSyncCore.h"

namespace {

std::string readFile(const std::string& path) {
  std::ifstream input(path);
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::string repoFile(const std::string& relative) { return readFile(std::string(TTL_REPO_ROOT) + "/" + relative); }

}  // namespace

TEST(TtlVersion, LabelIsTheRelease) {
  EXPECT_STREQ(ttl::kVersionNumber, "0.10.0");
  EXPECT_EQ(std::string(ttl::kVersionLabel), std::string("TTL ") + ttl::kVersionNumber);
  EXPECT_TRUE(ttl::kFirmwareOtaEnabled);
  EXPECT_STREQ(ttl::kDefaultServerUrl, "https://teenytinylibrary.app");
  EXPECT_STREQ(ttl::kBookDirectory, "/TTL");
  EXPECT_STREQ(ttl::kSystemDirectory, "/TTL/System");
  EXPECT_STREQ(ttl::kSystemInDirectory, "/TTL/System/In");
  EXPECT_STREQ(ttl::kSystemOutDirectory, "/TTL/System/Out");
  EXPECT_STREQ(ttl::kSyncLogPath, "/TTL/System/Out/ttl-sync-log.txt");
  EXPECT_STREQ(ttl::kLegacySyncLogPath, "/TTL/ttl-sync-log.txt");
  EXPECT_STREQ(ttl::kCrashReportPath, "/TTL/System/Out/crash_report.txt");
  EXPECT_STREQ(ttl::kLegacyCrashReportPath, "/crash_report.txt");
  EXPECT_STREQ(ttl::kOutStatePath, "/TTL/System/In/out-state.txt");
  EXPECT_EQ(ttl::kMaxSyncLogBytes, 12 * 1024);
  EXPECT_EQ(ttl::kMaxCrashReportBytes, 8 * 1024);
}

TEST(TtlVersion, ReleaseSourcesKeepTheVersion) {
  const std::string ini = repoFile("platformio.ini");
  EXPECT_NE(ini.find("version = 0.10.0"), std::string::npos);
  EXPECT_NE(ini.find("-DTTL_VERSION_NUMBER=\\\"0.10.0\\\""), std::string::npos);
  EXPECT_NE(ini.find("-DTTL_DISABLE_FIRMWARE_OTA=1"), std::string::npos);
  EXPECT_EQ(ini.find("-DCROSSPOINT_VERSION=\\\"${crosspoint.version}\\\""), std::string::npos);
  EXPECT_NE(ini.find("-DCROSSPOINT_VERSION=\\\"TTL ${crosspoint.version}\\\""), std::string::npos);

  const std::string branch = repoFile("scripts/git_branch.py");
  EXPECT_NE(branch.find("version_string = f'TTL {base_version}'"), std::string::npos);
  EXPECT_EQ(branch.find("-dev-"), std::string::npos);

  const std::string settings = repoFile("src/activities/settings/SettingsActivity.cpp");
  EXPECT_NE(settings.find("#ifndef TTL_DISABLE_FIRMWARE_OTA"), std::string::npos);
  const std::string main = repoFile("src/main.cpp");
  EXPECT_NE(main.find("#ifndef TTL_DISABLE_FIRMWARE_OTA"), std::string::npos);
}

TEST(TtlUrl, NormalizesThePortalRoot) {
  std::string out;
  std::string error;
  EXPECT_TRUE(ttl::ttlNormalizeServerUrl("  ", out, error));
  EXPECT_EQ(out, ttl::kDefaultServerUrl);

  EXPECT_TRUE(ttl::ttlNormalizeServerUrl("https://teenytinylibrary.app/api/sync/login/", out, error));
  EXPECT_EQ(out, "https://teenytinylibrary.app");
  EXPECT_EQ(ttl::ttlManifestUrl(out), "https://teenytinylibrary.app/api/sync/manifest");

  EXPECT_TRUE(ttl::ttlNormalizeServerUrl("https://example.test/base/api/sync", out, error));
  EXPECT_EQ(out, "https://example.test/base");

  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("https://user:secret@teenytinylibrary.app", out, error));
  EXPECT_TRUE(out.empty());
  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("ftp://teenytinylibrary.app", out, error));
  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("https://teenytinylibrary.app/path?x=1", out, error));
}

TEST(TtlNews, UsesTheManifestShapedNewsList) {
  EXPECT_EQ(ttl::ttlNewsManifestUrl("https://teenytinylibrary.app"),
            "https://teenytinylibrary.app/api/device/news?format=tsv");
  EXPECT_EQ(ttl::ttlNewsArticleUrl("https://teenytinylibrary.app", "d12c1ad18a58481a00dc"),
            "https://teenytinylibrary.app/api/device/news/d12c1ad18a58481a00dc");
  EXPECT_STREQ(ttl::kNewsDirectory, "/TTL/System/Apps/news/In");
  EXPECT_STREQ(ttl::kNewsIndexPath, "/TTL/System/Apps/news/In/news-index.tsv");
  EXPECT_STREQ(ttl::kLegacyNewsDirectory, "/TTL/News");
  EXPECT_STREQ(ttl::kLegacySystemNewsIndexPath, "/TTL/System/In/news-index.tsv");
  EXPECT_STREQ(ttl::kLegacyNewsIndexPath, "/TTL/News/index.tsv");
}

TEST(TtlSystemFiles, BuildsTheUploadUrl) {
  EXPECT_EQ(ttl::ttlSystemFilesUrl("https://teenytinylibrary.app", "ttl-sync-log.txt"),
            "https://teenytinylibrary.app/api/device/system-files?name=ttl-sync-log.txt");
  EXPECT_EQ(ttl::ttlSystemFilesUrl("https://teenytinylibrary.app", "crash_report.txt"),
            "https://teenytinylibrary.app/api/device/system-files?name=crash_report.txt");
}

TEST(TtlSystemFiles, TracksDirtyAndUploadedOutState) {
  EXPECT_FALSE(ttl::ttlOutStateIsUploaded("", "ttl-sync-log.txt"));
  EXPECT_FALSE(ttl::ttlOutStateIsUploaded("# comment\n", "ttl-sync-log.txt"));

  const std::string uploaded = ttl::ttlOutStateSetUploaded("", "ttl-sync-log.txt", true);
  EXPECT_EQ(uploaded, "ttl-sync-log.txt\n");
  EXPECT_TRUE(ttl::ttlOutStateIsUploaded(uploaded, "ttl-sync-log.txt"));
  EXPECT_FALSE(ttl::ttlOutStateIsUploaded(uploaded, "crash_report.txt"));

  const std::string both = ttl::ttlOutStateSetUploaded(uploaded, "crash_report.txt", true);
  EXPECT_TRUE(ttl::ttlOutStateIsUploaded(both, "ttl-sync-log.txt"));
  EXPECT_TRUE(ttl::ttlOutStateIsUploaded(both, "crash_report.txt"));

  const std::string dirtyLog = ttl::ttlOutStateSetUploaded(both, "ttl-sync-log.txt", false);
  EXPECT_FALSE(ttl::ttlOutStateIsUploaded(dirtyLog, "ttl-sync-log.txt"));
  EXPECT_TRUE(ttl::ttlOutStateIsUploaded(dirtyLog, "crash_report.txt"));
  EXPECT_EQ(dirtyLog, "crash_report.txt\n");

  // A new log line or crash report clears the uploaded flag so the next
  // "Upload system files" send is not skipped.
  EXPECT_EQ(ttl::ttlOutStateSetUploaded(uploaded, "ttl-sync-log.txt", false), "");
}

TEST(TtlSystemFiles, CapsACrashReportToHeaderAndTail) {
  const std::string header = "Guru Meditation Error\nPANIC: load prohibited\n";
  const std::string mid = std::string(9000, 'x') + "\n";
  const std::string tail = "stack tail line 1\nstack tail line 2\n";
  const std::string text = header + mid + tail;
  const std::string capped = ttl::ttlCapDiagnosticText(text, ttl::kMaxCrashReportBytes);
  EXPECT_LE(capped.size(), ttl::kMaxCrashReportBytes);
  EXPECT_TRUE(capped.find("Guru Meditation Error") == 0);
  EXPECT_NE(capped.find("stack tail line 2"), std::string::npos);
  EXPECT_NE(capped.find("...\n"), std::string::npos);
  EXPECT_EQ(ttl::ttlCapDiagnosticText("short", 100), "short");
}

TEST(TtlNews, OwnsOnlyNewsArticleFiles) {
  EXPECT_TRUE(ttl::ttlIsNewsFilename("news-0123456789abcdef0123.epub"));
  EXPECT_FALSE(ttl::ttlIsNewsFilename("news-.epub"));
  EXPECT_FALSE(ttl::ttlIsNewsFilename("Dune.epub"));
  EXPECT_FALSE(ttl::ttlIsNewsFilename("news-abc.txt"));
  EXPECT_FALSE(ttl::ttlIsNewsFilename("sub/news-abc.epub"));
}

TEST(TtlNews, ParsesOptionalSourceAndSection) {
  const char* json =
      "[{\"id\":\"a1\",\"title\":\"A tale\",\"author\":\"The Hindu\",\"filename\":\"news-a1.epub\","
      "\"file_size\":12,\"source\":\"The Hindu\",\"section\":\"Sport\"}]";
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseManifest(json, books, error)) << error;
  ASSERT_EQ(books.size(), 1u);
  EXPECT_EQ(books[0].source, "The Hindu");
  EXPECT_EQ(books[0].section, "Sport");
}

TEST(TtlNews, BuildsAndParsesTheHeadlineIndex) {
  const std::string line = ttl::ttlFormatNewsIndexLine({"news-abc.epub", "BBC News", "World", "A story now"});
  EXPECT_EQ(std::count(line.begin(), line.end(), '\t'), 3);
  EXPECT_EQ(line.back(), '\n');
  EXPECT_EQ(ttl::ttlSanitizeTsvField(std::string("A") + "\t" + "B\r\nC"), "A B  C");
  EXPECT_EQ(ttl::ttlSanitizeTsvField("plain"), "plain");

  std::vector<ttl::TtlNewsIndexEntry> entries;
  const std::string text = std::string("news-a.epub") + "\t" + "The Hindu" + "\t" + "India" + "\t" + "First" + "\n" +
                           "news-b.epub" + "\t" + "The Hindu" + "\t" + "Sport" + "\t" + "Second" + "\n" +
                           "news-c.epub" + "\t" + "BBC News" + "\t" + "World" + "\t" + "Third" + "\n";
  ASSERT_TRUE(ttl::ttlParseNewsIndex(text, entries));
  ASSERT_EQ(entries.size(), 3u);
  EXPECT_EQ(entries[0].source, "The Hindu");
  EXPECT_EQ(entries[0].section, "India");
  EXPECT_EQ(entries[0].title, "First");
  const auto sources = ttl::ttlNewsSources(entries);
  ASSERT_EQ(sources.size(), 2u);
  EXPECT_EQ(sources[0], "The Hindu");
  EXPECT_EQ(sources[1], "BBC News");
  const auto sections = ttl::ttlNewsSections(entries, "The Hindu");
  ASSERT_EQ(sections.size(), 2u);
  EXPECT_EQ(sections[0], "India");
  EXPECT_EQ(sections[1], "Sport");
  EXPECT_TRUE(ttl::ttlIsNewsBookPath("/TTL/System/Apps/news/In/news-a.epub"));
  EXPECT_FALSE(ttl::ttlIsNewsBookPath("/TTL/News/news-a.epub"));  // moved at boot in 0.9.0
  EXPECT_FALSE(ttl::ttlIsNewsBookPath("/TTL/System/Apps/news/Input/news-a.epub"));
  EXPECT_FALSE(ttl::ttlIsNewsBookPath("/TTL/System/Apps/news/In/"));
  EXPECT_FALSE(ttl::ttlIsNewsBookPath("/TTL/Dune.epub"));
}

TEST(TtlNews, BuildsAFullWidthTocAndHopsSections) {
  const std::vector<ttl::TtlNewsIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "First India"}, {"news-b.epub", "The Hindu", "India", "Second India"},
      {"news-c.epub", "The Hindu", "Sport", "First Sport"}, {"news-d.epub", "The Hindu", "Sport", "Second Sport"},
      {"news-e.epub", "BBC News", "World", "Only World"},
  };
  const auto hindu = ttl::ttlBuildNewsToc(entries, "The Hindu");
  ASSERT_EQ(hindu.size(), 6u);
  EXPECT_EQ(hindu[0].kind, ttl::TtlNewsTocKind::Section);
  EXPECT_EQ(hindu[0].label, "India");
  EXPECT_EQ(hindu[1].kind, ttl::TtlNewsTocKind::Article);
  EXPECT_EQ(hindu[1].number, 1);
  EXPECT_EQ(hindu[1].articleIndex, 0);
  EXPECT_EQ(hindu[2].number, 2);
  EXPECT_EQ(hindu[3].kind, ttl::TtlNewsTocKind::Section);
  EXPECT_EQ(hindu[3].label, "Sport");
  EXPECT_EQ(hindu[4].number, 3);
  EXPECT_EQ(hindu[4].articleIndex, 2);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(hindu, 1, 1), 4);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(hindu, 4, 1), 4);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(hindu, 4, -1), 1);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(hindu, 1, -1), 1);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(hindu, 0, 1), 4);

  const auto bbc = ttl::ttlBuildNewsToc(entries, "BBC News");
  ASSERT_EQ(bbc.size(), 1u);
  EXPECT_EQ(bbc[0].kind, ttl::TtlNewsTocKind::Article);
  EXPECT_EQ(bbc[0].label, "Only World");
  EXPECT_EQ(bbc[0].number, 1);
  EXPECT_EQ(ttl::ttlNewsTocSectionHop(bbc, 0, 1), 0);
}

TEST(TtlNews, ParsesEmptyOrMissingHeadlineIndexWithoutSources) {
  std::vector<ttl::TtlNewsIndexEntry> entries;
  EXPECT_TRUE(ttl::ttlParseNewsIndex("", entries));
  EXPECT_TRUE(entries.empty());
  EXPECT_TRUE(ttl::ttlParseNewsIndex("\n\r\n", entries));
  EXPECT_TRUE(entries.empty());
  EXPECT_TRUE(ttl::ttlNewsSources(entries).empty());
  EXPECT_TRUE(ttl::ttlNewsSections(entries, "The Hindu").empty());
  EXPECT_TRUE(ttl::ttlNewsSections({}, "").empty());
}

TEST(TtlSyncError, DescribesRejectedTokensAndBookErrors) {
  EXPECT_EQ(ttl::ttlSyncErrorText(0, "", ""), "Network error");
  EXPECT_EQ(ttl::ttlSyncErrorText(401, "unauthorized", ""), "Pair with code");
  EXPECT_EQ(ttl::ttlSyncErrorText(401, "", "Email or password is incorrect."), "Pair with code");
  EXPECT_EQ(ttl::ttlSyncErrorText(404, "not_found", ""), "Book missing");
  EXPECT_EQ(ttl::ttlSyncErrorText(500, "", std::string(80, 'x')), "Sync failed");
}

TEST(TtlManifest, ParsesThePortalBookArray) {
  const char* json =
      "[{\"id\":\"bk 1\",\"title\":\"Tamil\\nTale\",\"author\":\"A\",\"filename\":\"../Books/Tale.EPUB\","
      "\"file_size\":12,\"updated_at\":\"2026-01-01T00:00:00Z\","
      "\"download_url\":\"https://teenytinylibrary.app/api/sync/download/bk%201\"}]";
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseManifest(json, books, error)) << error;
  ASSERT_EQ(books.size(), 1u);
  EXPECT_EQ(books[0].id, "bk 1");
  EXPECT_EQ(books[0].title, "Tamil\nTale");
  EXPECT_EQ(books[0].author, "A");
  EXPECT_EQ(books[0].filename, "../Books/Tale.EPUB");
  EXPECT_TRUE(books[0].hasFileSize);
  EXPECT_EQ(books[0].fileSize, 12u);
  EXPECT_EQ(ttl::ttlBookLabel(books[0]), "Tamil Tale");

  std::string url;
  ASSERT_TRUE(ttl::ttlBookDownloadUrl("https://teenytinylibrary.app", books[0], url, error));
  EXPECT_EQ(url, "https://teenytinylibrary.app/api/sync/download/bk%201");

  books[0].downloadUrl.clear();
  ASSERT_TRUE(ttl::ttlBookDownloadUrl("https://teenytinylibrary.app", books[0], url, error));
  EXPECT_EQ(url, "https://teenytinylibrary.app/api/sync/download/bk%201");

  EXPECT_FALSE(ttl::ttlParseManifest("{\"books\":[]}", books, error));
  EXPECT_FALSE(ttl::ttlParseManifest("[{\"title\":\"No id\"}]", books, error));
  EXPECT_FALSE(ttl::ttlParseManifest("[{\"id\":\"a\",\"file_size\":\"12\"}]", books, error));
}

TEST(TtlPlan, SkipsOnlyAMatchingSize) {
  EXPECT_EQ(ttl::ttlPlanDownload(true, 12, true, 12), ttl::TtlBookAction::Skip);
  EXPECT_EQ(ttl::ttlPlanDownload(true, 0, true, 0), ttl::TtlBookAction::Skip);
  EXPECT_EQ(ttl::ttlPlanDownload(true, 11, true, 12), ttl::TtlBookAction::Download);
  EXPECT_EQ(ttl::ttlPlanDownload(false, 12, true, 12), ttl::TtlBookAction::Download);
  EXPECT_EQ(ttl::ttlPlanDownload(true, 12, false, 0), ttl::TtlBookAction::Download);
}

TEST(TtlFilename, StaysASingleEpubSegment) {
  EXPECT_EQ(ttl::ttlSanitizeFilename("../../Books/Tale.EPUB", "id"), "Tale.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("CON", "id"), "_CON.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("com1.epub", "id"), "_com1.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("???", ""), "___.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("", ""), "book.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("", "a/b"), "b.epub");
  EXPECT_EQ(ttl::ttlSanitizeFilename("தமிழ்.epub", "id"), "தமிழ்.epub");

  const std::string longName(200, 'a');
  const std::string safe = ttl::ttlSanitizeFilename(longName + "\u0BA4", "id");
  EXPECT_LE(safe.size(), 120u);
  EXPECT_EQ(safe.substr(safe.size() - 5), ".epub");
  EXPECT_EQ(static_cast<unsigned char>(safe[safe.size() - 6]), 'a');
}

TEST(TtlSemVer, ComparesMajorMinorPatchNumerically) {
  EXPECT_LT(ttl::compareSemVer("0.1.1", "0.2.0"), 0);
  EXPECT_EQ(ttl::compareSemVer("0.2.0", "0.2.0"), 0);
  EXPECT_GT(ttl::compareSemVer("0.10.0", "0.2.0"), 0);
  EXPECT_EQ(ttl::compareSemVer("v0.2.0", "TTL 0.2.0"), 0);
  EXPECT_EQ(ttl::compareSemVer("TTL 0.2.0", "0.2.0"), 0);
  EXPECT_EQ(ttl::compareSemVer("ttl 0.2", "0.2.0"), 0);
  EXPECT_LT(ttl::compareSemVer("0.2.0", "0.2.1"), 0);
  EXPECT_GT(ttl::compareSemVer("1.0.0", "0.9.9"), 0);
  // A pre-release (spike/test build) sorts before its release, so 0.7.0 still updates a 0.7.0-spike device.
  EXPECT_LT(ttl::compareSemVer("0.7.0-spike", "0.7.0"), 0);
  EXPECT_GT(ttl::compareSemVer("0.7.0", "TTL 0.7.0-spike"), 0);
  EXPECT_GT(ttl::compareSemVer("0.7.0", "0.6.1"), 0);  // the release is offered to a 0.6.1 device
  EXPECT_EQ(ttl::compareSemVer("0.7.0", "0.7.0"), 0);
}

TEST(TtlFirmwareManifest, ParsesThePortalObject) {
  const char* json =
      "{\"device\":\"xteink-x4\",\"version\":\"0.2.0\",\"filename\":\"ttl-x4-v0.2.0.bin\","
      "\"download_url\":\"https://teenytinylibrary.app/firmware/ttl-x4-v0.2.0.bin\","
      "\"size\":5757440,\"sha256\":\"0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef\","
      "\"notes\":\"Short release note\"}";
  ttl::TtlFirmwareManifest manifest;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseFirmwareManifest(json, manifest, error)) << error;
  EXPECT_EQ(manifest.device, "xteink-x4");
  EXPECT_EQ(manifest.version, "0.2.0");
  EXPECT_EQ(manifest.filename, "ttl-x4-v0.2.0.bin");
  EXPECT_EQ(manifest.downloadUrl, "https://teenytinylibrary.app/firmware/ttl-x4-v0.2.0.bin");
  EXPECT_EQ(manifest.size, 5757440u);
  EXPECT_EQ(manifest.sha256, "0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef");
  EXPECT_EQ(manifest.notes, "Short release note");
  EXPECT_EQ(ttl::ttlVersionLabel(manifest.version), "TTL 0.2.0");
  EXPECT_EQ(ttl::ttlFormatFirmwareSize(manifest.size), "5.5 MB");
  EXPECT_EQ(ttl::ttlFirmwareLatestUrl("https://teenytinylibrary.app"),
            "https://teenytinylibrary.app/api/firmware/latest");
  EXPECT_TRUE(ttl::ttlFirmwareManifestUsable(manifest, error));
}

TEST(TtlFirmwareManifest, RejectsUnusableFields) {
  auto accept = [](const std::string& json) {
    ttl::TtlFirmwareManifest manifest;
    std::string error;
    return ttl::ttlParseFirmwareManifest(json, manifest, error);
  };
  const std::string sha(64, 'a');
  const std::string good = std::string("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/ttl.bin\",") +
                           "\"size\":5757440,\"sha256\":\"" + sha + "\"}";
  EXPECT_TRUE(accept(good));
  EXPECT_TRUE(accept(std::string("{\"version\":\"0.2.0\",\"download_url\":\"http://example.test/ttl.bin\",") +
                     "\"size\":1,\"sha256\":\"" + sha + "\",\"notes\":\"line\\nbreak\"}"));

  EXPECT_FALSE(
      accept("{\"version\":\"\",\"download_url\":\"https://example.test/a\",\"size\":1,\"sha256\":\"" + sha + "\"}"));
  EXPECT_FALSE(accept("{\"download_url\":\"https://example.test/a\",\"size\":1,\"sha256\":\"" + sha + "\"}"));
  EXPECT_FALSE(accept("{\"version\":\"0.2.0\",\"download_url\":\"ftp://example.test/a\",\"size\":1,\"sha256\":\"" +
                      sha + "\"}"));
  EXPECT_FALSE(accept("{\"version\":\"0.2.0\",\"download_url\":\"https://\",\"size\":1,\"sha256\":\"" + sha + "\"}"));
  EXPECT_FALSE(accept("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/a\",\"size\":0,\"sha256\":\"" +
                      sha + "\"}"));
  EXPECT_FALSE(
      accept("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/a\",\"sha256\":\"" + sha + "\"}"));
  EXPECT_FALSE(accept("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/a\",\"size\":1,\"sha256\":\"" +
                      std::string(63, 'a') + "\"}"));
  EXPECT_FALSE(accept("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/a\",\"size\":1,\"sha256\":\"" +
                      std::string(63, 'a') + "g\"}"));
  EXPECT_FALSE(accept("[]"));
  EXPECT_FALSE(
      accept("{\"version\":\"0.2.0\",\"download_url\":\"https://example.test/a\",\"size\":\"12\",\"sha256\":\"" + sha +
             "\"}"));

  ttl::TtlFirmwareManifest parsed;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseFirmwareManifest(
      std::string("{\"version\":\"0.3.0\",\"download_url\":\"https://example.test/a.bin\",\"size\":12,\"sha256\":\"") +
          sha + "\",\"notes\":\"hello\\nthere\"}",
      parsed, error));
  EXPECT_EQ(parsed.notes, "hello there");

  uint8_t digest[32] = {};
  digest[0] = 0xab;
  digest[31] = 0x0f;
  std::string hex(64, '0');
  hex[0] = 'A';
  hex[1] = 'b';
  hex[62] = '0';
  hex[63] = 'F';
  EXPECT_TRUE(ttl::ttlSha256HexMatches(digest, 32, hex));
  EXPECT_FALSE(ttl::ttlSha256HexMatches(digest, 32, std::string(64, '0')));
  EXPECT_FALSE(ttl::ttlSha256HexMatches(digest, 31, hex));
  EXPECT_EQ(ttl::ttlClipNote(std::string(80, 'a'), 20).size(), 20u);
  EXPECT_EQ(ttl::ttlClipNote(std::string(80, 'a'), 20).substr(17), "...");
}

TEST(TtlPair, FormatsTheDeviceIdAndRequest) {
  EXPECT_EQ(ttl::ttlFormatDeviceId(0xAABBCCDDEEFFULL), "x4-aabbccddeeff");
  EXPECT_EQ(ttl::ttlFormatDeviceId(0x1122334455667788ULL), "x4-334455667788");
  EXPECT_EQ(ttl::ttlFormatDeviceId(0), "x4-000000000000");
  EXPECT_EQ(ttl::ttlPairStartUrl("https://teenytinylibrary.app"), "https://teenytinylibrary.app/api/device/pair/start");
  EXPECT_EQ(ttl::ttlPairPollUrl("https://teenytinylibrary.app"), "https://teenytinylibrary.app/api/device/pair/poll");
  EXPECT_EQ(ttl::ttlMeUrl("https://teenytinylibrary.app"), "https://teenytinylibrary.app/api/sync/me");
  EXPECT_EQ(ttl::ttlBuildPairStartJson("x4-aabbccddeeff"),
            std::string("{\"device_id\":\"x4-aabbccddeeff\",\"model\":\"xteink-x4\",\"fw_version\":\"") +
                ttl::kVersionNumber + "\"}");
  EXPECT_EQ(ttl::ttlBuildPairPollJson("ab\"c"), "{\"poll_token\":\"ab\\\"c\"}");
}

TEST(TtlPair, ParsesStartAndPoll) {
  const auto started = ttl::ttlParsePairStart(
      200, "{\"code\":\"482193\",\"poll_token\":\"abcdefghijklmnopqrst\",\"expires_in\":600,\"interval\":5}");
  EXPECT_TRUE(started.ok);
  EXPECT_EQ(started.code, "482193");
  EXPECT_EQ(started.pollToken, "abcdefghijklmnopqrst");
  EXPECT_EQ(started.intervalSeconds, 5);
  EXPECT_EQ(started.expiresInSeconds, 600);

  const auto extra = ttl::ttlParsePairStart(
      200, "{\"ok\":true,\"code\":\"AB12-CD\",\"poll_token\":\"abcd1234\",\"expires_in\":90,\"interval\":0}");
  EXPECT_TRUE(extra.ok);
  EXPECT_EQ(extra.code, "AB12-CD");
  EXPECT_EQ(extra.intervalSeconds, 5);
  EXPECT_EQ(extra.expiresInSeconds, 90);

  const auto clamped = ttl::ttlParsePairStart(
      200, "{\"code\":\"ABCDEFGH\",\"poll_token\":\"abcd1234\",\"expires_in\":9,\"interval\":90}");
  EXPECT_TRUE(clamped.ok);
  EXPECT_EQ(clamped.intervalSeconds, 60);
  EXPECT_EQ(clamped.expiresInSeconds, 600);

  const auto badBody = ttl::ttlParsePairStart(400, "{\"code\":\"482193\",\"poll_token\":\"abcdefghijklmnopqrst\"}");
  EXPECT_FALSE(badBody.ok);
  EXPECT_TRUE(badBody.code.empty());
  EXPECT_EQ(badBody.message, "Could not pair");
  EXPECT_EQ(ttl::ttlParsePairStart(429, "{}").message, "Too many attempts");
  EXPECT_EQ(ttl::ttlParsePairStart(0, "").message, "Network error");
  EXPECT_FALSE(ttl::ttlParsePairStart(200, "{\"code\":\"12\",\"poll_token\":\"abcd1234\"}").ok);
  EXPECT_FALSE(ttl::ttlParsePairStart(200, "{\"code\":\"482193\",\"poll_token\":\"short\"}").ok);

  const auto pending = ttl::ttlParsePairPoll(200, "{\"status\":\"pending\"}");
  EXPECT_EQ(pending.kind, ttl::TtlPairPollKind::Pending);

  const auto paired = ttl::ttlParsePairPoll(
      200, "{\"status\":\"paired\",\"device_token\":\"abcdefghijklmnopqrst\",\"user_display\":\"Ada\\nLovelace\"}");
  EXPECT_EQ(paired.kind, ttl::TtlPairPollKind::Paired);
  EXPECT_EQ(paired.deviceToken, "abcdefghijklmnopqrst");
  EXPECT_EQ(paired.userDisplay, "Ada Lovelace");

  const auto nullName = ttl::ttlParsePairPoll(
      200, "{\"status\":\"paired\",\"device_token\":\"abcdefghijklmnopqrst\",\"user_display\":null}");
  EXPECT_EQ(nullName.kind, ttl::TtlPairPollKind::Paired);
  EXPECT_TRUE(nullName.userDisplay.empty());

  EXPECT_EQ(ttl::ttlParsePairPoll(200, "{\"status\":\"paired\",\"device_token\":\"short-token\"}").kind,
            ttl::TtlPairPollKind::Failed);
  EXPECT_EQ(ttl::ttlParsePairPoll(410, "{\"status\":\"expired\"}").kind, ttl::TtlPairPollKind::Expired);
  EXPECT_EQ(ttl::ttlParsePairPoll(200, "{\"status\":\"expired\"}").kind, ttl::TtlPairPollKind::Expired);
  EXPECT_EQ(ttl::ttlParsePairPoll(404, "{\"status\":\"unknown\"}").kind, ttl::TtlPairPollKind::Unknown);
  EXPECT_EQ(ttl::ttlParsePairPoll(0, "").kind, ttl::TtlPairPollKind::Retry);
  EXPECT_EQ(ttl::ttlParsePairPoll(429, "{}").kind, ttl::TtlPairPollKind::Retry);
  EXPECT_EQ(ttl::ttlParsePairPoll(429, "{}").message, "Too many attempts");
  EXPECT_EQ(ttl::ttlParsePairPoll(500, "").message, "Network error");

  std::string display;
  EXPECT_TRUE(ttl::ttlParseMeResponse(200, "{\"user_display\":\"ada@example.com\"}", display));
  EXPECT_EQ(display, "ada@example.com");
  EXPECT_TRUE(ttl::ttlParseMeResponse(200, "{\"ok\":true,\"user_display\":\"\"}", display));
  EXPECT_TRUE(display.empty());
  EXPECT_FALSE(ttl::ttlParseMeResponse(401, "{\"user_display\":\"ada@example.com\"}", display));
  EXPECT_TRUE(display.empty());
}

TEST(TtlLog, SummaryAndLinesStaySingleLine) {
  EXPECT_EQ(ttl::ttlSyncSummary(2, 3, 1), "Saved 2, skipped 3, failed 1");
  EXPECT_EQ(ttl::ttlFormatLogLine("2026-01-01T00:00:00Z", "saved\nTamil"), "2026-01-01T00:00:00Z saved Tamil");
}

TEST(TtlNewsRead, MarksLoadsAndPrunesCompletedFilenames) {
  EXPECT_STREQ(ttl::kNewsReadPath, "/TTL/System/Apps/news/Out/read.txt");
  EXPECT_STREQ(ttl::kLegacyNewsReadPath, "/TTL/System/In/news-read.txt");
  EXPECT_STREQ(ttl::kLegacyNewsCursorPath, "/TTL/System/In/news-cursor.txt");
  EXPECT_EQ(ttl::ttlNewsFilenameFromPath("/TTL/News/news-abc.epub"), "news-abc.epub");
  EXPECT_EQ(ttl::ttlNewsFilenameFromPath("news-abc.epub"), "news-abc.epub");

  std::vector<std::string> read;
  EXPECT_TRUE(ttl::ttlParseNewsRead("# comment\nnews-a.epub\n\nnews-b.epub\nnews-a.epub\n", read));
  EXPECT_EQ(read, (std::vector<std::string>{"news-a.epub", "news-b.epub"}));
  EXPECT_TRUE(ttl::ttlNewsIsRead(read, "news-a.epub"));
  EXPECT_FALSE(ttl::ttlNewsIsRead(read, "news-c.epub"));
  EXPECT_EQ(ttl::ttlFormatNewsRead(read), "news-a.epub\nnews-b.epub\n");

  const auto marked = ttl::ttlMarkNewsRead(read, "news-c.epub");
  EXPECT_EQ(marked, (std::vector<std::string>{"news-a.epub", "news-b.epub", "news-c.epub"}));
  EXPECT_EQ(ttl::ttlMarkNewsRead(marked, "news-a.epub"), marked);

  std::vector<ttl::TtlNewsIndexEntry> entries;
  entries.push_back({"news-a.epub", "The Hindu", "Top", "One"});
  entries.push_back({"news-c.epub", "The Hindu", "World", "Three"});
  EXPECT_EQ(ttl::ttlPruneNewsRead(marked, entries), (std::vector<std::string>{"news-a.epub", "news-c.epub"}));
}

TEST(TtlNewsRead, SelectsTheNextArticleInTheSection) {
  std::vector<ttl::TtlNewsIndexEntry> articles = {
      {"news-a.epub", "The Hindu", "Top", "One"},
      {"news-b.epub", "The Hindu", "Top", "Two"},
      {"news-c.epub", "The Hindu", "Top", "Three"},
  };
  const std::vector<std::string> none;
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex(articles, 0, none), 1);
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex(articles, 1, none), 2);

  // Last item: prefer the first unread (A was just marked read).
  const auto afterC = ttl::ttlMarkNewsRead(none, "news-c.epub");
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex(articles, 2, afterC), 0);

  const auto aAndC = ttl::ttlMarkNewsRead(afterC, "news-a.epub");
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex(articles, 2, aAndC), 1);

  const auto all = ttl::ttlMarkNewsRead(aAndC, "news-b.epub");
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex(articles, 2, all), 2);
  EXPECT_EQ(ttl::ttlNextNewsArticleIndex({}, 0, none), 0);

  ttl::TtlNewsResume resume;
  resume.source = "The Hindu";
  resume.section = "All";
  resume.articleFilename = "news-b.epub";
  EXPECT_EQ(ttl::ttlFormatNewsResume(resume), "The Hindu\tAll\tnews-b.epub\n");
  ttl::TtlNewsResume parsed;
  EXPECT_TRUE(ttl::ttlParseNewsResume("The Hindu\tAll\tnews-b.epub\n", parsed));
  EXPECT_EQ(parsed.source, "The Hindu");
  EXPECT_EQ(parsed.section, "All");
  EXPECT_EQ(parsed.articleFilename, "news-b.epub");
}

TEST(TtlNews, ParsesACompactTsvManifest) {
  const char* tsv =
      "#ttl-news-v1\n"
      "abc123\tThe Hindu\tTop\t4321\tA headline with a long wrap title\n"
      "def456\tBBC News\tWorld\t1111\tSecond story\n"
      "\n"
      "ghi789\tArs Technica\t\t2000\tTabs  become spaces already\n";
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseNewsManifest(tsv, books, error)) << error;
  ASSERT_EQ(books.size(), 3u);
  EXPECT_EQ(books[0].id, "abc123");
  EXPECT_EQ(books[0].source, "The Hindu");
  EXPECT_EQ(books[0].section, "Top");
  EXPECT_EQ(books[0].fileSize, 4321u);
  EXPECT_TRUE(books[0].hasFileSize);
  EXPECT_EQ(books[0].title, "A headline with a long wrap title");
  EXPECT_EQ(books[0].filename, "news-abc123.epub");
  EXPECT_TRUE(books[0].downloadUrl.empty());
  EXPECT_EQ(books[1].source, "BBC News");
  EXPECT_EQ(books[2].section, "Top");
  EXPECT_EQ(books[2].filename, "news-ghi789.epub");

  const char* json =
      "[{\"id\":\"zzz999\",\"title\":\"JSON fallback\",\"source\":\"Al Jazeera\",\"section\":\"World\","
      "\"filename\":\"news-zzz999.epub\",\"file_size\":9}]";
  books.clear();
  ASSERT_TRUE(ttl::ttlParseNewsManifest(json, books, error)) << error;
  ASSERT_EQ(books.size(), 1u);
  EXPECT_EQ(books[0].id, "zzz999");
  EXPECT_EQ(books[0].source, "Al Jazeera");
}

TEST(TtlNews, CapsAManifestFairlyAcrossSources) {
  std::vector<ttl::TtlBook> books;
  const char* sources[] = {"The Hindu", "BBC News", "Ars Technica"};
  for (int i = 0; i < 12; ++i) {
    for (const char* source : sources) {
      ttl::TtlBook book;
      book.source = source;
      book.author = source;
      book.title = std::string(source) + " " + std::to_string(i);
      book.filename = std::string("news-") + source[0] + std::to_string(i) + ".epub";
      books.push_back(std::move(book));
    }
  }
  ASSERT_EQ(books.size(), 36u);
  ttl::ttlCapNewsManifestFairly(books, 12);
  ASSERT_EQ(books.size(), 12u);
  int hindu = 0, bbc = 0, ars = 0;
  for (const auto& book : books) {
    if (book.source == "The Hindu")
      ++hindu;
    else if (book.source == "BBC News")
      ++bbc;
    else if (book.source == "Ars Technica")
      ++ars;
  }
  EXPECT_EQ(hindu, 4);
  EXPECT_EQ(bbc, 4);
  EXPECT_EQ(ars, 4);
  ttl::ttlCapNewsManifestFairly(books, 12);
  EXPECT_EQ(books.size(), 12u);
}

namespace {

std::vector<ttl::TtlNewsTocRow> articleRows(int count) {
  std::vector<ttl::TtlNewsTocRow> rows(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    rows[static_cast<size_t>(i)].kind = ttl::TtlNewsTocKind::Article;
    rows[static_cast<size_t>(i)].articleIndex = i;
    rows[static_cast<size_t>(i)].number = i + 1;
  }
  return rows;
}

}  // namespace

TEST(TtlNewsPaging, StepsArticlesAndSkipsHeadingsWithoutWrapping) {
  const std::vector<ttl::TtlNewsIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
  };
  const auto rows = ttl::ttlBuildNewsToc(entries, "The Hindu");  // India, A, B, Sport, C
  ASSERT_EQ(rows.size(), 5u);
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 1, 1), 2);
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 2, 1), 4);  // jumps over the Sport heading
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 4, 1), 4);  // clamps at the last article
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 4, -1), 2);
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 1, -1), 1);  // clamps at the first article
  EXPECT_EQ(ttl::ttlNewsTocStepArticle(rows, 0, 1), 1);   // from a heading
  EXPECT_EQ(ttl::ttlNewsTocStepArticle({}, 0, 1), 0);
}

TEST(TtlNewsPaging, SplitsRowsIntoDiscretePages) {
  const auto rows = articleRows(7);
  const std::vector<int> heights(7, 100);
  const auto pages = ttl::ttlPaginateNewsRows(rows, heights, 350);  // 3 rows per page
  ASSERT_EQ(pages.size(), 3u);
  EXPECT_EQ(pages[0].first, 0);
  EXPECT_EQ(pages[0].count, 3);
  EXPECT_EQ(pages[1].first, 3);
  EXPECT_EQ(pages[1].count, 3);
  EXPECT_EQ(pages[2].first, 6);
  EXPECT_EQ(pages[2].count, 1);
  EXPECT_EQ(ttl::ttlNewsPageForRow(pages, 0), 0);
  EXPECT_EQ(ttl::ttlNewsPageForRow(pages, 2), 0);
  EXPECT_EQ(ttl::ttlNewsPageForRow(pages, 3), 1);
  EXPECT_EQ(ttl::ttlNewsPageForRow(pages, 6), 2);
  EXPECT_EQ(ttl::ttlNewsPageForRow(pages, 99), 2);
  EXPECT_EQ(ttl::ttlNewsPageForRow({}, 3), 0);

  // Everything fits: one page, so the UI draws no dots.
  EXPECT_EQ(ttl::ttlPaginateNewsRows(rows, heights, 700).size(), 1u);
  EXPECT_TRUE(ttl::ttlPaginateNewsRows({}, {}, 700).empty());
}

TEST(TtlNewsPaging, TallRowsGetTheirOwnPageAndHeadingsStayWithTheirArticle) {
  const auto rows = articleRows(2);
  EXPECT_EQ(ttl::ttlPaginateNewsRows(rows, {900, 50}, 300).size(), 2u);

  const std::vector<ttl::TtlNewsIndexEntry> entries = {
      {"news-a.epub", "S", "One", "A"},
      {"news-b.epub", "S", "One", "B"},
      {"news-c.epub", "S", "Two", "C"},
  };
  const auto toc = ttl::ttlBuildNewsToc(entries, "S");  // One, A, B, Two, C
  ASSERT_EQ(toc.size(), 5u);
  // Page 1 would end on the "Two" heading; the heading moves to page 2 with C.
  const auto pages = ttl::ttlPaginateNewsRows(toc, {40, 100, 100, 40, 100}, 290);
  ASSERT_EQ(pages.size(), 2u);
  EXPECT_EQ(pages[0].first, 0);
  EXPECT_EQ(pages[0].count, 3);
  EXPECT_EQ(pages[1].first, 3);
  EXPECT_EQ(pages[1].count, 2);
  EXPECT_EQ(toc[static_cast<size_t>(pages[1].first)].kind, ttl::TtlNewsTocKind::Section);
}

TEST(TtlNewsBack, SelectsTheNextArticleOfTheSourceInTocOrder) {
  const std::vector<ttl::TtlNewsIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
      {"news-d.epub", "BBC News", "World", "D"},
  };
  const std::vector<std::string> none;

  ttl::TtlNewsResume saved;
  saved.source = "The Hindu";
  saved.section = "India";
  saved.articleFilename = "news-a.epub";
  auto resume = ttl::ttlNewsResumeAfterArticle(entries, none, "news-a.epub", saved);
  EXPECT_EQ(resume.source, "The Hindu");
  EXPECT_EQ(resume.articleFilename, "news-b.epub");
  EXPECT_EQ(resume.section, "India");

  // The next article may sit in the next section of the same source.
  saved.articleFilename = "news-b.epub";
  resume = ttl::ttlNewsResumeAfterArticle(entries, none, "news-b.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-c.epub");
  EXPECT_EQ(resume.section, "Sport");

  // Without a saved cursor the source comes from the index.
  resume = ttl::ttlNewsResumeAfterArticle(entries, none, "news-a.epub", {});
  EXPECT_EQ(resume.source, "The Hindu");
  EXPECT_EQ(resume.articleFilename, "news-b.epub");

  // Last article: wrap to the first unread, else stay put. Never leaves the source.
  saved.articleFilename = "news-c.epub";
  resume = ttl::ttlNewsResumeAfterArticle(entries, {"news-a.epub"}, "news-c.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-b.epub");
  resume = ttl::ttlNewsResumeAfterArticle(entries, {"news-a.epub", "news-b.epub", "news-c.epub"}, "news-c.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-c.epub");
  EXPECT_EQ(resume.source, "The Hindu");

  // A single-article source stays on that article.
  resume = ttl::ttlNewsResumeAfterArticle(entries, none, "news-d.epub", {});
  EXPECT_EQ(resume.source, "BBC News");
  EXPECT_EQ(resume.articleFilename, "news-d.epub");

  // An article the index no longer lists keeps its name so the News page falls back to the top.
  resume = ttl::ttlNewsResumeAfterArticle(entries, none, "news-gone.epub", {});
  EXPECT_EQ(resume.articleFilename, "news-a.epub");
}

TEST(TtlNewsRetention, ParsesAndFormatsStamps) {
  std::vector<ttl::TtlNewsStamp> stamps;
  ASSERT_TRUE(ttl::ttlParseNewsStamps(
      "# comment\nnews-a.epub\t1790000000\nbroken\nnews-b.epub\tabc\nnews-a.epub\t1\n\r\nnews-c.epub\t1790000500\r\n",
      stamps));
  ASSERT_EQ(stamps.size(), 2u);
  EXPECT_EQ(stamps[0].filename, "news-a.epub");
  EXPECT_EQ(stamps[0].seenAt, 1790000000);
  EXPECT_EQ(stamps[1].filename, "news-c.epub");
  EXPECT_EQ(ttl::ttlFormatNewsStamps(stamps), "news-a.epub\t1790000000\nnews-c.epub\t1790000500\n");
  EXPECT_TRUE(ttl::ttlParseNewsStamps("", stamps));
  EXPECT_TRUE(stamps.empty());
}

TEST(TtlNewsRetention, KeepDaysDefaultsToTwoAndClamps) {
  EXPECT_EQ(ttl::kNewsKeepDaysDefault, 2);
  EXPECT_EQ(ttl::ttlClampNewsKeepDays(0), 1);
  EXPECT_EQ(ttl::ttlClampNewsKeepDays(2), 2);
  EXPECT_EQ(ttl::ttlClampNewsKeepDays(30), 7);
  const std::string settings = repoFile("src/CrossPointSettings.h");
  EXPECT_NE(settings.find("TTL_NEWS_KEEP_DAYS_DEFAULT = 2"), std::string::npos);
  EXPECT_NE(settings.find("uint8_t ttlNewsKeepDays = TTL_NEWS_KEEP_DAYS_DEFAULT"), std::string::npos);
}

TEST(TtlNewsRetention, ExpiresOnlyArticlesOlderThanKeepDays) {
  constexpr int64_t kNow = 1790000000;
  constexpr int64_t kDay = 86400;
  const std::vector<std::string> present = {"news-old.epub", "news-edge.epub", "news-new.epub"};
  const std::vector<ttl::TtlNewsStamp> stamps = {
      {"news-old.epub", kNow - 3 * kDay},
      {"news-edge.epub", kNow - 2 * kDay},      // exactly two days: expired
      {"news-new.epub", kNow - 2 * kDay + 60},  // a minute short of two days: kept
      {"news-missing.epub", kNow - 9 * kDay},   // file already gone: stamp dropped
  };
  const auto plan = ttl::ttlPlanNewsRetention(present, stamps, kNow, 2);
  EXPECT_TRUE(plan.clockValid);
  ASSERT_EQ(plan.expire.size(), 2u);
  EXPECT_EQ(plan.expire[0], "news-old.epub");
  EXPECT_EQ(plan.expire[1], "news-edge.epub");
  EXPECT_TRUE(plan.stampsChanged);
  ASSERT_EQ(plan.stamps.size(), 3u);

  // Seven days keeps everything above; one day expires the newest too.
  EXPECT_TRUE(ttl::ttlPlanNewsRetention(present, stamps, kNow, 7).expire.empty());
  EXPECT_EQ(ttl::ttlPlanNewsRetention(present, stamps, kNow, 1).expire.size(), 3u);
  // Out-of-range settings behave like the nearest valid value.
  EXPECT_EQ(ttl::ttlPlanNewsRetention(present, stamps, kNow, 0).expire.size(), 3u);
  EXPECT_TRUE(ttl::ttlPlanNewsRetention(present, stamps, kNow, 200).expire.empty());
}

TEST(TtlNewsRetention, StampsUnknownFilesAndFixesBadStamps) {
  constexpr int64_t kNow = 1790000000;
  const std::vector<std::string> present = {"news-a.epub", "news-b.epub", "news-c.epub"};
  const std::vector<ttl::TtlNewsStamp> stamps = {
      {"news-b.epub", kNow + 10 * 86400},  // from the future: wrong clock when stamped
      {"news-c.epub", 5},                  // before the valid window
  };
  const auto plan = ttl::ttlPlanNewsRetention(present, stamps, kNow, 2);
  EXPECT_TRUE(plan.expire.empty());  // legacy and repaired articles get a fresh window
  EXPECT_TRUE(plan.stampsChanged);
  ASSERT_EQ(plan.stamps.size(), 3u);
  for (const auto& stamp : plan.stamps) EXPECT_EQ(stamp.seenAt, kNow);

  // Nothing to change: stamps are reported as unchanged.
  const auto again = ttl::ttlPlanNewsRetention(present, plan.stamps, kNow + 60, 2);
  EXPECT_FALSE(again.stampsChanged);
  EXPECT_TRUE(again.expire.empty());
}

TEST(TtlNewsRetention, AnUnsetClockNeverDeletesOrStampsAnything) {
  const std::vector<std::string> present = {"news-a.epub", "news-b.epub"};
  const std::vector<ttl::TtlNewsStamp> stamps = {{"news-a.epub", 1790000000}, {"news-b.epub", 1700000000}};
  for (const int64_t now : {int64_t{0}, int64_t{86400 * 3}, ttl::kNewsMinValidEpoch - 1}) {
    const auto plan = ttl::ttlPlanNewsRetention(present, stamps, now, 1);
    EXPECT_FALSE(plan.clockValid) << now;
    EXPECT_TRUE(plan.expire.empty()) << now;
    ASSERT_EQ(plan.stamps.size(), 2u) << now;
    EXPECT_EQ(plan.stamps[0].seenAt, 1790000000) << now;
    EXPECT_EQ(plan.stamps[1].seenAt, 1700000000) << now;
  }
  // Unstamped files stay unstamped until the clock is valid.
  const auto unstamped = ttl::ttlPlanNewsRetention(present, {}, 0, 2);
  EXPECT_TRUE(unstamped.expire.empty());
  EXPECT_TRUE(unstamped.stamps.empty());
  EXPECT_FALSE(unstamped.stampsChanged);
}

TEST(TtlNewsRetention, ExpiredNamesStayOffTheDeviceOnlyWhileThePortalListsThem) {
  const auto kept =
      ttl::ttlKeepNewsExpiredListed({"news-a.epub", "news-b.epub", "news-a.epub"}, {"news-a.epub", "news-z.epub"});
  ASSERT_EQ(kept.size(), 1u);
  EXPECT_EQ(kept[0], "news-a.epub");
  EXPECT_TRUE(ttl::ttlKeepNewsExpiredListed({"news-a.epub"}, {}).empty());
}

TEST(TtlNewsWiring, ReaderBackSweepAndButtonsFollowTheContract) {
  const std::string reader = repoFile("src/activities/reader/ReaderActivity.cpp");
  EXPECT_EQ(reader.find("goToNews"), std::string::npos);  // News articles take the list-view app path
  EXPECT_NE(reader.find("tta::markDocRead(appId, doc.file)"), std::string::npos);
  EXPECT_NE(reader.find("returnToList(false)"), std::string::npos);  // Back leaves an article unread
  EXPECT_NE(reader.find("opensFromList() && mappedInput.homeButtonAction()"), std::string::npos);

  // The list itself (tabs, TOC, page dots, stepping) is the shared NewsListView, driven by the News app.
  const std::string view = repoFile("src/components/NewsListView.cpp");
  EXPECT_NE(view.find("drawPageDots("), std::string::npos);
  const std::string app = repoFile("src/tta/TtaAppActivity.cpp");
  EXPECT_NE(app.find("kLongPressMs = 500"), std::string::npos);  // same hold as the built-in list had

  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("ttlSweepNewsRetention(SETTINGS.ttlNewsKeepDays, true)"), std::string::npos);

  const std::string manager = repoFile("src/activities/ActivityManager.cpp");
  EXPECT_NE(manager.find("mappedInput.setPowerNavigation(isForegroundReader()"), std::string::npos);
  const std::string utils = repoFile("src/activities/reader/ReaderUtils.h");
  EXPECT_NE(utils.find("input.wasPowerNavigationClick()"), std::string::npos);
}

// ---- v0.4.8: book folders ----------------------------------------------------

TEST(TtlFolders, ManifestReadsOptionalFolder) {
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseManifest(R"([{"id":"a","filename":"a.epub","file_size":10,"folder":"Tamil novels"},)"
                                    R"({"id":"b","filename":"b.epub","file_size":20},)"
                                    R"({"id":"c","filename":"c.epub","folder":null},)"
                                    R"({"id":"d","filename":"d.epub","folder":""}])",
                                    books, error))
      << error;
  ASSERT_EQ(books.size(), 4u);
  EXPECT_EQ(books[0].folder, "Tamil novels");
  EXPECT_TRUE(books[1].folder.empty());
  EXPECT_TRUE(books[2].folder.empty());
  EXPECT_TRUE(books[3].folder.empty());
}

TEST(TtlFolders, SanitizesFolderNamesForFat) {
  EXPECT_EQ(ttl::ttlSanitizeFolderName("Tamil novels"), "Tamil novels");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("  Sci/Fi: <best>  "), "Sci_Fi_ _best_");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("..\\..\\etc"), "_.._etc");
  EXPECT_EQ(ttl::ttlSanitizeFolderName(".."), "");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("."), "");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("///"), "");
  EXPECT_EQ(ttl::ttlSanitizeFolderName(""), "");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("con"), "_con");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("Notes."), "Notes");
  EXPECT_EQ(ttl::ttlSanitizeFolderName("_Drafts"), "_Drafts");
  const std::string tamil = "தமிழ் நாவல்கள் தொகுப்பு";  // multi-byte UTF-8
  const std::string clipped = ttl::ttlSanitizeFolderName(tamil);
  EXPECT_LE(clipped.size(), ttl::kMaxFolderName);
  EXPECT_FALSE(clipped.empty());
  EXPECT_EQ(tamil.compare(0, clipped.size(), clipped), 0);
  EXPECT_EQ(ttl::ttlSanitizeFolderName(std::string(60, 'x')).size(), ttl::kMaxFolderName);
}

TEST(TtlFolders, DestinationAndLookupPaths) {
  EXPECT_STREQ(ttl::kBooksDirectory, "/TTL/Books");
  ttl::TtlBook book;
  book.id = "id1";
  book.filename = "ponniyin-selvan.epub";
  EXPECT_EQ(ttl::ttlBookDestPath(book), "/TTL/Books/ponniyin-selvan.epub");
  book.folder = "Tamil novels";
  EXPECT_EQ(ttl::ttlBookDestPath(book), "/TTL/Books/Tamil novels/ponniyin-selvan.epub");
  book.filename = "Old/../evil.epub";
  EXPECT_EQ(ttl::ttlBookDestPath(book), "/TTL/Books/Tamil novels/evil.epub");
  book.filename = "ponniyin-selvan.epub";

  const auto lookups = ttl::ttlBookLookupPaths(book, {"Tamil novels", "Old", "..", "a/b"});
  ASSERT_EQ(lookups.size(), 3u);
  EXPECT_EQ(lookups[0], "/TTL/ponniyin-selvan.epub");
  EXPECT_EQ(lookups[1], "/TTL/Books/ponniyin-selvan.epub");
  EXPECT_EQ(lookups[2], "/TTL/Books/Old/ponniyin-selvan.epub");

  book.folder.clear();
  const auto unfiled = ttl::ttlBookLookupPaths(book, {"Tamil novels"});
  ASSERT_EQ(unfiled.size(), 2u);
  EXPECT_EQ(unfiled[0], "/TTL/ponniyin-selvan.epub");
  EXPECT_EQ(unfiled[1], "/TTL/Books/Tamil novels/ponniyin-selvan.epub");
}

TEST(TtlFolders, PlansSkipMoveOrDownload) {
  const ttl::TtlBookProbe destOk{"/TTL/Books/F/a.epub", true, 100};
  const ttl::TtlBookProbe destMissing{"/TTL/Books/F/a.epub", false, 0};
  const ttl::TtlBookProbe destStale{"/TTL/Books/F/a.epub", true, 99};
  const std::vector<ttl::TtlBookProbe> legacy = {{"/TTL/a.epub", true, 100}};
  const std::vector<ttl::TtlBookProbe> wrongSize = {{"/TTL/a.epub", true, 50}};
  const std::vector<ttl::TtlBookProbe> otherFolder = {{"/TTL/a.epub", false, 0}, {"/TTL/Books/G/a.epub", true, 100}};

  EXPECT_EQ(ttl::ttlPlanBookPlacement(destOk, legacy, true, 100).action, ttl::TtlBookAction::Skip);
  auto plan = ttl::ttlPlanBookPlacement(destMissing, legacy, true, 100);
  EXPECT_EQ(plan.action, ttl::TtlBookAction::Move);
  EXPECT_EQ(plan.from, "/TTL/a.epub");
  plan = ttl::ttlPlanBookPlacement(destMissing, otherFolder, true, 100);
  EXPECT_EQ(plan.action, ttl::TtlBookAction::Move);
  EXPECT_EQ(plan.from, "/TTL/Books/G/a.epub");
  EXPECT_EQ(ttl::ttlPlanBookPlacement(destMissing, wrongSize, true, 100).action, ttl::TtlBookAction::Download);
  EXPECT_EQ(ttl::ttlPlanBookPlacement(destMissing, {}, true, 100).action, ttl::TtlBookAction::Download);
  // Never move over an existing (stale) file, and never trust a copy without a size.
  EXPECT_EQ(ttl::ttlPlanBookPlacement(destStale, legacy, true, 100).action, ttl::TtlBookAction::Download);
  EXPECT_EQ(ttl::ttlPlanBookPlacement(destMissing, legacy, false, 0).action, ttl::TtlBookAction::Download);
}

TEST(TtlFolders, OnlyPrunesFoldersInsideBooks) {
  EXPECT_TRUE(ttl::ttlIsPrunableBooksDir("/TTL/Books/Tamil novels"));
  EXPECT_TRUE(ttl::ttlIsPrunableBooksDir("/TTL/Books/Old/"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/TTL/Books"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/TTL"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/TTL/News"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/TTL/System"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/TTL/Books/../News"));
  EXPECT_FALSE(ttl::ttlIsPrunableBooksDir("/Books/Tamil"));
}

TEST(TtlFolders, LibraryFolderGrouping) {
  std::string folder;
  EXPECT_TRUE(ttl::ttlLibraryBookFolder("/TTL/Books/Tamil novels/a.epub", folder));
  EXPECT_EQ(folder, "Tamil novels");
  EXPECT_TRUE(ttl::ttlLibraryBookFolder("/TTL/Books/a.epub", folder));
  EXPECT_TRUE(folder.empty());
  EXPECT_TRUE(ttl::ttlLibraryBookFolder("/TTL/legacy.epub", folder));  // pre-0.4.8 flat sync
  EXPECT_TRUE(folder.empty());
  EXPECT_TRUE(ttl::ttlLibraryBookFolder("ttl/books/Tamil/x.epub", folder));
  EXPECT_EQ(folder, "Tamil");
  EXPECT_FALSE(ttl::ttlLibraryBookFolder("/TTL/News/news-1.epub", folder));
  EXPECT_FALSE(ttl::ttlLibraryBookFolder("/TTL/System/In/x.txt", folder));
  EXPECT_FALSE(ttl::ttlLibraryBookFolder("/TTL/ttl-sync-log.txt", folder));
  EXPECT_FALSE(ttl::ttlLibraryBookFolder("/Books/a.epub", folder));
}

// ---- v0.4.8: circular News navigation and long Left/Right paging ----------------

TEST(TtlNewsCircular, ShortStepsWrapWithinThePage) {
  const auto rows = articleRows(6);
  const std::vector<ttl::TtlNewsPage> pages = {{0, 3}, {3, 3}};
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 0, 1), 1);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 2, 1), 0);   // last -> first of the same page
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 0, -1), 2);  // first -> last of the same page
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 5, 1), 3);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 3, -1), 5);
  // No page split yet: the whole TOC is one page.
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, {}, 5, 1), 0);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage({}, pages, 0, 1), 0);
}

TEST(TtlNewsCircular, WrapSkipsSectionHeadings) {
  const std::vector<ttl::TtlNewsIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
  };
  const auto rows = ttl::ttlBuildNewsToc(entries, "The Hindu");  // India, A, B, Sport, C
  const std::vector<ttl::TtlNewsPage> pages = {{0, 5}};
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 4, 1), 1);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 1, -1), 4);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 2, 1), 4);
  EXPECT_EQ(ttl::ttlNewsStepArticleInPage(rows, pages, 0, 1), 1);  // heading snaps to its article
  EXPECT_EQ(ttl::ttlNewsFirstArticleOnPage(rows, pages, 0), 1);
}

TEST(TtlNewsCircular, LongLeftRightTurnPagesThenSources) {
  // 3 sources; the current one has 3 pages.
  auto t = ttl::ttlNewsLongStep(1, 3, 0, 3, 1);
  EXPECT_EQ(t.source, 1);
  EXPECT_EQ(t.page, 1);
  t = ttl::ttlNewsLongStep(1, 3, 2, 3, 1);  // last page -> next source, page 0
  EXPECT_EQ(t.source, 2);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlNewsLongStep(2, 3, 0, 1, 1);  // last source wraps to the first
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlNewsLongStep(1, 3, 2, 3, -1);
  EXPECT_EQ(t.source, 1);
  EXPECT_EQ(t.page, 1);
  t = ttl::ttlNewsLongStep(1, 3, 0, 3, -1);  // page 0 -> previous source
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlNewsLongStep(0, 3, 0, 2, -1);  // first source wraps to the last
  EXPECT_EQ(t.source, 2);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlNewsLongStep(0, 0, 0, 0, 1);
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);

  const auto rows = articleRows(6);
  const std::vector<ttl::TtlNewsPage> pages = {{0, 3}, {3, 3}};
  EXPECT_EQ(ttl::ttlNewsFirstArticleOnPage(rows, pages, 1), 3);
}

TEST(TtlV048Wiring, SettingsMovedAndFoldersWired) {
  const std::string settings = repoFile("src/activities/settings/SettingsActivity.cpp");
  EXPECT_EQ(settings.find("deliver.nameText = \"Deliver Newspaper Now\""), std::string::npos);
  EXPECT_EQ(settings.find("ttlNewsKeepDays) return SettingsSection::Network"), std::string::npos);
  const std::string sync = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_EQ(sync.find("\"Deliver Newspaper Now\""), std::string::npos);  // N4: Deliver Now is on Home and in News
  EXPECT_NE(sync.find("\"Keep news on device\""), std::string::npos);
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("ttl::ttlBookDestPath(book)"), std::string::npos);
  EXPECT_NE(session.find("relocateBookWithState(placement.from, dest)"), std::string::npos);
  EXPECT_NE(session.find("library::markLibraryIndexDirty()"), std::string::npos);
  const std::string library = repoFile("src/activities/library/LibraryListActivity.cpp");
  EXPECT_NE(library.find("FOLDERS_TAB"), std::string::npos);
  const std::string news = repoFile("src/components/NewsListView.cpp");
  EXPECT_NE(news.find("ttlNewsStepArticleInPage"), std::string::npos);
  EXPECT_NE(news.find("ttlNewsLongStep"), std::string::npos);
}

// ---- v0.4.9: no-throw streamed news index, Tamil fonts, newspaper headlines ----

TEST(TtlNewsIndex049, ParsesSixColumnLangAndLegacyLines) {
  ttl::TtlNewsIndexEntry entry;
  // Device index with the language column (written from the portal's 6-column TSV).
  ASSERT_TRUE(ttl::ttlParseNewsIndexLine(
      "news-a.epub\tBBC Tamil\tTop\t\xE0\xAE\xA4\xE0\xAE\xAE\xE0\xAE\xBF\xE0\xAE\xB4\tta\r", entry));
  EXPECT_EQ(entry.filename, "news-a.epub");
  EXPECT_EQ(entry.source, "BBC Tamil");
  EXPECT_EQ(entry.title, "\xE0\xAE\xA4\xE0\xAE\xAE\xE0\xAE\xBF\xE0\xAE\xB4");
  EXPECT_EQ(entry.lang, "ta");
  // Legacy 4-column line: no language, title untouched.
  ASSERT_TRUE(ttl::ttlParseNewsIndexLine("news-b.epub\tArs Technica\t\tHello world", entry));
  EXPECT_EQ(entry.lang, "");
  EXPECT_EQ(entry.section, "Top");
  EXPECT_EQ(entry.title, "Hello world");
  // Extra columns never leak into the language.
  ASSERT_TRUE(ttl::ttlParseNewsIndexLine("news-c.epub\tS\tX\tT\ten\tfuture", entry));
  EXPECT_EQ(entry.lang, "en");
  EXPECT_FALSE(ttl::ttlParseNewsIndexLine("news-d.epub\tonly\ttwo", entry));
  EXPECT_FALSE(ttl::ttlParseNewsIndexLine("", entry));
  EXPECT_FALSE(ttl::ttlParseNewsIndexLine(nullptr, entry));
}

TEST(TtlNewsIndex049, FormatRoundTripsLangAndStaysLegacyWithout) {
  ttl::TtlNewsIndexEntry entry;
  entry.filename = "news-x.epub";
  entry.source = "The Hindu Tamil";
  entry.section = "Top";
  entry.title = "Title";
  EXPECT_EQ(ttl::ttlFormatNewsIndexLine(entry), "news-x.epub\tThe Hindu Tamil\tTop\tTitle\n");
  entry.lang = "ta";
  const std::string line = ttl::ttlFormatNewsIndexLine(entry);
  EXPECT_EQ(line, "news-x.epub\tThe Hindu Tamil\tTop\tTitle\tta\n");
  std::vector<ttl::TtlNewsIndexEntry> entries;
  ASSERT_TRUE(ttl::ttlParseNewsIndex(line + "news-y.epub\tBBC\tWorld\tOld\n", entries));
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].lang, "ta");
  EXPECT_EQ(entries[1].lang, "");
}

TEST(TtlNewsIndex049, CrashFixStreamsTheIndexAndSkipsTheSecondSweep) {
  const std::string files = repoFile("src/ttl/TtlSystemFiles.cpp");
  const size_t loader = files.find("bool ttlLoadNewsIndex(");
  ASSERT_NE(loader, std::string::npos);
  const size_t loaderEnd = files.find("\n}\n", loader);
  const std::string body = files.substr(loader, loaderEnd - loader);
  EXPECT_EQ(body.find("readFileToString"), std::string::npos);  // no whole-file string
  EXPECT_NE(body.find("ttlParseNewsIndexLine"), std::string::npos);
  EXPECT_NE(body.find("ttlHeapHasRoom"), std::string::npos);
  EXPECT_EQ(files.find("48 * 1024"), std::string::npos);

  const std::string core = repoFile("src/ttl/TtlSyncCore.cpp");
  EXPECT_NE(core.find("catch (const std::bad_alloc&)"), std::string::npos);

  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("ttl::ttlLoadNewsIndex(written)"), std::string::npos);
  const std::string endOfBook = repoFile("src/activities/reader/EndOfBookOptions.cpp");
  EXPECT_NE(endOfBook.find("ttl::ttlLoadNewsIndex(entries)"), std::string::npos);
}

TEST(TtlScript049, DetectsTamilScriptAndLanguage) {
  EXPECT_TRUE(ttl::ttlHasTamilScript("\xE0\xAE\x85"));            // U+0B85 TAMIL LETTER A
  EXPECT_TRUE(ttl::ttlHasTamilScript("News: \xE0\xAF\xA6 end"));  // U+0BE6 TAMIL DIGIT ZERO
  EXPECT_TRUE(ttl::ttlHasTamilScript("\xE0\xAE\x80"));            // U+0B80 range start
  EXPECT_TRUE(ttl::ttlHasTamilScript("\xE0\xAF\xBF"));            // U+0BFF range end
  EXPECT_FALSE(ttl::ttlHasTamilScript("\xE0\xA4\x85"));           // U+0905 Devanagari
  EXPECT_FALSE(ttl::ttlHasTamilScript("\xE0\xB0\x85"));           // U+0C05 Telugu
  EXPECT_FALSE(ttl::ttlHasTamilScript("Plain English headline"));
  EXPECT_FALSE(ttl::ttlHasTamilScript("\xE0\xAE"));  // truncated sequence
  EXPECT_TRUE(ttl::ttlNeedsTamilFont("ta", ""));
  EXPECT_TRUE(ttl::ttlNeedsTamilFont("ta-IN", ""));
  EXPECT_TRUE(ttl::ttlNeedsTamilFont("TA", ""));
  EXPECT_TRUE(ttl::ttlNeedsTamilFont("", "\xE0\xAE\xA4"));  // cached title without lang
  EXPECT_FALSE(ttl::ttlNeedsTamilFont("tam", ""));
  EXPECT_FALSE(ttl::ttlNeedsTamilFont("en", "Hello"));
  EXPECT_FALSE(ttl::ttlNeedsTamilFont("", ""));
}

TEST(TtlScript049, PicksAnInstalledTamilFamilyOnlyForTamil) {
  const std::vector<std::string> families = {"Literata", "NotoSansTamil", "Bookerly"};
  EXPECT_EQ(ttl::ttlPickScriptFontFamily(families, "ta", ""), "NotoSansTamil");
  EXPECT_EQ(ttl::ttlPickScriptFontFamily(families, "", "\xE0\xAE\xA4"), "NotoSansTamil");
  EXPECT_EQ(ttl::ttlPickScriptFontFamily({"mukta-TAMIL"}, "ta", ""), "mukta-TAMIL");
  EXPECT_EQ(ttl::ttlPickScriptFontFamily(families, "en", "Hello"), "");  // English keeps the saved font
  EXPECT_EQ(ttl::ttlPickScriptFontFamily({"Literata"}, "ta", ""), "");   // none installed: fallback
  EXPECT_EQ(ttl::ttlPickScriptFontFamily({}, "ta", ""), "");

  const std::string reader = repoFile("src/activities/reader/ReaderActivity.cpp");
  EXPECT_NE(reader.find("ttl::ttlApplyScriptFont(renderer, getBookLanguage(), getBookTitle())"), std::string::npos);
  const std::string settings = repoFile("src/CrossPointSettings.cpp");
  // The session family is resolved for rendering but never serialized, and a failed load never
  // clears the saved family.
  EXPECT_NE(settings.find("readerFontFamilyName()"), std::string::npos);
  EXPECT_EQ(settings.find("doc[\"sessionFontFamilyName\"]"), std::string::npos);
  EXPECT_NE(settings.find("A failed session-only script font must never wipe the saved reader font."),
            std::string::npos);
}

TEST(TtlHeadline049, ShortTitlesGetBiggerTiersNeverBelowBase) {
  EXPECT_EQ(ttl::ttlUtf8Length("abc"), 3u);
  EXPECT_EQ(ttl::ttlUtf8Length("\xE0\xAE\xA4\xE0\xAE\xAE"), 2u);
  EXPECT_EQ(ttl::ttlHeadlineTier("Short headline"), 0);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(40, 'a')), 0);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(41, 'a')), 1);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(70, 'a')), 1);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(71, 'a')), 2);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(110, 'a')), 2);
  EXPECT_EQ(ttl::ttlHeadlineTier(std::string(400, 'a')), 3);
  // Counts code points, so a 30-letter Tamil headline (90 bytes) is still "short".
  std::string tamil;
  for (int i = 0; i < 30; ++i) tamil += "\xE0\xAE\xA4";
  EXPECT_EQ(ttl::ttlHeadlineTier(tamil), 0);

  const std::string news = repoFile("src/components/NewsDownloadView.cpp");
  EXPECT_NE(news.find("void drawNewsDownload("), std::string::npos);
  EXPECT_NE(news.find("ttl::ttlHeadlineTier(status.title)"), std::string::npos);
  // The smallest headline face is the previous loading-screen font.
  const size_t fonts = news.find("kHeadlineFonts[] = {");
  ASSERT_NE(fonts, std::string::npos);
  EXPECT_NE(news.find("UI_12_FONT_ID};", fonts), std::string::npos);
}

// ---- v0.4.10: news memory guard, capped auto-resume, source logos ----

TEST(TtlNewsMemory0410, NewsFloorIsLowerThanTlsButKeepsTheBlockCheck) {
  EXPECT_EQ(ttl::kNewsMinFreeHeap, 30000u);
  EXPECT_EQ(ttl::kNewsMinMaxAlloc, 20000u);
  EXPECT_TRUE(ttl::ttlNewsHeapReady(32856, 23540));  // the v0.4.9 log line that stopped a run
  EXPECT_FALSE(ttl::ttlNewsHeapReady(29999, 40000));
  EXPECT_FALSE(ttl::ttlNewsHeapReady(60000, 19999));
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("callbacks.releaseMemory(callbacks.ctx)"), std::string::npos);
  EXPECT_NE(session.find("if (!waitForNewsHeap(callbacks)) {"), std::string::npos);
  const std::string downloader = repoFile("src/network/HttpDownloader.h");
  EXPECT_NE(downloader.find("MIN_TLS_FREE_HEAP = 40000"), std::string::npos);  // OTA and book sync unchanged
}

TEST(TtlNewsRetry0410, ResumesAreCappedAndCounted) {
  EXPECT_EQ(ttl::ttlNewsRetryRequestText("", 3), "pending 1");
  std::string next;
  EXPECT_TRUE(ttl::ttlNewsRetryConsume("pending 1", next));
  EXPECT_EQ(next, "used 1");
  EXPECT_EQ(ttl::ttlNewsRetryRequestText("used 1", 3), "pending 2");
  EXPECT_EQ(ttl::ttlNewsRetryRequestText("used 2", 3), "pending 3");
  EXPECT_EQ(ttl::ttlNewsRetryRequestText("used 3", 3), "");
  EXPECT_FALSE(ttl::ttlNewsRetryConsume("used 3", next));
  // Legacy v0.4.9 files count as one resume.
  EXPECT_EQ(ttl::ttlNewsRetryRequestText("used", 3), "pending 2");
  EXPECT_TRUE(ttl::ttlNewsRetryConsume("pending", next));
  EXPECT_EQ(next, "used 1");
}

TEST(TtlNewsLogo0410, ParsesTokensAndBuildsSafePaths) {
  std::string id;
  std::string code;
  EXPECT_TRUE(ttl::ttlParseNewsLogoToken("src-bbc-news:a1b2c3d4", id, code));
  EXPECT_EQ(id, "src-bbc-news");
  EXPECT_EQ(code, "a1b2c3d4");
  EXPECT_FALSE(ttl::ttlParseNewsLogoToken("", id, code));
  EXPECT_FALSE(ttl::ttlParseNewsLogoToken("src-bbc-news:", id, code));
  EXPECT_FALSE(ttl::ttlParseNewsLogoToken("../x:abc", id, code));
  EXPECT_FALSE(ttl::ttlParseNewsLogoToken("src:abcdefghijklmnopq", id, code));
  EXPECT_EQ(ttl::ttlNewsLogoPath("src-bbc-news"), "/TTL/System/News/Logos/src-bbc-news.bmp");
  EXPECT_EQ(ttl::ttlNewsLogoUrl("https://teenytinylibrary.app/", "src-bbc-news", "a1b2"),
            "https://teenytinylibrary.app/api/device/news/logo/src-bbc-news?v=a1b2");
}

TEST(TtlNewsLogo0410, DownloadsOnlyMissingOrChangedLogos) {
  auto codes = ttl::ttlParseNewsLogoCodes("src-a\tc1\n# bad\nsrc-b\tc2\r\nbad line\n../x\tc3\n");
  ASSERT_EQ(codes.size(), 2u);
  EXPECT_FALSE(ttl::ttlNewsLogoNeedsDownload(codes, "src-a", "c1", true));
  EXPECT_TRUE(ttl::ttlNewsLogoNeedsDownload(codes, "src-a", "c1", false));
  EXPECT_TRUE(ttl::ttlNewsLogoNeedsDownload(codes, "src-a", "c9", true));
  EXPECT_TRUE(ttl::ttlNewsLogoNeedsDownload(codes, "src-new", "c1", true));
  ttl::ttlSetNewsLogoCode(codes, "src-a", "c9");
  ttl::ttlSetNewsLogoCode(codes, "src-c", "c3");
  EXPECT_EQ(ttl::ttlFormatNewsLogoCodes(codes), "src-a\tc9\nsrc-b\tc2\nsrc-c\tc3\n");
  std::vector<ttl::TtlNewsLogoCode> many;
  for (size_t i = 0; i < ttl::kMaxNewsLogos + 5; ++i) ttl::ttlSetNewsLogoCode(many, "s" + std::to_string(i), "c");
  EXPECT_EQ(many.size(), ttl::kMaxNewsLogos);
}

TEST(TtlNewsLogo0410, ScreenStreamsBmpOnlyAndLogosComeAfterArticles) {
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  const size_t loopEnd = session.find("if (completeRun) downloadNewsLogos(callbacks, token);");
  ASSERT_NE(loopEnd, std::string::npos);
  EXPECT_LT(session.find("logLine(\"saved \" + label);"), loopEnd);
  EXPECT_NE(session.find("logos skipped: low memory"), std::string::npos);
  const std::string screen = repoFile("src/components/NewsDownloadView.cpp");
  EXPECT_NE(screen.find("Bitmap bitmap(file);"), std::string::npos);
  EXPECT_EQ(screen.find("Png"), std::string::npos);
  EXPECT_EQ(screen.find("Jpeg"), std::string::npos);
  EXPECT_EQ(screen.find("drawLine("), std::string::npos);  // no rule under the name
  const std::string sync = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_NE(sync.find("count[0] ? count : nullptr"), std::string::npos);
  EXPECT_NE(sync.find("drawNewsDownload(renderer"), std::string::npos);
}

TEST(TtlNewsN4, OneStoreAndAOneTimeGuardedMove) {
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_EQ(session.find("ttlMirrorNewsToApp"), std::string::npos);  // no dual-write
  EXPECT_FALSE(std::ifstream(std::string(TTL_REPO_ROOT) + "/src/activities/ttl/TtlNewsActivity.cpp").good());
  const std::string files = repoFile("src/ttl/TtlSystemFiles.cpp");
  const size_t move = files.find("void migrateNewsToApp() {");
  ASSERT_NE(move, std::string::npos);
  const size_t guard = files.find("if (Storage.exists(kNewsMigratedPath)) return;", move);
  const size_t rename = files.find("Storage.rename(from.c_str(), to.c_str())", move);
  const size_t merge = files.find("ttlMarkNewsRead(std::move(read), name)", move);
  const size_t marker = files.find("writeSmallText(kNewsMigratedPath", move);
  ASSERT_NE(guard, std::string::npos);
  EXPECT_LT(guard, rename);
  EXPECT_LT(rename, merge);
  EXPECT_LT(merge, marker);  // the marker is the last step
  EXPECT_NE(files.find("if (ok && writeSmallText(kNewsMigratedPath"), std::string::npos);
  EXPECT_NE(files.find("migrateNewsToApp();\n", files.find("void ttlMigrateLegacySystemFiles() {")), std::string::npos);
  const std::string sync = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_EQ(sync.find("Deliver Newspaper Now"), std::string::npos);  // one Deliver Now: Home and the app
  EXPECT_NE(sync.find("silentRestartToNews()"), std::string::npos);
  const std::string installer = repoFile("src/tta/TtaInstaller.cpp");
  EXPECT_EQ(installer.find("kInstallHeapBytes"), std::string::npos);
  EXPECT_NE(installer.find("ttlHeapHasRoom(size + kInflateStateBytes)"), std::string::npos);
  EXPECT_NE(repoFile("src/ttl/TtlAppSync.cpp").find("text += \" \" + heapHint()"), std::string::npos);
}

// ---- 0.10.0: next unread article, OTA diagnostics, migration log line -------------

namespace {
std::vector<ttl::TtlNewsIndexEntry> twoSourceEntries() {
  std::vector<ttl::TtlNewsIndexEntry> entries;
  for (const char* name : {"a1", "a2", "a3"}) entries.push_back({name, "Alpha", "World", name});
  for (const char* name : {"b1", "b2"}) entries.push_back({name, "Beta", "World", name});
  return entries;
}
}  // namespace

TEST(TtlNewsNextUnread, WalksTheListInOrderAcrossSourcesAndWrapsOnce) {
  const auto entries = twoSourceEntries();
  const std::vector<std::string> sources = {"Alpha", "Beta"};
  auto next = ttl::ttlNewsNextUnread(entries, sources, {}, 0, 0);  // one section: rows are the articles
  EXPECT_TRUE(next.found);
  EXPECT_EQ(next.source, 0);
  EXPECT_EQ(next.row, 1);
  next = ttl::ttlNewsNextUnread(entries, sources, {"a2"}, 0, 0);  // read articles are skipped
  EXPECT_EQ(next.row, 2);
  next = ttl::ttlNewsNextUnread(entries, sources, {"a2", "a3"}, 0, 0);  // rest of Alpha is read: Beta's first
  EXPECT_EQ(next.source, 1);
  EXPECT_EQ(next.row, 0);
  next = ttl::ttlNewsNextUnread(entries, sources, {"b1", "b2"}, 1, 0);  // end: wraps to the start of Alpha
  EXPECT_EQ(next.source, 0);
  EXPECT_EQ(next.row, 0);
  next = ttl::ttlNewsNextUnread(entries, sources, {"a1", "a2", "a3", "b2"}, 1, 1);  // wraps to the one left
  EXPECT_EQ(next.source, 1);
  EXPECT_EQ(next.row, 0);
}

TEST(TtlNewsNextUnread, StaysPutWhenEverythingIsReadOrTheListIsEmpty) {
  const auto entries = twoSourceEntries();
  const std::vector<std::string> sources = {"Alpha", "Beta"};
  EXPECT_FALSE(ttl::ttlNewsNextUnread(entries, sources, {"a1", "a2", "a3", "b1", "b2"}, 0, 1).found);
  EXPECT_FALSE(ttl::ttlNewsNextUnread({}, {}, {}, 0, 0).found);
  // Past the end of a source: wraps to the start of the list.
  const auto past = ttl::ttlNewsNextUnread(entries, sources, {}, 1, 99);
  EXPECT_TRUE(past.found);
  EXPECT_EQ(past.source, 0);
  EXPECT_EQ(past.row, 0);
  const auto single = ttl::ttlNewsNextUnread(entries, {}, {"a1"}, 0, 0);  // no source tabs: one list of everything
  EXPECT_TRUE(single.found);
  EXPECT_EQ(single.row, 1);
}

TEST(TtlNewsNextUnread, TheAppAsksForItAfterAFinishedArticle) {
  const std::string view = repoFile("src/components/NewsListView.cpp");
  EXPECT_NE(view.find("ttl::ttlNewsNextUnread(entries_, sources_, read_, sourceIndex_, focusRow_)"), std::string::npos);
  EXPECT_NE(repoFile("src/tta/TtaAppActivity.cpp").find("case tta::kViewNextUnread:"), std::string::npos);
  EXPECT_NE(repoFile("tta-apps/news/news.c").find("ttl_view_nav(TTL_VIEW_NEXT_UNREAD, 1)"), std::string::npos);
  EXPECT_NE(repoFile("tta-apps/news/app.json").find("\"minCore\": 4"), std::string::npos);  // needs core 4
}

TEST(TtlOtaDiag091, FailedStepsLeaveOneSyncLogLine) {
  const std::string ota = repoFile("src/ttl/TtlOtaSession.cpp");
  EXPECT_NE(ota.find("\"ota diag stage=%s try=%d http=%d got=%u/%u heap=%u/%u\""), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"dl\", attempt, status, writer.written(), expected)"), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"write\", attempt,"), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"check\", 1, status, body.size(), 0)"), std::string::npos);
  EXPECT_NE(ota.find("callbacks, 2);"), std::string::npos);  // the retry carries its own try number
  const std::string files = repoFile("src/ttl/TtlSystemFiles.cpp");
  const size_t marker = files.find("writeSmallText(kNewsMigratedPath");
  ASSERT_NE(marker, std::string::npos);
  EXPECT_NE(files.find("ttlAppendSyncLog(\"news moved to the News app: \"", marker), std::string::npos);
}
