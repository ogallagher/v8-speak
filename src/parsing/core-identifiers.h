#ifndef V8_PARSING_CORE_IDENTIFIERS_H_
#define V8_PARSING_CORE_IDENTIFIERS_H_

#include <string_view>
#include <unordered_map>
#include <vector>

#include "src/base/logging.h"
#include "src/base/macros.h"
#include "src/common/globals.h"
#include "src/parsing/identifiers-gen.h"
#include "src/parsing/source-dialect.h"

// The core identifiers: V8's own, from the generated tables, followed by the
// vocabulary that the embedder registered, if any. Embedder words take the
// indices from kBuiltinCoreIdentifierCount up.

namespace v8 {

struct EmbedderIdentifiers;

namespace internal {

// The most UTF-8 bytes in a spelling, in any dialect. Fixed, since it is
// compiled into the embedded builtins, before any embedder registers its
// vocabulary. The generator also enforces it (MAX_SPELLING_LENGTH).
constexpr size_t kCoreIdentifierMaxLength = 64;
static_assert(kBuiltinCoreIdentifierMaxLength <= kCoreIdentifierMaxLength);

// The vocabulary that an embedder registers with v8::V8::SetEmbedderIdentifiers
// before V8 is initialized. It never changes after that, so any thread can read
// it without synchronization.
class V8_EXPORT_PRIVATE EmbedderVocabulary {
 public:
  // Returns the registered vocabulary, or nullptr.
  static const EmbedderVocabulary* Get() { return instance_; }

  // Registers |identifiers|, for the rest of the process. Fails fatally if
  // there already is a vocabulary, or if |identifiers| is not valid.
  static void Register(const EmbedderIdentifiers& identifiers);

  EmbedderVocabulary(const EmbedderVocabulary&) = delete;
  EmbedderVocabulary& operator=(const EmbedderVocabulary&) = delete;

  // Returns the embedder's identifier that |word| spells in |source_dialect|,
  // or kNoCoreIdentifier.
  CoreIdentifierIndex Lookup(SourceDialect source_dialect,
                             std::string_view word) const {
    const WordMap& words = words_[static_cast<size_t>(source_dialect)];
    auto it = words.find(word);
    return it == words.end() ? kNoCoreIdentifier : it->second;
  }

  // Returns the spelling of |index|, one of the embedder's identifiers.
  const char* Spelling(SourceDialect source_dialect,
                       CoreIdentifierIndex index) const {
    DCHECK_GE(index, kBuiltinCoreIdentifierCount);
    return spellings_[static_cast<size_t>(source_dialect)]
                     [index - kBuiltinCoreIdentifierCount];
  }

  // Returns the CoreIdentifierCategory flags of |index|, which can be one of
  // V8's identifiers.
  uint8_t Categories(CoreIdentifierIndex index) const {
    return categories_[index];
  }

  // The number of core identifiers, including V8's.
  CoreIdentifierIndex total_count() const {
    return static_cast<CoreIdentifierIndex>(categories_.size());
  }

  // A hash of the contents, which is the same in every process. Not 0.
  uint32_t hash() const { return hash_; }

 private:
  using WordMap = std::unordered_map<std::string_view, CoreIdentifierIndex>;

  explicit EmbedderVocabulary(const EmbedderIdentifiers& identifiers);

  static const EmbedderVocabulary* instance_;

  // By dialect.
  WordMap words_[arraysize(kSourceDialects)];
  std::vector<const char*> spellings_[arraysize(kSourceDialects)];
  // By core identifier index, V8's included.
  std::vector<uint8_t> categories_;
  uint32_t hash_;
};

// The number of core identifiers.
V8_INLINE CoreIdentifierIndex CoreIdentifierCount() {
  const EmbedderVocabulary* embedder = EmbedderVocabulary::Get();
  return embedder == nullptr ? kBuiltinCoreIdentifierCount
                             : embedder->total_count();
}

// Returns whether core identifier |index| is one of the embedder's own.
V8_INLINE bool IsEmbedderCoreIdentifier(CoreIdentifierIndex index) {
  DCHECK_LT(index, CoreIdentifierCount());
  return index >= kBuiltinCoreIdentifierCount;
}

// Returns a hash of the embedder's vocabulary, or 0 if there is none.
V8_INLINE uint32_t EmbedderVocabularyHash() {
  const EmbedderVocabulary* embedder = EmbedderVocabulary::Get();
  return embedder == nullptr ? 0 : embedder->hash();
}

// Returns the core identifier that the UTF-8 characters |str| (of |len|
// bytes) spell in |source_dialect|, or kNoCoreIdentifier.
V8_INLINE CoreIdentifierIndex SourceDialectLookupCoreIdentifier(
    SourceDialect source_dialect, const char* str, size_t len) {
  CoreIdentifierIndex index =
      LookupBuiltinCoreIdentifier(source_dialect, str, len);
  if (index != kNoCoreIdentifier) return index;
  const EmbedderVocabulary* embedder = EmbedderVocabulary::Get();
  if (V8_LIKELY(embedder == nullptr)) return kNoCoreIdentifier;
  return embedder->Lookup(source_dialect, std::string_view(str, len));
}

// Returns the UTF-8 spelling of core identifier |index| in |source_dialect|.
V8_INLINE const char* SourceDialectCoreIdentifierSpelling(
    SourceDialect source_dialect, CoreIdentifierIndex index) {
  if (V8_LIKELY(!IsEmbedderCoreIdentifier(index))) {
    return BuiltinCoreIdentifierSpelling(source_dialect, index);
  }
  return EmbedderVocabulary::Get()->Spelling(source_dialect, index);
}

// Returns the canonical (storage) name of core identifier |index|.
V8_INLINE const char* CoreIdentifierCanonicalName(CoreIdentifierIndex index) {
  return SourceDialectCoreIdentifierSpelling(SourceDialect::kJsEng, index);
}

// Returns the CoreIdentifierCategory flags of core identifier |index|.
V8_INLINE uint8_t CoreIdentifierCategories(CoreIdentifierIndex index) {
  DCHECK_LT(index, CoreIdentifierCount());
  const EmbedderVocabulary* embedder = EmbedderVocabulary::Get();
  return embedder == nullptr ? BuiltinCoreIdentifierCategories(index)
                             : embedder->Categories(index);
}

}  // namespace internal
}  // namespace v8

#endif  // V8_PARSING_CORE_IDENTIFIERS_H_
