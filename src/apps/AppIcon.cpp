// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/AppIcon.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

#include "components/icons/listIcons.h"

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif
#if TTA_ENABLED
#include "tta/TtaRegistry.h"
#endif

namespace apps {
namespace {

constexpr int kBorder = 3;
constexpr int kRadius = 8;
constexpr int kGap = 8;  // icon to name

struct IconName {
  const char* name;
  const freeink::Icon* icon;
};
// Manifest icon names with built-in art.
constexpr IconName kBuiltins[] = {{"Book", &icon_book_32},         {"Recent", &icon_book_open_32},
                                  {"Folder", &icon_folder_32},     {"Library", &icon_library_32},
                                  {"Bookmark", &icon_bookmark_32}, {"Settings", &icon_settings_32},
                                  {"Wifi", &icon_wifi_32}};

}  // namespace

const uint8_t kTtlIcon[kIconBytes] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFC, 0x7F, 0xFF, 0xFF, 0xFC, 0x7F, 0xFF, 0xFF, 0xE1, 0x0F,
    0xFF, 0xFF, 0xE1, 0x0F, 0xFF, 0xFF, 0xC5, 0xC3, 0xFF, 0xFF, 0x03, 0xC0, 0xFF, 0xFE, 0x07, 0xF0, 0x7F, 0xFC, 0x1F,
    0xFC, 0x3F, 0xF8, 0x7F, 0xFE, 0x1F, 0xF0, 0xFF, 0xFF, 0x0F, 0xF0, 0xFF, 0xFF, 0x8F, 0xF1, 0xFF, 0xFF, 0xCF, 0xE1,
    0xFF, 0xFF, 0xC7, 0xE3, 0xFF, 0xF8, 0x63, 0xC3, 0xE0, 0xF0, 0x21, 0x81, 0xCE, 0x67, 0x81, 0x95, 0x9F, 0x27, 0xC5,
    0xB4, 0x9D, 0x88, 0xC5, 0xB4, 0x18, 0xA0, 0xC1, 0x94, 0x98, 0x20, 0x81, 0x94, 0xCC, 0x31, 0x03, 0xC1, 0xC0, 0x78,
    0x6F, 0xE1, 0xF1, 0xAF, 0xCF, 0xFC, 0xFF, 0x87, 0x9F, 0xFE, 0x7F, 0xFF, 0x3F, 0xFF, 0x1F, 0xFC, 0x7F, 0xFF, 0x01,
    0xC0, 0x7F, 0xFE, 0x70, 0x07, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

const uint8_t* builtinIcon(const char* name) {
  const auto it = std::find_if(std::begin(kBuiltins), std::end(kBuiltins), [name](const IconName& entry) {
    return name != nullptr && std::string_view(name) == entry.name;
  });
  return it == std::end(kBuiltins) ? icon_blocks_32.bits : it->icon->bits;
}

const uint8_t* appIcon(const char* id, const char* manifestIcon, uint8_t* buf) {
#if TTA_ENABLED
  uint8_t packed[kIconBytes];
  if (tta::readIcon(id, packed)) {
    uprightIcon(packed, buf);
    return buf;
  }
  tta::Manifest manifest;
  if (manifestIcon == nullptr && tta::readManifest(id, manifest)) return builtinIcon(manifest.icon.c_str());
#endif
  return builtinIcon(manifestIcon);
}

freeink::ui::BitmapRef iconRef(const uint8_t* bits) {
  return freeink::ui::BitmapRef{bits, kIconSize, kIconSize, freeink::ui::BitmapFormat::Mask1, false};
}

const freeink::ui::BitmapRef& gearRef() {
  static const freeink::ui::BitmapRef gear = freeink::ui::bitmapFromIcon(icon_settings_24);
  return gear;
}

void drawIconBits(const GfxRenderer& renderer, const int x, const int y, const uint8_t* bits, const int scale) {
  for (int row = 0; row < kIconSize; ++row) {
    for (int col = 0; col < kIconSize; ++col) {
      if (((bits[row * 4 + col / 8] >> (7 - col % 8)) & 1) != 0) continue;
      if (scale == 1) {
        renderer.drawPixel(x + col, y + row, true);
      } else {
        renderer.fillRect(x + col * scale, y + row * scale, scale, scale, true);
      }
    }
  }
}

void drawBoxedIcon(const GfxRenderer& renderer, const int x, const int y, const uint8_t* bits, const bool focused) {
  if (focused) {
    renderer.fillRoundedRect(x + kBorder, y + kBorder, kIconBox - 2 * kBorder, kIconBox - 2 * kBorder,
                             kRadius - kBorder, Color::LightGray);
  }
  renderer.drawRoundedRect(x, y, kIconBox, kIconBox, kBorder, kRadius, true);
  if (bits) drawIconBits(renderer, x + (kIconBox - kIconSize) / 2, y + (kIconBox - kIconSize) / 2, bits);
}

int drawIconName(const GfxRenderer& renderer, const int fontId, const int x, const int y, const int width,
                 const uint8_t* bits, const char* name, const bool centred) {
  const int iconWidth = bits ? kIconSize + kGap : 0;
  const std::string text = renderer.truncatedText(fontId, name, std::max(0, width - iconWidth));
  const int lineHeight = renderer.getLineHeight(fontId);
  const int height = std::max(kIconSize, lineHeight);
  const int used = iconWidth + renderer.getTextWidth(fontId, text.c_str());
  int left = centred ? x + (width - used) / 2 : x;
  if (bits) {
    drawIconBits(renderer, left, y + (height - kIconSize) / 2, bits);
    left += iconWidth;
  }
  renderer.drawText(fontId, left, y + (height - lineHeight) / 2, text.c_str(), true);
  return height;
}

void AppIconSet::load(const std::vector<tta::AppEntry>& apps) {
  bits_.assign(apps.size(), {});
  art_.assign(apps.size(), nullptr);
#if TTA_ENABLED
  for (size_t i = 0; i < apps.size(); ++i) art_[i] = appIcon(apps[i].id, apps[i].icon, bits_[i].data());
#endif
}

freeink::ui::BitmapRef AppIconSet::ref(const size_t index) const {
  return index < art_.size() && art_[index] ? iconRef(art_[index]) : freeink::ui::BitmapRef{};
}

void AppIconSet::clear() {
  decltype(bits_)().swap(bits_);
  decltype(art_)().swap(art_);
}

}  // namespace apps
