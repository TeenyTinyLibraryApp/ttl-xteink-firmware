#pragma once

// First row of a window of `visible` rows over `count` rows that keeps `selected` on screen.
// The window only moves when the selection would fall off the bottom, so lists that fit are untouched.
constexpr int listWindowFirst(const int selected, const int count, const int visible) {
  if (visible <= 0 || count <= visible) return 0;
  const int first = selected - visible + 1;
  const int last = count - visible;
  return first < 0 ? 0 : (first > last ? last : first);
}
