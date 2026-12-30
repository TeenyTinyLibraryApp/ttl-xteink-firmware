#include "LanguageRegistry.h"

// Pattern licenses and copyright notices: licenses/hyphenation.txt.

#include <algorithm>
#include <array>

#include "HyphenationCommon.h"
#ifndef TTL_NO_HYPHENATION
#include "generated/hyph-en.trie.h"
#endif

#ifndef TTL_NO_HYPHENATION
namespace {

// English hyphenation patterns (3/3 minimum prefix/suffix length)
LanguageHyphenator englishHyphenator(en_patterns, isLatinLetter, toLowerLatin, 3, 3);

using EntryArray = std::array<LanguageEntry, 1>;

const EntryArray& entries() {
  // TTL 0.20.0: English patterns only; other languages use the fallback break rules.
  static const EntryArray kEntries = {{{"english", "en", &englishHyphenator}}};
  return kEntries;
}

}  // namespace
#endif

const LanguageHyphenator* getLanguageHyphenatorForPrimaryTag(const std::string& primaryTag) {
#ifdef TTL_NO_HYPHENATION
  // TTL 0.20.5: no language patterns are built in; explicit hyphens and fallback breaks still apply.
  (void)primaryTag;
  return nullptr;
#else
  const auto& allEntries = entries();
  const auto it = std::find_if(allEntries.begin(), allEntries.end(),
                               [&primaryTag](const LanguageEntry& entry) { return primaryTag == entry.primaryTag; });
  return (it != allEntries.end()) ? it->hyphenator : nullptr;
#endif
}
