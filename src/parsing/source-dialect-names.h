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

}  // namespace internal
}  // namespace v8

#endif  // V8_PARSING_SOURCE_DIALECT_NAMES_H_
