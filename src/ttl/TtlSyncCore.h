// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors
//
// Independent community fork of CrossPoint Reader. Not affiliated with Xteink.
// The combined firmware executable is GPL-3.0-or-later because it includes
// wolfSSL. See NOTICE and licenses/README.md.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Host-testable TTL sync rules: version label, portal JSON, filenames, and
// which books to download. Device I/O lives in TtlSyncSession.

namespace ttl {

inline constexpr const char kVersionNumber[] = "0.4.6";
inline constexpr const char kVersionLabel[] = "TTL 0.4.6";
inline constexpr const char kDefaultServerUrl[] = "https://teenytinylibrary.app";
inline constexpr const char kDeviceModel[] = "xteink-x4";
inline constexpr const char kBookDirectory[] = "/TTL";
inline constexpr const char kSystemDirectory[] = "/TTL/System";
inline constexpr const char kSystemInDirectory[] = "/TTL/System/In";
inline constexpr const char kSystemOutDirectory[] = "/TTL/System/Out";
inline constexpr const char kSyncLogPath[] = "/TTL/System/Out/ttl-sync-log.txt";
inline constexpr const char kLegacySyncLogPath[] = "/TTL/ttl-sync-log.txt";
inline constexpr const char kCrashReportPath[] = "/TTL/System/Out/crash_report.txt";
inline constexpr const char kLegacyCrashReportPath[] = "/crash_report.txt";
inline constexpr const char kOutStatePath[] = "/TTL/System/In/out-state.txt";
inline constexpr size_t kMaxSyncLogBytes = 12 * 1024;
inline constexpr size_t kMaxCrashReportBytes = 8 * 1024;
// Live news articles (one tiny EPUB each). Files the server no longer lists are deleted.
inline constexpr const char kNewsDirectory[] = "/TTL/News";
inline constexpr const char kNewsIndexPath[] = "/TTL/System/In/news-index.tsv";
inline constexpr const char kNewsManifestPath[] = "/TTL/System/In/news-manifest.tsv";
inline constexpr const char kLegacyNewsIndexPath[] = "/TTL/News/index.tsv";
inline constexpr const char kNewsReadPath[] = "/TTL/System/In/news-read.txt";
inline constexpr const char kNewsCursorPath[] = "/TTL/System/In/news-cursor.txt";
inline constexpr const char kNewsRetryPath[] = "/TTL/System/In/news-retry.txt";
inline constexpr const char kNewsAllSection[] = "All";
inline constexpr size_t kMaxNewsArticles = 60;
// Portal OTA is offered from the TTL Sync screen. The GitHub updater stays
// behind TTL_DISABLE_FIRMWARE_OTA so that path adds no flash.
inline constexpr bool kFirmwareOtaEnabled = true;

inline constexpr size_t kMaxServerUrl = 200;
inline constexpr size_t kMaxEmail = 128;
inline constexpr size_t kMaxPassword = 128;
inline constexpr size_t kMaxToken = 256;
inline constexpr size_t kMaxDisplay = 96;
inline constexpr size_t kMaxManifestBytes = 256 * 1024;
inline constexpr size_t kMaxBooks = 500;

struct TtlBook {
  std::string id;
  std::string title;
  std::string author;
  std::string filename;
  std::string updatedAt;
  std::string downloadUrl;
  std::string source;
  std::string section;
  uint64_t fileSize = 0;
  bool hasFileSize = false;
};

struct TtlNewsIndexEntry {
  std::string filename;
  std::string source;
  std::string section;
  std::string title;
};

// Source, section, and article to restore when returning to the News page.
struct TtlNewsResume {
  std::string source;
  std::string section;
  std::string articleFilename;
  bool startRefresh = false;
};

enum class TtlNewsTocKind : uint8_t { Section, Article };

struct TtlNewsTocRow {
  TtlNewsTocKind kind = TtlNewsTocKind::Article;
  std::string label;
  std::string section;
  std::string filename;
  int articleIndex = -1;
  int number = 0;
};

// Full-width Newspaper TOC for one source. Section headings are included only
// when that source has two or more sections.
std::vector<TtlNewsTocRow> ttlBuildNewsToc(const std::vector<TtlNewsIndexEntry>& entries, const std::string& source);

// Long-press hop: first article of the previous/next section. currentRow is an
// index into the TOC (section rows are snapped to the nearest article).
int ttlNewsTocSectionHop(const std::vector<TtlNewsTocRow>& rows, int currentRow, int direction);

enum class TtlBookAction { Download, Skip };

// Empty or whitespace input becomes kDefaultServerUrl. A pasted /api/sync
// path is stripped back to the server root. Rejects missing schemes, userinfo,
// queries, fragments, and whitespace inside the URL.
bool ttlNormalizeServerUrl(const std::string& input, std::string& out, std::string& error);

std::string ttlManifestUrl(const std::string& server);

// GET /api/device/news?format=tsv (compact, no download URLs).
std::string ttlNewsManifestUrl(const std::string& server);

// GET {server}/api/device/news/{id}
std::string ttlNewsArticleUrl(const std::string& server, const std::string& id);

// True for a file name the news refresh owns: news-<id>.epub.
bool ttlIsNewsFilename(const std::string& name);

// True when the open file lives under /TTL/News/.
bool ttlIsNewsBookPath(const std::string& path);

// One TSV field: tabs and newlines become spaces.
std::string ttlSanitizeTsvField(const std::string& value);

std::string ttlFormatNewsIndexLine(const TtlNewsIndexEntry& entry);

// Parses /TTL/System/In/news-index.tsv (`filename\tsource\tsection\ttitle` per line).
bool ttlParseNewsIndex(const std::string& text, std::vector<TtlNewsIndexEntry>& entries);

// Unique source names, in first-seen order.
std::vector<std::string> ttlNewsSources(const std::vector<TtlNewsIndexEntry>& entries);

// Unique section names for one source, in first-seen order. Empty source = all.
std::vector<std::string> ttlNewsSections(const std::vector<TtlNewsIndexEntry>& entries, const std::string& source);

// Final path segment, or the whole string when there is no slash.
std::string ttlNewsFilenameFromPath(const std::string& path);

// news-read.txt: one article filename per line. Blank and # lines are ignored.
bool ttlParseNewsRead(const std::string& text, std::vector<std::string>& filenames);
std::string ttlFormatNewsRead(const std::vector<std::string>& filenames);
bool ttlNewsIsRead(const std::vector<std::string>& filenames, const std::string& filename);
std::vector<std::string> ttlMarkNewsRead(std::vector<std::string> filenames, const std::string& filename);
std::vector<std::string> ttlPruneNewsRead(const std::vector<std::string>& filenames,
                                          const std::vector<TtlNewsIndexEntry>& entries);

// Next item in the section, else the first unread, else the current (or 0).
int ttlNextNewsArticleIndex(const std::vector<TtlNewsIndexEntry>& articles, int currentIndex,
                            const std::vector<std::string>& read);

std::string ttlFormatNewsResume(const TtlNewsResume& resume);
bool ttlParseNewsResume(const std::string& text, TtlNewsResume& resume);

// Absolute http(s) download_url wins. Otherwise GET {server}/api/sync/download/{id}.
bool ttlBookDownloadUrl(const std::string& server, const TtlBook& book, std::string& out, std::string& error);

// Accepts a JSON array of book objects. Unknown fields are ignored.
bool ttlParseManifest(const std::string& json, std::vector<TtlBook>& books, std::string& error);

// Compact news manifest: optional `#ttl-news-v1` header, then
// `id\tsource\tsection\tsize\ttitle` per line. Filename and download URL
// are derived from the id. Falls back to ttlParseManifest when the body is JSON.
bool ttlParseNewsManifest(const std::string& payload, std::vector<TtlBook>& books, std::string& error);

// When a news manifest is longer than maxArticles, keep a fair newest-first
// share from every source instead of dropping quieter feeds off the end.
void ttlCapNewsManifestFairly(std::vector<TtlBook>& books, size_t maxArticles);

struct TtlFirmwareManifest {
  std::string device;
  std::string version;
  std::string filename;
  std::string downloadUrl;
  uint64_t size = 0;
  std::string sha256;
  std::string notes;
};

// Negative when a < b, zero when equal, positive when a > b.
// Strips a leading "TTL " and a single leading v, then compares MAJOR.MINOR.PATCH.
int compareSemVer(const std::string& a, const std::string& b);

std::string ttlFirmwareLatestUrl(const std::string& server);

// Parses one /api/firmware/latest object and rejects an unusable manifest.
bool ttlParseFirmwareManifest(const std::string& json, TtlFirmwareManifest& manifest, std::string& error);

// version non-empty, download URL http(s), size > 0, sha256 64 hex digits.
bool ttlFirmwareManifestUsable(const TtlFirmwareManifest& manifest, std::string& error);

// "0.2.0" and "v0.2.0" become "TTL 0.2.0". A value that already starts with "TTL " is kept.
std::string ttlVersionLabel(const std::string& version);

// Rounded half-up to a tenth of a mebibyte, e.g. 5757440 -> "5.5 MB".
std::string ttlFormatFirmwareSize(uint64_t bytes);

// One line, clipped on a UTF-8 boundary. Adds "..." when it does not fit.
std::string ttlClipNote(const std::string& notes, size_t maxBytes);

// Case-insensitive match of a raw SHA-256 digest against a 64-digit hex string.
bool ttlSha256HexMatches(const uint8_t* digest, size_t digestLen, const std::string& hex);

// Lower 48 bits of ESP.getEfuseMac(), as "x4-" plus 12 lowercase hex digits.
std::string ttlFormatDeviceId(uint64_t efuseMac);

std::string ttlPairStartUrl(const std::string& server);
std::string ttlPairPollUrl(const std::string& server);
std::string ttlMeUrl(const std::string& server);

// POST /api/device/pair/start and /api/device/pair/poll bodies.
std::string ttlBuildPairStartJson(const std::string& deviceId);
std::string ttlBuildPairPollJson(const std::string& pollToken);

struct TtlPairStartResult {
  bool ok = false;
  std::string code;
  std::string pollToken;
  int intervalSeconds = 5;
  int expiresInSeconds = 600;
  std::string message;
};

enum class TtlPairPollKind { Pending, Paired, Expired, Unknown, Retry, Failed };

struct TtlPairPollResult {
  TtlPairPollKind kind = TtlPairPollKind::Failed;
  std::string deviceToken;
  std::string userDisplay;
  std::string message;
};

// 200 with a usable code and poll_token. 400 and 429 are failures with message set.
TtlPairStartResult ttlParsePairStart(int httpStatus, const std::string& body);

// 200 pending, 200 paired (device_token once), 410 expired, 404 unknown.
// Transport failures are Retry so the code stays on screen.
TtlPairPollResult ttlParsePairPoll(int httpStatus, const std::string& body);

// GET /api/sync/me. Empty user_display is still success when the status is 2xx.
bool ttlParseMeResponse(int httpStatus, const std::string& body, std::string& userDisplay);

// Short on-screen text. Known portal error codes win over the server message.
std::string ttlSyncErrorText(int httpStatus, const std::string& errorCode, const std::string& message);

TtlBookAction ttlPlanDownload(bool exists, uint64_t existingSize, bool hasFileSize, uint64_t fileSize);

// Single path segment ending in .epub. Drops directories and reserved names.
std::string ttlSanitizeFilename(const std::string& filename, const std::string& idFallback);

std::string ttlBookLabel(const TtlBook& book);

std::string ttlSyncSummary(int saved, int skipped, int failed);

// One physical log line. Newlines in the message become spaces.
std::string ttlFormatLogLine(const std::string& stamp, const std::string& message);

std::string ttlSystemFilesUrl(const std::string& server, const std::string& filename);

// out-state.txt: one uploaded filename per line. Lines starting with # are ignored.
bool ttlOutStateIsUploaded(const std::string& text, const std::string& filename);
std::string ttlOutStateSetUploaded(const std::string& text, const std::string& filename, bool uploaded);

// Keeps the panic/header and the tail when the text is larger than maxBytes.
std::string ttlCapDiagnosticText(const std::string& text, size_t maxBytes);

}  // namespace ttl
