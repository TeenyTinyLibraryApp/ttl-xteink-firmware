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
  EXPECT_STREQ(ttl::kVersionNumber, TTL_VERSION_NUMBER);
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
  EXPECT_NE(ini.find(std::string("version = ") + ttl::kVersionNumber), std::string::npos);
  EXPECT_NE(ini.find(std::string(R"(-DTTL_VERSION_NUMBER=\")") + ttl::kVersionNumber + R"(\")"), std::string::npos);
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

TEST(TtlNews, BuildsAFullWidthTocAndHopsSections) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "First India"}, {"news-b.epub", "The Hindu", "India", "Second India"},
      {"news-c.epub", "The Hindu", "Sport", "First Sport"}, {"news-d.epub", "The Hindu", "Sport", "Second Sport"},
      {"news-e.epub", "BBC News", "World", "Only World"},
  };
  const auto hindu = ttl::ttlBuildDocToc(entries, "The Hindu");
  ASSERT_EQ(hindu.size(), 6u);
  EXPECT_EQ(hindu[0].kind, ttl::TtlDocTocKind::Section);
  EXPECT_EQ(hindu[0].label, "India");
  EXPECT_EQ(hindu[1].kind, ttl::TtlDocTocKind::Article);
  EXPECT_EQ(hindu[1].number, 1);
  EXPECT_EQ(hindu[1].articleIndex, 0);
  EXPECT_EQ(hindu[2].number, 2);
  EXPECT_EQ(hindu[3].kind, ttl::TtlDocTocKind::Section);
  EXPECT_EQ(hindu[3].label, "Sport");
  EXPECT_EQ(hindu[4].number, 3);
  EXPECT_EQ(hindu[4].articleIndex, 2);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(hindu, 1, 1), 4);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(hindu, 4, 1), 4);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(hindu, 4, -1), 1);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(hindu, 1, -1), 1);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(hindu, 0, 1), 4);

  const auto bbc = ttl::ttlBuildDocToc(entries, "BBC News");
  ASSERT_EQ(bbc.size(), 1u);
  EXPECT_EQ(bbc[0].kind, ttl::TtlDocTocKind::Article);
  EXPECT_EQ(bbc[0].label, "Only World");
  EXPECT_EQ(bbc[0].number, 1);
  EXPECT_EQ(ttl::ttlDocTocSectionHop(bbc, 0, 1), 0);
}

TEST(TtlNews, ParsesEmptyOrMissingHeadlineIndexWithoutSources) {
  std::vector<ttl::TtlDocIndexEntry> entries;
  EXPECT_TRUE(ttl::ttlParseDocIndex("", entries));
  EXPECT_TRUE(entries.empty());
  EXPECT_TRUE(ttl::ttlParseDocIndex("\n\r\n", entries));
  EXPECT_TRUE(entries.empty());
  EXPECT_TRUE(ttl::ttlDocSources(entries).empty());
  EXPECT_TRUE(ttl::ttlDocSections(entries, "The Hindu").empty());
  EXPECT_TRUE(ttl::ttlDocSections({}, "").empty());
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

TEST(TtlFirmwareManifest, BoardChannel) {
  // Host tests build the plain X4 channel: no board query, any device accepted.
  EXPECT_EQ(ttl::kFirmwareBoard, nullptr);
  EXPECT_EQ(ttl::kFirmwareDevice, nullptr);
  EXPECT_EQ(ttl::ttlFirmwareLatestUrl("https://teenytinylibrary.app", nullptr),
            "https://teenytinylibrary.app/api/firmware/latest");
  EXPECT_EQ(ttl::ttlFirmwareLatestUrl("https://teenytinylibrary.app", ""),
            "https://teenytinylibrary.app/api/firmware/latest");
  // The X4 Pro build (FREEINK_DEVICE_X4PRO) passes "x4pro".
  EXPECT_EQ(ttl::ttlFirmwareLatestUrl("https://teenytinylibrary.app", "x4pro"),
            "https://teenytinylibrary.app/api/firmware/latest?board=x4pro");

  ttl::TtlFirmwareManifest manifest;
  std::string error;
  manifest.device = "xteink-x4";
  EXPECT_TRUE(ttl::ttlFirmwareManifestForDevice(manifest, nullptr, error));
  EXPECT_FALSE(ttl::ttlFirmwareManifestForDevice(manifest, "xteink-x4pro", error));
  EXPECT_EQ(error, "Wrong device");
  manifest.device = " xteink-x4pro ";
  EXPECT_TRUE(ttl::ttlFirmwareManifestForDevice(manifest, "xteink-x4pro", error));
  manifest.device.clear();  // older portals send no device field
  EXPECT_TRUE(ttl::ttlFirmwareManifestForDevice(manifest, "xteink-x4pro", error));

  // The plain X4 channel still parses an X4 Pro manifest; only a Pro build rejects the other device.
  const std::string sha(64, 'a');
  EXPECT_TRUE(ttl::ttlParseFirmwareManifest(
      std::string(
          "{\"device\":\"xteink-x4pro\",\"version\":\"0.19.3\",\"download_url\":\"https://example.test/a.bin\",") +
          "\"size\":12,\"sha256\":\"" + sha + "\"}",
      manifest, error));
  EXPECT_EQ(manifest.device, "xteink-x4pro");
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

TEST(TtlDocRead, SelectsTheNextArticleInTheSection) {
  std::vector<ttl::TtlDocIndexEntry> articles = {
      {"news-a.epub", "The Hindu", "Top", "One"},
      {"news-b.epub", "The Hindu", "Top", "Two"},
      {"news-c.epub", "The Hindu", "Top", "Three"},
  };
  const std::vector<std::string> none;
  EXPECT_EQ(ttl::ttlNextDocArticleIndex(articles, 0, none), 1);
  EXPECT_EQ(ttl::ttlNextDocArticleIndex(articles, 1, none), 2);

  // Last item: prefer the first unread (A was just marked read).
  const auto afterC = ttl::ttlMarkDocRead(none, "news-c.epub");
  EXPECT_EQ(ttl::ttlNextDocArticleIndex(articles, 2, afterC), 0);

  const auto aAndC = ttl::ttlMarkDocRead(afterC, "news-a.epub");
  EXPECT_EQ(ttl::ttlNextDocArticleIndex(articles, 2, aAndC), 1);

  const auto all = ttl::ttlMarkDocRead(aAndC, "news-b.epub");
  EXPECT_EQ(ttl::ttlNextDocArticleIndex(articles, 2, all), 2);
  EXPECT_EQ(ttl::ttlNextDocArticleIndex({}, 0, none), 0);

  ttl::TtlDocResume resume;
  resume.source = "The Hindu";
  resume.section = "All";
  resume.articleFilename = "news-b.epub";
  EXPECT_EQ(ttl::ttlFormatDocResume(resume), "The Hindu\tAll\tnews-b.epub\n");
  ttl::TtlDocResume parsed;
  EXPECT_TRUE(ttl::ttlParseDocResume("The Hindu\tAll\tnews-b.epub\n", parsed));
  EXPECT_EQ(parsed.source, "The Hindu");
  EXPECT_EQ(parsed.section, "All");
  EXPECT_EQ(parsed.articleFilename, "news-b.epub");
}

namespace {

std::vector<ttl::TtlDocTocRow> articleRows(int count) {
  std::vector<ttl::TtlDocTocRow> rows(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    rows[static_cast<size_t>(i)].kind = ttl::TtlDocTocKind::Article;
    rows[static_cast<size_t>(i)].articleIndex = i;
    rows[static_cast<size_t>(i)].number = i + 1;
  }
  return rows;
}

}  // namespace

TEST(TtlDocPaging, StepsArticlesAndSkipsHeadingsWithoutWrapping) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
  };
  const auto rows = ttl::ttlBuildDocToc(entries, "The Hindu");  // India, A, B, Sport, C
  ASSERT_EQ(rows.size(), 5u);
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 1, 1), 2);
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 2, 1), 4);  // jumps over the Sport heading
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 4, 1), 4);  // clamps at the last article
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 4, -1), 2);
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 1, -1), 1);  // clamps at the first article
  EXPECT_EQ(ttl::ttlDocTocStepArticle(rows, 0, 1), 1);   // from a heading
  EXPECT_EQ(ttl::ttlDocTocStepArticle({}, 0, 1), 0);
}

TEST(TtlDocPaging, SplitsRowsIntoDiscretePages) {
  const auto rows = articleRows(7);
  const std::vector<int> heights(7, 100);
  const auto pages = ttl::ttlPaginateDocRows(rows, heights, 350);  // 3 rows per page
  ASSERT_EQ(pages.size(), 3u);
  EXPECT_EQ(pages[0].first, 0);
  EXPECT_EQ(pages[0].count, 3);
  EXPECT_EQ(pages[1].first, 3);
  EXPECT_EQ(pages[1].count, 3);
  EXPECT_EQ(pages[2].first, 6);
  EXPECT_EQ(pages[2].count, 1);
  EXPECT_EQ(ttl::ttlDocPageForRow(pages, 0), 0);
  EXPECT_EQ(ttl::ttlDocPageForRow(pages, 2), 0);
  EXPECT_EQ(ttl::ttlDocPageForRow(pages, 3), 1);
  EXPECT_EQ(ttl::ttlDocPageForRow(pages, 6), 2);
  EXPECT_EQ(ttl::ttlDocPageForRow(pages, 99), 2);
  EXPECT_EQ(ttl::ttlDocPageForRow({}, 3), 0);

  // Everything fits: one page, so the UI draws no dots.
  EXPECT_EQ(ttl::ttlPaginateDocRows(rows, heights, 700).size(), 1u);
  EXPECT_TRUE(ttl::ttlPaginateDocRows({}, {}, 700).empty());
}

TEST(TtlDocPaging, TallRowsGetTheirOwnPageAndHeadingsStayWithTheirArticle) {
  const auto rows = articleRows(2);
  EXPECT_EQ(ttl::ttlPaginateDocRows(rows, {900, 50}, 300).size(), 2u);

  const std::vector<ttl::TtlDocIndexEntry> entries = {
      {"news-a.epub", "S", "One", "A"},
      {"news-b.epub", "S", "One", "B"},
      {"news-c.epub", "S", "Two", "C"},
  };
  const auto toc = ttl::ttlBuildDocToc(entries, "S");  // One, A, B, Two, C
  ASSERT_EQ(toc.size(), 5u);
  // Page 1 would end on the "Two" heading; the heading moves to page 2 with C.
  const auto pages = ttl::ttlPaginateDocRows(toc, {40, 100, 100, 40, 100}, 290);
  ASSERT_EQ(pages.size(), 2u);
  EXPECT_EQ(pages[0].first, 0);
  EXPECT_EQ(pages[0].count, 3);
  EXPECT_EQ(pages[1].first, 3);
  EXPECT_EQ(pages[1].count, 2);
  EXPECT_EQ(toc[static_cast<size_t>(pages[1].first)].kind, ttl::TtlDocTocKind::Section);
}

TEST(TtlDocBack, SelectsTheNextArticleOfTheSourceInTocOrder) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
      {"news-d.epub", "BBC News", "World", "D"},
  };
  const std::vector<std::string> none;

  ttl::TtlDocResume saved;
  saved.source = "The Hindu";
  saved.section = "India";
  saved.articleFilename = "news-a.epub";
  auto resume = ttl::ttlDocResumeAfterArticle(entries, none, "news-a.epub", saved);
  EXPECT_EQ(resume.source, "The Hindu");
  EXPECT_EQ(resume.articleFilename, "news-b.epub");
  EXPECT_EQ(resume.section, "India");

  // The next article may sit in the next section of the same source.
  saved.articleFilename = "news-b.epub";
  resume = ttl::ttlDocResumeAfterArticle(entries, none, "news-b.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-c.epub");
  EXPECT_EQ(resume.section, "Sport");

  // Without a saved cursor the source comes from the index.
  resume = ttl::ttlDocResumeAfterArticle(entries, none, "news-a.epub", {});
  EXPECT_EQ(resume.source, "The Hindu");
  EXPECT_EQ(resume.articleFilename, "news-b.epub");

  // Last article: wrap to the first unread, else stay put. Never leaves the source.
  saved.articleFilename = "news-c.epub";
  resume = ttl::ttlDocResumeAfterArticle(entries, {"news-a.epub"}, "news-c.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-b.epub");
  resume = ttl::ttlDocResumeAfterArticle(entries, {"news-a.epub", "news-b.epub", "news-c.epub"}, "news-c.epub", saved);
  EXPECT_EQ(resume.articleFilename, "news-c.epub");
  EXPECT_EQ(resume.source, "The Hindu");

  // A single-article source stays on that article.
  resume = ttl::ttlDocResumeAfterArticle(entries, none, "news-d.epub", {});
  EXPECT_EQ(resume.source, "BBC News");
  EXPECT_EQ(resume.articleFilename, "news-d.epub");

  // An article the index no longer lists keeps its name so the News page falls back to the top.
  resume = ttl::ttlDocResumeAfterArticle(entries, none, "news-gone.epub", {});
  EXPECT_EQ(resume.articleFilename, "news-a.epub");
}

TEST(TtlDocWiring, ReaderBackSweepAndButtonsFollowTheContract) {
  const std::string reader = repoFile("src/activities/reader/ReaderActivity.cpp");
  EXPECT_EQ(reader.find("goToNews"), std::string::npos);  // News articles take the list-view app path
  EXPECT_NE(reader.find("tta::markDocRead(appId, doc.file)"), std::string::npos);
  EXPECT_NE(reader.find("returnToList(false)"), std::string::npos);  // Back leaves an article unread
  EXPECT_NE(reader.find("opensFromList() && mappedInput.homeButtonAction()"), std::string::npos);

  // The list itself (tabs, TOC, page dots, stepping) is the shared DocListView, driven by the News app.
  const std::string view = repoFile("src/components/DocListView.cpp");
  EXPECT_NE(view.find("drawPageDots("), std::string::npos);
  const std::string app = repoFile("src/tta/TtaAppActivity.cpp");
  EXPECT_NE(app.find("kLongPressMs = 500"), std::string::npos);  // same hold as the built-in list had

  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_EQ(session.find("ttlSweepDocRetention"), std::string::npos);  // 0.11.0: Keep news on device removed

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

TEST(TtlDocCircular, ShortStepsWrapWithinThePage) {
  const auto rows = articleRows(6);
  const std::vector<ttl::TtlDocPage> pages = {{0, 3}, {3, 3}};
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 0, 1), 1);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 2, 1), 0);   // last -> first of the same page
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 0, -1), 2);  // first -> last of the same page
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 5, 1), 3);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 3, -1), 5);
  // No page split yet: the whole TOC is one page.
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, {}, 5, 1), 0);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage({}, pages, 0, 1), 0);
}

TEST(TtlDocCircular, WrapSkipsSectionHeadings) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {
      {"news-a.epub", "The Hindu", "India", "A"},
      {"news-b.epub", "The Hindu", "India", "B"},
      {"news-c.epub", "The Hindu", "Sport", "C"},
  };
  const auto rows = ttl::ttlBuildDocToc(entries, "The Hindu");  // India, A, B, Sport, C
  const std::vector<ttl::TtlDocPage> pages = {{0, 5}};
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 4, 1), 1);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 1, -1), 4);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 2, 1), 4);
  EXPECT_EQ(ttl::ttlDocStepArticleInPage(rows, pages, 0, 1), 1);  // heading snaps to its article
  EXPECT_EQ(ttl::ttlDocFirstArticleOnPage(rows, pages, 0), 1);
}

TEST(TtlDocCircular, LongLeftRightTurnPagesThenSources) {
  // 3 sources; the current one has 3 pages.
  auto t = ttl::ttlDocLongStep(1, 3, 0, 3, 1);
  EXPECT_EQ(t.source, 1);
  EXPECT_EQ(t.page, 1);
  t = ttl::ttlDocLongStep(1, 3, 2, 3, 1);  // last page -> next source, page 0
  EXPECT_EQ(t.source, 2);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlDocLongStep(2, 3, 0, 1, 1);  // last source wraps to the first
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlDocLongStep(1, 3, 2, 3, -1);
  EXPECT_EQ(t.source, 1);
  EXPECT_EQ(t.page, 1);
  t = ttl::ttlDocLongStep(1, 3, 0, 3, -1);  // page 0 -> previous source
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlDocLongStep(0, 3, 0, 2, -1);  // first source wraps to the last
  EXPECT_EQ(t.source, 2);
  EXPECT_EQ(t.page, 0);
  t = ttl::ttlDocLongStep(0, 0, 0, 0, 1);
  EXPECT_EQ(t.source, 0);
  EXPECT_EQ(t.page, 0);

  const auto rows = articleRows(6);
  const std::vector<ttl::TtlDocPage> pages = {{0, 3}, {3, 3}};
  EXPECT_EQ(ttl::ttlDocFirstArticleOnPage(rows, pages, 1), 3);
}

TEST(TtlV048Wiring, SettingsMovedAndFoldersWired) {
  const std::string settings = repoFile("src/activities/settings/SettingsActivity.cpp");
  EXPECT_EQ(settings.find("deliver.nameText = \"Deliver Newspaper Now\""), std::string::npos);
  EXPECT_EQ(settings.find("ttlDocKeepDays) return SettingsSection::Network"), std::string::npos);
  const std::string sync = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_EQ(sync.find("\"Deliver Newspaper Now\""), std::string::npos);  // N4: Deliver Now is on Home and in News
  EXPECT_EQ(sync.find("\"Keep news on device\""), std::string::npos);
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("ttl::ttlBookDestPath(book)"), std::string::npos);
  EXPECT_NE(session.find("relocateBookWithState(placement.from, dest)"), std::string::npos);
  EXPECT_NE(session.find("library::markLibraryIndexDirty()"), std::string::npos);
  const std::string library = repoFile("src/activities/library/LibraryListActivity.cpp");
  EXPECT_NE(library.find("FOLDERS_TAB"), std::string::npos);
  const std::string news = repoFile("src/components/DocListView.cpp");
  EXPECT_NE(news.find("ttlDocStepArticleInPage"), std::string::npos);
  EXPECT_EQ(news.find("ttlDocLongStep"), std::string::npos);  // 0.19.6: one source at a time, paging stays in it
}

// ---- v0.4.9: no-throw streamed news index, Tamil fonts, newspaper headlines ----

TEST(TtlDocIndex049, ParsesSixColumnLangAndLegacyLines) {
  ttl::TtlDocIndexEntry entry;
  // Device index with the language column (written from the portal's 6-column TSV).
  ASSERT_TRUE(ttl::ttlParseDocIndexLine(
      "news-a.epub\tBBC Tamil\tTop\t\xE0\xAE\xA4\xE0\xAE\xAE\xE0\xAE\xBF\xE0\xAE\xB4\tta\r", entry));
  EXPECT_EQ(entry.filename, "news-a.epub");
  EXPECT_EQ(entry.source, "BBC Tamil");
  EXPECT_EQ(entry.title, "\xE0\xAE\xA4\xE0\xAE\xAE\xE0\xAE\xBF\xE0\xAE\xB4");
  EXPECT_EQ(entry.lang, "ta");
  // Legacy 4-column line: no language, title untouched.
  ASSERT_TRUE(ttl::ttlParseDocIndexLine("news-b.epub\tArs Technica\t\tHello world", entry));
  EXPECT_EQ(entry.lang, "");
  EXPECT_EQ(entry.section, "Top");
  EXPECT_EQ(entry.title, "Hello world");
  // Extra columns never leak into the language.
  ASSERT_TRUE(ttl::ttlParseDocIndexLine("news-c.epub\tS\tX\tT\ten\tfuture", entry));
  EXPECT_EQ(entry.lang, "en");
  EXPECT_FALSE(ttl::ttlParseDocIndexLine("news-d.epub\tonly\ttwo", entry));
  EXPECT_FALSE(ttl::ttlParseDocIndexLine("", entry));
  EXPECT_FALSE(ttl::ttlParseDocIndexLine(nullptr, entry));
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

// ---- v0.4.10: news memory guard, capped auto-resume, source logos ----

TEST(TtlDocMemory0410, NewsFloorIsLowerThanTlsButKeepsTheBlockCheck) {
  EXPECT_EQ(ttl::kFetchMinFreeHeap, 30000u);
  EXPECT_EQ(ttl::kFetchMinMaxAlloc, 20000u);
  EXPECT_TRUE(ttl::ttlFetchHeapReady(32856, 23540));  // the v0.4.9 log line that stopped a run
  EXPECT_FALSE(ttl::ttlFetchHeapReady(29999, 40000));
  EXPECT_FALSE(ttl::ttlFetchHeapReady(60000, 19999));
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(repoFile("src/ttl/TtlSyncNet.cpp").find("gate.release(gate.ctx)"), std::string::npos);
  EXPECT_NE(session.find("if (!waitForFetchHeap(callbacks)) {"), std::string::npos);
  const std::string downloader = repoFile("src/network/HttpDownloader.h");
  EXPECT_NE(downloader.find("MIN_TLS_FREE_HEAP = 40000"), std::string::npos);  // OTA and book sync unchanged
}

TEST(TtlDocRetry0410, ResumesAreCappedAndCounted) {
  EXPECT_EQ(ttl::ttlRetryRequestText("", 3), "pending 1");
  std::string next;
  EXPECT_TRUE(ttl::ttlRetryConsume("pending 1", next));
  EXPECT_EQ(next, "used 1");
  EXPECT_EQ(ttl::ttlRetryRequestText("used 1", 3), "pending 2");
  EXPECT_EQ(ttl::ttlRetryRequestText("used 2", 3), "pending 3");
  EXPECT_EQ(ttl::ttlRetryRequestText("used 3", 3), "");
  EXPECT_FALSE(ttl::ttlRetryConsume("used 3", next));
  // Legacy v0.4.9 files count as one resume.
  EXPECT_EQ(ttl::ttlRetryRequestText("used", 3), "pending 2");
  EXPECT_TRUE(ttl::ttlRetryConsume("pending", next));
  EXPECT_EQ(next, "used 1");
}

TEST(TtlFetchCard, DrawsBmpLogosOnly) {
  const std::string screen = repoFile("src/components/FetchCardView.cpp");
  EXPECT_NE(screen.find("Bitmap bitmap(file);"), std::string::npos);
  EXPECT_EQ(screen.find("Png"), std::string::npos);
  EXPECT_EQ(screen.find("Jpeg"), std::string::npos);
  EXPECT_EQ(screen.find("drawLine("), std::string::npos);  // no rule under the name
  const std::string sync = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_NE(sync.find("count[0] ? count : nullptr"), std::string::npos);
  EXPECT_NE(sync.find("drawFetchCard(renderer"), std::string::npos);
}

// ---- 0.10.0: next unread article, OTA diagnostics, migration log line -------------

namespace {
std::vector<ttl::TtlDocIndexEntry> twoSourceEntries() {
  std::vector<ttl::TtlDocIndexEntry> entries;
  for (const char* name : {"a1", "a2", "a3"}) entries.push_back({name, "Alpha", "World", name});
  for (const char* name : {"b1", "b2"}) entries.push_back({name, "Beta", "World", name});
  return entries;
}
}  // namespace

TEST(TtlDocNextUnread, WalksTheListInOrderAcrossSourcesAndWrapsOnce) {
  const auto entries = twoSourceEntries();
  const std::vector<std::string> sources = {"Alpha", "Beta"};
  auto next = ttl::ttlDocNextUnread(entries, sources, {}, 0, 0);  // one section: rows are the articles
  EXPECT_TRUE(next.found);
  EXPECT_EQ(next.source, 0);
  EXPECT_EQ(next.row, 1);
  next = ttl::ttlDocNextUnread(entries, sources, {"a2"}, 0, 0);  // read articles are skipped
  EXPECT_EQ(next.row, 2);
  next = ttl::ttlDocNextUnread(entries, sources, {"a2", "a3"}, 0, 0);  // rest of Alpha is read: Beta's first
  EXPECT_EQ(next.source, 1);
  EXPECT_EQ(next.row, 0);
  next = ttl::ttlDocNextUnread(entries, sources, {"b1", "b2"}, 1, 0);  // end: wraps to the start of Alpha
  EXPECT_EQ(next.source, 0);
  EXPECT_EQ(next.row, 0);
  next = ttl::ttlDocNextUnread(entries, sources, {"a1", "a2", "a3", "b2"}, 1, 1);  // wraps to the one left
  EXPECT_EQ(next.source, 1);
  EXPECT_EQ(next.row, 0);
}

TEST(TtlDocNextUnread, StaysPutWhenEverythingIsReadOrTheListIsEmpty) {
  const auto entries = twoSourceEntries();
  const std::vector<std::string> sources = {"Alpha", "Beta"};
  EXPECT_FALSE(ttl::ttlDocNextUnread(entries, sources, {"a1", "a2", "a3", "b1", "b2"}, 0, 1).found);
  EXPECT_FALSE(ttl::ttlDocNextUnread({}, {}, {}, 0, 0).found);
  // Past the end of a source: wraps to the start of the list.
  const auto past = ttl::ttlDocNextUnread(entries, sources, {}, 1, 99);
  EXPECT_TRUE(past.found);
  EXPECT_EQ(past.source, 0);
  EXPECT_EQ(past.row, 0);
  const auto single = ttl::ttlDocNextUnread(entries, {}, {"a1"}, 0, 0);  // no source tabs: one list of everything
  EXPECT_TRUE(single.found);
  EXPECT_EQ(single.row, 1);
}

TEST(TtlDocNextUnread, TheAppAsksForItAfterAFinishedArticle) {
  const std::string view = repoFile("src/components/DocListView.cpp");
  EXPECT_NE(view.find("ttl::ttlDocNextUnread(entries_, sources_, read_, sourceIndex_, focusRow_)"), std::string::npos);
  EXPECT_NE(repoFile("src/tta/TtaAppActivity.cpp").find("case tta::kViewNextUnread:"), std::string::npos);
  // 0.19.6: the reader opens the next unread article of the same source itself.
  EXPECT_NE(repoFile("src/activities/reader/ReaderActivity.cpp").find("apps::nextUnreadArticle(appId"),
            std::string::npos);
  EXPECT_NE(repoFile("tta-apps/news/app.json").find("\"minCore\": 6"), std::string::npos);  // needs core 6
}
TEST(TtlOtaDiag091, FailedStepsLeaveOneSyncLogLine) {
  const std::string ota = repoFile("src/ttl/TtlOtaSession.cpp");
  EXPECT_NE(ota.find("\"ota diag stage=%s try=%d http=%d got=%u/%u heap=%u/%u\""), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"dl\", attempt, status, writer.written(), expected)"), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"write\", attempt,"), std::string::npos);
  EXPECT_NE(ota.find("logDiag(\"check\", 1, status, body.size(), 0)"), std::string::npos);
  EXPECT_NE(ota.find("callbacks, 2);"), std::string::npos);  // the retry carries its own try number
}

TEST(TtlSyncActivity0121, UploadUpdateAndPairDoNotPaintTheLastFetchCard) {
  const std::string activity = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  for (const char* job : {"BusyJob::Upload;", "BusyJob::Check;", "BusyJob::Pair;"}) {
    EXPECT_NE(activity.find(std::string(job) + "\n    clearFetchCard();"), std::string::npos) << job;
  }
  const std::string header = repoFile("src/activities/ttl/TtlSyncActivity.h");
  EXPECT_NE(header.find("fetchRun_ = false;\n    card_ = {};"), std::string::npos);
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("deferred = true;"), std::string::npos);  // no heap for a stage: not an App error
  EXPECT_NE(session.find("Saved — list builds on open"), std::string::npos);
}

TEST(TtlUpdates013, FormatParseIgnoreAndCompare) {
  const std::vector<ttl::TtlUpdate> updates = {{'F', "", 0, "0.13.1", "Update\talerts"},
                                               {'A', "news", 6, "2.0.1", "Fixes"}};
  const std::string text = ttl::ttlFormatUpdates(updates);
  std::vector<ttl::TtlUpdate> parsed = ttl::ttlParseUpdates(text + "junk\nA\tx\t0\tv\n");
  ASSERT_EQ(parsed.size(), 2u);
  EXPECT_EQ(parsed[0].kind, 'F');
  EXPECT_EQ(parsed[1].id, "news");
  EXPECT_EQ(parsed[1].build, 6u);
  EXPECT_EQ(parsed[1].notes, "Fixes");
  ttl::ttlDropIgnored(parsed, "A\tnews\t60\nF\t0.13.1\n");
  ASSERT_EQ(parsed.size(), 1u);  // build 60 is a different version
  EXPECT_EQ(parsed[0].build, 6u);
  ttl::ttlDropIgnored(parsed, ttl::ttlIgnoreLine(parsed[0]) + "\n");
  EXPECT_TRUE(parsed.empty());
  EXPECT_TRUE(ttl::ttlVersionNewer("0.13.1", "0.12.1"));
  EXPECT_TRUE(ttl::ttlVersionNewer("0.10.0", "0.9.9"));
  EXPECT_FALSE(ttl::ttlVersionNewer("0.13.1", "0.13.1"));
  EXPECT_FALSE(ttl::ttlVersionNewer("0.12.9", "0.13"));
}

TEST(TtlUpdates013, AlertsAreWiredWithoutAppSpecificCode) {
  const std::string sync = repoFile("src/ttl/TtlAppSync.cpp");
  EXPECT_NE(sync.find("tta::applyPins(wanted, offered, pins)"), std::string::npos);
  EXPECT_NE(sync.find("saveUpdates(offered, installed);"), std::string::npos);
  const std::string home = repoFile("src/apps/HomeScreens.cpp");
  EXPECT_NE(home.find("ttl::ttlHasPendingUpdate('F')"), std::string::npos);
  EXPECT_NE(home.find("ttl::ttlHasPendingUpdate('A')"), std::string::npos);
  const std::string alert = repoFile("src/activities/ttl/UpdateAlertActivity.cpp");
  EXPECT_NE(alert.find("\"Update\", \"Later\", \"Ignore this version\""), std::string::npos);
  EXPECT_NE(alert.find("ttl::ttlPinApp(update.id, update.build);"), std::string::npos);
  EXPECT_EQ(alert.find("news"), std::string::npos);
}

TEST(TtlFetch0131, DeferredAndPartialRunsAreSuccessesThatRestartIntoTheApp) {
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("if (deferred) return done(true, false, \"Saved — list builds on open\");"),
            std::string::npos);
  EXPECT_NE(session.find("done(run.failed == 0 || run.saved > 0, false,"), std::string::npos);
}

TEST(TtlFetch0131, TheResultScreenHasOneBackHint) {
  const std::string activity = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  // Button boards: Back only (touch boards get one OK tap button instead, components/TouchActionBar).
  // Redesign: the result screen offers Back and Done (touch boards: Done and Open buttons).
  EXPECT_NE(activity.find("Keys{\"Done\", \"Open\"} : Keys{tr(STR_BACK), \"Done\"}"), std::string::npos);
  EXPECT_EQ(activity.find("tr(STR_BACK), tr(STR_BACK)"), std::string::npos);
}

TEST(TtlFetch0131, LaterStagesCanLoadTheScriptFont) {
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("callbacks.applyScript(callbacks.ctx, tta::fetchScript(next))"), std::string::npos);
  const std::string activity = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_NE(activity.find("callbacks.applyScript = "), std::string::npos);
  EXPECT_NE(activity.find("applyScript(tta::fetchScript(next));"), std::string::npos);
}

// ---- v0.19.2: book sync frees the screen's caches once before giving up on memory ----

TEST(TtlDocMemory0192, EveryHeapWaitSharesOneReleaseStep) {
  const std::string net = repoFile("src/ttl/TtlSyncNet.cpp");
  EXPECT_NE(
      net.find("bool waitForHeap(const TtlSyncCallbacks& callbacks) { return waitForHeapWith(callbacks, heapReady); }"),
      std::string::npos);
  EXPECT_NE(net.find("return releaseCaches(gate, \"sync\") && settleHeap(gate, ready);"), std::string::npos);
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  // Book sync, its start checks and the app-fetch retry all go through the shared helpers.
  EXPECT_NE(session.find("if (!waitForHeap(callbacks)) {\n      lowMemory = true;"), std::string::npos);
  EXPECT_EQ(session.find("if (!heapReady())"), std::string::npos);
  EXPECT_NE(session.find("releaseCaches(callbacks, \"fetch \" + appId)"), std::string::npos);
  EXPECT_NE(session.find("waitForHeapWith(callbacks, fetchHeapReady)"), std::string::npos);
  EXPECT_EQ(session.find("callbacks.releaseMemory"), std::string::npos);
}

// 17 Dec 2026 sleep-sync crash: 33 books grew the list 32 -> 64 (one 14.8 KB block) and the allocation aborted.
// The parser now reserves exactly the books the JSON holds, so the list is one block that never regrows.
TEST(TtlSyncCore, ManifestReservesExactlyItsBooksSoTheListNeverRegrows) {
  std::string json = "[";
  for (int i = 0; i < 33; ++i) {
    if (i) json += ",";
    json += "{\"id\":\"b" + std::to_string(i) + "\",\"title\":\"A {brace} [x] \\\"q\\\" " + std::to_string(i) +
            "\",\"file_size\":12}";
  }
  json += "]";
  EXPECT_EQ(ttl::ttlManifestBookCount(json), 33u);
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseManifest(json, books, error)) << error;
  EXPECT_EQ(books.size(), 33u);
  EXPECT_EQ(books.capacity(), 33u);
  EXPECT_EQ(books[32].title, "A {brace} [x] \"q\" 32");
  EXPECT_EQ(ttl::ttlManifestBookCount("[]"), 0u);
  EXPECT_EQ(ttl::ttlManifestBookCount("\xEF\xBB\xBF[{\"id\":\"a\",\"x\":{\"y\":1}}]"), 1u);
  EXPECT_EQ(ttl::ttlManifestBookCount("not json"), 0u);
}

// ---- v0.19.3: every TLS step frees the font caches first through one shared gate (sync, OTA, upload) ----

TEST(TtlDocMemory0193, SyncOtaAndUploadShareOneHeapGate) {
  const std::string session = repoFile("src/ttl/TtlSyncSession.cpp");
  EXPECT_NE(session.find("prepareHeap(gateOf(callbacks), heapReady, \"start\")"), std::string::npos);
  EXPECT_NE(session.find("ttl::ttlManifestBookCount(payload) * sizeof(ttl::TtlBook)"), std::string::npos);
  const std::string ota = repoFile("src/ttl/TtlOtaSession.cpp");
  EXPECT_NE(ota.find("ttlsync::prepareHeap(gate, ready, \"ota\")"), std::string::npos);
  EXPECT_EQ(ota.find("if (!heapForTls("), std::string::npos);  // every OTA heap check goes through the gate
  const std::string activity = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_NE(activity.find("ttlsync::prepareHeap(gate, ttlsync::heapReady, \"upload\")"), std::string::npos);
  EXPECT_NE(activity.find("callbacks.releaseMemory = releaseFontCaches;"), std::string::npos);
  EXPECT_EQ(activity.find("fcm->releaseSdFontCaches()"), activity.rfind("fcm->releaseSdFontCaches()"));  // one copy
  const std::string app = repoFile("src/tta/TtaAppActivity.cpp");
  EXPECT_NE(app.find("vm_.setCallBudget(tta::kInitBudgetMs);"), std::string::npos);
}

TEST(TtlScriptFont, AnyNeedsTamilFontCoversBookCardAndWidgets) {
  EXPECT_FALSE(ttl::ttlAnyNeedsTamilFont({}));
  EXPECT_FALSE(ttl::ttlAnyNeedsTamilFont({"The Great Gatsby", "F. Scott Fitzgerald", "BBC World"}));
  // Tamil in Continue Reading book title even when all widgets are English
  EXPECT_TRUE(ttl::ttlAnyNeedsTamilFont(
      {"BBC World", "English headline",
       "\xE0\xAE\xAA\xE0\xAF\x8A\xE0\xAE\xA9\xE0\xAF\x8D\xE0\xAE\xA9\xE0\xAE\xBF\xE0\xAE\xAF\xE0\xAE\xBF\xE0\xAE\xA9"
       "\xE0\xAF\x8D \xE0\xAE\x9A\xE0\xAF\x86\xE0\xAE\xB2\xE0\xAF\x8D\xE0\xAE\xB5\xE0\xAE\xA9\xE0\xAF\x8D"}));
  // Tamil in author name only
  EXPECT_TRUE(ttl::ttlAnyNeedsTamilFont({"Story", "\xE0\xAE\x95\xE0\xAE\xB2\xE0\xAF\x8D\xE0\xAE\x95\xE0\xAE\xBF"}));
}

// ---- v0.19.9: 23 Dec 2026 X4 crash while receiving /api/sync/manifest, and system-file upload http=0 ----

// The manifest body is spooled to SD during TLS and read back once at its exact size after TLS closes, so the
// payload string never doubles in RAM next to the TLS buffers (bad_alloc -> abort on the fragmented X4 heap).
TEST(TtlManifest0199, ManifestBodyIsSpooledToSdNotGrownInRam) {
  const std::string net = repoFile("src/ttl/TtlSyncNet.cpp");
  const size_t fn = net.find("ManifestFetch fetchManifest(");
  ASSERT_NE(fn, std::string::npos);
  const std::string body = net.substr(fn);
  EXPECT_EQ(body.find("payload.append("), std::string::npos);
  EXPECT_NE(body.find("Storage.openFileForWrite(\"TTL\", kManifestSpoolPath, spool)"), std::string::npos);
  EXPECT_NE(body.find("spool.write(data, len) != len"), std::string::npos);
  const size_t close = body.find("spool.close();");
  const size_t load = body.find("Storage.readFileToString(\"TTL\", kManifestSpoolPath, maxBytes, payload)");
  ASSERT_NE(close, std::string::npos);
  ASSERT_NE(load, std::string::npos);
  EXPECT_LT(close, load);  // read back only after the download (and its TLS session) is done
  EXPECT_NE(body.find("if (status == 401)"), std::string::npos);
  EXPECT_NE(body.find("written + len > maxBytes"), std::string::npos);
  // The read-back probes the largest free block before allocating, so a fragmented heap fails softly.
  const std::string hal = repoFile("lib/hal/HalStorage.cpp");
  const size_t rfs = hal.find("bool HalStorage::readFileToString(");
  ASSERT_NE(rfs, std::string::npos);
  EXPECT_NE(hal.substr(rfs, 900).find("heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < size + 512"),
            std::string::npos);
}

// A 38-book manifest like Raja's (~13 KB) still parses after the spool round trip.
TEST(TtlManifest0199, ThirtyEightBookManifestParses) {
  std::string json = "[";
  for (int i = 0; i < 38; ++i) {
    if (i) json += ",";
    json += "{\"id\":\"id-" + std::to_string(i) + "\",\"title\":\"Book " + std::to_string(i) +
            "\",\"author\":\"Author\",\"filename\":\"book-" + std::to_string(i) +
            ".epub\",\"file_size\":115310,\"download_url\":\"https://teenytinylibrary.app/api/sync/download/x\"}";
  }
  json += "]";
  std::vector<ttl::TtlBook> books;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseManifest(json, books, error)) << error;
  EXPECT_EQ(books.size(), 38u);
  EXPECT_EQ(books.capacity(), 38u);
}

// Upload failures with http=0 now say whether DNS, Wi-Fi or the connection failed, and how long the try took.
TEST(TtlUpload0199, UploadFailureLogsTheNetworkStep) {
  const std::string activity = repoFile("src/activities/ttl/TtlSyncActivity.cpp");
  EXPECT_NE(activity.find("std::string uploadFailureDetail(const std::string& url, const uint32_t elapsedMs)"),
            std::string::npos);
  EXPECT_NE(activity.find("net=dns-failed"), std::string::npos);
  EXPECT_NE(activity.find("net=wifi-down"), std::string::npos);
  EXPECT_NE(activity.find("net=connect/tls-failed"), std::string::npos);
  EXPECT_NE(activity.find("(status == 0 ? uploadFailureDetail(url, elapsedMs) : \"\")"), std::string::npos);
}
