#include "src/parsing/core-identifiers.h"

#include <cstring>
#include <string>

#include "include/v8-source-dialect.h"
#include "src/base/functional.h"
#include "src/base/vector.h"

namespace v8 {
namespace internal {

// static
const EmbedderVocabulary* EmbedderVocabulary::instance_ = nullptr;

namespace {

void CheckLength(const char* word) {
  if (word == nullptr || *word == '\0') {
    FATAL("embedder identifiers: empty name or spelling");
  }
  if (std::strlen(word) > kCoreIdentifierMaxLength) {
    FATAL("embedder identifiers: '%s' is longer than %zu bytes", word,
          kCoreIdentifierMaxLength);
  }
}

// Canonical names are kept as one-byte strings, and prefixed for custom keys,
// so they have to be ASCII.
void CheckCanonicalName(const char* name) {
  CheckLength(name);
  for (const char* p = name; *p != '\0'; p++) {
    bool is_digit = *p >= '0' && *p <= '9';
    bool is_letter = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                     *p == '_' || *p == '$';
    if (!is_letter && !(is_digit && p != name)) {
      FATAL("embedder identifiers: '%s' is not an ASCII identifier", name);
    }
  }
}

// V8's own words keep their meaning: |word|, for the embedder's identifier
// |name|, must not be a spelling of V8's in |source_dialect|, nor the canonical
// name of a core identifier of V8's, which is also a stored key.
void CheckNotBuiltin(SourceDialect source_dialect, const char* word,
                     const char* name) {
  for (SourceDialect dialect : {source_dialect, SourceDialect::kJsEng}) {
    CoreIdentifierIndex index =
        LookupBuiltinCoreIdentifier(dialect, word, std::strlen(word));
    if (index != kNoCoreIdentifier) {
      FATAL("embedder identifiers: '%s' (%s) is V8's %s name for '%s'", word,
            name, SourceDialectName(dialect),
            BuiltinCoreIdentifierSpelling(SourceDialect::kJsEng, index));
    }
  }
}

void CheckCategories(const EmbedderIdentifiers::Identifier& identifier) {
  constexpr uint8_t kAllCategories =
      EmbedderIdentifiers::kGlobal | EmbedderIdentifiers::kWrapperParameter;
  if ((identifier.categories & ~kAllCategories) != 0) {
    FATAL("embedder identifiers: '%s' has unknown categories", identifier.name);
  }
}

uint8_t ToCoreIdentifierCategories(uint8_t embedder_categories) {
  uint8_t categories = 0;
  if (embedder_categories & EmbedderIdentifiers::kGlobal) {
    categories |= kCoreIdentifierGlobal;
  }
  if (embedder_categories & EmbedderIdentifiers::kWrapperParameter) {
    categories |= kCoreIdentifierWrapperParameter;
  }
  return categories;
}

// Appends |identifier| to the contents that the vocabulary's hash covers.
void AppendIdentifier(const EmbedderIdentifiers::Identifier& identifier,
                      std::string* contents) {
  contents->append(identifier.name)
      .append("\1")
      .append(std::to_string(identifier.categories))
      .append("\2");
}

}  // namespace

EmbedderVocabulary::EmbedderVocabulary(const EmbedderIdentifiers& identifiers) {
  if (identifiers.identifier_count >=
      size_t{kNoCoreIdentifier} - kBuiltinCoreIdentifierCount) {
    FATAL("embedder identifiers: too many");
  }
  // Everything that the hash covers, separated by characters that names and
  // spellings do not have.
  std::string contents;
  const size_t count = identifiers.identifier_count;
  categories_.reserve(kBuiltinCoreIdentifierCount + count);
  for (CoreIdentifierIndex index = 0; index < kBuiltinCoreIdentifierCount;
       index++) {
    categories_.push_back(BuiltinCoreIdentifierCategories(index));
  }

  constexpr size_t kEng = static_cast<size_t>(SourceDialect::kJsEng);
  for (size_t i = 0; i < count; i++) {
    const EmbedderIdentifiers::Identifier& identifier =
        identifiers.identifiers[i];
    CheckCanonicalName(identifier.name);
    CheckCategories(identifier);
    for (SourceDialect source_dialect : kSourceDialects) {
      CheckNotBuiltin(source_dialect, identifier.name, identifier.name);
    }
    CoreIdentifierIndex index =
        static_cast<CoreIdentifierIndex>(kBuiltinCoreIdentifierCount + i);
    if (!words_[kEng].emplace(identifier.name, index).second) {
      FATAL("embedder identifiers: duplicate name '%s'", identifier.name);
    }
    spellings_[kEng].push_back(identifier.name);
    categories_.push_back(ToCoreIdentifierCategories(identifier.categories));
    AppendIdentifier(identifier, &contents);
  }

  for (size_t i = 0; i < identifiers.builtin_identifier_count; i++) {
    const EmbedderIdentifiers::Identifier& identifier =
        identifiers.builtin_identifiers[i];
    CheckLength(identifier.name);
    CheckCategories(identifier);
    CoreIdentifierIndex index = LookupBuiltinCoreIdentifier(
        SourceDialect::kJsEng, identifier.name, std::strlen(identifier.name));
    if (index == kNoCoreIdentifier) {
      FATAL("embedder identifiers: '%s' is not one of V8's names",
            identifier.name);
    }
    categories_[index] |= ToCoreIdentifierCategories(identifier.categories);
    contents.append("\3");
    AppendIdentifier(identifier, &contents);
  }

  for (size_t i = 0; i < identifiers.dialect_count; i++) {
    const EmbedderIdentifiers::Dialect& dialect = identifiers.dialects[i];
    SourceDialect source_dialect;
    if (dialect.source_dialect == nullptr ||
        !TryParseSourceDialect(base::OneByteVector(dialect.source_dialect),
                               &source_dialect)) {
      FATAL("embedder identifiers: unknown dialect '%s'",
            dialect.source_dialect == nullptr ? "(null)"
                                              : dialect.source_dialect);
    }
    if (source_dialect == SourceDialect::kJsEng) {
      FATAL("embedder identifiers: js-eng uses the canonical names");
    }
    WordMap& words = words_[static_cast<size_t>(source_dialect)];
    std::vector<const char*>& spellings =
        spellings_[static_cast<size_t>(source_dialect)];
    if (!spellings.empty()) {
      FATAL("embedder identifiers: duplicate dialect %s",
            dialect.source_dialect);
    }
    contents.append("\4").append(dialect.source_dialect);
    for (size_t j = 0; j < count; j++) {
      const char* spelling = dialect.spellings[j];
      const char* name = identifiers.identifiers[j].name;
      CheckLength(spelling);
      CheckNotBuiltin(source_dialect, spelling, name);
      CoreIdentifierIndex index =
          static_cast<CoreIdentifierIndex>(kBuiltinCoreIdentifierCount + j);
      auto canonical = words_[kEng].find(spelling);
      if (canonical != words_[kEng].end() && canonical->second != index) {
        FATAL("embedder identifiers: '%s' (%s) is another identifier's name",
              spelling, name);
      }
      if (!words.emplace(spelling, index).second) {
        FATAL("embedder identifiers: duplicate %s spelling '%s'",
              dialect.source_dialect, spelling);
      }
      spellings.push_back(spelling);
      contents.append("\5").append(spelling);
    }
  }

  // The other dialects use the canonical names.
  for (SourceDialect source_dialect : kSourceDialects) {
    size_t dialect = static_cast<size_t>(source_dialect);
    if (!spellings_[dialect].empty()) continue;
    spellings_[dialect] = spellings_[kEng];
    words_[dialect] = words_[kEng];
  }

  hash_ = static_cast<uint32_t>(base::hash_range(
              contents.data(), contents.data() + contents.size())) |
          1;
}

// static
void EmbedderVocabulary::Register(const EmbedderIdentifiers& identifiers) {
  if (instance_ != nullptr) {
    FATAL("embedder identifiers were already set");
  }
  // Never freed, like the tables it points to.
  instance_ = new EmbedderVocabulary(identifiers);
}

}  // namespace internal
}  // namespace v8
