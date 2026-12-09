// Tests the source dialect view of property keys and binding names.

#include "src/parsing/source-dialect-view.h"

#include <string>

#include "src/execution/isolate.h"
#include "src/heap/factory.h"
#include "src/objects/objects-inl.h"
#include "src/objects/string-inl.h"
#include "test/unittests/test-utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace v8 {
namespace internal {

namespace {

using Kind = SourceDialectView::Kind;

CoreIdentifierIndex Core(const char* canonical_name) {
  CoreIdentifierIndex index = SourceDialectLookupCoreIdentifier(
      SourceDialect::kJsEng, canonical_name, std::strlen(canonical_name));
  CHECK_NE(index, kNoCoreIdentifier);
  return index;
}

base::Vector<const uint8_t> OneByte(const char* chars) {
  return base::OneByteVector(chars);
}

base::Vector<const uint16_t> TwoByte(const std::u16string& chars) {
  return base::Vector<const uint16_t>(
      reinterpret_cast<const uint16_t*>(chars.data()), chars.size());
}

// The js-spa spelling of year, as the scanner keeps it: one-byte Latin-1.
const uint8_t kAnioLatin1[] = {'a', 0xF1, 'o'};

}  // namespace

TEST(SourceDialectViewTest, JsEngToKeyIsTheIdentity) {
  for (const char* chars : {"name", "nombre", "constructor", "x"}) {
    EXPECT_EQ(SourceDialectView{},
              SourceDialectToKey(SourceDialect::kJsEng, OneByte(chars)));
  }
  EXPECT_EQ(SourceDialectView{},
            SourceDialectToKey(SourceDialect::kJsEng, TwoByte(u"﷐name")));
}

TEST(SourceDialectViewTest, ToKey) {
  const SourceDialect spa = SourceDialect::kJsSpa;
  // A spelling becomes its canonical name.
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("name")}),
            SourceDialectToKey(spa, OneByte("nombre")));
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("year")}),
            SourceDialectToKey(spa, base::Vector<const uint8_t>(
                                        kAnioLatin1, arraysize(kAnioLatin1))));
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("year")}),
            SourceDialectToKey(spa, TwoByte(u"año")));
  // Keywords that are core names take their keyword spelling.
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("return")}),
            SourceDialectToKey(spa, OneByte("devuelve")));
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("get")}),
            SourceDialectToKey(spa, OneByte("lee")));
  // A canonical name the dialect spells differently becomes a custom key.
  EXPECT_EQ((SourceDialectView{Kind::kCustomKey, Core("name")}),
            SourceDialectToKey(spa, OneByte("name")));
  EXPECT_EQ((SourceDialectView{Kind::kCustomKey, Core("return")}),
            SourceDialectToKey(spa, OneByte("return")));
  // A spelling equal to its canonical name, and other words, are unchanged.
  for (const char* chars : {"constructor", "eval", "this", "ano", "x", ""}) {
    EXPECT_EQ(SourceDialectView{}, SourceDialectToKey(spa, OneByte(chars)));
  }
  // Lone surrogates and long strings are never core names.
  EXPECT_EQ(SourceDialectView{}, SourceDialectToKey(spa, TwoByte(std::u16string(1, char16_t{0xD800}))));
  EXPECT_EQ(SourceDialectView{},
            SourceDialectToKey(
                spa, OneByte("nombrenombrenombrenombrenombrenombrenombre")));
}

TEST(SourceDialectViewTest, ToString) {
  const SourceDialect eng = SourceDialect::kJsEng;
  const SourceDialect spa = SourceDialect::kJsSpa;
  // A canonical name shows as the dialect's spelling.
  EXPECT_EQ((SourceDialectView{Kind::kDialectSpelling, Core("name")}),
            SourceDialectToString(spa, OneByte("name")));
  EXPECT_EQ(SourceDialectView{}, SourceDialectToString(eng, OneByte("name")));
  // A custom key shows as its name, or collides where that name is the core
  // name.
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("name")}),
            SourceDialectToString(spa, TwoByte(u"﷐name")));
  EXPECT_EQ((SourceDialectView{Kind::kCollision, Core("name")}),
            SourceDialectToString(eng, TwoByte(u"﷐name")));
  EXPECT_EQ((SourceDialectView{Kind::kCollision, Core("constructor")}),
            SourceDialectToString(spa, TwoByte(u"﷐constructor")));
  // A plain key written as a dialect spelling collides in that dialect only.
  EXPECT_EQ((SourceDialectView{Kind::kCollision, Core("name")}),
            SourceDialectToString(spa, OneByte("nombre")));
  EXPECT_EQ((SourceDialectView{Kind::kCollision, Core("year")}),
            SourceDialectToString(spa, TwoByte(u"año")));
  EXPECT_EQ(SourceDialectView{}, SourceDialectToString(eng, OneByte("nombre")));
  // Other keys are unchanged.
  for (const char* chars : {"constructor", "this", "x", ""}) {
    EXPECT_EQ(SourceDialectView{}, SourceDialectToString(spa, OneByte(chars)));
    EXPECT_EQ(SourceDialectView{}, SourceDialectToString(eng, OneByte(chars)));
  }
  EXPECT_EQ(SourceDialectView{},
            SourceDialectToString(spa, TwoByte(u"﷐nombre")));
  EXPECT_EQ(SourceDialectView{}, SourceDialectToString(spa, TwoByte(u"﷐")));
}

// Every core identifier round trips through every dialect's view.
TEST(SourceDialectViewTest, RoundTripsEveryCoreIdentifier) {
  for (SourceDialect source_dialect : kSourceDialects) {
    for (CoreIdentifierIndex index = 0; index < kCoreIdentifierCount;
         index++) {
      const char* spelling =
          SourceDialectCoreIdentifierSpelling(source_dialect, index);
      const char* canonical = CoreIdentifierCanonicalName(index);
      bool same = SourceDialectSpellsAsCanonical(source_dialect, index);
      EXPECT_EQ(std::strcmp(spelling, canonical) == 0, same);
      SourceDialectView shown =
          SourceDialectToString(source_dialect, OneByte(canonical));
      EXPECT_EQ((same ? SourceDialectView{}
                      : SourceDialectView{Kind::kDialectSpelling, index}),
                shown);
      // Test spellings as two-byte strings, which hold any script. (This
      // decodes UTF-8 up to two bytes per character, enough for Latin-1.)
      std::u16string spelling16;
      for (const char* p = spelling; *p;) {
        uint8_t c = static_cast<uint8_t>(*p++);
        if (c < 0x80) {
          spelling16.push_back(c);
        } else {
          CHECK_EQ(c & 0xE0, 0xC0);
          spelling16.push_back(static_cast<char16_t>(
              ((c & 0x1F) << 6) | (static_cast<uint8_t>(*p++) & 0x3F)));
        }
      }
      SourceDialectView key =
          SourceDialectToKey(source_dialect, TwoByte(spelling16));
      EXPECT_EQ((same ? SourceDialectView{}
                      : SourceDialectView{Kind::kCanonicalName, index}),
                key);
    }
  }
}

class SourceDialectViewHeapTest : public TestWithIsolate {
 protected:
  Handle<String> Internalized(const char* utf8) {
    return i_isolate()->factory()->InternalizeUtf8String(utf8);
  }

  Handle<String> ToKey(SourceDialect source_dialect, Handle<String> string) {
    return SourceDialectToKey(i_isolate(), source_dialect, string);
  }

  Handle<String> ToString(SourceDialect source_dialect, Handle<String> key,
                          CoreIdentifierIndex* collision) {
    return SourceDialectToString(i_isolate(), source_dialect, key, collision);
  }
};

TEST_F(SourceDialectViewHeapTest, RoundTripsEveryCoreIdentifier) {
  for (SourceDialect source_dialect : kSourceDialects) {
    for (CoreIdentifierIndex index = 0; index < kCoreIdentifierCount;
         index++) {
      HandleScope scope(i_isolate());
      Handle<String> canonical =
          Internalized(CoreIdentifierCanonicalName(index));
      Handle<String> spelling = Internalized(
          SourceDialectCoreIdentifierSpelling(source_dialect, index));
      CoreIdentifierIndex collision;
      EXPECT_EQ(*spelling, *ToString(source_dialect, canonical, &collision));
      EXPECT_EQ(kNoCoreIdentifier, collision);
      EXPECT_EQ(*canonical, *ToKey(source_dialect, spelling));

      Handle<String> custom_key = SourceDialectCustomKey(i_isolate(), index);
      EXPECT_TRUE(custom_key->IsInternalizedString());
      EXPECT_EQ(*canonical, *ToString(source_dialect, custom_key, &collision));
      if (SourceDialectSpellsAsCanonical(source_dialect, index)) {
        EXPECT_EQ(index, collision);
        EXPECT_EQ(*canonical, *ToKey(source_dialect, canonical));
      } else {
        EXPECT_EQ(kNoCoreIdentifier, collision);
        EXPECT_EQ(*custom_key, *ToKey(source_dialect, canonical));
        // The spelling itself, as a plain key, collides.
        EXPECT_EQ(*spelling, *ToString(source_dialect, spelling, &collision));
        EXPECT_EQ(index, collision);
      }
    }
  }
}

TEST_F(SourceDialectViewHeapTest, MatchesTheCharacterView) {
  const SourceDialect spa = SourceDialect::kJsSpa;
  CoreIdentifierIndex collision;
  EXPECT_EQ(*Internalized("name"), *ToKey(spa, Internalized("nombre")));
  EXPECT_EQ(*SourceDialectCustomKey(i_isolate(), Core("name")),
            *ToKey(spa, Internalized("name")));
  EXPECT_EQ(*Internalized("x"), *ToKey(spa, Internalized("x")));
  EXPECT_EQ(*Internalized("nombre"),
            *ToKey(SourceDialect::kJsEng, Internalized("nombre")));
  EXPECT_EQ(*Internalized("x"),
            *ToString(SourceDialect::kJsEng, Internalized("x"), &collision));
  EXPECT_EQ(kNoCoreIdentifier, collision);
  EXPECT_EQ(*Internalized("nombre"),
            *ToString(SourceDialect::kJsEng, Internalized("nombre"),
                      &collision));
  EXPECT_EQ(kNoCoreIdentifier, collision);
}

TEST_F(SourceDialectViewHeapTest, InternalizesItsInput) {
  Handle<String> nombre =
      i_isolate()->factory()->NewStringFromAsciiChecked("nombre");
  EXPECT_FALSE(nombre->IsInternalizedString());
  Handle<String> key = ToKey(SourceDialect::kJsSpa, nombre);
  EXPECT_EQ(*Internalized("name"), *key);
  Handle<String> x = i_isolate()->factory()->NewStringFromAsciiChecked("x");
  EXPECT_TRUE(ToKey(SourceDialect::kJsSpa, x)->IsInternalizedString());
}

TEST_F(SourceDialectViewHeapTest, SurvivesGarbageCollection) {
  const SourceDialect spa = SourceDialect::kJsSpa;
  EXPECT_EQ(*Internalized("name"), *ToKey(spa, Internalized("nombre")));
  CollectAllGarbage();
  CollectAllGarbage();
  EXPECT_EQ(*Internalized("name"), *ToKey(spa, Internalized("nombre")));
  EXPECT_EQ(*Internalized("year"), *ToKey(spa, Internalized("a\xC3\xB1o")));
}

}  // namespace internal
}  // namespace v8
