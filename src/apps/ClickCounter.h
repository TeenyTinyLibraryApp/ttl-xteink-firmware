#pragma once

#include <cstdint>

// Click test app counter rules (pure, host-tested). The count wraps to 0 after kMaxCount so five
// digits always fit the big-digit layout.
namespace apps {

inline constexpr uint32_t kClickMaxCount = 99999;

constexpr uint32_t nextClickCount(const uint32_t count) { return count >= kClickMaxCount ? 0 : count + 1; }

// A stored value above the cap (hand-edited file) is treated as a fresh counter.
constexpr uint32_t sanitizeClickCount(const uint32_t stored) { return stored > kClickMaxCount ? 0 : stored; }

}  // namespace apps
