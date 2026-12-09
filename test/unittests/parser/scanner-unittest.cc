// Copyright 2016 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests v8::internal::Scanner. Note that presently most unit tests for the
// Scanner are in parsing-unittest.cc, rather than here.

#include "src/parsing/scanner.h"

#include <string>

#include "src/ast/ast-value-factory.h"
#include "src/handles/handles-inl.h"
#include "src/numbers/hash-seed-inl.h"
#include "src/objects/objects-inl.h"
#include "src/parsing/parse-info.h"
#include "src/parsing/scanner-character-streams.h"
#include "src/parsing/source-dialect-names.h"
#include "src/zone/zone.h"
#include "test/unittests/test-utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace v8 {
namespace internal {

class ScannerTest : public TestWithIsolate {
 public:
  struct ScannerTestHelper {
    ScannerTestHelper() = default;
    ScannerTestHelper(ScannerTestHelper&& other) V8_NOEXCEPT
        : stream(std::move(other.stream)),
          scanner(std::move(other.scanner)) {}

    std::unique_ptr<Utf16CharacterStream> stream;
    std::unique_ptr<Scanner> scanner;

    Scanner* operator->() const { return scanner.get(); }
    Scanner* get() const { return scanner.get(); }
  };
  ScannerTestHelper make_scanner(const char* src) {
    ScannerTestHelper helper;
    helper.stream = ScannerStream::ForTesting(src);
    helper.scanner = std::unique_ptr<Scanner>(new Scanner(
        helper.stream.get(),
        UnoptimizedCompileFlags::ForTest(
            reinterpret_cast<i::Isolate*>(v8::Isolate::GetCurrent()))));

    helper.scanner->Initialize();
    return helper;
  }
};
namespace {

const char src_simple[] = "function foo() { var x = 2 * a() + b; }";

}  // anonymous namespace

// CHECK_TOK checks token equality, but by checking for equality of the token
// names. That should have the same result, but has much nicer error messaages.
#define CHECK_TOK(a, b) CHECK_EQ(Token::Name(a), Token::Name(b))

TEST_F(ScannerTest, Bookmarks) {
  // Scan through the given source and record the tokens for use as reference
  // below.
  std::vector<Token::Value> tokens;
  {
    auto scanner = make_scanner(src_simple);
    do {
      tokens.push_back(scanner->Next());
    } while (scanner->current_token() != Token::EOS);
  }

  // For each position:
  // - Scan through file,
  // - set a bookmark once the position is reached,
  // - scan a bit more,
  // - reset to the bookmark, and
  // - scan until the end.
  // At each step, compare to the reference token sequence generated above.
  for (size_t bookmark_pos = 0; bookmark_pos < tokens.size(); bookmark_pos++) {
    auto scanner = make_scanner(src_simple);
    Scanner::BookmarkScope bookmark(scanner.get());

    for (size_t i = 0; i < std::min(bookmark_pos + 10, tokens.size()); i++) {
      if (i == bookmark_pos) {
        bookmark.Set(scanner->peek_location().beg_pos);
      }
      CHECK_TOK(tokens[i], scanner->Next());
    }

    bookmark.Apply();
    for (size_t i = bookmark_pos; i < tokens.size(); i++) {
      CHECK_TOK(tokens[i], scanner->Next());
    }
  }
}

TEST_F(ScannerTest, AllThePushbacks) {
  const struct {
    const char* src;
    const Token::Value tokens[5];  // Large enough for any of the test cases.
  } test_cases[] = {
      {"<-x", {Token::LT, Token::SUB, Token::IDENTIFIER, Token::EOS}},
      {"<!x", {Token::LT, Token::NOT, Token::IDENTIFIER, Token::EOS}},
      {"<!-x",
       {Token::LT, Token::NOT, Token::SUB, Token::IDENTIFIER, Token::EOS}},
      {"<!-- xx -->\nx", {Token::IDENTIFIER, Token::EOS}},
  };

  for (const auto& test_case : test_cases) {
    auto scanner = make_scanner(test_case.src);
    for (size_t i = 0; test_case.tokens[i] != Token::EOS; i++) {
      CHECK_TOK(test_case.tokens[i], scanner->Next());
    }
    CHECK_TOK(Token::EOS, scanner->Next());
  }
}

TEST_F(ScannerTest, DialectSpellingMatchesScannedIdentifier) {
  Zone zone(i_isolate()->allocator(), ZONE_NAME);
  AstValueFactory ast_value_factory(&zone, i_isolate()->ast_string_constants(),
                                    HashSeed(i_isolate()));
  struct {
    const char* utf8;
    std::u16string utf16;
  } cases[] = {
      // ASCII.
      {"argumentos", u"argumentos"},
      // Latin-1, which the scanner keeps one-byte.
      {"funci\xC3\xB3n", u"funci\u00F3n"},
      // Outside Latin-1, which the scanner makes two-byte.
      {"\xEA\xB3\x84\xEC\x82\xB0", u"\uACC4\uC0B0"},
  };
  for (const auto& test_case : cases) {
    const AstRawString* spelling = SourceDialectNames::InternalizeSpelling(
        &ast_value_factory, test_case.utf8);
    auto stream = ScannerStream::ForTesting(
        reinterpret_cast<const uint16_t*>(test_case.utf16.data()),
        test_case.utf16.size());
    Scanner scanner(stream.get(),
                    UnoptimizedCompileFlags::ForTest(i_isolate()));
    scanner.Initialize();
    CHECK_TOK(Token::IDENTIFIER, scanner.Next());
    EXPECT_EQ(spelling, scanner.CurrentSymbol(&ast_value_factory));
    EXPECT_TRUE(scanner.CurrentLiteralEquals(spelling));
  }

  // A literal with different characters does not match.
  const AstRawString* spelling = SourceDialectNames::InternalizeSpelling(
      &ast_value_factory, "\xEA\xB3\x84\xEC\x82\xB0");
  std::u16string other = u"\uACC4\uACC4";
  auto stream = ScannerStream::ForTesting(
      reinterpret_cast<const uint16_t*>(other.data()), other.size());
  Scanner scanner(stream.get(), UnoptimizedCompileFlags::ForTest(i_isolate()));
  scanner.Initialize();
  CHECK_TOK(Token::IDENTIFIER, scanner.Next());
  EXPECT_NE(spelling, scanner.CurrentSymbol(&ast_value_factory));
  EXPECT_FALSE(scanner.CurrentLiteralEquals(spelling));
}

TEST_F(ScannerTest, DialectKeywordsWithNonAsciiCharacters) {
  struct {
    SourceDialect source_dialect;
    std::u16string source;
    Token::Value token;
  } cases[] = {
      // Latin-1, which the scanner keeps one-byte.
      {SourceDialect::kJsSpa, u"funci\u00F3n", Token::FUNCTION},
      {SourceDialect::kJsSpa, u"vac\u00EDo", Token::VOID},
      {SourceDialect::kJsSpa, u"est\u00E1tico", Token::STATIC},
      // An escaped keyword.
      {SourceDialect::kJsSpa, u"funci\\u00F3n", Token::ESCAPED_KEYWORD},
      // Without the accent, or with other characters, it is an identifier.
      {SourceDialect::kJsSpa, u"funcion", Token::IDENTIFIER},
      {SourceDialect::kJsSpa, u"funci\u00F2n", Token::IDENTIFIER},
      {SourceDialect::kJsSpa, u"funci\u00F3nes", Token::IDENTIFIER},
      // Outside Latin-1, which the scanner makes two-byte.
      {SourceDialect::kJsSpa, u"funci\u00F3n\uACC4", Token::IDENTIFIER},
      {SourceDialect::kJsSpa, u"\uACC4\uC0B0", Token::IDENTIFIER},
      // Longer than any keyword.
      {SourceDialect::kJsSpa, u"\u00F3\u00F3\u00F3\u00F3\u00F3\u00F3\u00F3",
       Token::IDENTIFIER},
      // Other dialects' spellings are identifiers.
      {SourceDialect::kJsEng, u"funci\u00F3n", Token::IDENTIFIER},
  };
  for (const auto& test_case : cases) {
    auto stream = ScannerStream::ForTesting(
        reinterpret_cast<const uint16_t*>(test_case.source.data()),
        test_case.source.size());
    UnoptimizedCompileFlags flags =
        UnoptimizedCompileFlags::ForTest(i_isolate());
    flags.set_source_dialect(test_case.source_dialect);
    Scanner scanner(stream.get(), flags);
    scanner.Initialize();
    CHECK_TOK(test_case.token, scanner.Next());
    CHECK_TOK(Token::EOS, scanner.Next());
  }
}

}  // namespace internal
}  // namespace v8
