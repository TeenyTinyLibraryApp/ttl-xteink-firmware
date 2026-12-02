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
  EXPECT_STREQ(ttl::kVersionNumber, "0.4.3");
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
  EXPECT_NE(ini.find("version = 0.4.3"), std::string::npos);
  EXPECT_NE(ini.find("-DTTL_VERSION_NUMBER=\\\"0.4.3\\\""), std::string::npos);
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
  EXPECT_STREQ(ttl::kNewsDirectory, "/TTL/News");
  EXPECT_STREQ(ttl::kNewsIndexPath, "/TTL/System/In/news-index.tsv");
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
  EXPECT_TRUE(ttl::ttlIsNewsBookPath("/TTL/News/news-a.epub"));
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
  EXPECT_STREQ(ttl::kNewsReadPath, "/TTL/System/In/news-read.txt");
  EXPECT_STREQ(ttl::kNewsCursorPath, "/TTL/System/In/news-cursor.txt");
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
