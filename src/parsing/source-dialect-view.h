#ifndef V8_PARSING_SOURCE_DIALECT_VIEW_H_
#define V8_PARSING_SOURCE_DIALECT_VIEW_H_

#include <cstring>
#include <vector>

#include "include/v8-maybe.h"
#include "src/base/strings.h"
#include "src/base/vector.h"
#include "src/handles/handles.h"
#include "src/handles/maybe-handles.h"
#include "src/parsing/core-identifiers.h"
#include "src/parsing/source-dialect.h"

// The dialect view of property keys and binding names.
//
// Core identifiers (the names of builtin bindings, properties and protocols)
// are stored by their canonical spelling, which is js-eng's. Each dialect sees
// them through its own spelling: the view converts at the edges where a string
// becomes a key, and where a key becomes a string again.
//
// String to key in dialect D:
//  - D's spelling of a core identifier becomes its canonical name
//    (js-spa "nombre" becomes "name").
//  - A canonical name that D spells differently is a custom name of D, and
//    becomes a custom key: kSourceDialectCustomKeyPrefix followed by the name.
//    So js-spa custom "name" and core "nombre" are distinct properties.
//  - Any other string is the key as written. js-eng's view is the identity.
//
// Key to string in D:
//  - A canonical name becomes D's spelling.
//  - A custom key becomes its name, unless D spells that core identifier as
//    the name itself (as js-eng does): then it is a collision.
//  - A key written as D's spelling of a core identifier that is not its
//    canonical name (js-eng "nombre", read in js-spa) is a collision.
//  - Any other key is shown as written.
//
// A collision is a key that one dialect defined as a custom name, which would
// act as a core name in D. Defining such a key is never an error; reading it
// in D is, unless --ignore-dialect-name-collisions is set.

namespace v8 {
namespace internal {

class FixedArray;
class Isolate;
class JSFunction;
class JSGlobalObject;
class JSObject;
class JSReceiver;
class Module;
class Name;
class Script;
class String;

// The first character of a custom key. It is a Unicode noncharacter, which
// Unicode reserves for internal use, and which cannot occur in an identifier.
constexpr base::uc16 kSourceDialectCustomKeyPrefix = 0xFDD0;

struct SourceDialectView {
  enum class Kind : uint8_t {
    // The string or key as written.
    kUnchanged,
    // CoreIdentifierCanonicalName(index).
    kCanonicalName,
    // kSourceDialectCustomKeyPrefix followed by the canonical name of index.
    kCustomKey,
    // SourceDialectCoreIdentifierSpelling(dialect, index).
    kDialectSpelling,
    // The key would act as core identifier index in the dialect.
    kCollision,
  };

  Kind kind = Kind::kUnchanged;
  CoreIdentifierIndex index = kNoCoreIdentifier;

  bool operator==(const SourceDialectView& other) const {
    return kind == other.kind && index == other.index;
  }
};

// Returns whether |source_dialect| spells core identifier |index| as its
// canonical name.
V8_INLINE bool SourceDialectSpellsAsCanonical(SourceDialect source_dialect,
                                              CoreIdentifierIndex index) {
  if (source_dialect == SourceDialect::kJsEng) return true;
  return std::strcmp(SourceDialectCoreIdentifierSpelling(source_dialect, index),
                     CoreIdentifierCanonicalName(index)) == 0;
}

namespace source_dialect_view_internal {

// The UTF-8 encoding of a string short enough to be a core identifier.
struct Utf8Word {
  char chars[kCoreIdentifierMaxLength];
  size_t length = 0;
};

// Encodes the one-byte (Latin-1) |chars| as UTF-8. Returns false if the result
// would be longer than any core identifier.
V8_INLINE bool EncodeUtf8(base::Vector<const uint8_t> chars, Utf8Word* word) {
  if (chars.size() > kCoreIdentifierMaxLength) return false;
  for (uint8_t c : chars) {
    if (c < 0x80) {
      if (word->length + 1 > kCoreIdentifierMaxLength) return false;
      word->chars[word->length++] = static_cast<char>(c);
    } else {
      if (word->length + 2 > kCoreIdentifierMaxLength) return false;
      word->chars[word->length++] = static_cast<char>(0xC0 | (c >> 6));
      word->chars[word->length++] = static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return true;
}

// Encodes the two-byte (UTF-16) |chars| as UTF-8. Returns false if the result
// would be longer than any core identifier, or if |chars| has a lone
// surrogate, which no core identifier has.
V8_INLINE bool EncodeUtf8(base::Vector<const uint16_t> chars, Utf8Word* word) {
  if (chars.size() > kCoreIdentifierMaxLength) return false;
  for (size_t i = 0; i < chars.size(); i++) {
    uint32_t c = chars[i];
    if (c >= 0xD800 && c <= 0xDFFF) {
      if (c >= 0xDC00 || i + 1 == chars.size() || chars[i + 1] < 0xDC00 ||
          chars[i + 1] > 0xDFFF) {
        return false;
      }
      c = 0x10000 + ((c - 0xD800) << 10) + (chars[++i] - 0xDC00);
    }
    size_t bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (word->length + bytes > kCoreIdentifierMaxLength) return false;
    char* out = word->chars + word->length;
    switch (bytes) {
      case 1:
        out[0] = static_cast<char>(c);
        break;
      case 2:
        out[0] = static_cast<char>(0xC0 | (c >> 6));
        out[1] = static_cast<char>(0x80 | (c & 0x3F));
        break;
      case 3:
        out[0] = static_cast<char>(0xE0 | (c >> 12));
        out[1] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out[2] = static_cast<char>(0x80 | (c & 0x3F));
        break;
      default:
        out[0] = static_cast<char>(0xF0 | (c >> 18));
        out[1] = static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out[2] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out[3] = static_cast<char>(0x80 | (c & 0x3F));
        break;
    }
    word->length += bytes;
  }
  return true;
}

template <typename Char>
V8_INLINE CoreIdentifierIndex Lookup(SourceDialect source_dialect,
                                     base::Vector<const Char> chars) {
  Utf8Word word;
  if (!EncodeUtf8(chars, &word)) return kNoCoreIdentifier;
  return SourceDialectLookupCoreIdentifier(source_dialect, word.chars,
                                           word.length);
}

// Returns the core identifier whose custom key is |chars|, or
// kNoCoreIdentifier.
V8_INLINE CoreIdentifierIndex LookupCustomKey(base::Vector<const uint8_t>) {
  // Custom keys start with a two-byte character.
  return kNoCoreIdentifier;
}

V8_INLINE CoreIdentifierIndex LookupCustomKey(base::Vector<const uint16_t> chars) {
  if (chars.size() < 2 || chars[0] != kSourceDialectCustomKeyPrefix) {
    return kNoCoreIdentifier;
  }
  return Lookup(SourceDialect::kJsEng, chars.SubVectorFrom(1));
}

}  // namespace source_dialect_view_internal

// Returns the property key that |chars| (one-byte Latin-1 or two-byte UTF-16)
// names in |source_dialect|: kUnchanged, kCanonicalName or kCustomKey.
template <typename Char>
V8_INLINE SourceDialectView SourceDialectToKey(SourceDialect source_dialect,
                                               base::Vector<const Char> chars) {
  using Kind = SourceDialectView::Kind;
  if (source_dialect == SourceDialect::kJsEng) return {};
  CoreIdentifierIndex index =
      source_dialect_view_internal::Lookup(source_dialect, chars);
  if (index != kNoCoreIdentifier) {
    if (SourceDialectSpellsAsCanonical(source_dialect, index)) return {};
    return {Kind::kCanonicalName, index};
  }
  // A canonical name that is not a spelling of this dialect.
  index = source_dialect_view_internal::Lookup(SourceDialect::kJsEng, chars);
  if (index != kNoCoreIdentifier) return {Kind::kCustomKey, index};
  return {};
}

// Returns how property key |key| (one-byte Latin-1 or two-byte UTF-16) is
// shown in |source_dialect|: kUnchanged, kCanonicalName (for a custom key),
// kDialectSpelling or kCollision.
template <typename Char>
V8_INLINE SourceDialectView SourceDialectToString(SourceDialect source_dialect,
                                                  base::Vector<const Char> key) {
  using Kind = SourceDialectView::Kind;
  CoreIdentifierIndex index =
      source_dialect_view_internal::LookupCustomKey(key);
  if (index != kNoCoreIdentifier) {
    if (SourceDialectSpellsAsCanonical(source_dialect, index)) {
      return {Kind::kCollision, index};
    }
    return {Kind::kCanonicalName, index};
  }
  index = source_dialect_view_internal::Lookup(SourceDialect::kJsEng, key);
  if (index != kNoCoreIdentifier) {
    if (SourceDialectSpellsAsCanonical(source_dialect, index)) return {};
    return {Kind::kDialectSpelling, index};
  }
  if (source_dialect == SourceDialect::kJsEng) return {};
  // A spelling of this dialect that is not a canonical name.
  index = source_dialect_view_internal::Lookup(source_dialect, key);
  if (index != kNoCoreIdentifier) return {Kind::kCollision, index};
  return {};
}

// The view applied to heap strings. These use per-isolate tables that are
// built the first time they are needed, keyed by internalized string.

// Returns the internalized property key that |string| names in
// |source_dialect|.
V8_EXPORT_PRIVATE Handle<String> SourceDialectToKey(Isolate* isolate,
                                                    SourceDialect source_dialect,
                                                    Handle<String> string);

// Returns the internalized string that shows property key |key| in
// |source_dialect|. If the key collides there, sets |*collision| to the core
// identifier it would act as, and returns the key's name as it would be shown;
// otherwise sets |*collision| to kNoCoreIdentifier.
V8_EXPORT_PRIVATE Handle<String> SourceDialectToString(
    Isolate* isolate, SourceDialect source_dialect, Handle<String> key,
    CoreIdentifierIndex* collision);

// The source_dialect_key_cache root caches SourceDialectResolveKey results
// for receivers whose map and prototype chain determine them. It is empty
// until first used, and emptied by full GCs. Each of its slots holds
// undefined or an entry, a FixedArray that is never changed once stored, so
// compiler threads can read it: the receiver map, the key as written
// (internalized), the dialect, the prototype chain validity cell (or the valid
// sentinel Smi) and the resolved key.
constexpr int kSourceDialectKeyCacheEntries = 256;
constexpr uint32_t kSourceDialectKeyCacheDialectFactor = 0x9E3779B1u;
constexpr int kSourceDialectKeyCacheMapOffset = 0;
constexpr int kSourceDialectKeyCacheKeyOffset = 1;
constexpr int kSourceDialectKeyCacheDialectOffset = 2;
constexpr int kSourceDialectKeyCacheValidityCellOffset = 3;
constexpr int kSourceDialectKeyCacheResultOffset = 4;
constexpr int kSourceDialectKeyCacheEntrySize = 5;

// Returns the entry index for the low 32 bits of a map's address, a key's
// hash and a dialect. CodeStubAssembler code computes the same.
constexpr uint32_t SourceDialectKeyCacheHash(uint32_t map_bits,
                                             uint32_t key_hash,
                                             uint32_t source_dialect) {
  return ((map_bits >> kTaggedSizeLog2) ^ key_hash ^
          (source_dialect * kSourceDialectKeyCacheDialectFactor)) &
         (kSourceDialectKeyCacheEntries - 1);
}

// Returns a table of the builtin |objects|, for the native context's
// source_dialect_builtin_objects: pairs of identity hash and object, sorted by
// hash. Identity hashes do not depend on the hash seed, so the table needs no
// rehashing when it is deserialized.
V8_EXPORT_PRIVATE Handle<FixedArray> SourceDialectNewBuiltinObjects(
    Isolate* isolate, const std::vector<Handle<JSReceiver>>& objects);

// Returns whether |object| is in |table|, a table that
// SourceDialectNewBuiltinObjects made, or undefined.
V8_EXPORT_PRIVATE bool SourceDialectIsBuiltinObject(Object table,
                                                    JSReceiver object);

// Returns the property key that |key|, written in |source_dialect| code at a
// property site whose meaning depends on |receiver|, stands for. A vocabulary
// word stands for its core identifier where the core identifier's canonical
// name is a property the engine defined on |receiver| or its prototype chain
// (a property of a builtin object or of an object the embedder marked as core,
// a native accessor, a property of functions, or a property the engine creates
// on errors, regexps, arguments objects and match results), and always for
// language protocol names. Elsewhere, and for
// keys that are not vocabulary words, returns |key|. Numbers and symbols pass
// through.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectResolveKey(
    Isolate* isolate, Handle<Object> receiver, Handle<Object> key,
    SourceDialect source_dialect);

// Returns the binding name that |name|, written in |source_dialect| code,
// has where it resolves to the global scope: the global name of a builtin
// global (as DeclarationScope::RecordDialectGlobalName records it), and |name|
// otherwise.
V8_EXPORT_PRIVATE Handle<String> SourceDialectGlobalName(
    Isolate* isolate, Handle<String> name, SourceDialect source_dialect);

// Returns the key cache's result for |key| written in |source_dialect| code
// on receivers with |map|, or an Object whose address is kNullAddress if the
// cache has no valid entry for them. Safe to call from compiler threads.
V8_EXPORT_PRIVATE Object SourceDialectLookupKeyCache(
    Isolate* isolate, Map map, String key, SourceDialect source_dialect);

// Returns the property key that |key|, written as the key of a class member
// in |source_dialect| code, stands for. It is resolved like a property key
// (see SourceDialectResolveKey) on the class's prototype, or for static
// members on the class constructor, before they exist: from the parent that
// the class definition gives them, |super_class| (the hole without an extends
// clause). Where that parent is not known without running user code, the key
// is as written.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectResolveClassKey(
    Isolate* isolate, Handle<Object> super_class, Handle<Object> key,
    SourceDialect source_dialect, bool is_static);

// Returns the property key that |key|, written at a super property access in
// |source_dialect| code, stands for: SourceDialectResolveKey on the object
// where the lookup starts, the prototype of |home_object|.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectResolveSuperKey(
    Isolate* isolate, Handle<JSReceiver> home_object, Handle<Object> key,
    SourceDialect source_dialect);

// Returns the string that shows property key |key| of |receiver| to
// |source_dialect| code, such as a key that for-in enumerates: a custom key
// shows as its name, and a canonical name that the dialect spells
// differently as the spelling where the spelling stands for it on
// |receiver|. Other keys, and keys that are not strings, show as they are.
// Throws a TypeError if the key collides on |receiver| in |source_dialect|
// (see SourceDialectCheckAccess).
V8_EXPORT_PRIVATE MaybeHandle<Object> SourceDialectKeyName(
    Isolate* isolate, Handle<Object> receiver, Handle<Object> key,
    SourceDialect source_dialect);

// Returns the internalized custom key of core identifier |index|.
V8_EXPORT_PRIVATE Handle<String> SourceDialectCustomKey(
    Isolate* isolate, CoreIdentifierIndex index);

// Builtin boundaries. Builtins that turn strings into property keys, or
// property keys into strings, do so for the JavaScript code that called them:
// they apply the view of the caller's source dialect.

// Invalidates the JsEngOnly protector if |script| is in a source dialect other
// than js-eng, and then looks for objects that already hold keys that can
// collide (see "Collision detection" below). Called when a script is compiled
// or deserialized, before any of its code runs.
V8_EXPORT_PRIVATE void SourceDialectNoteScript(Isolate* isolate,
                                               Script script);

// Returns the source dialect of the JavaScript code that called the running
// builtin: the dialect of the script of the topmost frame of user JavaScript.
// Returns js-eng without such a frame, and without looking for one while the
// JsEngOnly protector is intact.
V8_EXPORT_PRIVATE SourceDialect SourceDialectOfCaller(Isolate* isolate);

// Returns the property key that |key|, which the calling JavaScript code
// passed to a builtin, stands for on |receiver|: SourceDialectResolveKey in
// the caller's source dialect.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectCallerKey(
    Isolate* isolate, Handle<Object> receiver, Handle<Object> key);

// Returns |keys|, own property keys of |receiver|, as |source_dialect| code
// sees them: each key replaced by SourceDialectKeyName, which throws if a key
// collides. Returns |keys| itself if no key changes.
V8_EXPORT_PRIVATE MaybeHandle<FixedArray> SourceDialectKeyNames(
    Isolate* isolate, Handle<Object> receiver, Handle<FixedArray> keys,
    SourceDialect source_dialect);

// Returns |name|, the name of |function|, as the calling JavaScript code sees
// it. The name of a builtin function that is a canonical name shows as the
// caller's spelling (Array.from's name is "desde" in js-spa), and so does the
// name of a function from a js-eng script of the embedder (see
// v8::ScriptOriginOptions::IsEmbedderCore). The names of other functions are as
// written.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectFunctionName(
    Isolate* isolate, Handle<JSFunction> function, Handle<Object> name);

// Returns the source dialect of the script of |function|, or of the target
// of a bound function. Returns js-eng for other callables, functions that are
// not user JavaScript, and while the JsEngOnly protector is intact.
V8_EXPORT_PRIVATE SourceDialect SourceDialectOfFunction(
    Isolate* isolate, Handle<Object> function);

// Returns |key|, a property key of |holder| that a builtin passes to
// |callback| (a Proxy trap, a JSON reviver or replacer, toJSON), as the
// callback's code sees it: SourceDialectKeyName in the source dialect of
// |callback|.
V8_EXPORT_PRIVATE Handle<Object> SourceDialectCallbackKey(
    Isolate* isolate, Handle<Object> callback, Handle<Object> holder,
    Handle<Object> key);

// Returns |keys|, which |callback| returned as property keys of |holder| (a
// Proxy ownKeys trap), with each string resolved on |holder| in the source
// dialect of |callback|. Returns |keys| itself if no key changes.
V8_EXPORT_PRIVATE Handle<FixedArray> SourceDialectCallbackKeys(
    Isolate* isolate, Handle<Object> callback, Handle<Object> holder,
    Handle<FixedArray> keys);

// Returns the key that a builtin reads option |canonical| under from
// |options|, an object the calling JavaScript code passed (an options bag,
// an array-like's length): the caller's spelling of |canonical|, resolved on
// |options|. So js-spa code passes {longitud: 2} where js-eng code passes
// {length: 2}, and arrays have their length under either spelling.
V8_EXPORT_PRIVATE Handle<String> SourceDialectOptionKey(
    Isolate* isolate, Handle<Object> options, Handle<String> canonical);

// Returns the name that |name|, the import name of an import or an indirect
// export in |source_dialect| code as the parser gives it, has in
// |requested_module|: the core key it stands for (see SourceDialectResolveKey)
// where that is a core export of the module (see
// Module::IsSourceDialectCoreExport), and |name| otherwise.
V8_EXPORT_PRIVATE Handle<String> SourceDialectImportName(
    Isolate* isolate, Handle<Module> requested_module, Handle<String> name,
    SourceDialect source_dialect);

// Returns the name that parameter |name| has in |source_dialect| code that the
// embedder compiles as the body of a function (see
// v8::ScriptCompiler::CompileFunction): the dialect's spelling of a canonical
// name that the embedder listed as a wrapper parameter, and |name| otherwise.
V8_EXPORT_PRIVATE Handle<String> SourceDialectWrapperParameter(
    Isolate* isolate, Handle<String> name, SourceDialect source_dialect);

// Returns |options|, an options object that the embedder's API received, with
// the canonical names that the embedder reads in place of the spellings of the
// code that called the API; see v8::Object::SourceDialectOptions.
V8_EXPORT_PRIVATE MaybeHandle<JSReceiver> SourceDialectEmbedderOptions(
    Isolate* isolate, Handle<JSReceiver> options);

// Returns |key| with a custom key replaced by its name, as JSON text holds
// keys. Other keys are returned as they are.
V8_EXPORT_PRIVATE Handle<String> SourceDialectPlainKey(Isolate* isolate,
                                                       Handle<String> key);

// Returns the name that |function|, the value of a class member or field
// whose key was computed, takes from |key|: the key as the code of
// |function| would show it on |holder| (see SourceDialectKeyName), without
// collision checks. So a key that a dialect resolved from its spelling of a
// core name gives the spelling, and a custom key its name. |holder| is the
// object the key was resolved on, or undefined.
V8_EXPORT_PRIVATE Handle<Name> SourceDialectMemberFunctionName(
    Isolate* isolate, Handle<JSFunction> function, Handle<Object> holder,
    Handle<Name> key);

// Marks |result|, an object that a builtin created and filled to return its
// result (Promise.allSettled outcomes, Intl resolvedOptions(), ...), so that
// the properties it has now count as engine-defined (see
// SourceDialectResolveKey): dialect code reads them through its spellings.
// Properties that are added later are not engine-defined. Results are marked
// in js-eng too, since code in another dialect can receive them after its
// first script is compiled.
V8_EXPORT_PRIVATE void SourceDialectNoteResult(Isolate* isolate,
                                               Handle<JSObject> result);

// Returns whether SourceDialectMarkCore can mark |object|: an object with
// properties of its own, so not a proxy, whose words resolve on its target;
// not a global object or a module namespace, which have rules of their own (see
// SourceDialectResolveKey); and not a shared object, whose layout is fixed.
V8_EXPORT_PRIVATE bool SourceDialectCanMarkCore(JSReceiver object);

// Marks |object|, an object of the embedder, as core: every property it has,
// now or later, counts as engine-defined (see SourceDialectResolveKey), as
// the properties of a builtin object do. The mark is a private symbol
// property, so the object's map determines it: marking an object changes its
// map, which invalidates what was cached for it or for objects that inherit
// from it. Does nothing if |object| is already marked.
V8_EXPORT_PRIVATE void SourceDialectMarkCore(Isolate* isolate,
                                             Handle<JSObject> object);

// RegExp named capture groups. The name of a group is the key of its
// property on the groups objects of matches, which have no prototype: the key
// the name has in a null-prototype object literal written in the pattern's
// source dialect. So language protocol names convert (js-spa "valor" is the
// key "value", and js-spa "value" a custom key), and other words are as
// written. $<name> in a replacement pattern reads the group like
// groups[name] in the dialect of the code that passed the pattern.

// Returns the key of the named capture group |name|, written in
// |source_dialect| code. Sets |*may_collide| to whether the key can collide
// on a groups object in some dialect, whether or not the JsEngOnly protector
// is intact (see SourceDialectIsCollidableKey).
V8_EXPORT_PRIVATE Handle<String> SourceDialectGroupNameKey(
    Isolate* isolate, Handle<String> name, SourceDialect source_dialect,
    bool* may_collide);

// Returns whether |key|, the key of a named capture group, is the key of the
// group name |name| written in |source_dialect| code (see
// SourceDialectGroupNameKey). Does not allocate.
V8_EXPORT_PRIVATE bool SourceDialectGroupNameIs(
    String key, SourceDialect source_dialect,
    base::Vector<const uint8_t> name);
V8_EXPORT_PRIVATE bool SourceDialectGroupNameIs(
    String key, SourceDialect source_dialect,
    base::Vector<const base::uc16> name);

// Checks a read of the named capture group with key |key| by the calling
// JavaScript code, from the groups of a match of a regexp whose capture name
// map is |capture_name_map|, as SourceDialectCheckAccess checks a load from
// the groups object: throws a TypeError if a key of the map collides with
// |key| in the caller's source dialect. For $<name> in replacement patterns,
// which the groups object may not exist for.
V8_EXPORT_PRIVATE Maybe<bool> SourceDialectCheckGroupNameAccess(
    Isolate* isolate, Handle<FixedArray> capture_name_map, Handle<String> key);

// Collision detection.
//
// A key that one dialect defined collides in dialect D where D would show it
// as the spelling of a core name that is core on that object: a custom key
// read in a dialect that spells the name canonically (js-spa custom "name"
// on a function, read in js-eng), or a plain key that is D's spelling of a
// core name (js-eng "nombre" on a function, or a language protocol spelling
// such as js-eng {valor: 1}, read in js-spa). Defining such a key is never an
// error. Loading the core name from D code on an object that holds the key,
// and listing the key in D, throw a TypeError, unless
// --ignore-dialect-name-collisions is set.
//
// Objects that hold such keys are kept in dictionary mode, with
// NameDictionary::may_have_dialect_collisions set. ICs do not cache accesses
// that could collide, and generic accesses to flagged objects go to the
// runtime, so the check runs on every such access. Global objects are not
// flagged: their keys are checked when an IC misses, and adding a key that can
// collide to a global object, or declaring it as a global lexical binding,
// invalidates what global ICs and optimized code hold for the core name it
// collides with: its property cell, or its global lexical binding. Objects
// that hold such keys when the first script in a dialect other than js-eng is
// compiled are found then, by a walk of the heap, and the map transitions
// that add such keys are retired (see SourceDialectIsRetiredTransition).

// Returns whether adding property |name| to |object| adds a key that can
// collide in some dialect: a custom key, or a dialect's spelling of a core
// name that is core on |object|. Returns false while the JsEngOnly protector
// is intact, for global objects, and with --ignore-dialect-name-collisions.
V8_EXPORT_PRIVATE bool SourceDialectIsCollidableKey(Isolate* isolate,
                                                    Handle<JSReceiver> object,
                                                    Handle<Name> name);

// Returns whether |transition|, the target of a map transition, was retired
// when the first script in a dialect other than js-eng was compiled: it adds
// a key that can collide, and js-eng code made it without checks. Its
// prototype validity cell is then the source_dialect_retired_transition_cell
// root, which is never valid, so stores that check validity cells miss on it.
// Stores that define own properties (object literals, class fields,
// Object.fromEntries, spread), the JSON parser and optimized code check for
// it here or against the root, and go to the runtime, which decides for each
// receiver map whether the key can collide. A store IC that then follows the
// transition replaces the cell. Safe to call from compiler threads.
V8_EXPORT_PRIVATE bool SourceDialectIsRetiredTransition(Isolate* isolate,
                                                        Map transition);

// Records that |object|, which has dictionary properties, now holds a key
// that can collide: flags its dictionary, and gives it a map of its own, so
// that handlers cached for its former map miss.
V8_EXPORT_PRIVATE void SourceDialectNoteCollidableKey(Isolate* isolate,
                                                      Handle<JSObject> object);

// Checks the own keys of |object|, which were defined without
// SourceDialectIsCollidableKey (such as the members of a class), and turns
// it into a flagged dictionary-mode object if one can collide.
V8_EXPORT_PRIVATE void SourceDialectNoteKeys(Isolate* isolate,
                                             Handle<JSObject> object);

// Records that key |name| was added to |global|, as a property or a global
// lexical binding: invalidates the property cells of the core names that it
// can collide with, and the global IC feedback and optimized code that hold
// global lexical bindings of those names.
V8_EXPORT_PRIVATE void SourceDialectNoteGlobalKey(Isolate* isolate,
                                                  Handle<JSGlobalObject> global,
                                                  Handle<Name> name);

// The keys that an access checks for collisions.
enum class SourceDialectAccess {
  // Loads, `in` and stores: keys on the prototype chain, up to the first
  // object that has the property as its own.
  kChain,
  // Own property queries and deletes: keys of the object itself.
  kOwn,
};

// Checks an access to |name| that the calling JavaScript code makes through
// |lookup_start|. Throws a TypeError if a key that the access checks (see
// SourceDialectAccess) collides with |name| in the caller's source dialect.
// Otherwise returns whether an IC can cache the access: false if such a key
// collides in another dialect, since megamorphic stub caches are shared by
// code in every dialect.
V8_EXPORT_PRIVATE Maybe<bool> SourceDialectCheckAccess(
    Isolate* isolate, Handle<Object> lookup_start, Handle<Name> name,
    SourceDialectAccess access = SourceDialectAccess::kChain);

// Checks a load or store of global binding |name| by the calling JavaScript
// code: throws a TypeError if the global object or a global lexical binding
// holds the key that collides with |name| in the caller's source dialect.
// Global ICs are per call site, so there is no other dialect to consider.
V8_EXPORT_PRIVATE Maybe<bool> SourceDialectCheckGlobal(Isolate* isolate,
                                                       Handle<Name> name);

// Returns SourceDialectCallerKey(|receiver|, |key|), after checking the
// access to it with SourceDialectCheckAccess. For builtins that take a key
// and read it, or a property under it.
V8_EXPORT_PRIVATE MaybeHandle<Object> SourceDialectCheckedCallerKey(
    Isolate* isolate, Handle<Object> receiver, Handle<Object> key,
    SourceDialectAccess access);

}  // namespace internal
}  // namespace v8

#endif  // V8_PARSING_SOURCE_DIALECT_VIEW_H_
