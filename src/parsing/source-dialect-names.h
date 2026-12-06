// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef V8_PARSING_SOURCE_DIALECT_NAMES_H_
#define V8_PARSING_SOURCE_DIALECT_NAMES_H_

#include <array>

#include "src/ast/ast-value-factory.h"
#include "src/base/logging.h"
#include "src/parsing/pseudokeywords-gen.h"
#include "src/parsing/source-dialect.h"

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
      const char* spelling = SourceDialectNameSpelling(source_dialect, name);
#ifdef DEBUG
      for (const char* c = spelling; *c != '\0'; ++c) {
        // Non-ASCII spellings would need two-byte internalization.
        DCHECK_EQ(0, *c & 0x80);
      }
#endif
      string = ast_value_factory->GetOneByteString(spelling);
    }
    return string;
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
