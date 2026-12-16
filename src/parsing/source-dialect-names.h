// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef V8_PARSING_SOURCE_DIALECT_NAMES_H_
#define V8_PARSING_SOURCE_DIALECT_NAMES_H_

#include <array>
#include <cstring>
#include <vector>

#include "src/ast/ast-value-factory.h"
#include "src/base/logging.h"
#include "src/base/vector.h"
#include "src/parsing/pseudokeywords-gen.h"
#include "src/parsing/source-dialect-view.h"
#include "src/parsing/source-dialect.h"
#include "src/strings/unicode-decoder.h"

namespace v8 {
namespace internal {

// Caches the internalized source dialect spellings of pseudokeywords, so that
// identifiers, which are internalized by the same AstValueFactory, can be
// matched against them by pointer comparison.
class SourceDialectNames {
 public:
  const AstRawString* Get(AstValueFactory* ast_value_factory,
                          SourceDialect source_dialect,
                          PseudoKeywordName name) const {
    if (V8_UNLIKELY(ast_value_factory != ast_value_factory_ ||
                    source_dialect != source_dialect_)) {
      strings_.fill(nullptr);
      ast_value_factory_ = ast_value_factory;
      source_dialect_ = source_dialect;
    }
    const AstRawString*& string = strings_[static_cast<size_t>(name)];
    if (V8_UNLIKELY(string == nullptr)) {
      string = InternalizeSpelling(
          ast_value_factory, SourceDialectNameSpelling(source_dialect, name));
    }
    return string;
  }

  // Internalizes the UTF-8 |spelling| in the representation that the scanner
  // gives identifiers: one-byte when every character is Latin-1, otherwise
  // two-byte. Strings with equal characters but different representations
  // are not equal AstRawStrings.
  static const AstRawString* InternalizeSpelling(
      AstValueFactory* ast_value_factory, const char* spelling) {
    base::Vector<const uint8_t> utf8(
        reinterpret_cast<const uint8_t*>(spelling), strlen(spelling));
    Utf8Decoder decoder(utf8);
    if (decoder.is_one_byte()) {
      std::vector<uint8_t> latin1(decoder.utf16_length());
      decoder.Decode(latin1.data(), utf8);
      return ast_value_factory->GetOneByteString(
          base::VectorOf(latin1.data(), latin1.size()));
    }
    std::vector<uint16_t> utf16(decoder.utf16_length());
    decoder.Decode(utf16.data(), utf8);
    return ast_value_factory->GetTwoByteString(
        base::VectorOf(utf16.data(), utf16.size()));
  }

  bool Equals(const AstRawString* identifier,
              AstValueFactory* ast_value_factory, SourceDialect source_dialect,
              PseudoKeywordName name) const {
    return identifier != nullptr &&
           identifier == Get(ast_value_factory, source_dialect, name);
  }

 private:
  mutable AstValueFactory* ast_value_factory_ = nullptr;
  mutable SourceDialect source_dialect_ = SourceDialect::kJsEng;
  mutable std::array<const AstRawString*, kPseudoKeywordNameCount> strings_ =
      {};
};

// Returns the view of |name|, as read from source in |source_dialect| (see
// src/parsing/source-dialect-view.h), for the core identifiers in any of the
// CoreIdentifierCategory flags |categories|. Other names are returned as they
// are. The view is not idempotent (js-spa "nombre" becomes "name", which would
// become a custom key), so it must be applied at most once to each name read
// from the source.
inline SourceDialectView SourceDialectViewOf(SourceDialect source_dialect,
                                             const AstRawString* name) {
  return name->is_one_byte()
             ? SourceDialectToKey(source_dialect,
                                  base::Vector<const uint8_t>(name->raw_data(),
                                                              name->length()))
             : SourceDialectToKey(
                   source_dialect,
                   base::Vector<const uint16_t>(
                       reinterpret_cast<const uint16_t*>(name->raw_data()),
                       name->length()));
}

// Returns whether |name|, as read from source in |source_dialect|, is a
// vocabulary word: a spelling of a core identifier, or a canonical name that
// the dialect spells differently.
inline bool SourceDialectIsVocabularyWord(SourceDialect source_dialect,
                                          const AstRawString* name) {
  SourceDialectView::Kind kind = SourceDialectViewOf(source_dialect, name).kind;
  return kind == SourceDialectView::Kind::kCanonicalName ||
         kind == SourceDialectView::Kind::kCustomKey;
}

// The |categories| of SourceDialectViewName for a position where every core
// identifier is core, such as the keys of import attributes, which the host
// reads by their canonical names.
constexpr uint8_t kSourceDialectEveryCoreIdentifier = 0xFF;

inline const AstRawString* SourceDialectViewName(
    AstValueFactory* ast_value_factory, SourceDialect source_dialect,
    const AstRawString* name, uint8_t categories) {
  using Kind = SourceDialectView::Kind;
  SourceDialectView view = SourceDialectViewOf(source_dialect, name);
  if (view.kind != Kind::kCanonicalName && view.kind != Kind::kCustomKey) {
    return name;
  }
  if (categories != kSourceDialectEveryCoreIdentifier &&
      (CoreIdentifierCategories(view.index) & categories) == 0) {
    return name;
  }
  const char* canonical = CoreIdentifierCanonicalName(view.index);
  if (view.kind == Kind::kCanonicalName) {
    // Canonical names are ASCII, so the scanner gives them as one-byte
    // strings, and they match the AstValueFactory's string constants.
    return ast_value_factory->GetOneByteString(canonical);
  }
  size_t length = strlen(canonical);
  std::vector<uint16_t> chars;
  chars.reserve(length + 1);
  chars.push_back(kSourceDialectCustomKeyPrefix);
  for (size_t i = 0; i < length; i++) {
    chars.push_back(static_cast<uint8_t>(canonical[i]));
  }
  return ast_value_factory->GetTwoByteString(
      base::VectorOf(chars.data(), chars.size()));
}

// See SourceDialectWrapperParameter in src/parsing/source-dialect-view.h.
inline const AstRawString* SourceDialectWrapperParameterName(
    AstValueFactory* ast_value_factory, SourceDialect source_dialect,
    const AstRawString* name) {
  // Canonical names are ASCII.
  if (source_dialect == SourceDialect::kJsEng || !name->is_one_byte()) {
    return name;
  }
  CoreIdentifierIndex index = SourceDialectLookupCoreIdentifier(
      SourceDialect::kJsEng, reinterpret_cast<const char*>(name->raw_data()),
      name->length());
  if (index == kNoCoreIdentifier ||
      (CoreIdentifierCategories(index) & kCoreIdentifierWrapperParameter) ==
          0) {
    return name;
  }
  return SourceDialectNames::InternalizeSpelling(
      ast_value_factory,
      SourceDialectCoreIdentifierSpelling(source_dialect, index));
}

}  // namespace internal
}  // namespace v8

#endif  // V8_PARSING_SOURCE_DIALECT_NAMES_H_
