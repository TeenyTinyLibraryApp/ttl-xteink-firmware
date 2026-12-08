// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncCore.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace ttl {
namespace {

constexpr size_t kMaxString = 2048;
constexpr int kMaxDepth = 8;
constexpr size_t kMaxFilename = 120;

bool isUnreserved(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
         c == '_' || c == '~';
}

bool isTokenChar(char c) { return isUnreserved(c); }

std::string percentEncode(const std::string& value) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(value.size());
  for (unsigned char c : value) {
    if (isUnreserved(static_cast<char>(c))) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

void appendUtf8(std::string& out, uint32_t cp) {
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

void clipUtf8(std::string& value, size_t maxBytes) {
  if (value.size() <= maxBytes) return;
  size_t end = maxBytes;
  while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xC0) == 0x80) --end;
  value.resize(end);
}

std::string trim(const std::string& value) {
  size_t begin = 0;
  while (begin < value.size() &&
         (value[begin] == ' ' || value[begin] == '\t' || value[begin] == '\n' || value[begin] == '\r')) {
    ++begin;
  }
  size_t end = value.size();
  while (end > begin &&
         (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\n' || value[end - 1] == '\r')) {
    --end;
  }
  return value.substr(begin, end - begin);
}

bool hasInteriorWhitespace(const std::string& value) {
  return std::any_of(value.begin(), value.end(),
                     [](const char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; });
}

bool startsWith(const std::string& value, const char* prefix) {
  const size_t n = std::strlen(prefix);
  return value.size() >= n && value.compare(0, n, prefix) == 0;
}

bool endsWithIgnoreCase(const std::string& value, const char* suffix) {
  const size_t n = std::strlen(suffix);
  if (value.size() < n) return false;
  for (size_t i = 0; i < n; ++i) {
    char a = value[value.size() - n + i];
    char b = suffix[i];
    if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
    if (a != b) return false;
  }
  return true;
}

std::string jsonEscape(const std::string& value) {
  std::string out;
  out.reserve(value.size() + 2);
  for (unsigned char c : value) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04X", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

std::string oneLine(std::string value) {
  std::replace_if(value.begin(), value.end(), [](const char c) { return c == '\n' || c == '\r'; }, ' ');
  return value;
}

char asciiLower(char c) {
  if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
  return c;
}

bool isHexDigit(char c) {
  c = asciiLower(c);
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

int hexValue(char c) {
  c = asciiLower(c);
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool isReservedStem(const std::string& stem) {
  std::string upper;
  upper.reserve(stem.size());
  for (char c : stem) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    upper.push_back(c);
  }
  if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL") return true;
  if (upper.size() == 4 && (upper.compare(0, 3, "COM") == 0 || upper.compare(0, 3, "LPT") == 0) && upper[3] >= '1' &&
      upper[3] <= '9') {
    return true;
  }
  return false;
}

struct PairFields {
  std::string code;
  std::string pollToken;
  std::string status;
  std::string deviceToken;
  std::string userDisplay;
  std::string errorCode;
  std::string message;
  bool hasExpires = false;
  bool hasInterval = false;
  uint64_t expiresIn = 0;
  uint64_t interval = 0;
};

struct Fields {
  std::string id;
  std::string title;
  std::string author;
  std::string filename;
  std::string updatedAt;
  std::string downloadUrl;
  std::string source;
  std::string section;
  std::string folder;
  bool sawId = false;
  bool hasFileSize = false;
  uint64_t fileSize = 0;
};

class Parser {
 public:
  explicit Parser(const std::string& in) : in_(in) {}

  bool parseManifest(std::vector<TtlBook>& books, std::string& error) {
    i_ = 0;
    if (in_.size() >= 3 && static_cast<unsigned char>(in_[0]) == 0xEF && static_cast<unsigned char>(in_[1]) == 0xBB &&
        static_cast<unsigned char>(in_[2]) == 0xBF) {
      i_ = 3;
    }
    if (!consume('[')) return fail(error, "Bad book list");
    skipWs();
    if (consume(']')) {
      skipWs();
      if (i_ != in_.size()) return fail(error, "Bad book list");
      return true;
    }
    while (true) {
      if (books.size() >= kMaxBooks) return fail(error, "Too many books");
      Fields fields;
      if (!parseObject(fields, error)) return false;
      if (!fields.sawId || fields.id.empty()) return fail(error, "Book missing id");
      TtlBook book;
      book.id = std::move(fields.id);
      book.title = std::move(fields.title);
      book.author = std::move(fields.author);
      book.filename = std::move(fields.filename);
      book.updatedAt = std::move(fields.updatedAt);
      book.downloadUrl = std::move(fields.downloadUrl);
      book.source = std::move(fields.source);
      book.section = std::move(fields.section);
      book.folder = std::move(fields.folder);
      book.fileSize = fields.fileSize;
      book.hasFileSize = fields.hasFileSize;
      books.push_back(std::move(book));
      skipWs();
      if (consume(']')) break;
      if (!consume(',')) return fail(error, "Bad book list");
    }
    skipWs();
    if (i_ != in_.size()) return fail(error, "Bad book list");
    return true;
  }

 private:
  const std::string& in_;
  size_t i_ = 0;
  int depth_ = 0;

  static bool fail(std::string& error, const char* message) {
    error = message;
    return false;
  }

  void skipWs() {
    while (i_ < in_.size()) {
      const char c = in_[i_];
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
      ++i_;
    }
  }

  bool consume(char expected) {
    skipWs();
    if (i_ < in_.size() && in_[i_] == expected) {
      ++i_;
      return true;
    }
    return false;
  }

  bool parseObject(Fields& fields, std::string& error) {
    if (depth_ >= kMaxDepth) return fail(error, "Bad book list");
    if (!consume('{')) return fail(error, "Bad book list");
    ++depth_;
    skipWs();
    if (consume('}')) {
      --depth_;
      return true;
    }
    while (true) {
      std::string key;
      if (!parseString(key, error)) return false;
      if (!consume(':')) return fail(error, "Bad book list");
      if (key == "id" || key == "title" || key == "author" || key == "filename" || key == "updated_at" ||
          key == "download_url" || key == "source" || key == "section") {
        std::string value;
        if (!parseString(value, error)) return false;
        if (key == "id") {
          fields.id = std::move(value);
          fields.sawId = true;
        } else if (key == "title") {
          fields.title = std::move(value);
        } else if (key == "author") {
          fields.author = std::move(value);
        } else if (key == "filename") {
          fields.filename = std::move(value);
        } else if (key == "updated_at") {
          fields.updatedAt = std::move(value);
        } else if (key == "download_url") {
          fields.downloadUrl = std::move(value);
        } else if (key == "source") {
          fields.source = std::move(value);
        } else {
          fields.section = std::move(value);
        }
      } else if (key == "file_size") {
        if (!parseUint(fields.fileSize, error)) return false;
        fields.hasFileSize = true;
      } else if (key == "folder") {
        // Optional (portal v0.7.9+). A null or non-string value means unfiled.
        skipWs();
        if (i_ < in_.size() && in_[i_] == '"') {
          if (!parseString(fields.folder, error)) return false;
        } else if (!skipValue(error)) {
          return false;
        }
      } else if (!skipValue(error)) {
        return false;
      }
      skipWs();
      if (consume('}')) break;
      if (!consume(',')) return fail(error, "Bad book list");
    }
    --depth_;
    return true;
  }

  bool parseString(std::string& out, std::string& error) {
    skipWs();
    if (i_ >= in_.size() || in_[i_] != '"') return fail(error, "Bad book list");
    ++i_;
    out.clear();
    while (i_ < in_.size()) {
      const unsigned char c = static_cast<unsigned char>(in_[i_++]);
      if (c == '"') {
        if (out.size() > kMaxString) return fail(error, "Field too long");
        return true;
      }
      if (c == '\\') {
        if (i_ >= in_.size()) return fail(error, "Bad book list");
        const char esc = in_[i_++];
        switch (esc) {
          case '"':
          case '\\':
          case '/':
            out.push_back(esc);
            break;
          case 'b':
            out.push_back('\b');
            break;
          case 'f':
            out.push_back('\f');
            break;
          case 'n':
            out.push_back('\n');
            break;
          case 'r':
            out.push_back('\r');
            break;
          case 't':
            out.push_back('\t');
            break;
          case 'u':
            if (!parseUnicodeEscape(out, error)) return false;
            break;
          default:
            return fail(error, "Bad book list");
        }
      } else if (c < 0x20) {
        return fail(error, "Bad book list");
      } else {
        out.push_back(static_cast<char>(c));
      }
      if (out.size() > kMaxString) return fail(error, "Field too long");
    }
    return fail(error, "Bad book list");
  }

  bool parseHex4(uint32_t& cp, std::string& error) {
    cp = 0;
    if (i_ + 4 > in_.size()) return fail(error, "Bad book list");
    for (int n = 0; n < 4; ++n) {
      const char c = in_[i_++];
      cp <<= 4;
      if (c >= '0' && c <= '9')
        cp += static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f')
        cp += static_cast<uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F')
        cp += static_cast<uint32_t>(c - 'A' + 10);
      else
        return fail(error, "Bad book list");
    }
    return true;
  }

  bool parseUnicodeEscape(std::string& out, std::string& error) {
    uint32_t cp = 0;
    if (!parseHex4(cp, error)) return false;
    if (cp >= 0xD800 && cp <= 0xDBFF) {
      if (i_ + 2 <= in_.size() && in_[i_] == '\\' && in_[i_ + 1] == 'u') {
        i_ += 2;
        uint32_t low = 0;
        if (!parseHex4(low, error)) return false;
        if (low >= 0xDC00 && low <= 0xDFFF) {
          cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
        } else {
          cp = 0xFFFD;
        }
      } else {
        cp = 0xFFFD;
      }
    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
      cp = 0xFFFD;
    }
    appendUtf8(out, cp);
    return true;
  }

  bool parseUint(uint64_t& out, std::string& error) {
    skipWs();
    if (i_ >= in_.size() || in_[i_] < '0' || in_[i_] > '9') return fail(error, "Bad book list");
    uint64_t value = 0;
    while (i_ < in_.size() && in_[i_] >= '0' && in_[i_] <= '9') {
      const uint64_t digit = static_cast<uint64_t>(in_[i_] - '0');
      if (value > (UINT64_MAX - digit) / 10) return fail(error, "Bad book list");
      value = value * 10 + digit;
      ++i_;
    }
    if (i_ < in_.size()) {
      const char c = in_[i_];
      if (c == '.' || c == 'e' || c == 'E') return fail(error, "Bad book list");
    }
    out = value;
    return true;
  }

  bool skipValue(std::string& error) {
    skipWs();
    if (i_ >= in_.size()) return fail(error, "Bad book list");
    const char c = in_[i_];
    if (c == '"') {
      std::string ignored;
      return parseString(ignored, error);
    }
    if (c == '{') {
      if (depth_ >= kMaxDepth) return fail(error, "Bad book list");
      ++i_;
      ++depth_;
      skipWs();
      if (i_ < in_.size() && in_[i_] == '}') {
        ++i_;
        --depth_;
        return true;
      }
      while (true) {
        std::string ignored;
        if (!parseString(ignored, error)) return false;
        if (!consume(':')) return fail(error, "Bad book list");
        if (!skipValue(error)) return false;
        skipWs();
        if (consume('}')) break;
        if (!consume(',')) return fail(error, "Bad book list");
      }
      --depth_;
      return true;
    }
    if (c == '[') {
      if (depth_ >= kMaxDepth) return fail(error, "Bad book list");
      ++i_;
      ++depth_;
      skipWs();
      if (i_ < in_.size() && in_[i_] == ']') {
        ++i_;
        --depth_;
        return true;
      }
      while (true) {
        if (!skipValue(error)) return false;
        skipWs();
        if (consume(']')) break;
        if (!consume(',')) return fail(error, "Bad book list");
      }
      --depth_;
      return true;
    }
    if (c == 't' && in_.compare(i_, 4, "true") == 0) {
      i_ += 4;
      return true;
    }
    if (c == 'f' && in_.compare(i_, 5, "false") == 0) {
      i_ += 5;
      return true;
    }
    if (c == 'n' && in_.compare(i_, 4, "null") == 0) {
      i_ += 4;
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      if (c == '-') ++i_;
      if (i_ >= in_.size() || in_[i_] < '0' || in_[i_] > '9') return fail(error, "Bad book list");
      while (i_ < in_.size()) {
        const char n = in_[i_];
        if ((n >= '0' && n <= '9') || n == '.' || n == 'e' || n == 'E' || n == '+' || n == '-') {
          ++i_;
          continue;
        }
        break;
      }
      return true;
    }
    return fail(error, "Bad book list");
  }

 public:
  bool parseFirmware(std::string& device, std::string& version, std::string& filename, std::string& downloadUrl,
                     std::string& sha256, std::string& notes, bool& hasSize, uint64_t& size, std::string& error) {
    i_ = 0;
    if (in_.size() >= 3 && static_cast<unsigned char>(in_[0]) == 0xEF && static_cast<unsigned char>(in_[1]) == 0xBB &&
        static_cast<unsigned char>(in_[2]) == 0xBF) {
      i_ = 3;
    }
    if (!consume('{')) return fail(error, "Bad update info");
    ++depth_;
    skipWs();
    if (consume('}')) {
      --depth_;
      skipWs();
      if (i_ != in_.size()) return fail(error, "Bad update info");
      return true;
    }
    while (true) {
      std::string key;
      if (!parseString(key, error)) return fail(error, "Bad update info");
      if (!consume(':')) return fail(error, "Bad update info");
      if (key == "device" || key == "version" || key == "filename" || key == "download_url" || key == "sha256" ||
          key == "notes") {
        std::string value;
        if (!parseString(value, error)) return fail(error, "Bad update info");
        if (key == "device")
          device = std::move(value);
        else if (key == "version")
          version = std::move(value);
        else if (key == "filename")
          filename = std::move(value);
        else if (key == "download_url")
          downloadUrl = std::move(value);
        else if (key == "sha256")
          sha256 = std::move(value);
        else
          notes = std::move(value);
      } else if (key == "size") {
        if (!parseUint(size, error)) return fail(error, "Bad update info");
        hasSize = true;
      } else if (!skipValue(error)) {
        return fail(error, "Bad update info");
      }
      skipWs();
      if (consume('}')) break;
      if (!consume(',')) return fail(error, "Bad update info");
    }
    --depth_;
    skipWs();
    if (i_ != in_.size()) return fail(error, "Bad update info");
    return true;
  }

  bool parseStringOrNull(std::string& out, std::string& error) {
    skipWs();
    if (in_.compare(i_, 4, "null") == 0) {
      const size_t end = i_ + 4;
      const bool boundary = end == in_.size() || in_[end] == ',' || in_[end] == '}' || in_[end] == ' ' ||
                            in_[end] == '\n' || in_[end] == '\r' || in_[end] == '\t';
      if (boundary) {
        i_ = end;
        out.clear();
        return true;
      }
    }
    return parseString(out, error);
  }

  bool parsePair(PairFields& fields, std::string& error) {
    i_ = 0;
    if (in_.size() >= 3 && static_cast<unsigned char>(in_[0]) == 0xEF && static_cast<unsigned char>(in_[1]) == 0xBB &&
        static_cast<unsigned char>(in_[2]) == 0xBF) {
      i_ = 3;
    }
    if (!consume('{')) return fail(error, "Bad pair response");
    ++depth_;
    skipWs();
    if (consume('}')) {
      --depth_;
      skipWs();
      if (i_ != in_.size()) return fail(error, "Bad pair response");
      return true;
    }
    while (true) {
      std::string key;
      if (!parseString(key, error)) return fail(error, "Bad pair response");
      if (!consume(':')) return fail(error, "Bad pair response");
      if (key == "code" || key == "poll_token" || key == "status" || key == "device_token" || key == "error" ||
          key == "message") {
        std::string value;
        if (!parseString(value, error)) return fail(error, "Bad pair response");
        if (key == "code")
          fields.code = std::move(value);
        else if (key == "poll_token")
          fields.pollToken = std::move(value);
        else if (key == "status")
          fields.status = std::move(value);
        else if (key == "device_token")
          fields.deviceToken = std::move(value);
        else if (key == "error")
          fields.errorCode = std::move(value);
        else
          fields.message = std::move(value);
      } else if (key == "user_display") {
        std::string value;
        if (!parseStringOrNull(value, error)) return fail(error, "Bad pair response");
        fields.userDisplay = std::move(value);
      } else if (key == "expires_in") {
        if (!parseUint(fields.expiresIn, error)) return fail(error, "Bad pair response");
        fields.hasExpires = true;
      } else if (key == "interval") {
        if (!parseUint(fields.interval, error)) return fail(error, "Bad pair response");
        fields.hasInterval = true;
      } else if (!skipValue(error)) {
        return fail(error, "Bad pair response");
      }
      skipWs();
      if (consume('}')) break;
      if (!consume(',')) return fail(error, "Bad pair response");
    }
    --depth_;
    skipWs();
    if (i_ != in_.size()) return fail(error, "Bad pair response");
    return true;
  }
};

bool acceptableHttpUrl(const std::string& url, std::string& error) {
  if (!(startsWith(url, "https://") || startsWith(url, "http://"))) {
    error = "Bad URL";
    return false;
  }
  if (url.find('?') != std::string::npos || url.find('#') != std::string::npos || hasInteriorWhitespace(url)) {
    error = "Bad URL";
    return false;
  }
  const size_t scheme = url.find("://");
  const size_t host = scheme + 3;
  const size_t slash = url.find('/', host);
  const size_t hostEnd = slash == std::string::npos ? url.size() : slash;
  if (url.find('@', host) != std::string::npos && url.find('@', host) < hostEnd) {
    error = "Bad URL";
    return false;
  }
  if (hostEnd == host) {
    error = "Bad URL";
    return false;
  }
  return true;
}

constexpr size_t kMinDeviceToken = 20;
constexpr size_t kMinPollToken = 8;
constexpr size_t kMinPairCode = 4;
constexpr size_t kMaxPairCode = 16;
constexpr int kDefaultPairInterval = 5;
constexpr int kMaxPairInterval = 60;
constexpr int kDefaultPairExpires = 600;
constexpr int kMinPairExpires = 30;
constexpr int kMaxPairExpires = 3600;
constexpr size_t kMaxPairJson = 4096;

bool acceptableSecret(const std::string& token, size_t minLen) {
  if (token.size() < minLen || token.size() > kMaxToken) return false;
  return std::all_of(token.begin(), token.end(), [](const char c) { return isTokenChar(c); });
}

bool acceptableCode(const std::string& code) {
  if (code.size() < kMinPairCode || code.size() > kMaxPairCode) return false;
  return std::all_of(code.begin(), code.end(), [](const unsigned char c) {
    const bool digit = c >= '0' && c <= '9';
    const bool upper = c >= 'A' && c <= 'Z';
    const bool lower = c >= 'a' && c <= 'z';
    return digit || upper || lower || c == '-';
  });
}

int pairInterval(const PairFields& fields) {
  if (!fields.hasInterval || fields.interval < 1) return kDefaultPairInterval;
  if (fields.interval > static_cast<uint64_t>(kMaxPairInterval)) return kMaxPairInterval;
  return static_cast<int>(fields.interval);
}

int pairExpires(const PairFields& fields) {
  if (!fields.hasExpires || fields.expiresIn < static_cast<uint64_t>(kMinPairExpires) ||
      fields.expiresIn > static_cast<uint64_t>(kMaxPairExpires)) {
    return kDefaultPairExpires;
  }
  return static_cast<int>(fields.expiresIn);
}

std::string clipDisplay(std::string value) {
  value = oneLine(trim(value));
  clipUtf8(value, kMaxDisplay);
  return value;
}

}  // namespace

bool ttlNormalizeServerUrl(const std::string& input, std::string& out, std::string& error) {
  out = trim(input);
  if (out.empty()) {
    out = kDefaultServerUrl;
    error.clear();
    return true;
  }
  if (out.size() > kMaxServerUrl || !acceptableHttpUrl(out, error)) {
    if (out.size() > kMaxServerUrl) error = "Bad URL";
    out.clear();
    return false;
  }
  const auto api = out.find("/api/sync");
  if (api != std::string::npos) out.erase(api);
  while (!out.empty() && out.back() == '/') out.pop_back();
  if (!acceptableHttpUrl(out, error)) {
    out.clear();
    return false;
  }
  error.clear();
  return true;
}

std::string ttlManifestUrl(const std::string& server) { return server + "/api/sync/manifest"; }

std::string ttlNewsManifestUrl(const std::string& server) { return server + "/api/device/news?format=tsv"; }

std::string ttlNewsArticleUrl(const std::string& server, const std::string& id) {
  return server + "/api/device/news/" + percentEncode(id);
}

bool ttlIsNewsFilename(const std::string& name) {
  static constexpr char kPrefix[] = "news-";
  static constexpr char kSuffix[] = ".epub";
  constexpr size_t prefixLen = sizeof(kPrefix) - 1;
  constexpr size_t suffixLen = sizeof(kSuffix) - 1;
  if (name.size() <= prefixLen + suffixLen) return false;
  if (name.compare(0, prefixLen, kPrefix) != 0) return false;
  if (name.compare(name.size() - suffixLen, suffixLen, kSuffix) != 0) return false;
  return name.find('/') == std::string::npos;
}

bool ttlIsNewsBookPath(const std::string& path) {
  constexpr size_t dirLen = sizeof(kNewsDirectory) - 1;
  return path.size() > dirLen + 1 && path.compare(0, dirLen, kNewsDirectory) == 0 && path[dirLen] == '/';
}

std::string ttlSanitizeTsvField(const std::string& value) {
  std::string out(value.size(), ' ');
  std::transform(value.begin(), value.end(), out.begin(),
                 [](const char c) { return c == '\t' || c == '\r' || c == '\n' ? ' ' : c; });
  return out;
}

std::string ttlFormatNewsIndexLine(const TtlNewsIndexEntry& entry) {
  std::string line = ttlSanitizeTsvField(entry.filename) + "\t" + ttlSanitizeTsvField(entry.source) + "\t" +
                     ttlSanitizeTsvField(entry.section) + "\t" + ttlSanitizeTsvField(entry.title);
  if (!entry.lang.empty()) line += "\t" + ttlSanitizeTsvField(entry.lang);
  line += "\n";
  return line;
}

bool ttlParseNewsIndexLine(const char* line, TtlNewsIndexEntry& entry) {
  entry = TtlNewsIndexEntry{};
  if (line == nullptr || line[0] == '\0') return false;
  size_t len = std::strlen(line);
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) --len;
  if (len == 0) return false;
  const char* fields[5] = {line, nullptr, nullptr, nullptr, nullptr};
  size_t ends[5] = {len, len, len, len, len};
  int count = 1;
  for (size_t i = 0; i < len && count < 5; ++i) {
    if (line[i] != '\t') continue;
    ends[count - 1] = static_cast<size_t>(i);
    fields[count] = line + i + 1;
    ++count;
  }
  if (count < 4) return false;
  auto field = [&](int f) {
    const size_t begin = static_cast<size_t>(fields[f] - line);
    return std::string(fields[f], ends[f] > begin ? ends[f] - begin : 0);
  };
  entry.filename = field(0);
  if (entry.filename.empty()) return false;
  entry.source = field(1);
  entry.section = field(2);
  entry.title = field(3);
  if (count == 5) {
    entry.lang = field(4);
    const size_t tab = entry.lang.find('\t');
    if (tab != std::string::npos) entry.lang.resize(tab);
  }
  if (entry.source.empty()) entry.source = "News";
  if (entry.section.empty()) entry.section = "Top";
  if (entry.title.empty()) entry.title = entry.filename;
  return true;
}

namespace {

bool parseNewsIndexText(const std::string& text, std::vector<TtlNewsIndexEntry>& entries) {
  entries.clear();
  const auto lines = static_cast<size_t>(std::count(text.begin(), text.end(), '\n'));
  entries.reserve(lines + 1);
  std::string line;
  size_t i = 0;
  while (i < text.size()) {
    size_t end = text.find('\n', i);
    if (end == std::string::npos) end = text.size();
    line.assign(text, i, end - i);
    i = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    TtlNewsIndexEntry entry;
    if (!ttlParseNewsIndexLine(line.c_str(), entry)) {
      entries.clear();
      return false;
    }
    entries.push_back(std::move(entry));
  }
  return true;
}

}  // namespace

bool ttlParseNewsIndex(const std::string& text, std::vector<TtlNewsIndexEntry>& entries) {
#if defined(__cpp_exceptions)
  try {
    return parseNewsIndexText(text, entries);
  } catch (const std::bad_alloc&) {
    entries.clear();
    entries.shrink_to_fit();
    return false;
  }
#else
  return parseNewsIndexText(text, entries);
#endif
}

bool ttlHasTamilScript(const std::string& text) {
  // U+0B80..U+0BFF encodes as E0 AE 80..BF or E0 AF 80..BF.
  for (size_t i = 0; i + 2 < text.size(); ++i) {
    const auto b0 = static_cast<unsigned char>(text[i]);
    if (b0 != 0xE0) continue;
    const auto b1 = static_cast<unsigned char>(text[i + 1]);
    const auto b2 = static_cast<unsigned char>(text[i + 2]);
    if ((b1 == 0xAE || b1 == 0xAF) && b2 >= 0x80 && b2 <= 0xBF) return true;
  }
  return false;
}

bool ttlNeedsTamilFont(const std::string& lang, const std::string& sample) {
  if (lang.size() >= 2 && std::tolower(static_cast<unsigned char>(lang[0])) == 't' &&
      std::tolower(static_cast<unsigned char>(lang[1])) == 'a' &&
      (lang.size() == 2 || lang[2] == '-' || lang[2] == '_'))
    return true;
  return ttlHasTamilScript(sample);
}

std::string ttlPickScriptFontFamily(const std::vector<std::string>& families, const std::string& lang,
                                    const std::string& sample) {
  if (!ttlNeedsTamilFont(lang, sample)) return "";
  for (const auto& name : families) {
    std::string lower(name.size(), ' ');
    std::transform(name.begin(), name.end(), lower.begin(),
                   [](const char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    if (lower.find("tamil") != std::string::npos) return name;
  }
  return "";
}

size_t ttlUtf8Length(const std::string& text) {
  return static_cast<size_t>(std::count_if(
      text.begin(), text.end(), [](const char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

int ttlHeadlineTier(const std::string& title) {
  const size_t n = ttlUtf8Length(title);
  if (n <= 40) return 0;
  if (n <= 70) return 1;
  if (n <= 110) return 2;
  return 3;
}

std::vector<std::string> ttlNewsSources(const std::vector<TtlNewsIndexEntry>& entries) {
  std::vector<std::string> sources;
  for (const auto& entry : entries) {
    if (std::find(sources.begin(), sources.end(), entry.source) == sources.end()) sources.push_back(entry.source);
  }
  return sources;
}

std::vector<std::string> ttlNewsSections(const std::vector<TtlNewsIndexEntry>& entries, const std::string& source) {
  std::vector<std::string> sections;
  for (const auto& entry : entries) {
    if (!source.empty() && entry.source != source) continue;
    if (std::find(sections.begin(), sections.end(), entry.section) == sections.end()) sections.push_back(entry.section);
  }
  return sections;
}

std::string ttlNewsFilenameFromPath(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) return path;
  return path.substr(slash + 1);
}

namespace {

std::vector<std::string> parseNameLines(const std::string& text) {
  std::vector<std::string> names;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find('\n', start);
    const size_t stop = end == std::string::npos ? text.size() : end;
    std::string line = text.substr(start, stop - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t a = 0;
    while (a < line.size() && (line[a] == ' ' || line[a] == '\t')) ++a;
    size_t b = line.size();
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) --b;
    if (a < b && line[a] != '#') {
      const std::string name = line.substr(a, b - a);
      if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return names;
}

}  // namespace

bool ttlParseNewsRead(const std::string& text, std::vector<std::string>& filenames) {
  filenames = parseNameLines(text);
  return true;
}

std::string ttlFormatNewsRead(const std::vector<std::string>& filenames) {
  std::string out;
  for (const auto& name : filenames) {
    if (name.empty()) continue;
    out += name;
    out += '\n';
  }
  return out;
}

bool ttlNewsIsRead(const std::vector<std::string>& filenames, const std::string& filename) {
  if (filename.empty()) return false;
  return std::find(filenames.begin(), filenames.end(), filename) != filenames.end();
}

std::vector<std::string> ttlMarkNewsRead(std::vector<std::string> filenames, const std::string& filename) {
  if (filename.empty() || ttlNewsIsRead(filenames, filename)) return filenames;
  filenames.push_back(filename);
  return filenames;
}

std::vector<std::string> ttlPruneNewsRead(const std::vector<std::string>& filenames,
                                          const std::vector<TtlNewsIndexEntry>& entries) {
  std::vector<std::string> kept;
  for (const auto& name : filenames) {
    const auto it = std::find_if(entries.begin(), entries.end(),
                                 [&name](const TtlNewsIndexEntry& entry) { return entry.filename == name; });
    if (it != entries.end() && !ttlNewsIsRead(kept, name)) kept.push_back(name);
  }
  return kept;
}

int ttlNextNewsArticleIndex(const std::vector<TtlNewsIndexEntry>& articles, int currentIndex,
                            const std::vector<std::string>& read) {
  const int count = static_cast<int>(articles.size());
  if (count <= 0) return 0;
  if (currentIndex >= 0 && currentIndex + 1 < count) return currentIndex + 1;
  for (int i = 0; i < count; ++i) {
    if (!ttlNewsIsRead(read, articles[static_cast<size_t>(i)].filename)) return i;
  }
  if (currentIndex >= 0 && currentIndex < count) return currentIndex;
  return 0;
}

std::vector<TtlNewsTocRow> ttlBuildNewsToc(const std::vector<TtlNewsIndexEntry>& entries, const std::string& source) {
  std::vector<TtlNewsIndexEntry> articles;
  for (const auto& entry : entries) {
    if (!source.empty() && entry.source != source) continue;
    articles.push_back(entry);
  }
  const auto sections = ttlNewsSections(articles, "");
  const bool showHeadings = sections.size() >= 2;
  std::vector<TtlNewsTocRow> rows;
  rows.reserve(articles.size() + (showHeadings ? sections.size() : 0));
  auto appendArticle = [&](const TtlNewsIndexEntry& entry, int articleIndex) {
    TtlNewsTocRow row;
    row.kind = TtlNewsTocKind::Article;
    row.label = entry.title;
    row.section = entry.section;
    row.filename = entry.filename;
    row.articleIndex = articleIndex;
    row.number = articleIndex + 1;
    rows.push_back(std::move(row));
  };
  if (!showHeadings) {
    for (size_t i = 0; i < articles.size(); ++i) appendArticle(articles[i], static_cast<int>(i));
    return rows;
  }
  for (const auto& section : sections) {
    TtlNewsTocRow heading;
    heading.kind = TtlNewsTocKind::Section;
    heading.label = section;
    heading.section = section;
    rows.push_back(std::move(heading));
    for (size_t i = 0; i < articles.size(); ++i) {
      if (articles[i].section != section) continue;
      appendArticle(articles[i], static_cast<int>(i));
    }
  }
  return rows;
}

int ttlNewsTocSectionHop(const std::vector<TtlNewsTocRow>& rows, int currentRow, int direction) {
  if (rows.empty()) return 0;
  if (currentRow < 0) currentRow = 0;
  if (currentRow >= static_cast<int>(rows.size())) currentRow = static_cast<int>(rows.size()) - 1;
  std::vector<int> starts;
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    if (rows[static_cast<size_t>(i)].kind != TtlNewsTocKind::Article) continue;
    if (starts.empty() || rows[static_cast<size_t>(i)].section != rows[static_cast<size_t>(starts.back())].section) {
      starts.push_back(i);
    }
  }
  if (starts.empty()) return currentRow;
  int idx = 0;
  while (idx + 1 < static_cast<int>(starts.size()) && starts[static_cast<size_t>(idx + 1)] <= currentRow) ++idx;
  if (rows[static_cast<size_t>(currentRow)].kind == TtlNewsTocKind::Section) {
    // Snap a heading to the first article of that section (the next start at or after currentRow).
    for (int i = 0; i < static_cast<int>(starts.size()); ++i) {
      if (starts[static_cast<size_t>(i)] >= currentRow) {
        idx = i;
        break;
      }
    }
  }
  if (direction > 0) {
    if (idx + 1 < static_cast<int>(starts.size())) ++idx;
  } else if (direction < 0) {
    if (idx > 0) --idx;
  }
  return starts[static_cast<size_t>(idx)];
}

namespace {

TtlNewsPage pageOrWhole(const std::vector<TtlNewsTocRow>& rows, const std::vector<TtlNewsPage>& pages, const int page) {
  const int count = static_cast<int>(rows.size());
  if (pages.empty() || page < 0 || page >= static_cast<int>(pages.size())) return TtlNewsPage{0, count};
  TtlNewsPage out = pages[static_cast<size_t>(page)];
  out.first = std::max(0, std::min(out.first, count));
  out.count = std::max(0, std::min(out.count, count - out.first));
  return out;
}

}  // namespace

int ttlNewsStepArticleInPage(const std::vector<TtlNewsTocRow>& rows, const std::vector<TtlNewsPage>& pages,
                             int currentRow, const int direction) {
  const int count = static_cast<int>(rows.size());
  if (count <= 0) return 0;
  if (currentRow < 0) currentRow = 0;
  if (currentRow >= count) currentRow = count - 1;
  const TtlNewsPage page = pageOrWhole(rows, pages, pages.empty() ? 0 : ttlNewsPageForRow(pages, currentRow));
  std::vector<int> articles;
  for (int i = page.first; i < page.first + page.count; ++i) {
    if (rows[static_cast<size_t>(i)].kind == TtlNewsTocKind::Article) articles.push_back(i);
  }
  if (articles.empty()) return currentRow;
  int at = -1;
  for (int i = 0; i < static_cast<int>(articles.size()); ++i) {
    if (articles[static_cast<size_t>(i)] == currentRow) at = i;
  }
  const int n = static_cast<int>(articles.size());
  if (at < 0) {
    // On a heading (or outside the page): snap to the first article after it.
    for (int i = 0; i < n; ++i) {
      if (articles[static_cast<size_t>(i)] > currentRow) return articles[static_cast<size_t>(i)];
    }
    return articles.front();
  }
  if (direction == 0) return currentRow;
  const int next = direction > 0 ? (at + 1) % n : (at + n - 1) % n;
  return articles[static_cast<size_t>(next)];
}

int ttlNewsFirstArticleOnPage(const std::vector<TtlNewsTocRow>& rows, const std::vector<TtlNewsPage>& pages,
                              const int page) {
  if (rows.empty()) return 0;
  const TtlNewsPage span = pageOrWhole(rows, pages, page);
  for (int i = span.first; i < span.first + span.count; ++i) {
    if (rows[static_cast<size_t>(i)].kind == TtlNewsTocKind::Article) return i;
  }
  return span.count > 0 ? span.first : 0;
}

TtlNewsNavTarget ttlNewsLongStep(const int source, const int sourceCount, const int page, const int pageCount,
                                 const int direction) {
  TtlNewsNavTarget target;
  if (sourceCount <= 0) return target;
  const int pages = std::max(1, pageCount);
  target.source = std::max(0, std::min(source, sourceCount - 1));
  target.page = std::max(0, std::min(page, pages - 1));
  if (direction > 0) {
    if (target.page + 1 < pages) {
      ++target.page;
    } else {
      target.source = (target.source + 1) % sourceCount;
      target.page = 0;
    }
  } else if (direction < 0) {
    if (target.page > 0) {
      --target.page;
    } else {
      target.source = (target.source + sourceCount - 1) % sourceCount;
      target.page = 0;
    }
  }
  return target;
}

int ttlNewsTocStepArticle(const std::vector<TtlNewsTocRow>& rows, int currentRow, const int direction) {
  const int count = static_cast<int>(rows.size());
  if (count <= 0) return 0;
  if (currentRow < 0) currentRow = 0;
  if (currentRow >= count) currentRow = count - 1;
  if (direction == 0) return currentRow;
  const int step = direction > 0 ? 1 : -1;
  for (int next = currentRow + step; next >= 0 && next < count; next += step) {
    if (rows[static_cast<size_t>(next)].kind == TtlNewsTocKind::Article) return next;
  }
  return currentRow;
}

std::vector<TtlNewsPage> ttlPaginateNewsRows(const std::vector<TtlNewsTocRow>& rows, const std::vector<int>& heights,
                                             const int viewportHeight) {
  std::vector<TtlNewsPage> pages;
  const int count = static_cast<int>(std::min(rows.size(), heights.size()));
  if (count <= 0) return pages;
  const int limit = std::max(1, viewportHeight);
  int first = 0;
  while (first < count) {
    int used = 0;
    int end = first;  // exclusive
    while (end < count) {
      const int h = std::max(0, heights[static_cast<size_t>(end)]);
      if (end > first && used + h > limit) break;
      used += h;
      ++end;
    }
    // Never strand a section heading at the bottom: it travels with its first article.
    if (end < count && end - first > 1 && rows[static_cast<size_t>(end - 1)].kind == TtlNewsTocKind::Section) --end;
    pages.push_back(TtlNewsPage{first, end - first});
    first = end;
  }
  return pages;
}

int ttlNewsPageForRow(const std::vector<TtlNewsPage>& pages, const int row) {
  if (pages.empty()) return 0;
  const auto page = std::find_if(pages.begin(), pages.end(), [row](const TtlNewsPage& candidate) {
    return row < candidate.first + candidate.count;
  });
  if (page == pages.end()) return static_cast<int>(pages.size()) - 1;
  return static_cast<int>(page - pages.begin());
}

TtlNewsResume ttlNewsResumeAfterArticle(const std::vector<TtlNewsIndexEntry>& entries,
                                        const std::vector<std::string>& read, const std::string& filename,
                                        const TtlNewsResume& saved) {
  TtlNewsResume resume;
  if (saved.articleFilename == filename && !saved.source.empty()) {
    resume.source = saved.source;
  } else {
    const auto known = std::find_if(entries.begin(), entries.end(),
                                    [&filename](const TtlNewsIndexEntry& entry) { return entry.filename == filename; });
    if (known != entries.end()) resume.source = known->source;
  }
  const auto rows = ttlBuildNewsToc(entries, resume.source);
  std::vector<const TtlNewsTocRow*> articles;
  for (const auto& row : rows) {
    if (row.kind == TtlNewsTocKind::Article) articles.push_back(&row);
  }
  resume.articleFilename = filename;
  resume.section = saved.articleFilename == filename ? saved.section : std::string();
  if (articles.empty()) return resume;

  const int count = static_cast<int>(articles.size());
  int current = -1;
  for (int i = 0; i < count; ++i) {
    if (articles[static_cast<size_t>(i)]->filename == filename) {
      current = i;
      break;
    }
  }
  int pick = -1;
  if (current >= 0 && current + 1 < count) {
    pick = current + 1;
  } else {
    for (int i = 0; i < count; ++i) {
      if (!ttlNewsIsRead(read, articles[static_cast<size_t>(i)]->filename)) {
        pick = i;
        break;
      }
    }
    if (pick < 0) pick = current >= 0 ? current : 0;
  }
  const TtlNewsTocRow& chosen = *articles[static_cast<size_t>(pick)];
  resume.articleFilename = chosen.filename;
  resume.section = chosen.section;
  return resume;
}

TtlNewsPos ttlNewsNextUnread(const std::vector<TtlNewsIndexEntry>& entries, const std::vector<std::string>& sources,
                             const std::vector<std::string>& read, const int source, const int row) {
  const int count = sources.empty() ? 1 : static_cast<int>(sources.size());
  const int start = source >= 0 && source < count ? source : 0;
  for (int step = 0; step <= count; ++step) {  // the last step revisits the start source, above `row`
    const int at = (start + step) % count;
    const auto rows = ttlBuildNewsToc(entries, sources.empty() ? std::string() : sources[static_cast<size_t>(at)]);
    const int size = static_cast<int>(rows.size());
    const int first = step == 0 ? row + 1 : 0;
    const int last = step == count ? std::min(row, size) : size;
    for (int i = std::max(first, 0); i < last; ++i) {
      const TtlNewsTocRow& candidate = rows[static_cast<size_t>(i)];
      if (candidate.kind == TtlNewsTocKind::Article && !ttlNewsIsRead(read, candidate.filename)) return {at, i, true};
    }
  }
  return {};
}

int ttlClampNewsKeepDays(const int days) {
  if (days < kNewsKeepDaysMin) return kNewsKeepDaysMin;
  if (days > kNewsKeepDaysMax) return kNewsKeepDaysMax;
  return days;
}

bool ttlParseNewsStamps(const std::string& text, std::vector<TtlNewsStamp>& stamps) {
  stamps.clear();
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find('\n', start);
    const size_t stop = end == std::string::npos ? text.size() : end;
    std::string line = text.substr(start, stop - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t tab = line.find('\t');
    if (!line.empty() && line[0] != '#' && tab != std::string::npos && tab > 0) {
      const std::string name = line.substr(0, tab);
      const std::string number = line.substr(tab + 1);
      bool digits = !number.empty() && number.size() <= 18;
      for (const char c : number) {
        if (c < '0' || c > '9') digits = false;
      }
      const bool duplicate = std::any_of(stamps.begin(), stamps.end(),
                                         [&name](const TtlNewsStamp& stamp) { return stamp.filename == name; });
      if (digits && !duplicate) stamps.push_back(TtlNewsStamp{name, std::strtoll(number.c_str(), nullptr, 10)});
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return true;
}

std::string ttlFormatNewsStamps(const std::vector<TtlNewsStamp>& stamps) {
  std::string out;
  for (const auto& stamp : stamps) {
    if (stamp.filename.empty() || stamp.seenAt <= 0) continue;
    out += ttlSanitizeTsvField(stamp.filename);
    out += '\t';
    out += std::to_string(static_cast<long long>(stamp.seenAt));
    out += '\n';
  }
  return out;
}

TtlNewsRetentionPlan ttlPlanNewsRetention(const std::vector<std::string>& present,
                                          const std::vector<TtlNewsStamp>& stamps, const int64_t now,
                                          const int keepDays) {
  TtlNewsRetentionPlan plan;
  plan.clockValid = now >= kNewsMinValidEpoch;
  const int64_t window = static_cast<int64_t>(ttlClampNewsKeepDays(keepDays)) * 86400;
  const auto isPresent = [&present](const std::string& name) {
    return std::find(present.begin(), present.end(), name) != present.end();
  };

  for (const auto& stamp : stamps) {
    if (!isPresent(stamp.filename)) continue;
    const bool seen = std::any_of(plan.stamps.begin(), plan.stamps.end(),
                                  [&stamp](const TtlNewsStamp& kept) { return kept.filename == stamp.filename; });
    if (seen) continue;
    TtlNewsStamp kept = stamp;
    if (plan.clockValid) {
      if (kept.seenAt < kNewsMinValidEpoch || kept.seenAt > now + 86400) {
        kept.seenAt = now;  // corrupt or from a wrong clock: the article gets a fresh window
      } else if (now - kept.seenAt >= window) {
        plan.expire.push_back(kept.filename);
      }
    }
    plan.stamps.push_back(std::move(kept));
  }
  if (plan.clockValid) {
    for (const auto& name : present) {
      const bool stamped = std::any_of(plan.stamps.begin(), plan.stamps.end(),
                                       [&name](const TtlNewsStamp& kept) { return kept.filename == name; });
      if (!stamped) plan.stamps.push_back(TtlNewsStamp{name, now});
    }
  }
  if (plan.stamps.size() != stamps.size()) {
    plan.stampsChanged = true;
  } else {
    for (size_t i = 0; i < stamps.size(); ++i) {
      if (stamps[i].filename != plan.stamps[i].filename || stamps[i].seenAt != plan.stamps[i].seenAt) {
        plan.stampsChanged = true;
        break;
      }
    }
  }
  return plan;
}

std::vector<std::string> ttlKeepNewsExpiredListed(const std::vector<std::string>& expired,
                                                  const std::vector<std::string>& manifestFilenames) {
  std::vector<std::string> kept;
  for (const auto& name : expired) {
    if (std::find(manifestFilenames.begin(), manifestFilenames.end(), name) == manifestFilenames.end()) continue;
    if (std::find(kept.begin(), kept.end(), name) == kept.end()) kept.push_back(name);
  }
  return kept;
}

std::string ttlFormatNewsResume(const TtlNewsResume& resume) {
  return ttlSanitizeTsvField(resume.source) + "\t" + ttlSanitizeTsvField(resume.section) + "\t" +
         ttlSanitizeTsvField(resume.articleFilename) + "\n";
}

bool ttlParseNewsResume(const std::string& text, TtlNewsResume& resume) {
  resume = {};
  std::string line = text;
  const size_t nl = line.find('\n');
  if (nl != std::string::npos) line.resize(nl);
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line.empty()) return false;
  const size_t tab1 = line.find('\t');
  if (tab1 == std::string::npos) {
    resume.source = line;
    return true;
  }
  resume.source = line.substr(0, tab1);
  const size_t tab2 = line.find('\t', tab1 + 1);
  if (tab2 == std::string::npos) {
    resume.section = line.substr(tab1 + 1);
    return true;
  }
  resume.section = line.substr(tab1 + 1, tab2 - tab1 - 1);
  resume.articleFilename = line.substr(tab2 + 1);
  return true;
}

bool ttlBookDownloadUrl(const std::string& server, const TtlBook& book, std::string& out, std::string& error) {
  if (!book.downloadUrl.empty()) {
    if (!acceptableHttpUrl(book.downloadUrl, error)) {
      out.clear();
      return false;
    }
    out = book.downloadUrl;
    error.clear();
    return true;
  }
  if (book.id.empty()) {
    error = "Book missing id";
    out.clear();
    return false;
  }
  out = server + "/api/sync/download/" + percentEncode(book.id);
  error.clear();
  return true;
}

bool ttlParseManifest(const std::string& json, std::vector<TtlBook>& books, std::string& error) {
  books.clear();
  if (json.size() > kMaxManifestBytes) {
    error = "Book list too large";
    return false;
  }
  Parser parser(json);
  return parser.parseManifest(books, error);
}

bool ttlParseNewsManifest(const std::string& payload, std::vector<TtlBook>& books, std::string& error) {
  books.clear();
  if (payload.size() > kMaxManifestBytes) {
    error = "Book list too large";
    return false;
  }
  size_t start = 0;
  while (start < payload.size() &&
         (payload[start] == ' ' || payload[start] == '\t' || payload[start] == '\r' || payload[start] == '\n')) {
    ++start;
  }
  if (start < payload.size() && payload[start] == '[') return ttlParseManifest(payload, books, error);

  size_t i = 0;
  while (i < payload.size()) {
    size_t end = payload.find('\n', i);
    if (end == std::string::npos) end = payload.size();
    std::string line = payload.substr(i, end - i);
    i = end == payload.size() ? end : end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    if (line[0] == '#') continue;
    // id \t source \t section \t size \t title
    std::string parts[5];
    size_t field = 0;
    size_t from = 0;
    while (field < 4) {
      const size_t tab = line.find('\t', from);
      if (tab == std::string::npos) {
        error = "Bad news list";
        books.clear();
        return false;
      }
      parts[field++] = line.substr(from, tab - from);
      from = tab + 1;
    }
    parts[4] = line.substr(from);
    if (parts[0].empty()) {
      error = "Book missing id";
      books.clear();
      return false;
    }
    if (books.size() >= kMaxBooks) {
      error = "Too many books";
      books.clear();
      return false;
    }
    TtlBook book;
    book.id = std::move(parts[0]);
    book.source = std::move(parts[1]);
    book.author = book.source;
    book.section = parts[2].empty() ? "Top" : std::move(parts[2]);
    if (!parts[3].empty()) {
      char* stop = nullptr;
      const unsigned long size = std::strtoul(parts[3].c_str(), &stop, 10);
      if (stop != parts[3].c_str() && stop && *stop == '\0') {
        book.fileSize = size;
        book.hasFileSize = true;
      }
    }
    book.title = std::move(parts[4]);
    book.filename = "news-" + book.id + ".epub";
    books.push_back(std::move(book));
  }
  return true;
}

std::string ttlSyncErrorText(int httpStatus, const std::string& errorCode, const std::string& message) {
  if (httpStatus == 0) return "Network error";
  if (errorCode == "unauthorized" || httpStatus == 401) return "Pair with code";
  if (errorCode == "not_found" || httpStatus == 404) return "Book missing";
  const std::string line = oneLine(message);
  if (!line.empty() && line.size() <= 48) return line;
  return "Sync failed";
}

TtlBookAction ttlPlanDownload(bool exists, uint64_t existingSize, bool hasFileSize, uint64_t fileSize) {
  if (exists && hasFileSize && existingSize == fileSize) return TtlBookAction::Skip;
  return TtlBookAction::Download;
}

std::string ttlSanitizeFilename(const std::string& filename, const std::string& idFallback) {
  auto clean = [](std::string name) {
    const auto slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name.erase(0, slash + 1);
    for (char& c : name) {
      const unsigned char u = static_cast<unsigned char>(c);
      if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*' ||
          u < 0x20 || u == 0x7F) {
        c = '_';
      }
    }
    size_t begin = 0;
    while (begin < name.size() && (name[begin] == '.' || name[begin] == ' ')) ++begin;
    size_t end = name.size();
    while (end > begin && (name[end - 1] == '.' || name[end - 1] == ' ')) --end;
    return name.substr(begin, end - begin);
  };

  std::string base = clean(filename);
  if (base.empty()) base = clean(idFallback);
  if (base.empty()) base = "book";
  if (endsWithIgnoreCase(base, ".epub")) {
    base.erase(base.size() - 5);
  }
  if (base.empty()) base = "book";
  if (isReservedStem(base)) base.insert(base.begin(), '_');
  clipUtf8(base, kMaxFilename - 5);
  if (base.empty()) base = "book";
  return base + ".epub";
}

namespace {

bool equalsIgnoreCaseAscii(const std::string& a, const char* b) {
  const size_t n = std::strlen(b);
  if (a.size() != n) return false;
  for (size_t i = 0; i < n; ++i) {
    if (asciiLower(a[i]) != asciiLower(b[i])) return false;
  }
  return true;
}

std::vector<std::string> pathSegments(const std::string& path) {
  std::vector<std::string> parts;
  size_t start = 0;
  while (start <= path.size()) {
    const size_t slash = path.find('/', start);
    const size_t end = slash == std::string::npos ? path.size() : slash;
    if (end > start) {
      std::string part = path.substr(start, end - start);
      if (part != ".") parts.push_back(std::move(part));
    }
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return parts;
}

}  // namespace

std::string ttlSanitizeFolderName(const std::string& folder) {
  std::string name = folder;
  for (char& c : name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*' ||
        u < 0x20 || u == 0x7F) {
      c = '_';
    }
  }
  auto strip = [](std::string& value) {
    size_t begin = 0;
    while (begin < value.size() && (value[begin] == '.' || value[begin] == ' ')) ++begin;
    size_t end = value.size();
    while (end > begin && (value[end - 1] == '.' || value[end - 1] == ' ')) --end;
    value = value.substr(begin, end - begin);
  };
  strip(name);
  // Nothing usable left (only separators or reserved characters): unfiled.
  if (name.find_first_not_of("_ .") == std::string::npos) return "";
  if (isReservedStem(name)) name.insert(name.begin(), '_');
  clipUtf8(name, kMaxFolderName);
  // Clipping may expose a trailing space or dot again.
  size_t end = name.size();
  while (end > 0 && (name[end - 1] == '.' || name[end - 1] == ' ')) --end;
  name.resize(end);
  return name;
}

std::string ttlBookDestPath(const TtlBook& book) {
  const std::string file = ttlSanitizeFilename(book.filename, book.id);
  const std::string folder = ttlSanitizeFolderName(book.folder);
  std::string path = kBooksDirectory;
  if (!folder.empty()) path += "/" + folder;
  return path + "/" + file;
}

std::vector<std::string> ttlBookLookupPaths(const TtlBook& book, const std::vector<std::string>& existingFolders) {
  const std::string file = ttlSanitizeFilename(book.filename, book.id);
  const std::string dest = ttlBookDestPath(book);
  std::vector<std::string> paths;
  auto add = [&](const std::string& path) {
    if (path == dest) return;
    if (std::find(paths.begin(), paths.end(), path) != paths.end()) return;
    paths.push_back(path);
  };
  add(std::string(kBookDirectory) + "/" + file);
  add(std::string(kBooksDirectory) + "/" + file);
  for (const auto& folder : existingFolders) {
    if (folder.empty() || folder == "." || folder == ".." || folder.find('/') != std::string::npos) continue;
    add(std::string(kBooksDirectory) + "/" + folder + "/" + file);
  }
  return paths;
}

TtlBookPlacement ttlPlanBookPlacement(const TtlBookProbe& dest, const std::vector<TtlBookProbe>& lookups,
                                      const bool hasFileSize, const uint64_t fileSize) {
  TtlBookPlacement plan;
  if (ttlPlanDownload(dest.exists, dest.size, hasFileSize, fileSize) == TtlBookAction::Skip) {
    plan.action = TtlBookAction::Skip;
    return plan;
  }
  if (dest.exists || !hasFileSize) return plan;  // never move over a file; size is the only identity
  const auto copy = std::find_if(lookups.begin(), lookups.end(), [&dest, fileSize](const TtlBookProbe& probe) {
    return probe.exists && probe.size == fileSize && probe.path != dest.path;
  });
  if (copy != lookups.end()) {
    plan.action = TtlBookAction::Move;
    plan.from = copy->path;
  }
  return plan;
}

bool ttlIsPrunableBooksDir(const std::string& path) {
  const auto parts = pathSegments(path);
  if (parts.size() < 3) return false;
  if (std::any_of(parts.begin(), parts.end(), [](const std::string& part) { return part == ".."; })) return false;
  return parts[0] == "TTL" && parts[1] == "Books";
}

bool ttlLibraryBookFolder(const std::string& path, std::string& folder) {
  folder.clear();
  const auto parts = pathSegments(path);
  if (parts.size() < 2 || !equalsIgnoreCaseAscii(parts[0], "TTL")) return false;
  if (parts.size() == 2) {
    // Legacy flat sync location: only EPUBs (logs and other files are not books).
    const std::string& name = parts[1];
    return name.size() > 5 && equalsIgnoreCaseAscii(name.substr(name.size() - 5), ".epub");
  }
  if (!equalsIgnoreCaseAscii(parts[1], "Books")) return false;
  if (parts.size() >= 4) folder = parts[2];
  return true;
}

std::string ttlBookLabel(const TtlBook& book) {
  if (!book.title.empty()) return oneLine(book.title);
  if (!book.filename.empty()) return oneLine(book.filename);
  if (!book.id.empty()) return oneLine(book.id);
  return "book";
}

std::string ttlSyncSummary(int saved, int skipped, int failed) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), "Saved %d, skipped %d, failed %d", saved, skipped, failed);
  return buf;
}

std::string ttlFormatLogLine(const std::string& stamp, const std::string& message) {
  return stamp + " " + oneLine(message);
}

namespace {

constexpr size_t kMaxFirmwareJson = 4096;
constexpr size_t kMaxVersionLen = 32;

void stripVersionPrefix(std::string& value) {
  value = trim(value);
  if (value.size() >= 4 && asciiLower(value[0]) == 't' && asciiLower(value[1]) == 't' && asciiLower(value[2]) == 'l' &&
      value[3] == ' ') {
    value.erase(0, 4);
    value = trim(value);
  }
  if (!value.empty() && (value[0] == 'v' || value[0] == 'V')) value.erase(0, 1);
}

unsigned readVersionPart(const std::string& value, size_t& index) {
  constexpr unsigned kCap = 1000000;
  unsigned part = 0;
  while (index < value.size() && value[index] >= '0' && value[index] <= '9') {
    const unsigned digit = static_cast<unsigned>(value[index] - '0');
    if (part > (kCap - digit) / 10)
      part = kCap;
    else
      part = part * 10 + digit;
    ++index;
  }
  return part;
}

bool httpDownloadUrl(const std::string& url) {
  const bool https = startsWith(url, "https://");
  const bool http = startsWith(url, "http://");
  if (!https && !http) return false;
  const size_t host = https ? 8 : 7;
  return url.size() > host && !hasInteriorWhitespace(url);
}

}  // namespace

int compareSemVer(const std::string& a, const std::string& b) {
  auto partsOf = [](const std::string& text) {
    std::string value = text;
    stripVersionPrefix(value);
    unsigned parts[3] = {0, 0, 0};
    size_t index = 0;
    for (int part = 0; part < 3; ++part) {
      parts[part] = readVersionPart(value, index);
      if (part < 2 && index < value.size() && value[index] == '.')
        ++index;
      else
        break;
    }
    // A "-suffix" pre-release sorts before the same release: 0.7.0-spike < 0.7.0.
    const unsigned release = index < value.size() && value[index] == '-' ? 0 : 1;
    return std::array<unsigned, 4>{parts[0], parts[1], parts[2], release};
  };
  const auto left = partsOf(a);
  const auto right = partsOf(b);
  for (int part = 0; part < 4; ++part) {
    if (left[part] < right[part]) return -1;
    if (left[part] > right[part]) return 1;
  }
  return 0;
}

std::string ttlFirmwareLatestUrl(const std::string& server) { return server + "/api/firmware/latest"; }

bool ttlFirmwareManifestUsable(const TtlFirmwareManifest& manifest, std::string& error) {
  const std::string version = trim(manifest.version);
  if (version.empty() || version.size() > kMaxVersionLen) {
    error = "Bad version";
    return false;
  }
  if (!httpDownloadUrl(manifest.downloadUrl)) {
    error = "Bad URL";
    return false;
  }
  if (manifest.size == 0) {
    error = "Bad size";
    return false;
  }
  if (manifest.sha256.size() != 64 ||
      !std::all_of(manifest.sha256.begin(), manifest.sha256.end(), [](const char c) { return isHexDigit(c); })) {
    error = "Bad checksum";
    return false;
  }
  error.clear();
  return true;
}

void ttlCapNewsManifestFairly(std::vector<TtlBook>& books, size_t maxArticles) {
  if (books.size() <= maxArticles) return;
  std::vector<std::string> sources;
  std::vector<std::vector<size_t>> groups;
  for (size_t i = 0; i < books.size(); ++i) {
    const std::string key = !books[i].source.empty() ? books[i].source : books[i].author;
    const size_t group = static_cast<size_t>(std::find(sources.begin(), sources.end(), key) - sources.begin());
    if (group == sources.size()) {
      sources.push_back(key);
      groups.emplace_back();
    }
    groups[group].push_back(i);
  }
  std::vector<unsigned char> keep(books.size(), 0);
  size_t kept = 0;
  size_t round = 0;
  while (kept < maxArticles) {
    bool any = false;
    for (const auto& group : groups) {
      if (round < group.size()) {
        keep[group[round]] = 1;
        kept += 1;
        any = true;
        if (kept >= maxArticles) break;
      }
    }
    if (!any) break;
    round += 1;
  }
  std::vector<TtlBook> next;
  next.reserve(kept);
  for (size_t i = 0; i < books.size(); ++i) {
    if (keep[i]) next.push_back(std::move(books[i]));
  }
  books.swap(next);
}

bool ttlParseFirmwareManifest(const std::string& json, TtlFirmwareManifest& manifest, std::string& error) {
  manifest = {};
  if (json.size() > kMaxFirmwareJson) {
    error = "Bad update info";
    return false;
  }
  Parser parser(json);
  TtlFirmwareManifest parsed;
  bool hasSize = false;
  if (!parser.parseFirmware(parsed.device, parsed.version, parsed.filename, parsed.downloadUrl, parsed.sha256,
                            parsed.notes, hasSize, parsed.size, error)) {
    return false;
  }
  if (!hasSize) parsed.size = 0;
  parsed.version = trim(parsed.version);
  parsed.downloadUrl = trim(parsed.downloadUrl);
  parsed.sha256 = trim(parsed.sha256);
  if (!ttlFirmwareManifestUsable(parsed, error)) return false;
  parsed.notes = ttlClipNote(parsed.notes, 96);
  manifest = std::move(parsed);
  return true;
}

std::string ttlVersionLabel(const std::string& version) {
  std::string value = trim(version);
  if (value.size() >= 4 && asciiLower(value[0]) == 't' && asciiLower(value[1]) == 't' && asciiLower(value[2]) == 'l' &&
      value[3] == ' ') {
    return value;
  }
  return std::string("TTL ") + value;
}

std::string ttlFormatFirmwareSize(uint64_t bytes) {
  // Tenth of a mebibyte. The app slot is far below 400 MiB, so the whole part fits
  // in an unsigned and %u stays valid on newlib-nano.
  const uint64_t tenths = (bytes * 10 + 524288) / 1048576;
  const unsigned whole = tenths > 4000 ? 4000 : static_cast<unsigned>(tenths / 10);
  const unsigned frac = tenths > 4000 ? 0 : static_cast<unsigned>(tenths % 10);
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%u.%u MB", whole, frac);
  return buf;
}

std::string ttlClipNote(const std::string& notes, size_t maxBytes) {
  std::string line = oneLine(trim(notes));
  if (maxBytes == 0) return std::string();
  if (line.size() <= maxBytes) return line;
  if (maxBytes <= 3) {
    clipUtf8(line, maxBytes);
    return line;
  }
  clipUtf8(line, maxBytes - 3);
  const size_t word = line.find_last_of(' ');
  if (word != std::string::npos && word + 16 >= line.size() && word > 0) line.resize(word);
  while (!line.empty() && line.back() == ' ') line.pop_back();
  if (line.empty()) return "...";
  line += "...";
  return line;
}

bool ttlSha256HexMatches(const uint8_t* digest, size_t digestLen, const std::string& hex) {
  if (digest == nullptr || digestLen != 32 || hex.size() != 64) return false;
  for (size_t i = 0; i < 32; ++i) {
    const int hi = hexValue(hex[i * 2]);
    const int lo = hexValue(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    if (digest[i] != static_cast<uint8_t>((hi << 4) | lo)) return false;
  }
  return true;
}

std::string ttlFormatDeviceId(uint64_t efuseMac) {
  static constexpr char kHex[] = "0123456789abcdef";
  char buf[16];
  buf[0] = 'x';
  buf[1] = '4';
  buf[2] = '-';
  uint64_t mac = efuseMac & 0xFFFFFFFFFFFFULL;
  for (int i = 11; i >= 0; --i) {
    buf[3 + i] = kHex[mac & 0xF];
    mac >>= 4;
  }
  buf[15] = '\0';
  return std::string(buf, 15);
}

std::string ttlPairStartUrl(const std::string& server) { return server + "/api/device/pair/start"; }

std::string ttlPairPollUrl(const std::string& server) { return server + "/api/device/pair/poll"; }

std::string ttlMeUrl(const std::string& server) { return server + "/api/sync/me"; }

std::string ttlBuildPairStartJson(const std::string& deviceId) {
  const std::string safeId = deviceId.size() > 32 ? deviceId.substr(0, 32) : deviceId;
  return std::string("{\"device_id\":\"") + jsonEscape(safeId) + "\",\"model\":\"" + kDeviceModel +
         "\",\"fw_version\":\"" + kVersionNumber + "\"}";
}

std::string ttlBuildPairPollJson(const std::string& pollToken) {
  const std::string safe = pollToken.size() > kMaxToken ? pollToken.substr(0, kMaxToken) : pollToken;
  return std::string("{\"poll_token\":\"") + jsonEscape(safe) + "\"}";
}

TtlPairStartResult ttlParsePairStart(int httpStatus, const std::string& body) {
  TtlPairStartResult result;
  if (httpStatus < 200 || httpStatus >= 300) {
    if (httpStatus == 0)
      result.message = "Network error";
    else if (httpStatus == 429)
      result.message = "Too many attempts";
    else
      result.message = "Could not pair";
    return result;
  }
  if (body.size() > kMaxPairJson) {
    result.message = "Could not pair";
    return result;
  }
  PairFields fields;
  std::string error;
  Parser parser(body);
  if (!parser.parsePair(fields, error) || !acceptableCode(fields.code) ||
      !acceptableSecret(fields.pollToken, kMinPollToken)) {
    result.message = "Could not pair";
    return result;
  }
  result.ok = true;
  result.code = std::move(fields.code);
  result.pollToken = std::move(fields.pollToken);
  result.intervalSeconds = pairInterval(fields);
  result.expiresInSeconds = pairExpires(fields);
  return result;
}

TtlPairPollResult ttlParsePairPoll(int httpStatus, const std::string& body) {
  TtlPairPollResult result;
  if (httpStatus == 410) {
    result.kind = TtlPairPollKind::Expired;
    return result;
  }
  if (httpStatus == 404) {
    result.kind = TtlPairPollKind::Unknown;
    return result;
  }
  if (httpStatus == 0 || httpStatus == 429 || httpStatus >= 500) {
    result.kind = TtlPairPollKind::Retry;
    result.message = httpStatus == 429 ? "Too many attempts" : "Network error";
    return result;
  }
  if (httpStatus < 200 || httpStatus >= 300) {
    result.kind = TtlPairPollKind::Failed;
    result.message = "Could not pair";
    return result;
  }
  if (body.size() > kMaxPairJson) {
    result.kind = TtlPairPollKind::Retry;
    result.message = "Network error";
    return result;
  }
  PairFields fields;
  std::string error;
  Parser parser(body);
  if (!parser.parsePair(fields, error)) {
    result.kind = TtlPairPollKind::Retry;
    result.message = "Network error";
    return result;
  }
  if (fields.status == "pending") {
    result.kind = TtlPairPollKind::Pending;
    return result;
  }
  if (fields.status == "expired") {
    result.kind = TtlPairPollKind::Expired;
    return result;
  }
  if (fields.status == "unknown") {
    result.kind = TtlPairPollKind::Unknown;
    return result;
  }
  if (fields.status == "paired") {
    if (!acceptableSecret(fields.deviceToken, kMinDeviceToken)) {
      result.kind = TtlPairPollKind::Failed;
      result.message = "Could not pair";
      return result;
    }
    result.kind = TtlPairPollKind::Paired;
    result.deviceToken = std::move(fields.deviceToken);
    result.userDisplay = clipDisplay(fields.userDisplay);
    return result;
  }
  result.kind = TtlPairPollKind::Retry;
  result.message = "Network error";
  return result;
}

bool ttlParseMeResponse(int httpStatus, const std::string& body, std::string& userDisplay) {
  userDisplay.clear();
  if (httpStatus < 200 || httpStatus >= 300 || body.size() > kMaxPairJson) return false;
  PairFields fields;
  std::string error;
  Parser parser(body);
  if (!parser.parsePair(fields, error)) return false;
  userDisplay = clipDisplay(fields.userDisplay);
  return true;
}

std::string ttlSystemFilesUrl(const std::string& server, const std::string& filename) {
  return server + "/api/device/system-files?name=" + filename;
}

namespace {

std::vector<std::string> parseOutStateNames(const std::string& text) {
  std::vector<std::string> names;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find('\n', start);
    const size_t stop = end == std::string::npos ? text.size() : end;
    std::string line = text.substr(start, stop - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t a = 0;
    while (a < line.size() && (line[a] == ' ' || line[a] == '\t')) ++a;
    size_t b = line.size();
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) --b;
    if (a < b && line[a] != '#') {
      const std::string name = line.substr(a, b - a);
      if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return names;
}

}  // namespace

bool ttlOutStateIsUploaded(const std::string& text, const std::string& filename) {
  if (filename.empty()) return false;
  const auto names = parseOutStateNames(text);
  return std::find(names.begin(), names.end(), filename) != names.end();
}

std::string ttlOutStateSetUploaded(const std::string& text, const std::string& filename, bool uploaded) {
  auto names = parseOutStateNames(text);
  const auto it = std::find(names.begin(), names.end(), filename);
  if (uploaded) {
    if (!filename.empty() && it == names.end()) names.push_back(filename);
  } else if (it != names.end()) {
    names.erase(it);
  }
  std::string out;
  for (const auto& name : names) {
    out += name;
    out += '\n';
  }
  return out;
}

std::string ttlCapDiagnosticText(const std::string& text, size_t maxBytes) {
  if (text.size() <= maxBytes) return text;
  if (maxBytes == 0) return {};
  if (maxBytes <= 8) return text.substr(text.size() - maxBytes);

  const size_t headBudget = std::min<size_t>(1024, maxBytes / 4);
  size_t headLen = headBudget;
  if (headLen > 0 && headLen < text.size()) {
    const size_t nl = text.rfind('\n', headLen - 1);
    if (nl != std::string::npos && nl + 1 >= 32) headLen = nl + 1;
  }

  const char kMark[] = "...\n";
  const size_t markLen = 4;
  size_t tailLen = maxBytes - headLen;
  if (tailLen > markLen) tailLen -= markLen;
  if (headLen + markLen + tailLen > maxBytes) {
    if (maxBytes > markLen + headLen)
      tailLen = maxBytes - markLen - headLen;
    else {
      headLen = 0;
      tailLen = maxBytes;
    }
  }

  size_t tailStart = text.size() - tailLen;
  const size_t nl = text.find('\n', tailStart);
  if (nl != std::string::npos && nl + 1 < text.size()) {
    const size_t adjusted = text.size() - (nl + 1);
    if (headLen + markLen + adjusted <= maxBytes) {
      tailStart = nl + 1;
      tailLen = adjusted;
    }
  }

  std::string out;
  out.reserve(headLen + markLen + tailLen);
  out.append(text, 0, headLen);
  if (headLen > 0) out.append(kMark, markLen);
  out.append(text, tailStart, tailLen);
  if (out.size() > maxBytes) out.resize(maxBytes);
  return out;
}

// ---- v0.4.10 ----

bool ttlNewsHeapReady(const uint32_t freeBytes, const uint32_t largestBlock) {
  return freeBytes >= kNewsMinFreeHeap && largestBlock >= kNewsMinMaxAlloc;
}

namespace {

int retryCount(const std::string& text) {
  const size_t space = text.find(' ');
  if (space == std::string::npos) return text.empty() ? 0 : 1;
  const int n = std::atoi(text.c_str() + space + 1);
  return n > 0 ? n : 1;
}

}  // namespace

std::string ttlNewsRetryRequestText(const std::string& current, const int maxRetries) {
  const int done = retryCount(current);
  if (done >= maxRetries) return "";
  return "pending " + std::to_string(done + 1);
}

bool ttlNewsRetryConsume(const std::string& current, std::string& next) {
  next.clear();
  if (current.find("pending") == std::string::npos) return false;
  next = "used " + std::to_string(retryCount(current));
  return true;
}

bool ttlIsSafeNewsLogoId(const std::string& sourceId) {
  if (sourceId.empty() || sourceId.size() > kMaxNewsLogoId) return false;
  return std::all_of(sourceId.begin(), sourceId.end(), [](const char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

bool ttlParseNewsLogoToken(const std::string& token, std::string& sourceId, std::string& code) {
  sourceId.clear();
  code.clear();
  const size_t colon = token.rfind(':');
  if (colon == std::string::npos) return false;
  const std::string id = token.substr(0, colon);
  const std::string version = token.substr(colon + 1);
  if (!ttlIsSafeNewsLogoId(id) || !ttlIsSafeNewsLogoId(version) || version.size() > kMaxNewsLogoCode) return false;
  sourceId = id;
  code = version;
  return true;
}

std::string ttlNewsLogoPath(const std::string& sourceId) {
  return std::string(kNewsLogoDirectory) + "/" + sourceId + ".bmp";
}

std::string ttlNewsLogoUrl(const std::string& server, const std::string& sourceId, const std::string& code) {
  std::string base = server;
  while (!base.empty() && base.back() == '/') base.pop_back();
  return base + "/api/device/news/logo/" + sourceId + "?v=" + code;
}

std::vector<TtlNewsLogoCode> ttlParseNewsLogoCodes(const std::string& text) {
  std::vector<TtlNewsLogoCode> codes;
  size_t start = 0;
  while (start < text.size() && codes.size() < kMaxNewsLogos) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    TtlNewsLogoCode entry{line.substr(0, tab), line.substr(tab + 1)};
    if (!ttlIsSafeNewsLogoId(entry.sourceId) || !ttlIsSafeNewsLogoId(entry.code)) continue;
    ttlSetNewsLogoCode(codes, entry.sourceId, entry.code);
  }
  return codes;
}

std::string ttlFormatNewsLogoCodes(const std::vector<TtlNewsLogoCode>& codes) {
  std::string out;
  for (const auto& entry : codes) out += entry.sourceId + "\t" + entry.code + "\n";
  return out;
}

bool ttlNewsLogoNeedsDownload(const std::vector<TtlNewsLogoCode>& saved, const std::string& sourceId,
                              const std::string& code, const bool fileExists) {
  if (!fileExists) return true;
  const auto it = std::find_if(saved.begin(), saved.end(),
                               [&sourceId](const TtlNewsLogoCode& entry) { return entry.sourceId == sourceId; });
  return it == saved.end() || it->code != code;
}

void ttlSetNewsLogoCode(std::vector<TtlNewsLogoCode>& saved, const std::string& sourceId, const std::string& code) {
  const auto it = std::find_if(saved.begin(), saved.end(),
                               [&sourceId](const TtlNewsLogoCode& entry) { return entry.sourceId == sourceId; });
  if (it != saved.end()) {
    it->code = code;
    return;
  }
  if (saved.size() >= kMaxNewsLogos) saved.erase(saved.begin());
  saved.push_back(TtlNewsLogoCode{sourceId, code});
}

}  // namespace ttl
