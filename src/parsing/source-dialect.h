// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef V8_PARSING_SOURCE_DIALECT_H_
#define V8_PARSING_SOURCE_DIALECT_H_

#include <cstring>

#include "src/base/optional.h"
#include "src/base/vector.h"
#include "src/common/globals.h"
#include "src/flags/flags.h"
#include "src/parsing/keywords-spa-gen.h"
#include "src/parsing/token.h"

namespace v8 {
namespace internal {

enum class SourceDialect : uint8_t {
  kJsEng,
  kJsSpa,
};

constexpr SourceDialect kSourceDialects[] = {SourceDialect::kJsEng,
                                             SourceDialect::kJsSpa};

V8_INLINE bool MatchesSourceDialectString(base::Vector<const uint8_t> value,
                                          const char* expected) {
  size_t expected_length = std::strlen(expected);
  return value.length() == static_cast<int>(expected_length) &&
         std::strncmp(reinterpret_cast<const char*>(value.begin()), expected,
                      expected_length) == 0;
}

V8_INLINE bool TryParseSourceDialect(base::Vector<const uint8_t> value,
                                     SourceDialect* source_dialect) {
  if (MatchesSourceDialectString(value, "js-eng")) {
    *source_dialect = SourceDialect::kJsEng;
    return true;
  }
  if (MatchesSourceDialectString(value, "js-spa")) {
    *source_dialect = SourceDialect::kJsSpa;
    return true;
  }
  return false;
}

// Returns the dialect that the --source-dialect flag selects for user
// JavaScript without a sourceDialect magic comment. The flag is validated
// during V8 initialization.
V8_INLINE SourceDialect DefaultSourceDialect() {
  const char* name = v8_flags.source_dialect;
  SourceDialect source_dialect;
  if (name != nullptr &&
      TryParseSourceDialect(base::OneByteVector(name), &source_dialect)) {
    return source_dialect;
  }
  return SourceDialect::kJsEng;
}

// Returns |source_dialect|, the dialect an embedder chose for one compile, or
// the --source-dialect default when it chose none.
V8_INLINE SourceDialect
SourceDialectOrDefault(base::Optional<SourceDialect> source_dialect) {
  return source_dialect.has_value() ? *source_dialect : DefaultSourceDialect();
}

// Returns the first spelling of the keyword |token| in |source_dialect|, or
// nullptr if the dialect has none.
V8_INLINE const char* SourceDialectKeywordSpelling(SourceDialect source_dialect,
                                                   Token::Value token) {
  switch (source_dialect) {
    case SourceDialect::kJsEng:
      return Token::String(token);
    case SourceDialect::kJsSpa:
      return JsSpaKeywordHash::GetSpelling(token);
  }
  UNREACHABLE();
}

V8_INLINE const char* SourceDialectName(SourceDialect source_dialect) {
  switch (source_dialect) {
    case SourceDialect::kJsEng:
      return "js-eng";
    case SourceDialect::kJsSpa:
      return "js-spa";
  }
  UNREACHABLE();
}

}  // namespace internal
}  // namespace v8

#endif  // V8_PARSING_SOURCE_DIALECT_H_
