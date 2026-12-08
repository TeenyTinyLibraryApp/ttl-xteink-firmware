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

inline constexpr const char kVersionNumber[] = "0.10.0";
inline constexpr const char kVersionLabel[] = "TTL 0.10.0";
inline constexpr const char kDefaultServerUrl[] = "https://teenytinylibrary.app";
inline constexpr const char kDeviceModel[] = "xteink-x4";
inline constexpr const char kBookDirectory[] = "/TTL";
// Synced books: /TTL/Books/<file> (unfiled) or /TTL/Books/<Folder>/<file>.
inline constexpr const char kBooksDirectory[] = "/TTL/Books";
inline constexpr size_t kMaxFolderName = 40;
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
// Live news articles (one tiny EPUB each) and their index sit in the News app's In/ (N4, 0.9.0); files
// the server no longer lists are deleted. Must equal tta::appPath(tta::kNewsAppId, "In") (unit-tested).
inline constexpr const char kNewsDirectory[] = "/TTL/System/Apps/news/In";
inline constexpr const char kNewsIndexPath[] = "/TTL/System/Apps/news/In/news-index.tsv";
inline constexpr const char kNewsOutDirectory[] = "/TTL/System/Apps/news/Out";
inline constexpr const char kNewsManifestPath[] = "/TTL/System/In/news-manifest.tsv";
inline constexpr const char kLegacyNewsIndexPath[] = "/TTL/News/index.tsv";
// The app's read list (tta::kReadListFile): the reader marks articles read here, sync prunes it.
inline constexpr const char kNewsReadPath[] = "/TTL/System/Apps/news/Out/read.txt";
// The built-in Newspaper's files before 0.9.0, moved once at boot (kNewsMigratedPath marks it done).
inline constexpr const char kLegacyNewsDirectory[] = "/TTL/News";
inline constexpr const char kLegacySystemNewsIndexPath[] = "/TTL/System/In/news-index.tsv";
inline constexpr const char kLegacyNewsReadPath[] = "/TTL/System/In/news-read.txt";
inline constexpr const char kLegacyNewsCursorPath[] = "/TTL/System/In/news-cursor.txt";
inline constexpr const char kNewsMigratedPath[] = "/TTL/System/In/news-n4.done";
inline constexpr const char kNewsRetryPath[] = "/TTL/System/In/news-retry.txt";
inline constexpr const char kNewsSeenPath[] = "/TTL/System/In/news-seen.tsv";
inline constexpr const char kNewsExpiredPath[] = "/TTL/System/In/news-expired.txt";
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
  // Portal library folder (display name). Empty = unfiled.
  std::string folder;
  uint64_t fileSize = 0;
  bool hasFileSize = false;
};

struct TtlNewsIndexEntry {
  std::string filename;
  std::string source;
  std::string section;
  std::string title;
  std::string lang{};  // BCP-47-ish article language from the portal ("ta", "en", ...); empty = unknown
};

// Source, section, and article to restore when returning to the News page.
// A position in the News list: source tab number and TOC row.
struct TtlNewsPos {
  int source = 0;
  int row = 0;
  bool found = false;
};

struct TtlNewsResume {
  std::string source;
  std::string section;
  std::string articleFilename;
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

// Step to the previous/next article row (direction < 0 / > 0), skipping section
// headings. Stays put at either end of the source. currentRow may be any row.
int ttlNewsTocStepArticle(const std::vector<TtlNewsTocRow>& rows, int currentRow, int direction);

// One screenful of TOC rows: [first, first + count).
struct TtlNewsPage {
  int first = 0;
  int count = 0;
};

// Splits a source's TOC into discrete pages. heights[i] is the pixel height of
// rows[i] and viewportHeight the space under the source tabs. Rows are never
// split or clipped, every page holds at least one row, and a section heading
// is never stranded at the bottom of a page (it moves to the next page with
// its first article). Returns at least one page for a non-empty TOC.
std::vector<TtlNewsPage> ttlPaginateNewsRows(const std::vector<TtlNewsTocRow>& rows, const std::vector<int>& heights,
                                             int viewportHeight);

// Index of the page holding row (clamped to the first/last page); 0 when there are no pages.
int ttlNewsPageForRow(const std::vector<TtlNewsPage>& pages, int row);

// Long-press hop: first article of the previous/next section. currentRow is an
// index into the TOC (section rows are snapped to the nearest article).
int ttlNewsTocSectionHop(const std::vector<TtlNewsTocRow>& rows, int currentRow, int direction);
// Circular short-press step inside the page holding currentRow: past the last
// article of the page wraps to its first article, before the first wraps to
// its last. Section headings are skipped. Empty pages = the whole TOC is one page.
int ttlNewsStepArticleInPage(const std::vector<TtlNewsTocRow>& rows, const std::vector<TtlNewsPage>& pages,
                             int currentRow, int direction);
// First article row on `page` (or the page's first row when it has no article).
int ttlNewsFirstArticleOnPage(const std::vector<TtlNewsTocRow>& rows, const std::vector<TtlNewsPage>& pages, int page);
// Long-press Left/Right target. Right: next page of this source, else page 0
// of the next source (the last source wraps to the first). Left: previous page
// of this source, else page 0 of the previous source (the first wraps to the last).
struct TtlNewsNavTarget {
  int source = 0;
  int page = 0;
};
TtlNewsNavTarget ttlNewsLongStep(int source, int sourceCount, int page, int pageCount, int direction);

enum class TtlBookAction { Download, Skip, Move };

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

// Parses one news-index.tsv line: `filename\tsource\tsection\ttitle[\tlang]` (trailing CR allowed).
// Returns false for a malformed line; blank lines are malformed too (callers skip them first).
bool ttlParseNewsIndexLine(const char* line, TtlNewsIndexEntry& entry);

// Parses /TTL/System/In/news-index.tsv. Never throws: on out-of-memory the vector is cleared
// and false is returned.
bool ttlParseNewsIndex(const std::string& text, std::vector<TtlNewsIndexEntry>& entries);

// ---- v0.4.9: script-aware fonts and newspaper headlines ----
// True when the UTF-8 text holds a Tamil code point (U+0B80..U+0BFF).
bool ttlHasTamilScript(const std::string& text);
// True when an article/book should use a Tamil font: lang "ta"/"ta-*" or Tamil text in `sample`.
bool ttlNeedsTamilFont(const std::string& lang, const std::string& sample);
// Installed SD font family to use for `lang`/`sample` (e.g. "NotoSansTamil"), or "" when the
// text needs no special script font or none is installed. Prefers names containing "Tamil".
std::string ttlPickScriptFontFamily(const std::vector<std::string>& families, const std::string& lang,
                                    const std::string& sample);
// Code points in a UTF-8 string.
size_t ttlUtf8Length(const std::string& text);
// Headline size tier for the news download screen: 0 = largest (short title) .. 3 = base UI size
// (long title). Never below the base size.
int ttlHeadlineTier(const std::string& title);

// ---- v0.4.10: news memory guard, capped auto-resume, source logos ----
// News downloads need less free heap than the shared TLS floor (40000): the X4 log showed runs
// stopping at 32-34 KB free. The largest-block floor stays at 20000.
inline constexpr uint32_t kNewsMinFreeHeap = 30000;
inline constexpr uint32_t kNewsMinMaxAlloc = 20000;
// Low-memory stops resume by themselves (after a silent restart) at most this many times in a row.
inline constexpr int kNewsMaxAutoRetries = 3;
inline constexpr const char kNewsSystemDirectory[] = "/TTL/System/News";
inline constexpr const char kNewsLogoDirectory[] = "/TTL/System/News/Logos";
inline constexpr const char kNewsLogoCodesPath[] = "/TTL/System/News/Logos/codes.tsv";
inline constexpr size_t kMaxNewsLogos = 24;
inline constexpr size_t kMaxNewsLogoId = 48;
inline constexpr size_t kMaxNewsLogoCode = 16;
inline constexpr int kNewsLogoSize = 32;

bool ttlNewsHeapReady(uint32_t freeBytes, uint32_t largestBlock);

// news-retry.txt holds "pending N" (a resume is scheduled, N = resumes so far) or "used N".
// Legacy "pending"/"used" count as N = 1. Returns the text to write for one more resume, or ""
// when `maxRetries` resumes have already run (wait for Deliver Now).
std::string ttlNewsRetryRequestText(const std::string& current, int maxRetries);
// True when `current` schedules a resume; `next` is the "used N" text to write before running it.
bool ttlNewsRetryConsume(const std::string& current, std::string& next);

// Manifest column 7 (v0.7.13 portals): "<sourceId>:<code>", or empty when the source has no logo.
bool ttlParseNewsLogoToken(const std::string& token, std::string& sourceId, std::string& code);
// [A-Za-z0-9_-], 1..kMaxNewsLogoId chars: safe as a FAT file name and a URL path segment.
bool ttlIsSafeNewsLogoId(const std::string& sourceId);
std::string ttlNewsLogoPath(const std::string& sourceId);
std::string ttlNewsLogoUrl(const std::string& server, const std::string& sourceId, const std::string& code);

struct TtlNewsLogoCode {
  std::string sourceId;
  std::string code;
};
// codes.tsv: "<sourceId>\t<code>" per line; bad lines are skipped, at most kMaxNewsLogos kept.
std::vector<TtlNewsLogoCode> ttlParseNewsLogoCodes(const std::string& text);
std::string ttlFormatNewsLogoCodes(const std::vector<TtlNewsLogoCode>& codes);
// Download when the file is missing or the saved code differs.
bool ttlNewsLogoNeedsDownload(const std::vector<TtlNewsLogoCode>& saved, const std::string& sourceId,
                              const std::string& code, bool fileExists);
void ttlSetNewsLogoCode(std::vector<TtlNewsLogoCode>& saved, const std::string& sourceId, const std::string& code);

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
// The next unread article after (source, row) in list order: the rest of that source's TOC, then the
// following sources, then the start of that source again (wraps once). found = false when all are read.
TtlNewsPos ttlNewsNextUnread(const std::vector<TtlNewsIndexEntry>& entries, const std::vector<std::string>& sources,
                             const std::vector<std::string>& read, int source, int row);
std::vector<std::string> ttlMarkNewsRead(std::vector<std::string> filenames, const std::string& filename);
std::vector<std::string> ttlPruneNewsRead(const std::vector<std::string>& filenames,
                                          const std::vector<TtlNewsIndexEntry>& entries);

// Next item in the section, else the first unread, else the current (or 0).
int ttlNextNewsArticleIndex(const std::vector<TtlNewsIndexEntry>& articles, int currentIndex,
                            const std::vector<std::string>& read);

// News cursor after the reader leaves `filename` (finished it, or pressed Back):
// the next article in the source's TOC order, else the first unread article of
// the source, else the same article. `saved` is the cursor the News page wrote
// when it opened the article; its source wins when it names this article.
TtlNewsResume ttlNewsResumeAfterArticle(const std::vector<TtlNewsIndexEntry>& entries,
                                        const std::vector<std::string>& read, const std::string& filename,
                                        const TtlNewsResume& saved);

// ---- News retention (how long articles stay on the device) ----
inline constexpr int kNewsKeepDaysMin = 1;
inline constexpr int kNewsKeepDaysMax = 7;
inline constexpr int kNewsKeepDaysDefault = 2;
// 2025-01-01 UTC. A wall clock below this is an unset RTC (1970) or a cold boot.
inline constexpr int64_t kNewsMinValidEpoch = 1735689600;

int ttlClampNewsKeepDays(int days);

// news-seen.tsv: `filename\tepoch` per line, the wall-clock time the article
// first reached this device. Blank, # and malformed lines are ignored.
struct TtlNewsStamp {
  std::string filename;
  int64_t seenAt = 0;
};
bool ttlParseNewsStamps(const std::string& text, std::vector<TtlNewsStamp>& stamps);
std::string ttlFormatNewsStamps(const std::vector<TtlNewsStamp>& stamps);

struct TtlNewsRetentionPlan {
  bool clockValid = false;
  std::vector<std::string> expire;   // present files to delete
  std::vector<TtlNewsStamp> stamps;  // stamps to persist (present files only)
  bool stampsChanged = false;        // stamps differ from the input
};

// Decides which of the `present` article files have outlived keepDays. An
// unset or implausible clock (now < kNewsMinValidEpoch) never expires or
// stamps anything. Files without a stamp are stamped `now` (so articles that
// predate this feature get a full keepDays from the first valid-clock run).
// A stamp from the future or before kNewsMinValidEpoch is replaced by `now`.
TtlNewsRetentionPlan ttlPlanNewsRetention(const std::vector<std::string>& present,
                                          const std::vector<TtlNewsStamp>& stamps, int64_t now, int keepDays);

// Expired names the server still lists (stay off the device) vs. ones it has dropped.
std::vector<std::string> ttlKeepNewsExpiredListed(const std::vector<std::string>& expired,
                                                  const std::vector<std::string>& manifestFilenames);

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

// One FAT-safe folder name (no path separators, reserved characters, or
// leading/trailing dots/spaces), clipped to kMaxFolderName bytes. "" = unfiled.
std::string ttlSanitizeFolderName(const std::string& folder);
// /TTL/Books/<file> or /TTL/Books/<Folder>/<file>.
std::string ttlBookDestPath(const TtlBook& book);
// Where an earlier sync may have left this book: legacy /TTL/<file>, then
// /TTL/Books/<file> and /TTL/Books/<other>/<file> for each existing folder.
// Never includes the destination itself.
std::vector<std::string> ttlBookLookupPaths(const TtlBook& book, const std::vector<std::string>& existingFolders);
struct TtlBookProbe {
  std::string path;
  bool exists = false;
  uint64_t size = 0;
};
struct TtlBookPlacement {
  TtlBookAction action = TtlBookAction::Download;
  std::string from;  // Move: the existing copy to move to the destination
};
// Skip when the destination already holds the right size. Move when the
// destination is free and a lookup path holds a copy of the right size (no
// re-download). Download otherwise. A size is required to trust any copy.
TtlBookPlacement ttlPlanBookPlacement(const TtlBookProbe& dest, const std::vector<TtlBookProbe>& lookups,
                                      bool hasFileSize, uint64_t fileSize);
// True only for a directory strictly inside /TTL/Books (safe to prune when empty).
bool ttlIsPrunableBooksDir(const std::string& path);
// Library Folders tab: true when `path` is a TTL-synced book location
// (/TTL/Books/..., or legacy /TTL/<file>). folder = first directory under
// /TTL/Books, empty for unfiled. /TTL/News and /TTL/System are never books.
bool ttlLibraryBookFolder(const std::string& path, std::string& folder);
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
