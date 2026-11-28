#include <gtest/gtest.h>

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
  EXPECT_STREQ(ttl::kVersionNumber, "0.3.0");
  EXPECT_EQ(std::string(ttl::kVersionLabel), std::string("TTL ") + ttl::kVersionNumber);
  EXPECT_TRUE(ttl::kFirmwareOtaEnabled);
  EXPECT_STREQ(ttl::kDefaultServerUrl, "https://teenytinylibrary.app");
  EXPECT_STREQ(ttl::kBookDirectory, "/TTL");
  EXPECT_STREQ(ttl::kSyncLogPath, "/TTL/ttl-sync-log.txt");
}

TEST(TtlVersion, ReleaseSourcesKeepTheVersion) {
  const std::string ini = repoFile("platformio.ini");
  EXPECT_NE(ini.find("version = 0.3.0"), std::string::npos);
  EXPECT_NE(ini.find("-DTTL_VERSION_NUMBER=\\\"0.3.0\\\""), std::string::npos);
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
  EXPECT_EQ(ttl::ttlLoginUrl(out), "https://teenytinylibrary.app/api/sync/login");
  EXPECT_EQ(ttl::ttlManifestUrl(out), "https://teenytinylibrary.app/api/sync/manifest");

  EXPECT_TRUE(ttl::ttlNormalizeServerUrl("https://example.test/base/api/sync", out, error));
  EXPECT_EQ(out, "https://example.test/base");

  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("https://user:secret@teenytinylibrary.app", out, error));
  EXPECT_TRUE(out.empty());
  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("ftp://teenytinylibrary.app", out, error));
  EXPECT_FALSE(ttl::ttlNormalizeServerUrl("https://teenytinylibrary.app/path?x=1", out, error));
}

TEST(TtlLogin, BuildsEscapedJsonAndParsesTheToken) {
  const std::string body = ttl::ttlBuildLoginJson("a\"b@example.test", "p\\ass\nword");
  EXPECT_EQ(body, "{\"email\":\"a\\\"b@example.test\",\"password\":\"p\\\\ass\\nword\"}");

  const auto ok =
      ttl::ttlParseLoginResponse(200, "{\"ok\":true,\"token\":\"abcdefghijklmnopqrst\",\"token_type\":\"Bearer\"}");
  EXPECT_TRUE(ok.ok);
  EXPECT_EQ(ok.token, "abcdefghijklmnopqrst");

  const auto denied = ttl::ttlParseLoginResponse(
      401, "{\"ok\":false,\"error\":\"invalid_login\",\"message\":\"Email or password is incorrect.\"}");
  EXPECT_FALSE(denied.ok);
  EXPECT_TRUE(denied.token.empty());
  EXPECT_EQ(denied.errorCode, "invalid_login");
  EXPECT_EQ(ttl::ttlSyncErrorText(401, denied.errorCode, denied.message), "Wrong email or password");
  EXPECT_EQ(ttl::ttlSyncErrorText(0, "", ""), "Network error");
  EXPECT_EQ(ttl::ttlSyncErrorText(403, "unconfirmed", "Confirm your email address before signing in."),
            "Confirm email first");
  EXPECT_EQ(ttl::ttlSyncErrorText(401, "unauthorized", ""), "Sign in again");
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
