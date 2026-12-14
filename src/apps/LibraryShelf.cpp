// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/LibraryShelf.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "CrossPointSettings.h"
#include "RecentBooksStore.h"
#include "activities/RenderLock.h"
#include "apps/AppRegistry.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncCore.h"
#include "util/BookProgress.h"

namespace apps {
namespace {

using shelf::GroupBy;
using shelf::SlotKind;

constexpr char kPrefsPath[] = "/TTL/System/Engine/library-shelf.txt";
constexpr uint16_t kMaxBooks = 600;  // 8 B each while the Library is open
constexpr uint16_t kNone = 0xFFFF;
constexpr uint32_t kToastMs = 1500;

// Geometry (portrait 480 x 800). Three shelves, then the continue-reading block above the page dots.
constexpr int kHeaderH = 40;  // the Folder / Author / Genre tabs
constexpr int kLabelH = 24;   // group label above a rack's books
constexpr int kBookH = 138;
constexpr int kRowH = kLabelH + kBookH + 12;  // label, books, shelf edge
constexpr int kInset = 4;     // books start this far in from the shelf ends
constexpr int kFlatH = 26;    // a book lying in a stack
constexpr int kBarFace = 3;   // light top face of the shelf
constexpr int kBarFront = 5;  // dark front edge
constexpr int kRadius = 4;
constexpr shelf::ShelfMetrics kMetrics{432, 30, 100, 140, 4, 28, 3};

uint16_t sReturnOrdinal = kNone;
bool sReturn = false;

struct Geometry {
  int x;
  int width;
  int top;  // first shelf's book area
};

Geometry geometry(const Rect& content) {
  const auto& m = UITheme::getInstance().getMetrics();
  return Geometry{content.x + m.contentSidePadding, content.width - 2 * m.contentSidePadding,
                  m.homeTopPadding + kHeaderH};
}

int shelfBase(const Geometry& g, const int row) { return g.top + row * kRowH + kLabelH + kBookH; }

int slotWidth(const SlotKind kind) {
  return kind == SlotKind::Spine ? kMetrics.spine : (kind == SlotKind::Face ? kMetrics.face : kMetrics.stack);
}

GroupBy loadGroupBy() {
  HalFile file;
  char word[12] = {};
  if (Storage.openFileForRead("TTL", kPrefsPath, file)) {
    file.read(word, sizeof(word) - 1);
    file.close();
  }
  const GroupBy by = shelf::groupByFromName(word);
  return by;
}

void saveGroupBy(const GroupBy by) {
  HalFile file;
  if (!Storage.openFileForWrite("TTL", kPrefsPath, file)) return;
  const char* word = shelf::groupByName(by);
  file.write(word, std::strlen(word));
  file.close();
}

// Books carry no genre yet (portal D1 has folder and author only); Genre joins the cycle once they do.
constexpr bool kHasGenre = true;  // MOCK: genre is guessed from the author until books carry a genre field
constexpr const char* kGenres[] = {"Fiction", "Business", "Non-fiction", "Tamil"};
uint16_t mockGenre(const std::string& author) {
  if (ttl::ttlNeedsTamilFont("", author)) return 3;
  for (const char* a : {"Clear", "Newport", "Housel", "Cal "})
    if (author.find(a) != std::string::npos) return 1;
  for (const char* a : {"Harari", "Kahneman", "Konnikova"})
    if (author.find(a) != std::string::npos) return 2;
  return 0;
}

void dotted(const GfxRenderer& r, const int x, const int y, const int length) {
  for (int i = 0; i < length; i += 2) r.drawPixel(x + i, y, true);
}

// Finished: a small bookmark ribbon at the top right.
void ribbon(const GfxRenderer& r, const int right, const int top) {
  const int x = right - 13;
  r.fillRect(x, top, 9, 13, true);
  for (int i = 0; i < 4; ++i) r.drawLine(x + i, top + 12 - i, x + 8 - i, top + 12 - i, false);
}

// Progress mark on a book: thin line along \`y\` for a started book, the ribbon for a finished one.
void progressMark(const GfxRenderer& r, const int x, const int y, const int width, const int top, const int progress) {
  if (progress >= 100) {
    ribbon(r, x + width, top);
  } else if (progress > 0) {
    r.fillRect(x + 1, y, (width - 2) * progress / 100, 2, true);
  }
}

// Wooden shelf: light top face, dark front edge, soft shadow; the group sticker sits on its left end.
void drawBar(const GfxRenderer& r, const Geometry& g, const int y, const std::string& label) {
  r.fillRectDither(g.x, y, g.width, kBarFace, Color::LightGray);
  r.drawLine(g.x, y, g.x + g.width - 1, y, true);
  r.fillRectDither(g.x, y + kBarFace, g.width, kBarFront, Color::DarkGray);
  r.drawLine(g.x, y + kBarFace + kBarFront, g.x + g.width - 1, y + kBarFace + kBarFront, true);
  r.fillRectDither(g.x + 3, y + kBarFace + kBarFront + 1, g.width - 6, 2, Color::LightGray);
  if (label.empty()) return;
  constexpr int kPadX = 5;
  const std::string text = r.truncatedText(SMALL_FONT_ID, label.c_str(), g.width / 2);
  const int w = r.getTextWidth(SMALL_FONT_ID, text.c_str()) + 2 * kPadX;
  const int h = r.getLineHeight(SMALL_FONT_ID) + 2;
  const int sx = g.x + 8;
  const int sy = y + 2;  // hangs from the shelf top, clear of the books above
  r.fillRoundedRect(sx, sy, w, h, kRadius, Color::White);
  r.drawRoundedRect(sx, sy, w, h, 1, kRadius, true);
  r.drawText(SMALL_FONT_ID, sx + kPadX, sy + 1, text.c_str(), true);
}

void drawSpine(const GfxRenderer& r, const int x, const int base, const uint16_t ordinal, const std::string& title,
               const int progress, const bool selected) {
  const int w = kMetrics.spine;
  const int h = kBookH - static_cast<int>(ordinal * 7u % 3u) * 8;  // a little variety, stable per book
  const int y = base - h;
  r.fillRoundedRect(x, y, w, h, kRadius, true, true, false, false, selected ? Color::Black : Color::White);
  r.drawRoundedRect(x, y, w, h, 1, kRadius, true, true, false, false, true);
  if (!selected) r.fillRectDither(x + w - 4, y + kRadius, 3, h - kRadius - 1, Color::LightGray);
  const std::string text = r.truncatedText(SMALL_FONT_ID, title.c_str(), h - 34);
  const int tw = r.getTextWidth(SMALL_FONT_ID, text.c_str());
  const int th = r.getLineHeight(SMALL_FONT_ID);
  r.drawTextRotated90CW(SMALL_FONT_ID, x + (w - 3 - th) / 2, y + 10 + tw, text.c_str(), !selected);
  r.drawLine(x + 6, y + h - 14, x + w - 8, y + h - 14, !selected);
  r.drawLine(x + 6, y + h - 9, x + w - 8, y + h - 9, !selected);
  if (!selected) progressMark(r, x, base - 3, w, y + 2, progress);
}

void drawFlat(const GfxRenderer& r, const int x, const int y, const std::string& title, const int progress,
              const bool selected) {
  const int w = kMetrics.stack;
  r.fillRoundedRect(x, y, w, kFlatH, kRadius, selected ? Color::Black : Color::White);
  r.drawRoundedRect(x, y, w, kFlatH, 1, kRadius, true);
  r.drawLine(x + 6, y + 3, x + 6, y + kFlatH - 4, !selected);
  const std::string text = r.truncatedText(SMALL_FONT_ID, title.c_str(), w - 20);
  r.drawText(SMALL_FONT_ID, x + 12, y + (kFlatH - r.getLineHeight(SMALL_FONT_ID)) / 2, text.c_str(), !selected);
  if (!selected) progressMark(r, x, y + kFlatH - 4, w, y + 1, progress);
}

// One cover thumbnail, scaled into the box and sitting on the shelf. Returns the drawn rect (width 0: none).
Rect drawThumb(const GfxRenderer& r, const std::string& path, const int x, const int base) {
  Rect drawn{x, base - kBookH, 0, 0};
  if (path.empty()) return drawn;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return drawn;
  Bitmap bitmap(file, true);
  if (bitmap.parseHeaders() != BmpReaderError::Ok || bitmap.getWidth() <= 0 || bitmap.getHeight() <= 0) return drawn;
  const float scale = std::min(static_cast<float>(kMetrics.face) / static_cast<float>(bitmap.getWidth()),
                               static_cast<float>(kBookH) / static_cast<float>(bitmap.getHeight()));
  const int w = static_cast<int>(static_cast<float>(bitmap.getWidth()) * scale);
  const int h = static_cast<int>(static_cast<float>(bitmap.getHeight()) * scale);
  const Rect box{x + (kMetrics.face - w) / 2, base - h, w, h};
  if (r.drawBitmap(bitmap, box.x, box.y, w, h)) drawn = box;
  return drawn;
}

void drawFace(const GfxRenderer& r, const int x, const int base, const std::string& thumb, const std::string& title,
              const int progress, const bool selected) {
  Rect box = drawThumb(r, thumb, x, base);
  if (box.width == 0) {  // no cached cover: the title on a plain cover
    box = Rect{x, base - kBookH, kMetrics.face, kBookH};
    r.fillRect(box.x, box.y, box.width, box.height, false);
    const auto lines = r.wrappedText(SMALL_FONT_ID, title.c_str(), box.width - 12, 6);
    const int lh = r.getLineHeight(SMALL_FONT_ID);
    int ty = box.y + (box.height - lh * static_cast<int>(lines.size())) / 2;
    for (const auto& line : lines) {
      r.drawText(SMALL_FONT_ID, box.x + (box.width - r.getTextWidth(SMALL_FONT_ID, line.c_str())) / 2, ty, line.c_str(),
                 true);
      ty += lh;
    }
  }
  r.drawRect(box.x, box.y, box.width, box.height, 1, true);
  if (selected) r.drawRect(box.x - 5, box.y - 5, box.width + 10, box.height + 7, 4, true);
  progressMark(r, box.x, base - 3, box.width, box.y + 2, progress);
}

// Folder / Author / Genre tabs: the open one is solid. Each grouping is its own screen; a double press of Power
// moves to the next tab.
void drawTabs(const GfxRenderer& r, const Geometry& g, const GroupBy by) {
  constexpr int kGapTab = 8;
  constexpr int kTabH = 30;
  const char* names[] = {"Folder", "Author", "Genre"};
  const int count = kHasGenre ? 3 : 2;
  const int w = (g.width - (count - 1) * kGapTab) / count;
  const int y = g.top - kHeaderH + 2;
  for (int i = 0; i < count; ++i) {
    const int x = g.x + i * (w + kGapTab);
    const bool open = static_cast<int>(by) == i;
    if (open) {
      r.fillRoundedRect(x, y, w, kTabH, kRadius, Color::Black);
    } else {
      r.drawRoundedRect(x, y, w, kTabH, 1, kRadius, true);
    }
    const int tw = r.getTextWidth(UI_10_FONT_ID, names[i], EpdFontFamily::BOLD);
    r.drawText(UI_10_FONT_ID, x + (w - tw) / 2, y + (kTabH - r.getLineHeight(UI_10_FONT_ID)) / 2, names[i], !open,
               EpdFontFamily::BOLD);
  }
}

// Scroll bar in the right margin: the racks shown against all racks.
void drawScrollBar(const GfxRenderer& r, const Geometry& g, const int racks, const int top, const int visible) {
  if (racks <= visible) return;
  constexpr int kBarW = 4;
  const int x = g.x + g.width + 8;
  const int y = g.top;
  const int h = visible * kRowH - 12;
  for (int i = 0; i < h; i += 2) r.drawPixel(x + kBarW / 2, y + i, true);
  const int thumb = std::max(24, h * visible / racks);
  const int at = y + (h - thumb) * top / (racks - visible);
  r.fillRoundedRect(x, at, kBarW, thumb, 2, Color::Black);
}

// Label over one group's books on a rack: its name, a dotted line under it, and a dotted divider before it when
// another group sits to its left on the same rack.
void drawGroupLabel(const GfxRenderer& r, const int x, const int base, const int width, const std::string& label,
                    const bool divider) {
  const int top = base - kBookH - kLabelH;
  if (divider) {
    for (int y = top + 2; y < base; y += 3) r.drawPixel(x - 3, y, true);
  }
  const std::string text = r.truncatedText(SMALL_FONT_ID, label.c_str(), width - 6);
  r.drawText(SMALL_FONT_ID, x + 2, top + 1, text.c_str(), true);
  dotted(r, x, top + kLabelH - 3, width - 2);
}

// Continue-reading block: the selected book's full title (2 lines), author, and % with a small bar.
void drawCaption(const GfxRenderer& r, const Geometry& g, const int y, const std::string& title,
                 const std::string& author, const int progress) {
  constexpr int kRight = 64;
  dotted(r, g.x, y, g.width);
  const bool tamil = ttl::ttlNeedsTamilFont("", title);
  const int tamilFont = tamil ? ttl::ttlTamilReaderFontId() : 0;
  const int font = tamil ? (tamilFont != 0 ? tamilFont : UI_12_FONT_ID) : NOTOSANS_14_FONT_ID;
  const auto style = tamil ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
  const int lh = r.getLineHeight(font);
  int ty = y + 6;
  for (const auto& line : r.wrappedText(font, title.c_str(), g.width - kRight - 8, 2, style)) {
    r.drawText(font, g.x, ty, line.c_str(), true, style);
    ty += lh;
  }
  if (!author.empty()) {
    const std::string text = r.truncatedText(UI_10_FONT_ID, author.c_str(), g.width - kRight - 8);
    r.drawText(UI_10_FONT_ID, g.x, ty + 2, text.c_str(), true);
  }
  if (progress < 0) return;
  char pct[8];
  std::snprintf(pct, sizeof(pct), "%d%%", std::min(progress, 100));
  const int right = g.x + g.width;
  r.drawText(UI_12_FONT_ID, right - r.getTextWidth(UI_12_FONT_ID, pct, EpdFontFamily::BOLD), y + 8, pct, true,
             EpdFontFamily::BOLD);
  const int by = y + 12 + r.getLineHeight(UI_12_FONT_ID);
  constexpr int kBarW = 56;
  r.drawRoundedRect(right - kBarW, by, kBarW, 8, 1, 4, true);
  if (progress > 0)
    r.fillRoundedRect(right - kBarW + 1, by + 1, std::max(6, (kBarW - 2) * std::min(progress, 100) / 100), 6, 3,
                      Color::Black);
}

void drawToast(const GfxRenderer& r, const Geometry& g, const char* text) {
  const int w = r.getTextWidth(UI_12_FONT_ID, text, EpdFontFamily::BOLD) + 32;
  const int h = r.getLineHeight(UI_12_FONT_ID) + 18;
  const int x = g.x + (g.width - w) / 2;
  const int y = g.top + kRowH + kBookH / 2 - h / 2;
  r.fillRoundedRect(x, y, w, h, 8, Color::Black);
  r.drawText(UI_12_FONT_ID, x + 16, y + 9, text, false, EpdFontFamily::BOLD);
}

}  // namespace

bool openLibraryIndex(const GfxRenderer& renderer, library::LibraryIndexFile& index) {
  if (index.open(library::libraryIndexPath())) return true;
  index.close();
  GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
  library::BuildStats stats;
  return library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) &&
         index.open(library::libraryIndexPath());
}

LibraryShelf::LibraryShelf() = default;
LibraryShelf::~LibraryShelf() = default;

bool LibraryShelf::takeReturn() {
  const bool back = sReturn;
  sReturn = false;
  return back;
}

void LibraryShelf::begin(GfxRenderer& renderer) {
  renderer_ = &renderer;
  by_ = loadGroupBy();
  load();
  land(sReturnOrdinal);
  cacheWindow();
}

// Reads the index into grouped entries and lays the shelves out. App documents (News, Blogs) are left out.
void LibraryShelf::load() {
  entries_.clear();
  folderLabels_.clear();
  layout_ = shelf::ShelfLayout{};
  cachedTop_ = -1;
  top_ = 0;
  if (!index_) index_ = makeUniqueNoThrow<library::LibraryIndexFile>();
  if (!index_ || (!index_->isOpen() && !openLibraryIndex(*renderer_, *index_))) return;

  struct Folder {
    uint16_t id;
    bool hidden;
    uint16_t label;  // into folderLabels_
  };
  std::vector<Folder> folders;
  const auto folderFor = [&](const library::ClixRecord& record) -> const Folder& {
    const auto known =
        std::find_if(folders.begin(), folders.end(), [&](const Folder& f) { return f.id == record.folderId; });
    if (known != folders.end()) return *known;
    std::string path;
    index_->readPath(record, path);
    const std::string label = shelf::folderLabel(path.substr(0, path.rfind('/')));
    auto it = std::find(folderLabels_.begin(), folderLabels_.end(), label);
    if (it == folderLabels_.end()) it = folderLabels_.insert(folderLabels_.end(), label);
    folders.push_back(Folder{record.folderId, path.empty() || isAppDocument(path),
                             static_cast<uint16_t>(it - folderLabels_.begin())});
    return folders.back();
  };

  const bool byAuthor = by_ == GroupBy::Author;
  const auto order = byAuthor ? library::SortOrder::AuthorAsc : library::SortOrder::TitleAsc;
  const uint16_t total = index_->bookCount();
  entries_.reserve(std::min(total, kMaxBooks));
  library::ClixRecord record{};
  char prevKey[library::CLIX_AUTHOR_KEY_BYTES] = {};
  uint8_t prevKeyLen = 0xFF;
  uint16_t group = 0;
  for (uint16_t row = 0; row < total && entries_.size() < kMaxBooks; ++row) {
    const uint16_t ordinal = index_->ordinalForRow(order, row);
    if (ordinal == kNone || !index_->readRecord(ordinal, record)) continue;
    const Folder& folder = folderFor(record);
    if (folder.hidden) continue;
    if (byAuthor) {
      const uint8_t keyLen = std::min<uint8_t>(record.authorKeyLen, library::CLIX_AUTHOR_KEY_BYTES);
      if (!entries_.empty() && (keyLen != prevKeyLen || std::memcmp(prevKey, record.authorKey, keyLen) != 0)) ++group;
      std::memcpy(prevKey, record.authorKey, keyLen);
      prevKeyLen = keyLen;
    }
    const uint8_t titleLen =
        record.foldLen > 0 ? shelf::utf8Length(record.fold, std::min<size_t>(record.foldLen, library::CLIX_FOLD_BYTES))
                           : record.nameLen;
    entries_.push_back(Entry{ordinal, byAuthor ? group : folder.label, record.folderId, titleLen, shelf::kNotRecent});
  }
  if (by_ == GroupBy::Genre) {
    for (auto& e : entries_) {
      std::string author;
      readBook(e.ordinal, nullptr, &author, nullptr);
      e.group = mockGenre(author);
    }
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const Entry& a, const Entry& b) { return a.group < b.group; });
  } else if (!byAuthor) {
    const std::vector<uint16_t> rank = shelf::rankFolders(folderLabels_);
    for (auto& e : entries_) e.group = rank[e.group];
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const Entry& a, const Entry& b) { return a.group < b.group; });
    std::vector<std::string> sorted(folderLabels_.size());
    for (size_t i = 0; i < rank.size(); ++i) sorted[rank[i]] = std::move(folderLabels_[i]);
    folderLabels_.swap(sorted);
  }

  // Recently read books are the face-out candidates (0 = the book being read).
  const auto& recents = RECENT_BOOKS.getBooks();
  const size_t n = std::min(recents.size(), library::LibraryIndexFile::MAX_IDENTITY_LOOKUPS);
  library::BookIdentity ids[library::LibraryIndexFile::MAX_IDENTITY_LOOKUPS];
  uint16_t rows[library::LibraryIndexFile::MAX_IDENTITY_LOOKUPS];
  for (size_t i = 0; i < n; ++i)
    ids[i] = library::BookIdentity{library::clixPathHash(recents[i].path.data(), recents[i].path.size()), 0};
  if (n > 0 && index_->recentRowsFor(ids, n, rows)) {
    for (size_t i = 0; i < n; ++i) {
      const uint16_t ordinal = rows[i] == kNone ? kNone : index_->ordinalForRow(library::SortOrder::RecentAsc, rows[i]);
      for (auto& e : entries_) {
        if (e.ordinal == ordinal) e.rank = std::min(e.rank, static_cast<uint8_t>(i));
      }
    }
  }

  std::vector<shelf::ShelfBook> books(entries_.size());
  std::transform(entries_.begin(), entries_.end(), books.begin(),
                 [](const Entry& e) { return shelf::ShelfBook{e.group, e.titleLen, e.rank}; });
  shelf::layoutShelves(books, kMetrics, layout_);
}

// Selects \`ordinal\` when it is on a shelf, else the book being read, else the first book.
void LibraryShelf::land(const uint16_t ordinal) {
  sel_ = 0;
  int reading = -1;
  for (size_t p = 0; p < layout_.order.size(); ++p) {
    const Entry& e = entries_[layout_.order[p]];
    if (e.ordinal == ordinal && ordinal != kNone) {
      sel_ = static_cast<int>(p);
      scrollToSelection();
      return;
    }
    if (e.rank == 0) reading = static_cast<int>(p);
  }
  if (reading >= 0) sel_ = reading;
  scrollToSelection();
}

void LibraryShelf::scrollToSelection() {
  const int rack = shelf::shelfOfPosition(layout_, sel_);
  if (rack >= 0) top_ = shelf::topAfterMove(top_, rack, kPerPage);
}

bool LibraryShelf::readBook(const uint16_t ordinal, std::string* title, std::string* author, std::string* path) {
  library::ClixRecord record{};
  if (!index_ || !index_->readRecord(ordinal, record)) return false;
  if (title) {
    if (!index_->readTitle(record, *title) || title->empty()) index_->readName(record, *title);
    shelf::cleanTitle(*title);
  }
  if (author) index_->readAuthor(record, *author);
  return !path || index_->readPath(record, *path);
}

// Titles, authors, progress, cover paths and labels for the open page only.
void LibraryShelf::cacheWindow() {
  if (top_ == cachedTop_) return;
  cachedTop_ = top_;
  pageBooks_.clear();
  groupLabels_.clear();
  for (auto& s : faceThumbs_) s.clear();
  if (layout_.shelves.empty()) return;
  const int firstShelf = top_;
  const int lastShelf = std::min<int>(firstShelf + kPerPage, static_cast<int>(layout_.shelves.size()));
  pageFirst_ = layout_.shelves[firstShelf].firstBook;
  const auto& theme = UITheme::getInstance();
  const int themeThumb = GUI.homeCoverThumbHeight(*renderer_);
  const int thumbHeight = themeThumb > 0 ? themeThumb : theme.getMetrics().homeCoverHeight;
  const auto& recents = RECENT_BOOKS.getBooks();
  bool tamil = false;
  std::string path;
  for (int s = firstShelf; s < lastShelf; ++s) {
    const shelf::Shelf& sh = layout_.shelves[s];
    for (int k = 0; k < sh.slotCount; ++k) {
      const shelf::ShelfSlot& slot = layout_.slots[sh.firstSlot + k];
      for (int m = 0; m < slot.count; ++m) {
        const Entry& e = entries_[layout_.order[slot.first + m]];
        PageBook book;
        readBook(e.ordinal, &book.title, &book.author, &path);
        book.progress = static_cast<int8_t>(path.empty() ? -1 : std::min(loadBookProgress(path), 100));
        tamil = tamil || ttl::ttlNeedsTamilFont("", book.title + book.author);
        if (slot.kind == SlotKind::Face) {
          std::string& thumb = faceThumbs_[s - firstShelf];
          if (e.rank < recents.size() && !recents[e.rank].coverBmpPath.empty()) {
            thumb = UITheme::getCoverThumbPath(recents[e.rank].coverBmpPath, thumbHeight);
          } else if (FsHelpers::hasEpubExtension(path)) {
            thumb = Epub(path, "/.crosspoint").getThumbBmpPath(thumbHeight);
          }
        }
        const bool known = std::any_of(groupLabels_.begin(), groupLabels_.end(),
                                       [&](const auto& g) { return g.first == slot.group; });
        if (!known) {
          std::string label;
          if (by_ == GroupBy::Folder) {
            label = slot.group < folderLabels_.size() ? folderLabels_[slot.group] : std::string();
          } else if (by_ == GroupBy::Genre) {
            label = kGenres[std::min<size_t>(slot.group, std::size(kGenres) - 1)];
          } else {
            label = book.author;
            if (label.empty()) label = "Unknown";
          }
          groupLabels_.emplace_back(slot.group, std::move(label));
        }
        pageBooks_.push_back(std::move(book));
      }
    }
  }
  if (tamil) {
    RenderLock lock;
    ttl::ttlApplyScriptFont(*renderer_, "ta", "");
  }
}

const std::string& LibraryShelf::labelOf(const uint16_t group) const {
  static const std::string kNone;
  for (const auto& entry : groupLabels_) {
    if (entry.first == group) return entry.second;
  }
  return kNone;
}

const LibraryShelf::PageBook* LibraryShelf::pageBook(const int position) const {
  const int i = position - pageFirst_;
  return i >= 0 && i < static_cast<int>(pageBooks_.size()) ? &pageBooks_[i] : nullptr;
}

void LibraryShelf::cycleGroup() {
  const uint16_t keep = layout_.order.empty() ? kNone : entries_[layout_.order[sel_]].ordinal;
  by_ = shelf::nextGroupBy(by_, kHasGenre);
  saveGroupBy(by_);
  load();
  land(keep);
  cacheWindow();
}

ShelfAction LibraryShelf::handle(const ShelfInput& input, const uint32_t now) {
  ShelfAction action;
  if (toastUntil_ != 0 && static_cast<int32_t>(now - toastUntil_) >= 0) {
    toastUntil_ = 0;
    action.redraw = true;
  }
  bool confirm = input.confirm;
  if (input.powerTap || tap_.pending()) {
    const auto tap = tap_.update(now, input.powerTap);
    if (tap == shelf::DoubleTap::Tap::Double) {
      cycleGroup();
      toastUntil_ = now + kToastMs;
      action.redraw = true;
      return action;
    }
    confirm = confirm || (tap == shelf::DoubleTap::Tap::Single && input.powerSelects);
  }
  const int count = static_cast<int>(layout_.order.size());
  if ((input.rack != 0 || input.book != 0) && count > 0) {
    sel_ = input.rack != 0 ? shelf::rackJump(layout_, sel_, input.rack) : shelf::stepPosition(sel_, count, input.book);
    scrollToSelection();
    cacheWindow();
    action.redraw = true;
  } else if (confirm && count > 0) {
    const uint16_t ordinal = entries_[layout_.order[sel_]].ordinal;
    if (readBook(ordinal, nullptr, nullptr, &openPath_) && !openPath_.empty()) {
      sReturnOrdinal = ordinal;
      sReturn = true;
      action.open = true;
    }
  }
  return action;
}

void LibraryShelf::draw(const GfxRenderer& renderer, const Rect& content) const {
  const Geometry g = geometry(content);
  drawTabs(renderer, g, by_);
  const int racks = static_cast<int>(layout_.shelves.size());
  for (int row = 0; row < kPerPage; ++row) {
    const int base = shelfBase(g, row);
    const int s = top_ + row;
    if (s >= racks) {
      drawBar(renderer, g, base, std::string());
      continue;
    }
    const shelf::Shelf& sh = layout_.shelves[s];
    int x = g.x + kInset;
    int runX = x;
    uint16_t runGroup = 0;
    for (int k = 0; k < sh.slotCount; ++k) {
      const shelf::ShelfSlot& slot = layout_.slots[sh.firstSlot + k];
      if (k == 0 || slot.group != runGroup) {
        if (k > 0) {
          x = std::max(x, runX + shelf::kMinRun);
          drawGroupLabel(renderer, runX, base, x - runX - kMetrics.gap, labelOf(runGroup), runX > g.x + kInset);
        }
        runX = x;
        runGroup = slot.group;
      }
      for (int m = 0; m < slot.count; ++m) {
        const int pos = slot.first + m;
        const PageBook* book = pageBook(pos);
        if (!book) continue;
        const bool selected = pos == sel_;
        const uint16_t ordinal = entries_[layout_.order[pos]].ordinal;
        if (slot.kind == SlotKind::Spine) {
          drawSpine(renderer, x, base, ordinal, book->title, book->progress, selected);
        } else if (slot.kind == SlotKind::Face) {
          drawFace(renderer, x, base, faceThumbs_[row], book->title, book->progress, selected);
        } else {
          drawFlat(renderer, x, base - (slot.count - m) * kFlatH, book->title, book->progress, selected);
        }
      }
      x += slotWidth(slot.kind) + kMetrics.gap;
    }
    if (sh.slotCount > 0) drawGroupLabel(renderer, runX, base, x - runX - kMetrics.gap, labelOf(runGroup), runX > g.x + kInset);
    drawBar(renderer, g, base, std::string());
  }
  drawScrollBar(renderer, g, racks, top_, kPerPage);
  const int captionY = shelfBase(g, kPerPage - 1) + 16;
  if (layout_.order.empty()) {
    const char* empty = "No books yet";
    renderer.drawText(UI_12_FONT_ID, g.x + (g.width - renderer.getTextWidth(UI_12_FONT_ID, empty)) / 2,
                      shelfBase(g, 1) - kBookH / 2, empty, true);
  } else if (const PageBook* book = pageBook(sel_)) {
    drawCaption(renderer, g, captionY, book->title, book->author, book->progress);
  }
  if (toastUntil_ != 0) drawToast(renderer, g, shelf::groupByToast(by_));
}

}  // namespace apps
