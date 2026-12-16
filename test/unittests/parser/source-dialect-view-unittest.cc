// Tests the source dialect view of property keys and binding names.

#include "src/parsing/source-dialect-view.h"

#include <string>

#include "include/v8-initialization.h"
#include "include/v8-source-dialect.h"
#include "src/execution/isolate.h"
#include "src/flags/flags.h"
#include "src/heap/factory.h"
#include "src/heap/heap-inl.h"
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
  EXPECT_EQ(
      SourceDialectView{},
      SourceDialectToKey(spa, TwoByte(std::u16string(1, char16_t{0xD800}))));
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

namespace {

// Every core identifier round trips through every dialect's view.
void TestCharacterViewRoundTrips() {
  for (SourceDialect source_dialect : kSourceDialects) {
    for (CoreIdentifierIndex index = 0; index < CoreIdentifierCount();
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

}  // namespace

TEST(SourceDialectViewTest, RoundTripsEveryCoreIdentifier) {
  TestCharacterViewRoundTrips();
}

template <typename TestBase>
class SourceDialectViewHeapTestBase : public TestBase {
 protected:
  using TestBase::i_isolate;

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

  void TestRoundTrips();
};

template <typename TestBase>
void SourceDialectViewHeapTestBase<TestBase>::TestRoundTrips() {
  for (SourceDialect source_dialect : kSourceDialects) {
    for (CoreIdentifierIndex index = 0; index < CoreIdentifierCount();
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

using SourceDialectViewHeapTest =
    SourceDialectViewHeapTestBase<TestWithIsolate>;

TEST_F(SourceDialectViewHeapTest, RoundTripsEveryCoreIdentifier) {
  TestRoundTrips();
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
  EXPECT_EQ(
      *Internalized("nombre"),
      *ToString(SourceDialect::kJsEng, Internalized("nombre"), &collision));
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

// The embedder's vocabulary (v8::V8::SetEmbedderIdentifiers). A process can
// register only one, before it initializes V8.

namespace {

using Identifiers = v8::EmbedderIdentifiers;

constexpr Identifiers::Identifier kIdentifiers[] = {
    {"process", Identifiers::kGlobal},
    {"argv", Identifiers::kProperty},
    {"pid", Identifiers::kProperty},
};
constexpr const char* kSpaSpellings[] = {
    "proceso",
    "argumentosL\xC3\xADnea",
    "pid",
};
constexpr Identifiers::Dialect kDialects[] = {{"js-spa", kSpaSpellings}};
constexpr Identifiers::Identifier kBuiltinIdentifiers[] = {
    {"module", Identifiers::kGlobal},
};
constexpr Identifiers kEmbedderIdentifiers = {
    kIdentifiers,        arraysize(kIdentifiers),
    kDialects,           arraysize(kDialects),
    kBuiltinIdentifiers, arraysize(kBuiltinIdentifiers)};

// Registers the vocabulary before the fixtures that initialize V8.
class RegistersEmbedderIdentifiers : public ::testing::Test {
 public:
  RegistersEmbedderIdentifiers() {
    v8::V8::SetEmbedderIdentifiers(&kEmbedderIdentifiers);
  }
};

using TestWithEmbedderIdentifiers =
    WithInternalIsolateMixin<WithIsolateScopeMixin<WithIsolateMixin<
        WithDefaultPlatformMixin<RegistersEmbedderIdentifiers>>>>;

// Registers a vocabulary of one property, |name|, which js-spa code spells as
// |spelling|.
void RegisterOne(const char* name, const char* spelling,
                 const char* source_dialect = "js-spa") {
  Identifiers::Identifier identifier = {name, Identifiers::kProperty};
  Identifiers::Dialect dialect = {source_dialect, &spelling};
  Identifiers identifiers = {&identifier, 1, &dialect, 1, nullptr, 0};
  v8::V8::SetEmbedderIdentifiers(&identifiers);
}

}  // namespace

TEST(EmbedderIdentifiersTest, ExtendTheCoreIdentifiers) {
  const SourceDialect spa = SourceDialect::kJsSpa;
  EXPECT_EQ(kBuiltinCoreIdentifierCount, CoreIdentifierCount());
  CoreIdentifierIndex name = Core("name");
  EXPECT_EQ(0, CoreIdentifierCategories(Core("module")));
  EXPECT_EQ(SourceDialectView{}, SourceDialectToKey(spa, OneByte("proceso")));
  uint32_t flag_hash = FlagList::Hash();

  v8::V8::SetEmbedderIdentifiers(&kEmbedderIdentifiers);
  EXPECT_EQ(kBuiltinCoreIdentifierCount + arraysize(kIdentifiers),
            CoreIdentifierCount());
  // Code caches and snapshots compare this hash.
  EXPECT_NE(flag_hash, FlagList::Hash());

  // V8's identifiers stay as they were.
  EXPECT_EQ(name, Core("name"));
  EXPECT_FALSE(IsEmbedderCoreIdentifier(name));
  EXPECT_EQ(kCoreIdentifierFunction, CoreIdentifierCategories(name));
  EXPECT_EQ(kCoreIdentifierGlobal, CoreIdentifierCategories(Core("module")));

  EXPECT_TRUE(IsEmbedderCoreIdentifier(Core("process")));
  EXPECT_EQ(kCoreIdentifierGlobal, CoreIdentifierCategories(Core("process")));
  EXPECT_EQ(0, CoreIdentifierCategories(Core("argv")));
  EXPECT_EQ((SourceDialectView{Kind::kCanonicalName, Core("process")}),
            SourceDialectToKey(spa, OneByte("proceso")));
  EXPECT_EQ((SourceDialectView{Kind::kCustomKey, Core("process")}),
            SourceDialectToKey(spa, OneByte("process")));
  EXPECT_EQ(SourceDialectView{}, SourceDialectToKey(spa, OneByte("pid")));
  EXPECT_EQ((SourceDialectView{Kind::kCollision, Core("process")}),
            SourceDialectToString(spa, OneByte("proceso")));
  TestCharacterViewRoundTrips();
}

TEST(EmbedderIdentifiersTest, UnlistedDialectsUseTheCanonicalNames) {
  Identifiers identifiers = {
      kIdentifiers, arraysize(kIdentifiers), nullptr, 0, nullptr, 0};
  v8::V8::SetEmbedderIdentifiers(&identifiers);
  for (SourceDialect source_dialect : kSourceDialects) {
    EXPECT_TRUE(
        SourceDialectSpellsAsCanonical(source_dialect, Core("process")));
    EXPECT_EQ(SourceDialectView{},
              SourceDialectToKey(source_dialect, OneByte("process")));
  }
}

TEST(EmbedderIdentifiersTest, RejectsInvalidVocabularies) {
  const std::string longest(64, 'a');
  const std::string too_long(65, 'a');
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("", "x"), "empty name");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("a-b", "x"), "not an ASCII identifier");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("a\xC3\xB1o", "x"),
                            "not an ASCII identifier");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne(too_long.c_str(), "x"), "longer than");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", too_long.c_str()), "longer than");
  // V8's canonical names and spellings.
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("name", "x"), "name for 'name'");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("nombre", "x"), "name for 'name'");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", "name"), "name for 'name'");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", "nombre"), "name for 'name'");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", "y", "js-xyz"), "unknown dialect");
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", "y", "js-eng"), "js-eng uses");

  Identifiers::Identifier pair[] = {{"x", Identifiers::kProperty},
                                    {"y", Identifiers::kProperty}};
  const char* same[] = {"z", "z"};
  const char* swapped[] = {"y", "x"};
  Identifiers::Dialect dialect = {"js-spa", same};
  Identifiers identifiers = {pair, 2, &dialect, 1, nullptr, 0};
  ASSERT_DEATH_IF_SUPPORTED(v8::V8::SetEmbedderIdentifiers(&identifiers),
                            "duplicate js-spa spelling");
  dialect.spellings = swapped;
  ASSERT_DEATH_IF_SUPPORTED(v8::V8::SetEmbedderIdentifiers(&identifiers),
                            "another identifier's name");
  pair[1].name = "x";
  ASSERT_DEATH_IF_SUPPORTED(v8::V8::SetEmbedderIdentifiers(&identifiers),
                            "duplicate name");
  pair[1] = {"y", 1 << 1};
  ASSERT_DEATH_IF_SUPPORTED(v8::V8::SetEmbedderIdentifiers(&identifiers),
                            "unknown categories");
  Identifiers builtin = {nullptr, 0, nullptr, 0, pair, 1};
  ASSERT_DEATH_IF_SUPPORTED(v8::V8::SetEmbedderIdentifiers(&builtin),
                            "not one of V8's names");

  // The longest that is allowed. A second vocabulary is not.
  RegisterOne("x", longest.c_str());
  ASSERT_DEATH_IF_SUPPORTED(RegisterOne("x", "y"), "already set");
}

using EmbedderIdentifiersHeapTest =
    SourceDialectViewHeapTestBase<TestWithEmbedderIdentifiers>;

TEST_F(EmbedderIdentifiersHeapTest, RoundTripsEveryCoreIdentifier) {
  TestRoundTrips();
}

TEST_F(EmbedderIdentifiersHeapTest, RejectsLateRegistration) {
  ASSERT_DEATH_IF_SUPPORTED(
      v8::V8::SetEmbedderIdentifiers(&kEmbedderIdentifiers),
      "before V8::Initialize");
}

// Tables from a startup snapshot that was made with another vocabulary are
// built again.
TEST_F(EmbedderIdentifiersHeapTest, RebuildsTablesOfAnotherVocabulary) {
  const SourceDialect spa = SourceDialect::kJsSpa;
  EXPECT_EQ(*Internalized("process"), *ToKey(spa, Internalized("proceso")));
  Heap* heap = i_isolate()->heap();
  Handle<FixedArray> tables(heap->source_dialect_view_tables(), i_isolate());
  Handle<FixedArray> stale =
      i_isolate()->factory()->NewFixedArray(tables->length());
  // The tag is last.
  int tag_index = tables->length() - 1;
  for (int i = 0; i < tag_index; i++) {
    stale->set(i, ReadOnlyRoots(i_isolate()).empty_fixed_array());
  }
  stale->set(tag_index, Smi::FromInt(Smi::ToInt(tables->get(tag_index)) ^ 1));
  heap->SetSourceDialectViewTables(*stale);
  EXPECT_EQ(*Internalized("process"), *ToKey(spa, Internalized("proceso")));
  EXPECT_NE(*stale, heap->source_dialect_view_tables());
}

}  // namespace internal
}  // namespace v8
