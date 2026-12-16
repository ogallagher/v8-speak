#include "src/parsing/source-dialect-view.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "src/base/bits.h"
#include "src/base/functional.h"
#include "src/common/message-template.h"
#include "src/deoptimizer/deoptimizer.h"
#include "src/execution/frames-inl.h"
#include "src/execution/isolate.h"
#include "src/execution/protectors-inl.h"
#include "src/heap/factory-inl.h"
#include "src/heap/factory.h"
#include "src/heap/heap-inl.h"
#include "src/ic/stub-cache.h"
#include "src/numbers/hash-seed-inl.h"
#include "src/objects/cell-inl.h"
#include "src/objects/code-inl.h"
#include "src/objects/contexts-inl.h"
#include "src/objects/descriptor-array-inl.h"
#include "src/objects/dictionary-inl.h"
#include "src/objects/feedback-vector-inl.h"
#include "src/objects/fixed-array-inl.h"
#include "src/objects/hash-table-inl.h"
#include "src/objects/js-array-inl.h"
#include "src/objects/js-function-inl.h"
#include "src/objects/js-objects-inl.h"
#include "src/objects/js-proxy-inl.h"
#include "src/objects/keys.h"
#include "src/objects/lookup-inl.h"
#include "src/objects/map-inl.h"
#include "src/objects/module-inl.h"
#include "src/objects/property-cell-inl.h"
#include "src/objects/prototype-inl.h"
#include "src/objects/scope-info-inl.h"
#include "src/objects/script-inl.h"
#include "src/objects/slots-inl.h"
#include "src/objects/string-inl.h"
#include "src/objects/transitions-inl.h"
#include "src/parsing/parse-info.h"
#include "src/roots/roots-inl.h"

#ifdef V8_ENABLE_MAGLEV
#include "src/maglev/maglev-concurrent-dispatcher.h"
#endif  // V8_ENABLE_MAGLEV

namespace v8 {
namespace internal {

namespace {

// The view tables are kept in the source_dialect_view_tables root, which is
// empty until they are first needed. It then holds two tables per dialect,
// indexed by TableIndex.
//
// Each table is an open-addressed hash map in a FixedArray: entry i is the
// key at 2 * i and the value at 2 * i + 1, probed linearly from the key's
// hash. Keys are internalized strings, compared by identity. An undefined key
// marks a free entry. Strings keep their hash when the GC moves them, and the
// GC updates the table's references, so lookups stay valid.
//
// - The to-key table of dialect D maps D's spelling of a core identifier to
//   its canonical name, and a canonical name that D spells differently to its
//   custom key. It is empty for js-eng.
// - The to-string table of dialect D maps a canonical name that D spells
//   differently to D's spelling, a custom key to its name, and a spelling of
//   D that is not a canonical name to the collision's core identifier index,
//   as a Smi. A custom key that names a core identifier D spells as its
//   canonical name is also a collision.
enum class TableKind { kToKey, kToString };
constexpr int kTableKindCount = 2;

// After the tables, the root's array holds what the tables depend on besides
// V8's own core identifiers (see TablesTag).
constexpr int kDialectCount = static_cast<int>(arraysize(kSourceDialects));
constexpr int kTablesTagIndex = kDialectCount * kTableKindCount;
constexpr int kTablesLength = kTablesTagIndex + 1;

int TableIndex(SourceDialect source_dialect, TableKind kind) {
  return static_cast<int>(source_dialect) * kTableKindCount +
         static_cast<int>(kind);
}

class TableBuilder {
 public:
  void Add(Handle<String> key, Handle<Object> value) {
    DCHECK(key->IsInternalizedString());
    entries_.emplace_back(key, value);
  }

  Handle<FixedArray> Build(Isolate* isolate) {
    Factory* factory = isolate->factory();
    if (entries_.empty()) return factory->empty_fixed_array();
    // At most half full, so probe sequences stay short.
    uint32_t capacity = base::bits::RoundUpToPowerOfTwo32(
        static_cast<uint32_t>(entries_.size()) * 2);
    uint32_t mask = capacity - 1;
    Handle<FixedArray> table =
        factory->NewFixedArray(static_cast<int>(capacity * 2),
                               AllocationType::kOld);
    ReadOnlyRoots roots(isolate);
    for (const auto& [key, value] : entries_) {
      uint32_t entry = key->EnsureHash() & mask;
      while (!table->get(static_cast<int>(entry * 2)).IsUndefined(roots)) {
        DCHECK(table->get(static_cast<int>(entry * 2)) != *key);
        entry = (entry + 1) & mask;
      }
      table->set(static_cast<int>(entry * 2), *key);
      table->set(static_cast<int>(entry * 2 + 1), *value);
    }
    return table;
  }

 private:
  std::vector<std::pair<Handle<String>, Handle<Object>>> entries_;
};

Handle<String> InternalizeSpelling(Isolate* isolate, const char* utf8) {
  return isolate->factory()->InternalizeUtf8String(utf8);
}

Handle<String> NewCustomKey(Isolate* isolate, CoreIdentifierIndex index) {
  const char* name = CoreIdentifierCanonicalName(index);
  size_t length = std::strlen(name);
  std::vector<uint16_t> chars;
  chars.reserve(length + 1);
  chars.push_back(kSourceDialectCustomKeyPrefix);
  for (size_t i = 0; i < length; i++) {
    // Canonical names are ASCII.
    DCHECK_LT(static_cast<uint8_t>(name[i]), 0x80);
    chars.push_back(static_cast<uint8_t>(name[i]));
  }
  return isolate->factory()->InternalizeString(
      base::Vector<const uint16_t>(chars.data(), chars.size()));
}

// Returns the tag of tables built now. A startup snapshot can hold tables
// that were built with another embedder vocabulary, whose indices would be
// wrong, or for another hash seed, which orders the entries.
Smi TablesTag(Isolate* isolate) {
  size_t hash = base::hash_combine(EmbedderVocabularyHash(), HashSeed(isolate));
  return Smi::FromInt(static_cast<int>(hash & 0x3FFFFFFF));
}

Handle<FixedArray> BuildTables(Isolate* isolate) {
  Factory* factory = isolate->factory();
  std::vector<Handle<String>> canonical_names;
  std::vector<Handle<String>> custom_keys;
  const CoreIdentifierIndex count = CoreIdentifierCount();
  canonical_names.reserve(count);
  custom_keys.reserve(count);
  for (CoreIdentifierIndex index = 0; index < count; index++) {
    canonical_names.push_back(
        InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index)));
    custom_keys.push_back(NewCustomKey(isolate, index));
  }

  Handle<FixedArray> tables =
      factory->NewFixedArray(kTablesLength, AllocationType::kOld);
  for (SourceDialect source_dialect : kSourceDialects) {
    TableBuilder to_key;
    TableBuilder to_string;
    for (CoreIdentifierIndex index = 0; index < count; index++) {
      Handle<String> canonical = canonical_names[index];
      Handle<String> custom_key = custom_keys[index];
      if (SourceDialectSpellsAsCanonical(source_dialect, index)) {
        to_string.Add(custom_key, handle(Smi::FromInt(index), isolate));
        continue;
      }
      Handle<String> spelling = InternalizeSpelling(
          isolate, SourceDialectCoreIdentifierSpelling(source_dialect, index));
      to_key.Add(spelling, canonical);
      to_key.Add(canonical, custom_key);
      to_string.Add(canonical, spelling);
      to_string.Add(custom_key, canonical);
      to_string.Add(spelling, handle(Smi::FromInt(index), isolate));
    }
    tables->set(TableIndex(source_dialect, TableKind::kToKey),
                *to_key.Build(isolate));
    tables->set(TableIndex(source_dialect, TableKind::kToString),
                *to_string.Build(isolate));
  }
  tables->set(kTablesTagIndex, TablesTag(isolate));
  return tables;
}

FixedArray EnsureTables(Isolate* isolate) {
  FixedArray tables = isolate->heap()->source_dialect_view_tables();
  if (tables.length() == 0 ||
      tables.get(kTablesTagIndex) != TablesTag(isolate)) {
    HandleScope scope(isolate);
    Handle<FixedArray> built = BuildTables(isolate);
    isolate->heap()->SetSourceDialectViewTables(*built);
    // Its entries come from the tables.
    isolate->heap()->SetSourceDialectKeyCache(
        ReadOnlyRoots(isolate).empty_fixed_array());
    tables = *built;
  }
  return tables;
}

// Looks up the internalized string |key| in |table|. Returns false if it has
// no entry.
bool LookupInTable(Isolate* isolate, FixedArray table, String key,
                   Object* value) {
  DisallowGarbageCollection no_gc;
  DCHECK(key.IsInternalizedString());
  uint32_t capacity = static_cast<uint32_t>(table.length()) / 2;
  if (capacity == 0) return false;
  uint32_t mask = capacity - 1;
  ReadOnlyRoots roots(isolate);
  for (uint32_t entry = key.hash() & mask;; entry = (entry + 1) & mask) {
    Object candidate = table.get(static_cast<int>(entry * 2));
    if (candidate == key) {
      *value = table.get(static_cast<int>(entry * 2 + 1));
      return true;
    }
    if (candidate.IsUndefined(roots)) return false;
  }
}

bool Lookup(Isolate* isolate, SourceDialect source_dialect, TableKind kind,
            Handle<String> key, Object* value) {
  FixedArray table = FixedArray::cast(
      EnsureTables(isolate).get(TableIndex(source_dialect, kind)));
  return LookupInTable(isolate, table, *key, value);
}

bool IsCustomKey(String key) {
  return key.length() > 1 && key.IsTwoByteRepresentation() &&
         key.Get(0) == kSourceDialectCustomKeyPrefix;
}

// Returns the core identifier whose canonical name is |name|.
CoreIdentifierIndex CanonicalNameIndex(Isolate* isolate, Handle<String> name) {
  if (!name->IsOneByteRepresentation()) return kNoCoreIdentifier;
  DisallowGarbageCollection no_gc;
  String::FlatContent content = name->GetFlatContent(no_gc);
  if (!content.IsOneByte()) return kNoCoreIdentifier;
  base::Vector<const uint8_t> chars = content.ToOneByteVector();
  return SourceDialectLookupCoreIdentifier(
      SourceDialect::kJsEng, reinterpret_cast<const char*>(chars.begin()),
      chars.size());
}

// Returns whether |holder| is a builtin object of its native context.
bool IsBuiltinObject(Isolate* isolate, Handle<JSReceiver> holder) {
  Handle<NativeContext> native_context;
  if (!holder->GetCreationContext().ToHandle(&native_context)) {
    native_context = isolate->native_context();
  }
  return SourceDialectIsBuiltinObject(
      native_context->source_dialect_builtin_objects(), *holder);
}

// Returns whether |holder|'s own data property, which |it| found, is one that
// a builtin created before it marked |holder| as its result (see
// SourceDialectNoteResult): one that precedes the marker in the order the
// properties were added. For fast-mode objects, that order is in the map.
bool IsResultProperty(Isolate* isolate, Handle<JSReceiver> holder,
                      LookupIterator* it) {
  if (it->state() != LookupIterator::DATA || !holder->IsJSObject()) {
    return false;
  }
  Object symbol = isolate->heap()->source_dialect_result_symbol();
  if (!symbol.IsSymbol()) return false;
  LookupIterator marker(isolate, holder, handle(Symbol::cast(symbol), isolate),
                        holder, LookupIterator::OWN_SKIP_INTERCEPTOR);
  if (marker.state() != LookupIterator::DATA) return false;
  if (Handle<JSObject>::cast(holder)->HasFastProperties()) {
    Map map = holder->map();
    DescriptorArray descriptors = map.instance_descriptors(isolate);
    InternalIndex property = descriptors.Search(*it->GetName(), map);
    InternalIndex marker_index = descriptors.Search(Symbol::cast(symbol), map);
    return property.is_found() && marker_index.is_found() &&
           property.as_int() < marker_index.as_int();
  }
  return it->property_details().dictionary_index() <
         marker.property_details().dictionary_index();
}

// Returns whether |holder|'s own property |name|, which |it| found, is one
// the engine creates on objects of |holder|'s kind, or on |holder| as a
// builtin's result. The answer depends only on |holder|'s map.
bool IsEngineDefinedByKind(Isolate* isolate, Handle<JSReceiver> holder,
                           Handle<String> name, uint8_t categories,
                           LookupIterator* it) {
  // Native accessors: function name and length, array and string length,
  // error stack.
  if (it->state() == LookupIterator::ACCESSOR &&
      it->GetAccessors()->IsAccessorInfo()) {
    return true;
  }
  // Properties of functions.
  if ((holder->IsJSFunction() || holder->IsJSBoundFunction()) &&
      (categories & kCoreIdentifierFunction)) {
    return true;
  }
  // Data properties the engine creates on instances.
  Factory* factory = isolate->factory();
  if (holder->IsJSError()) {
    // AggregateError instances also get "errors".
    return name->Equals(*factory->message_string()) ||
           name->Equals(*factory->stack_string()) ||
           name->Equals(*factory->cause_string()) ||
           name->Equals(*factory->errors_string());
  }
  if (holder->IsJSRegExp()) return name->Equals(*factory->lastIndex_string());
  if (holder->IsJSArgumentsObject()) {
    return name->Equals(*factory->length_string()) ||
           name->Equals(*factory->callee_string());
  }
  Handle<NativeContext> native_context;
  if (holder->IsJSArray() &&
      holder->GetCreationContext().ToHandle(&native_context)) {
    Map map = holder->map();
    if (map == native_context->regexp_result_map() ||
        map == native_context->regexp_result_with_indices_map()) {
      return name->Equals(*factory->index_string()) ||
             name->Equals(*factory->input_string()) ||
             name->Equals(*factory->groups_string()) ||
             name->Equals(*factory->indices_string());
    }
    // A match's indices array.
    if (map == native_context->regexp_result_indices_map()) {
      return name->Equals(*factory->groups_string());
    }
    // Template objects, which tagged templates receive.
    if (native_context->HasTemplateLiteralObject(JSArray::cast(*holder))) {
      return name->Equals(*factory->raw_string());
    }
  }
  // Proxy.revocable results.
  if (holder->IsJSObject() &&
      holder->GetCreationContext().ToHandle(&native_context) &&
      holder->map() == native_context->proxy_revocable_result_map()) {
    return name->Equals(*factory->proxy_string()) ||
           name->Equals(*factory->revoke_string());
  }
  return IsResultProperty(isolate, holder, it);
}

// Returns whether the embedder marked |holder| as core (see
// SourceDialectMarkCore). The answer depends only on |holder|'s map, or for
// dictionary-mode objects on its properties.
bool IsMarkedCore(Isolate* isolate, Handle<JSReceiver> holder) {
  Object symbol = isolate->heap()->source_dialect_core_symbol();
  if (!symbol.IsSymbol() || !holder->IsJSObject()) return false;
  LookupIterator marker(isolate, holder, handle(Symbol::cast(symbol), isolate),
                        holder, LookupIterator::OWN_SKIP_INTERCEPTOR);
  return marker.state() == LookupIterator::DATA;
}

// Returns whether a receiver's resolution can be cached for its map: the map
// determines its own properties, and changes to its prototype chain
// invalidate the chain's validity cell.
bool IsCacheableReceiver(HeapObject receiver) {
  if (receiver.IsString()) return true;
  // Namespace objects have dictionary properties, but each has a map of its
  // own, and its exports are fixed.
  if (receiver.IsJSModuleNamespace()) return true;
  if (!receiver.IsJSObject() || receiver.IsJSGlobalProxy() ||
      receiver.IsJSGlobalObject()) {
    return false;
  }
  Map map = receiver.map();
  return !map.is_dictionary_map() && !map.has_named_interceptor() &&
         !map.is_access_check_needed();
}

int KeyCacheIndex(Map map, Name key, SourceDialect source_dialect) {
  return static_cast<int>(SourceDialectKeyCacheHash(
      static_cast<uint32_t>(map.ptr()), key.hash(),
      static_cast<uint32_t>(source_dialect)));
}

// Records that |key|, in |source_dialect| code, stands for |result| on
// receivers with |map|, while |validity_cell| is valid.
void AddToKeyCache(Isolate* isolate, Handle<Map> map, Handle<String> key,
                   SourceDialect source_dialect, Handle<Object> validity_cell,
                   Handle<Object> result) {
  Factory* factory = isolate->factory();
  Handle<FixedArray> cache(isolate->heap()->source_dialect_key_cache(),
                           isolate);
  if (cache->length() == 0) {
    cache = factory->NewFixedArray(kSourceDialectKeyCacheEntries,
                                   AllocationType::kOld);
    isolate->heap()->SetSourceDialectKeyCache(*cache);
  }
  Handle<FixedArray> entry = factory->NewFixedArray(
      kSourceDialectKeyCacheEntrySize, AllocationType::kOld);
  entry->set(kSourceDialectKeyCacheMapOffset, *map);
  entry->set(kSourceDialectKeyCacheKeyOffset, *key);
  entry->set(kSourceDialectKeyCacheDialectOffset,
             Smi::FromInt(static_cast<int>(source_dialect)));
  entry->set(kSourceDialectKeyCacheValidityCellOffset, *validity_cell);
  entry->set(kSourceDialectKeyCacheResultOffset, *result);
  cache->set(KeyCacheIndex(*map, *key, source_dialect), *entry, kReleaseStore);
}

// What resolving a written key needs to know about it, independent of the
// receiver.
struct WrittenKey {
  // The key the word stands for where it is a core name: the canonical name,
  // or the custom key of a canonical name that the dialect spells
  // differently.
  Handle<String> core_key;
  // The core identifier's canonical name.
  Handle<String> canonical;
  uint8_t categories;
  // Whether the core identifier is from the embedder's vocabulary.
  bool is_embedder_word;
  CoreIdentifierIndex index;
  // The dialect the word is written in.
  SourceDialect source_dialect;
};

// Returns false if |written| is not a vocabulary word of |source_dialect|.
bool LookupWrittenKey(Isolate* isolate, Handle<String> written,
                      SourceDialect source_dialect, WrittenKey* result) {
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToKey, written, &value)) {
    return false;
  }
  result->core_key = handle(String::cast(value), isolate);
  result->canonical =
      IsCustomKey(*result->core_key) ? written : result->core_key;
  CoreIdentifierIndex index = CanonicalNameIndex(isolate, result->canonical);
  DCHECK_NE(index, kNoCoreIdentifier);
  result->categories = CoreIdentifierCategories(index);
  result->is_embedder_word = IsEmbedderCoreIdentifier(index);
  result->index = index;
  result->source_dialect = source_dialect;
  return true;
}

// Returns whether |key|'s canonical name is a core export of |module|: the name
// of the default export, which the language defines, a language protocol name,
// or an export of a module that the embedder marked as core. Other exports are
// as written.
bool IsCoreExport(Isolate* isolate, Handle<Module> module,
                  const WrittenKey& key) {
  if (key.categories & (kCoreIdentifierModule | kCoreIdentifierProtocol)) {
    return true;
  }
  Handle<String> spelling = InternalizeSpelling(
      isolate,
      SourceDialectCoreIdentifierSpelling(key.source_dialect, key.index));
  return module->IsSourceDialectCoreExport(isolate, key.canonical, spelling);
}

// The most proxies ResolveOnChain follows to their targets. A proxy can be on
// the prototype chain of its own target.
constexpr int kMaxResolvedProxies = 32;

// Resolves |key|, a vocabulary word as written, on the prototype chain from
// |start|: returns its core key if an object on the chain has an
// engine-defined property of its canonical name, and |written| otherwise.
// Sets |*by_map| to false if the result depends on |receiver|'s identity,
// beyond its map and prototype chain.
Handle<String> ResolveOnChain(Isolate* isolate, Handle<JSReceiver> start,
                              Handle<Object> receiver, Handle<String> written,
                              const WrittenKey& key, bool* by_map) {
  Handle<JSReceiver> chain = start;
  for (int proxies = 0; proxies <= kMaxResolvedProxies; proxies++) {
    // A proxy has no properties of its own. A word stands for what it stands
    // for on the proxy's target, where traps that forward to the target find
    // it.
    MaybeHandle<JSReceiver> proxy_target;
    for (PrototypeIterator iter(isolate, chain, kStartAtReceiver);
         !iter.IsAtEnd(); iter.Advance()) {
      Handle<JSReceiver> holder =
          PrototypeIterator::GetCurrent<JSReceiver>(iter);
      if (holder->IsJSProxy()) {
        Object target = JSProxy::cast(*holder).target();
        if (target.IsJSReceiver()) {
          proxy_target = handle(JSReceiver::cast(target), isolate);
        }
        break;
      }
      // The global proxy's properties are on the global object, which comes
      // next.
      if (holder->IsJSGlobalProxy()) continue;
      LookupIterator it(isolate, holder, key.canonical, holder,
                        LookupIterator::OWN_SKIP_INTERCEPTOR);
      if (it.state() != LookupIterator::DATA &&
          it.state() != LookupIterator::ACCESSOR) {
        continue;
      }
      // Module namespace entries are exports, which never change.
      if (holder->IsJSModuleNamespace()) {
        Handle<Module> module(JSModuleNamespace::cast(*holder).module(),
                              isolate);
        if (it.state() == LookupIterator::ACCESSOR &&
            IsCoreExport(isolate, module, key)) {
          return key.core_key;
        }
        continue;
      }
      if (IsEngineDefinedByKind(isolate, holder, key.canonical,
                                key.categories, &it) ||
          IsMarkedCore(isolate, holder)) {
        return key.core_key;
      }
      // The engine does not define embedder words. Besides on marked objects,
      // only the embedder's globals are core, on the global object.
      if (key.is_embedder_word) {
        if (holder->IsJSGlobalObject() &&
            (key.categories & kCoreIdentifierGlobal)) {
          return key.core_key;
        }
        continue;
      }
      // Whether the holder is a builtin object depends on its identity. The
      // receiver's map does not determine that, but its prototypes are fixed
      // while the chain's validity cell is valid.
      if (holder.is_identical_to(receiver)) *by_map = false;
      // The global object also holds user globals, so only builtin global
      // names count there.
      if (IsBuiltinObject(isolate, holder) &&
          (!holder->IsJSGlobalObject() ||
           (key.categories & kCoreIdentifierGlobal))) {
        return key.core_key;
      }
    }
    if (!proxy_target.ToHandle(&chain)) break;
    // The receiver's map does not determine a proxy's target.
    *by_map = false;
  }
  return written;
}

// Resolves |key|, a vocabulary word written as |written| that is not a
// language protocol name, on |receiver|: returns its core key if the engine
// defined a property of its canonical name on |receiver| or its prototype
// chain, and |written| otherwise. Sets |*by_map| to false if the result
// depends on more than |receiver|'s map and prototype chain.
Handle<String> ResolveOnReceiver(Isolate* isolate, Handle<Object> receiver,
                                 Handle<String> written, const WrittenKey& key,
                                 bool* by_map) {
  if (receiver->IsNullOrUndefined(isolate)) {
    *by_map = false;
    return written;
  }
  Handle<JSReceiver> start;
  if (receiver->IsJSReceiver()) {
    start = Handle<JSReceiver>::cast(receiver);
  } else {
    if (receiver->IsString() &&
        key.canonical->Equals(*isolate->factory()->length_string())) {
      return key.core_key;
    }
    // A primitive's properties are on the prototype of its wrapper, which
    // its map does not determine.
    *by_map = false;
    Map root_map =
        receiver->IsSmi()
            ? isolate->native_context()->number_function().initial_map()
            : HeapObject::cast(*receiver).map().GetPrototypeChainRootMap(
                  isolate);
    start = handle(JSReceiver::cast(root_map.prototype()), isolate);
  }
  return ResolveOnChain(isolate, start, receiver, written, key, by_map);
}

// Resolves |written| on |receiver|; see SourceDialectResolveKey. Sets
// |*by_map| to whether the result is the same for every receiver with
// |receiver|'s map and prototype chain.
Handle<String> ResolveWrittenKey(Isolate* isolate, Handle<Object> receiver,
                                 Handle<String> written,
                                 SourceDialect source_dialect, bool* by_map) {
  *by_map = true;
  WrittenKey key;
  if (!LookupWrittenKey(isolate, written, source_dialect, &key)) {
    return written;
  }
  if (key.categories & kCoreIdentifierProtocol) return key.core_key;
  return ResolveOnReceiver(isolate, receiver, written, key, by_map);
}

// Returns whether core identifier |index| is a core name on |receiver| in
// |source_dialect|: a language protocol name, or a property that the engine
// defined on |receiver| or its prototype chain.
bool IsCoreOn(Isolate* isolate, Handle<Object> receiver,
              CoreIdentifierIndex index, SourceDialect source_dialect) {
  WrittenKey key;
  key.canonical =
      InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index));
  key.core_key = key.canonical;
  key.categories = CoreIdentifierCategories(index);
  key.is_embedder_word = IsEmbedderCoreIdentifier(index);
  key.index = index;
  key.source_dialect = source_dialect;
  if (key.categories & kCoreIdentifierProtocol) return true;
  Handle<String> none = isolate->factory()->empty_string();
  bool by_map;
  return !ResolveOnReceiver(isolate, receiver, none, key, &by_map)
              .is_identical_to(none);
}

// Returns the key that collides with core identifier |index| in
// |source_dialect|: the key that the dialect shows as its spelling of it,
// besides the core name itself. That is the custom key where the dialect
// spells it canonically, and the spelling as a plain key otherwise.
Handle<String> CollisionKey(Isolate* isolate, SourceDialect source_dialect,
                            CoreIdentifierIndex index) {
  if (SourceDialectSpellsAsCanonical(source_dialect, index)) {
    return NewCustomKey(isolate, index);
  }
  return InternalizeSpelling(
      isolate, SourceDialectCoreIdentifierSpelling(source_dialect, index));
}

// Returns whether |holder| may hold keys that collide: an object whose
// dictionary is flagged, or a global object.
bool MayHoldCollisionKeys(JSReceiver holder) {
  if constexpr (V8_ENABLE_SWISS_NAME_DICTIONARY_BOOL) {
    return false;
  } else {
    if (holder.IsJSGlobalObject()) return true;
    if (!holder.IsJSObject()) return false;
    JSObject object = JSObject::cast(holder);
    return !object.HasFastProperties() &&
           object.property_dictionary().may_have_dialect_collisions();
  }
}

// Returns whether |holder|, for which MayHoldCollisionKeys is true, has the
// internalized key |key| as its own property.
bool HoldsKey(Isolate* isolate, JSReceiver holder, Handle<String> key) {
  if constexpr (V8_ENABLE_SWISS_NAME_DICTIONARY_BOOL) {
    return false;
  } else {
    if (holder.IsJSGlobalObject()) {
      GlobalDictionary dictionary =
          JSGlobalObject::cast(holder).global_dictionary(kAcquireLoad);
      InternalIndex entry = dictionary.FindEntry(isolate, key);
      // Deleted global properties leave cells that hold the hole.
      return entry.is_found() &&
             !dictionary.CellAt(entry).value().IsTheHole(isolate);
    }
    return JSObject::cast(holder)
        .property_dictionary()
        .FindEntry(isolate, key)
        .is_found();
  }
}

// Returns the string that shows |key| to |source_dialect| code; see
// SourceDialectKeyName. Sets |*collision| to the core identifier the key
// collides with on |receiver|, or kNoCoreIdentifier.
Handle<Object> ShowKey(Isolate* isolate, Handle<Object> receiver,
                       Handle<Object> key, SourceDialect source_dialect,
                       CoreIdentifierIndex* collision) {
  *collision = kNoCoreIdentifier;
  if (!key->IsString()) return key;
  // js-eng shows every key as it is; only custom keys can collide there.
  if (source_dialect == SourceDialect::kJsEng &&
      (Protectors::IsJsEngOnlyIntact(isolate) ||
       !IsCustomKey(String::cast(*key)))) {
    return key;
  }
  Handle<String> string =
      isolate->factory()->InternalizeString(Handle<String>::cast(key));
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToString, string, &value)) {
    return string;
  }
  if (value.IsSmi()) {
    // A key that the dialect would read as its spelling of a core
    // identifier: it collides where that core identifier is a core name, and
    // otherwise shows as it is.
    CoreIdentifierIndex index =
        static_cast<CoreIdentifierIndex>(Smi::ToInt(value));
    if (!v8_flags.ignore_dialect_name_collisions &&
        IsCoreOn(isolate, receiver, index, source_dialect)) {
      *collision = index;
    }
    return string;
  }
  Handle<String> name(String::cast(value), isolate);
  // A custom key shows as its name.
  if (IsCustomKey(*string)) return name;
  // A canonical name that the dialect spells differently shows as its
  // spelling where the spelling stands for it on |receiver|.
  bool by_map;
  Handle<String> resolved =
      ResolveWrittenKey(isolate, receiver, name, source_dialect, &by_map);
  return resolved.is_identical_to(string) ? name : string;
}

// Throws the TypeError for a collision with core identifier |index| in
// |source_dialect|.
void ThrowCollision(Isolate* isolate, SourceDialect source_dialect,
                    CoreIdentifierIndex index) {
  Handle<String> name = InternalizeSpelling(
      isolate, SourceDialectCoreIdentifierSpelling(source_dialect, index));
  isolate->Throw(*isolate->factory()->NewTypeError(
      MessageTemplate::kSourceDialectNameCollision, name));
}

// Gets |constructor|.prototype as class definitions do, if that runs no user
// code: from a data property or a native accessor. Returns false otherwise.
bool GetPrototypeWithoutUserCode(Isolate* isolate,
                                 Handle<JSReceiver> constructor,
                                 Handle<Object>* prototype) {
  LookupIterator it(isolate, constructor,
                    isolate->factory()->prototype_string(), constructor,
                    LookupIterator::PROTOTYPE_CHAIN_SKIP_INTERCEPTOR);
  switch (it.state()) {
    case LookupIterator::DATA:
      *prototype = it.GetDataValue();
      return true;
    case LookupIterator::ACCESSOR:
      if (!it.GetAccessors()->IsAccessorInfo()) return false;
      return Object::GetProperty(&it).ToHandle(prototype);
    default:
      return false;
  }
}

}  // namespace

Handle<FixedArray> SourceDialectNewBuiltinObjects(
    Isolate* isolate, const std::vector<Handle<JSReceiver>>& objects) {
  std::vector<std::pair<int, Handle<JSReceiver>>> entries;
  entries.reserve(objects.size());
  for (Handle<JSReceiver> object : objects) {
    entries.emplace_back(object->GetOrCreateIdentityHash(isolate).value(),
                         object);
  }
  std::sort(entries.begin(), entries.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
  Handle<FixedArray> table = isolate->factory()->NewFixedArray(
      static_cast<int>(entries.size()) * 2, AllocationType::kOld);
  for (size_t i = 0; i < entries.size(); i++) {
    table->set(static_cast<int>(2 * i), Smi::FromInt(entries[i].first));
    table->set(static_cast<int>(2 * i + 1), *entries[i].second);
  }
  return table;
}

bool SourceDialectIsBuiltinObject(Object table, JSReceiver object) {
  if (!table.IsFixedArray()) return false;
  Object hash_object = object.GetIdentityHash();
  if (!hash_object.IsSmi()) return false;
  int hash = Smi::ToInt(hash_object);
  FixedArray entries = FixedArray::cast(table);
  // The first entry whose hash is not less than |hash|.
  int low = 0;
  int high = entries.length() / 2;
  while (low < high) {
    int middle = low + (high - low) / 2;
    if (Smi::ToInt(entries.get(2 * middle)) < hash) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  for (int i = low; i < entries.length() / 2 &&
                    Smi::ToInt(entries.get(2 * i)) == hash;
       i++) {
    if (entries.get(2 * i + 1) == object) return true;
  }
  return false;
}

Handle<Object> SourceDialectResolveKey(Isolate* isolate,
                                       Handle<Object> receiver,
                                       Handle<Object> key,
                                       SourceDialect source_dialect) {
  if (source_dialect == SourceDialect::kJsEng || !key->IsString()) return key;
  Handle<String> written =
      isolate->factory()->InternalizeString(Handle<String>::cast(key));
  bool by_map;
  Handle<String> result =
      ResolveWrittenKey(isolate, receiver, written, source_dialect, &by_map);
  if (by_map && receiver->IsHeapObject() &&
      IsCacheableReceiver(HeapObject::cast(*receiver))) {
    Handle<Map> map(HeapObject::cast(*receiver).map(), isolate);
    AddToKeyCache(isolate, map, written, source_dialect,
                  Map::GetOrCreatePrototypeChainValidityCell(map, isolate),
                  result);
  }
  return result;
}

Handle<String> SourceDialectGlobalName(Isolate* isolate, Handle<String> name,
                                       SourceDialect source_dialect) {
  name = isolate->factory()->InternalizeString(name);
  if (source_dialect == SourceDialect::kJsEng) return name;
  WrittenKey written_key;
  if (!LookupWrittenKey(isolate, name, source_dialect, &written_key) ||
      (written_key.categories & kCoreIdentifierGlobal) == 0) {
    return name;
  }
  return written_key.core_key;
}

Object SourceDialectLookupKeyCache(Isolate* isolate, Map map, String key,
                                   SourceDialect source_dialect) {
  DisallowGarbageCollection no_gc;
  // The main thread replaces the cache and stores entries with release
  // stores; an entry is complete once its slot holds it.
  Object cache_object =
      isolate->roots_table().slot(RootIndex::kSourceDialectKeyCache)
          .Acquire_Load();
  FixedArray cache = FixedArray::cast(cache_object);
  if (cache.length() == 0 || !key.IsInternalizedString()) return Object();
  Object entry_object =
      cache.get(KeyCacheIndex(map, key, source_dialect), kAcquireLoad);
  if (!entry_object.IsFixedArray()) return Object();
  FixedArray entry = FixedArray::cast(entry_object);
  if (entry.get(kSourceDialectKeyCacheMapOffset) != map ||
      entry.get(kSourceDialectKeyCacheKeyOffset) != key ||
      entry.get(kSourceDialectKeyCacheDialectOffset) !=
          Smi::FromInt(static_cast<int>(source_dialect))) {
    return Object();
  }
  Object validity_cell = entry.get(kSourceDialectKeyCacheValidityCellOffset);
  if (validity_cell.IsCell() &&
      Cell::cast(validity_cell).value(kRelaxedLoad) !=
          Smi::FromInt(Map::kPrototypeChainValid)) {
    return Object();
  }
  return entry.get(kSourceDialectKeyCacheResultOffset);
}

Handle<Object> SourceDialectResolveClassKey(Isolate* isolate,
                                           Handle<Object> super_class,
                                           Handle<Object> key,
                                           SourceDialect source_dialect,
                                           bool is_static) {
  if (source_dialect == SourceDialect::kJsEng || !key->IsString()) return key;
  Handle<String> written =
      isolate->factory()->InternalizeString(Handle<String>::cast(key));
  WrittenKey written_key;
  if (!LookupWrittenKey(isolate, written, source_dialect, &written_key)) {
    return written;
  }
  if (written_key.categories & kCoreIdentifierProtocol) {
    return written_key.core_key;
  }
  // The class constructor's own properties are those of functions.
  if (is_static && (written_key.categories & kCoreIdentifierFunction)) {
    return written_key.core_key;
  }
  // The parent of the constructor or of the prototype, as class definitions
  // choose it. Where that is not known without running user code, or the
  // definition will throw, the key is as written.
  Handle<NativeContext> native_context = isolate->native_context();
  Handle<Object> parent;
  if (super_class->IsTheHole(isolate)) {
    parent = is_static ? handle(native_context->function_prototype(), isolate)
                       : handle(native_context->initial_object_prototype(),
                                isolate);
  } else if (super_class->IsNull(isolate)) {
    if (!is_static) return written;
    parent = handle(native_context->function_prototype(), isolate);
  } else if (!super_class->IsConstructor()) {
    return written;
  } else if (is_static) {
    parent = super_class;
  } else if (!GetPrototypeWithoutUserCode(
                 isolate, Handle<JSReceiver>::cast(super_class), &parent)) {
    return written;
  }
  if (!parent->IsJSReceiver()) return written;
  bool by_map;
  return ResolveOnChain(isolate, Handle<JSReceiver>::cast(parent), parent,
                        written, written_key, &by_map);
}

Handle<Object> SourceDialectResolveSuperKey(Isolate* isolate,
                                           Handle<JSReceiver> home_object,
                                           Handle<Object> key,
                                           SourceDialect source_dialect) {
  // Super property lookups start at the home object's prototype. Home
  // objects are ordinary objects, so getting it runs no user code.
  PrototypeIterator iter(isolate, home_object, kStartAtPrototype);
  Handle<Object> lookup_start = PrototypeIterator::GetCurrent(iter);
  return SourceDialectResolveKey(isolate, lookup_start, key, source_dialect);
}

MaybeHandle<Object> SourceDialectKeyName(Isolate* isolate,
                                         Handle<Object> receiver,
                                         Handle<Object> key,
                                         SourceDialect source_dialect) {
  CoreIdentifierIndex collision;
  Handle<Object> name =
      ShowKey(isolate, receiver, key, source_dialect, &collision);
  if (collision != kNoCoreIdentifier) {
    ThrowCollision(isolate, source_dialect, collision);
    return MaybeHandle<Object>();
  }
  return name;
}

Handle<String> SourceDialectToKey(Isolate* isolate,
                                  SourceDialect source_dialect,
                                  Handle<String> string) {
  string = isolate->factory()->InternalizeString(string);
  if (source_dialect == SourceDialect::kJsEng) return string;
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToKey, string, &value)) {
    return string;
  }
  return handle(String::cast(value), isolate);
}

Handle<String> SourceDialectToString(Isolate* isolate,
                                     SourceDialect source_dialect,
                                     Handle<String> key,
                                     CoreIdentifierIndex* collision) {
  *collision = kNoCoreIdentifier;
  key = isolate->factory()->InternalizeString(key);
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToString, key, &value)) {
    return key;
  }
  if (value.IsSmi()) {
    *collision = static_cast<CoreIdentifierIndex>(Smi::ToInt(value));
    // A custom key shows as its name; a plain key as itself.
    if (key->IsTwoByteRepresentation() && key->length() > 1 &&
        key->Get(0) == kSourceDialectCustomKeyPrefix) {
      return InternalizeSpelling(isolate,
                                 CoreIdentifierCanonicalName(*collision));
    }
    return key;
  }
  return handle(String::cast(value), isolate);
}

Handle<String> SourceDialectCustomKey(Isolate* isolate,
                                      CoreIdentifierIndex index) {
  DCHECK_LT(index, CoreIdentifierCount());
  return NewCustomKey(isolate, index);
}

namespace {

// Returns whether |key_object| is a key that can collide on some object: a
// custom key, or a dialect's spelling of a core identifier that is not its
// canonical name. |tables| is EnsureTables(isolate).
bool MayCollideOnSomeObject(Isolate* isolate, FixedArray tables,
                            Object key_object) {
  DisallowGarbageCollection no_gc;
  if (!key_object.IsString()) return false;
  String key = String::cast(key_object);
  if (IsCustomKey(key)) return true;
  if (key.length() > static_cast<int>(kCoreIdentifierMaxLength) ||
      !key.IsInternalizedString()) {
    return false;
  }
  for (SourceDialect source_dialect : kSourceDialects) {
    if (source_dialect == SourceDialect::kJsEng) continue;
    Object value;
    if (LookupInTable(
            isolate,
            FixedArray::cast(
                tables.get(TableIndex(source_dialect, TableKind::kToString))),
            key, &value) &&
        value.IsSmi()) {
      return true;
    }
  }
  return false;
}

// Returns whether |object| has an own key for which MayCollideOnSomeObject
// is true. |fast_maps| caches the answer for maps of fast-mode objects.
bool HasKeyThatMayCollide(Isolate* isolate, FixedArray tables,
                          JSObject object,
                          std::unordered_map<Address, bool>* fast_maps) {
  DisallowGarbageCollection no_gc;
  Map map = object.map();
  if (!map.is_dictionary_map()) {
    auto cached = fast_maps->find(map.ptr());
    if (cached != fast_maps->end()) return cached->second;
    bool result = false;
    DescriptorArray descriptors = map.instance_descriptors(kRelaxedLoad);
    for (InternalIndex i : map.IterateOwnDescriptors()) {
      if (MayCollideOnSomeObject(isolate, tables, descriptors.GetKey(i))) {
        result = true;
        break;
      }
    }
    fast_maps->emplace(map.ptr(), result);
    return result;
  }
  if constexpr (V8_ENABLE_SWISS_NAME_DICTIONARY_BOOL) {
    return false;
  } else {
    NameDictionary dictionary = object.property_dictionary();
    ReadOnlyRoots roots(isolate);
    for (InternalIndex i : dictionary.IterateEntries()) {
      Object key;
      if (dictionary.ToKey(roots, i, &key) &&
          MayCollideOnSomeObject(isolate, tables, key)) {
        return true;
      }
    }
    return false;
  }
}

// Returns the cell that retired transitions hold as their prototype validity
// cell (see SourceDialectIsRetiredTransition), allocating it on first use.
// Its value is never valid.
Handle<Cell> EnsureRetiredTransitionCell(Isolate* isolate) {
  Object cell = isolate->heap()->source_dialect_retired_transition_cell();
  if (cell.IsCell()) return handle(Cell::cast(cell), isolate);
  Handle<Cell> created =
      isolate->factory()->NewCell(Smi::FromInt(Map::kPrototypeChainInvalid));
  isolate->heap()->SetSourceDialectRetiredTransitionCell(*created);
  return created;
}

// Deoptimizes all optimized code, after finishing the concurrent compilation
// jobs that may have read the state that changed: Turbofan's are dropped, and
// Maglev's are installed first, so that they are deoptimized too.
void DeoptimizeAllCode(Isolate* isolate) {
#ifdef V8_ENABLE_MAGLEV
  if (isolate->maglev_concurrent_dispatcher()->is_enabled()) {
    isolate->maglev_concurrent_dispatcher()->AwaitCompileJobs();
    isolate->maglev_concurrent_dispatcher()->FinalizeFinishedJobs();
  }
#endif  // V8_ENABLE_MAGLEV
  Deoptimizer::DeoptimizeAll(isolate);
}

// Finds the objects that hold keys that can collide when the JsEngOnly
// protector is invalidated, which were added without checks, and treats them
// as if they were added now: flags the objects that hold them, retires the
// map transitions that add them (which ICs, generic stores, the JSON parser
// and optimized code would otherwise follow; see
// SourceDialectIsRetiredTransition), and invalidates what global ICs and
// optimized code hold for global core names that they collide with.
void NoteExistingCollidableKeys(Isolate* isolate) {
  if (v8_flags.ignore_dialect_name_collisions) return;
  HandleScope scope(isolate);
  FixedArray tables = EnsureTables(isolate);
  std::vector<Handle<JSObject>> objects;
  std::vector<Handle<Map>> transitions;
  std::vector<Handle<JSGlobalObject>> globals;
  {
    std::unordered_map<Address, bool> fast_maps;
    HeapObjectIterator iterator(isolate->heap());
    for (HeapObject object = iterator.Next(); !object.is_null();
         object = iterator.Next()) {
      if (object.IsMap()) {
        // A transition that adds a key that may collide. Whether it can
        // collide depends on the receiver, so it is retired rather than
        // deprecated: objects that hold the key where it cannot collide keep
        // their maps.
        Map map = Map::cast(object);
        if (!map.is_dictionary_map() && !map.is_deprecated() &&
            !map.is_prototype_map() && map.NumberOfOwnDescriptors() > 0 &&
            map.GetBackPointer().IsMap() &&
            InstanceTypeChecker::IsJSObject(map.instance_type()) &&
            MayCollideOnSomeObject(
                isolate, tables,
                map.instance_descriptors(kRelaxedLoad)
                    .GetKey(map.LastAdded()))) {
          transitions.push_back(handle(map, isolate));
        }
        continue;
      }
      if (!object.IsJSObject() || object.IsJSGlobalProxy()) continue;
      if (object.IsJSGlobalObject()) {
        globals.push_back(handle(JSGlobalObject::cast(object), isolate));
        continue;
      }
      // Listing the keys of these would call into the embedder.
      Map object_map = object.map();
      if (object_map.has_named_interceptor() ||
          object_map.is_access_check_needed()) {
        continue;
      }
      if (HasKeyThatMayCollide(isolate, tables, JSObject::cast(object),
                               &fast_maps)) {
        objects.push_back(handle(JSObject::cast(object), isolate));
      }
    }
  }

  bool changed = false;
  for (Handle<JSObject> object : objects) {
    SourceDialectNoteKeys(isolate, object);
    changed |= MayHoldCollisionKeys(*object);
  }
  if (!transitions.empty()) {
    // Stores that follow the transitions miss, and the next store of the key
    // adds it through the runtime, which checks it.
    Handle<Cell> retired = EnsureRetiredTransitionCell(isolate);
    for (Handle<Map> map : transitions) {
      map->set_prototype_validity_cell(*retired, kRelaxedStore);
    }
    changed = true;
  }
  for (Handle<JSGlobalObject> global : globals) {
    std::vector<Handle<String>> keys;
    {
      DisallowGarbageCollection no_gc;
      GlobalDictionary dictionary = global->global_dictionary(kAcquireLoad);
      ReadOnlyRoots roots(isolate);
      for (InternalIndex i : dictionary.IterateEntries()) {
        Object key;
        if (dictionary.ToKey(roots, i, &key) &&
            MayCollideOnSomeObject(isolate, tables, key)) {
          keys.push_back(handle(String::cast(key), isolate));
        }
      }
      ScriptContextTable script_contexts =
          global->native_context().script_context_table();
      for (int i = 0; i < script_contexts.used(kAcquireLoad); i++) {
        ScopeInfo scope_info =
            script_contexts.get_context(i, kAcquireLoad).scope_info();
        for (auto it : ScopeInfo::IterateLocalNames(&scope_info, no_gc)) {
          if (MayCollideOnSomeObject(isolate, tables, it->name())) {
            keys.push_back(handle(it->name(), isolate));
          }
        }
      }
    }
    for (Handle<String> key : keys) {
      SourceDialectNoteGlobalKey(isolate, global, key);
      changed = true;
    }
  }
  if (!changed) return;
  // Optimized code may inline map transitions and literal boilerplates that
  // add keys that can collide, and megamorphic stub caches may hold handlers
  // for them.
  DeoptimizeAllCode(isolate);
  isolate->load_stub_cache()->Clear();
  isolate->store_stub_cache()->Clear();
}

}  // namespace

void SourceDialectNoteScript(Isolate* isolate, Script script) {
  if (Protectors::IsJsEngOnlyIntact(isolate) &&
      ScriptSourceDialect(script) != SourceDialect::kJsEng) {
    Protectors::InvalidateJsEngOnly(isolate);
    NoteExistingCollidableKeys(isolate);
  }
}

SourceDialect SourceDialectOfCaller(Isolate* isolate) {
  if (Protectors::IsJsEngOnlyIntact(isolate)) return SourceDialect::kJsEng;
  DebuggableStackFrameIterator it(isolate);
  if (it.done() || !it.is_javascript()) return SourceDialect::kJsEng;
  FrameSummary summary = it.GetTopValidFrame();
  Object script = *summary.script();
  if (!script.IsScript() || !Script::cast(script).IsUserJavaScript()) {
    return SourceDialect::kJsEng;
  }
  return ScriptSourceDialect(Script::cast(script));
}

Handle<Object> SourceDialectCallerKey(Isolate* isolate,
                                      Handle<Object> receiver,
                                      Handle<Object> key) {
  if (!key->IsString()) return key;
  return SourceDialectResolveKey(isolate, receiver, key,
                                 SourceDialectOfCaller(isolate));
}

MaybeHandle<FixedArray> SourceDialectKeyNames(Isolate* isolate,
                                              Handle<Object> receiver,
                                              Handle<FixedArray> keys,
                                              SourceDialect source_dialect) {
  if (source_dialect == SourceDialect::kJsEng &&
      Protectors::IsJsEngOnlyIntact(isolate)) {
    return keys;
  }
  Handle<FixedArray> names = keys;
  for (int i = 0; i < keys->length(); i++) {
    Handle<Object> key(keys->get(i), isolate);
    Handle<Object> name;
    ASSIGN_RETURN_ON_EXCEPTION(
        isolate, name,
        SourceDialectKeyName(isolate, receiver, key, source_dialect),
        FixedArray);
    if (*name == *key) continue;
    if (names.is_identical_to(keys)) {
      names = isolate->factory()->CopyFixedArray(keys);
    }
    names->set(i, *name);
  }
  return names;
}

Handle<Object> SourceDialectFunctionName(Isolate* isolate,
                                         Handle<JSFunction> function,
                                         Handle<Object> name) {
  if (!name->IsString()) return name;
  // Check the function first: finding the caller walks the stack.
  if (function->shared().IsUserJavaScript()) {
    // The embedder's own functions have canonical names where it writes them in
    // js-eng.
    Script script = Script::cast(function->shared().script());
    if (!script.origin_options().IsEmbedderCore() ||
        ScriptSourceDialect(script) != SourceDialect::kJsEng) {
      return name;
    }
  }
  SourceDialect source_dialect = SourceDialectOfCaller(isolate);
  if (source_dialect == SourceDialect::kJsEng) return name;
  Handle<String> string =
      isolate->factory()->InternalizeString(Handle<String>::cast(name));
  // Names other than canonical ones show as they are. Custom keys and dialect
  // spellings, which builtins never have as names, map to collisions.
  Object spelling;
  if (IsCustomKey(*string) ||
      !Lookup(isolate, source_dialect, TableKind::kToString, string,
              &spelling) ||
      !spelling.IsString()) {
    return name;
  }
  return handle(String::cast(spelling), isolate);
}

SourceDialect SourceDialectOfFunction(Isolate* isolate,
                                      Handle<Object> function) {
  if (Protectors::IsJsEngOnlyIntact(isolate)) return SourceDialect::kJsEng;
  Object object = *function;
  while (object.IsJSBoundFunction()) {
    object = JSBoundFunction::cast(object).bound_target_function();
  }
  if (!object.IsJSFunction()) return SourceDialect::kJsEng;
  SharedFunctionInfo shared = JSFunction::cast(object).shared();
  Object script = shared.script();
  if (!script.IsScript() || !shared.IsUserJavaScript()) {
    return SourceDialect::kJsEng;
  }
  return ScriptSourceDialect(Script::cast(script));
}

Handle<Object> SourceDialectCallbackKey(Isolate* isolate,
                                        Handle<Object> callback,
                                        Handle<Object> holder,
                                        Handle<Object> key) {
  if (!key->IsString()) return key;
  // Callbacks receive keys without collision checks: they do not read them
  // as core names.
  CoreIdentifierIndex collision;
  return ShowKey(isolate, holder, key,
                 SourceDialectOfFunction(isolate, callback), &collision);
}

Handle<FixedArray> SourceDialectCallbackKeys(Isolate* isolate,
                                             Handle<Object> callback,
                                             Handle<Object> holder,
                                             Handle<FixedArray> keys) {
  SourceDialect source_dialect = SourceDialectOfFunction(isolate, callback);
  if (source_dialect == SourceDialect::kJsEng) return keys;
  Handle<FixedArray> result = keys;
  for (int i = 0; i < keys->length(); i++) {
    Handle<Object> key(keys->get(i), isolate);
    Handle<Object> resolved =
        SourceDialectResolveKey(isolate, holder, key, source_dialect);
    if (*resolved == *key) continue;
    if (result.is_identical_to(keys)) {
      result = isolate->factory()->CopyFixedArray(keys);
    }
    result->set(i, *resolved);
  }
  return result;
}

Handle<String> SourceDialectOptionKey(Isolate* isolate,
                                      Handle<Object> options,
                                      Handle<String> canonical) {
  SourceDialect source_dialect = SourceDialectOfCaller(isolate);
  if (source_dialect == SourceDialect::kJsEng) return canonical;
  CoreIdentifierIndex collision;
  Handle<String> spelling =
      SourceDialectToString(isolate, source_dialect, canonical, &collision);
  return Handle<String>::cast(
      SourceDialectResolveKey(isolate, options, spelling, source_dialect));
}

Handle<String> SourceDialectImportName(Isolate* isolate,
                                       Handle<Module> requested_module,
                                       Handle<String> name,
                                       SourceDialect source_dialect) {
  if (source_dialect == SourceDialect::kJsEng) return name;
  name = isolate->factory()->InternalizeString(name);
  WrittenKey key;
  if (!LookupWrittenKey(isolate, name, source_dialect, &key)) return name;
  // The parser converted these, wherever they are imported from (see
  // Parser::kModuleExportNameCategories).
  if (key.categories & (kCoreIdentifierModule | kCoreIdentifierProtocol)) {
    return name;
  }
  return IsCoreExport(isolate, requested_module, key) ? key.core_key : name;
}

Handle<String> SourceDialectWrapperParameter(Isolate* isolate,
                                             Handle<String> name,
                                             SourceDialect source_dialect) {
  if (source_dialect == SourceDialect::kJsEng) return name;
  CoreIdentifierIndex index =
      CanonicalNameIndex(isolate, String::Flatten(isolate, name));
  if (index == kNoCoreIdentifier ||
      (CoreIdentifierCategories(index) & kCoreIdentifierWrapperParameter) ==
          0) {
    return name;
  }
  return InternalizeSpelling(
      isolate, SourceDialectCoreIdentifierSpelling(source_dialect, index));
}

namespace {

// Returns the source dialect of the code that called the embedder's API: that
// of the topmost frame of JavaScript that is not the embedder's own. Returns
// js-eng without such a frame.
SourceDialect SourceDialectOfEmbedderCaller(Isolate* isolate) {
  if (Protectors::IsJsEngOnlyIntact(isolate)) return SourceDialect::kJsEng;
  for (DebuggableStackFrameIterator it(isolate); !it.done(); it.Advance()) {
    if (!it.is_javascript()) return SourceDialect::kJsEng;
    // The last summary is the topmost function: optimized frames have one for
    // each inlined function.
    std::vector<FrameSummary> summaries;
    it.frame()->Summarize(&summaries);
    for (auto summary = summaries.rbegin(); summary != summaries.rend();
         ++summary) {
      Object object = *summary->script();
      if (!object.IsScript()) continue;
      Script script = Script::cast(object);
      if (!script.IsUserJavaScript() ||
          script.origin_options().IsEmbedderCore()) {
        continue;
      }
      return ScriptSourceDialect(script);
    }
  }
  return SourceDialect::kJsEng;
}

// What SourceDialectEmbedderOptions does with a key of the options object.
enum class OptionKeyAction {
  kKeep,
  // Takes the canonical name of the core identifier it spells.
  kCanonicalize,
  kDrop,
};

// Returns what to do with |key|, a string key that |options| has or inherits,
// for a caller in |source_dialect|. Sets |*index| for kCanonicalize.
OptionKeyAction ActionForOptionKey(Isolate* isolate, Handle<Object> options,
                                   Handle<String> key,
                                   SourceDialect source_dialect,
                                   CoreIdentifierIndex* index) {
  key = isolate->factory()->InternalizeString(key);
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToString, key, &value)) {
    return OptionKeyAction::kKeep;
  }
  // A custom name of some dialect. js-eng code has no use for it, and listing
  // it there can throw.
  if (IsCustomKey(*key)) return OptionKeyAction::kDrop;
  const bool is_spelling = value.IsSmi();
  *index = is_spelling
               ? static_cast<CoreIdentifierIndex>(Smi::ToInt(value))
               : CanonicalNameIndex(isolate, key);
  if (IsCoreOn(isolate, options, *index, source_dialect)) {
    return OptionKeyAction::kKeep;
  }
  return is_spelling ? OptionKeyAction::kCanonicalize : OptionKeyAction::kDrop;
}

}  // namespace

MaybeHandle<JSReceiver> SourceDialectEmbedderOptions(
    Isolate* isolate, Handle<JSReceiver> options) {
  const SourceDialect source_dialect = SourceDialectOfEmbedderCaller(isolate);
  if (source_dialect == SourceDialect::kJsEng) return options;

  struct Property {
    Handle<Object> key;
    Handle<Object> result_key;
    bool is_own;
  };
  std::vector<Property> properties;
  std::unordered_set<CoreIdentifierIndex> canonicalized;
  bool changed = false;

  Handle<FixedArray> own_keys;
  ASSIGN_RETURN_ON_EXCEPTION(
      isolate, own_keys,
      KeyAccumulator::GetKeys(isolate, options, KeyCollectionMode::kOwnOnly,
                              ALL_PROPERTIES,
                              GetKeysConversion::kConvertToString),
      JSReceiver);
  for (int i = 0; i < own_keys->length(); i++) {
    Handle<Object> key(own_keys->get(i), isolate);
    Handle<Object> result_key = key;
    if (key->IsString()) {
      CoreIdentifierIndex index;
      switch (ActionForOptionKey(isolate, options, Handle<String>::cast(key),
                                 source_dialect, &index)) {
        case OptionKeyAction::kKeep:
          break;
        case OptionKeyAction::kCanonicalize:
          changed = true;
          canonicalized.insert(index);
          result_key =
              InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index));
          break;
        case OptionKeyAction::kDrop:
          changed = true;
          continue;
      }
    }
    properties.push_back({key, result_key, true});
  }

  // The spellings that the object inherits from objects other than builtins.
  PrototypeIterator iter(isolate, options, kStartAtReceiver);
  while (true) {
    if (!iter.AdvanceFollowingProxies()) return MaybeHandle<JSReceiver>();
    if (iter.IsAtEnd()) break;
    Handle<JSReceiver> holder = PrototypeIterator::GetCurrent<JSReceiver>(iter);
    if (!IsBuiltinObject(isolate, holder)) {
      Handle<FixedArray> keys;
      ASSIGN_RETURN_ON_EXCEPTION(
          isolate, keys,
          KeyAccumulator::GetKeys(isolate, holder, KeyCollectionMode::kOwnOnly,
                                  SKIP_SYMBOLS,
                                  GetKeysConversion::kConvertToString),
          JSReceiver);
      for (int i = 0; i < keys->length(); i++) {
        Handle<String> key(String::cast(keys->get(i)), isolate);
        CoreIdentifierIndex index;
        if (ActionForOptionKey(isolate, options, key, source_dialect, &index) !=
                OptionKeyAction::kCanonicalize ||
            !canonicalized.insert(index).second) {
          continue;
        }
        changed = true;
        properties.push_back(
            {key,
             InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index)),
             false});
      }
    }
  }
  if (!changed) return options;

  Handle<HeapObject> prototype;
  ASSIGN_RETURN_ON_EXCEPTION(isolate, prototype,
                             JSReceiver::GetPrototype(isolate, options),
                             JSReceiver);
  Handle<JSObject> result;
  ASSIGN_RETURN_ON_EXCEPTION(isolate, result,
                             JSObject::ObjectCreate(isolate, prototype),
                             JSReceiver);
  for (const Property& property : properties) {
    PropertyKey key(isolate, property.key);
    PropertyAttributes attributes = DONT_ENUM;
    if (property.is_own) {
      LookupIterator own(isolate, options, key, options, LookupIterator::OWN);
      Maybe<PropertyAttributes> maybe = JSReceiver::GetPropertyAttributes(&own);
      MAYBE_RETURN(maybe, MaybeHandle<JSReceiver>());
      // A getter deleted it.
      if (maybe.FromJust() == ABSENT) continue;
      attributes =
          static_cast<PropertyAttributes>(maybe.FromJust() & DONT_ENUM);
    }
    LookupIterator it(isolate, options, key, options);
    Handle<Object> value;
    ASSIGN_RETURN_ON_EXCEPTION(isolate, value, Object::GetProperty(&it),
                               JSReceiver);
    LookupIterator target(isolate, result,
                          PropertyKey(isolate, property.result_key), result,
                          LookupIterator::OWN);
    RETURN_ON_EXCEPTION(isolate,
                        JSObject::DefineOwnPropertyIgnoreAttributes(
                            &target, value, attributes),
                        JSReceiver);
  }
  return result;
}

Handle<String> SourceDialectPlainKey(Isolate* isolate, Handle<String> key) {
  if (!IsCustomKey(*key)) return key;
  // The rest of a custom key is a canonical name, in ASCII.
  std::vector<uint8_t> chars;
  chars.reserve(key->length() - 1);
  for (int i = 1; i < key->length(); i++) {
    chars.push_back(static_cast<uint8_t>(key->Get(i)));
  }
  return isolate->factory()->InternalizeString(
      base::Vector<const uint8_t>(chars.data(), chars.size()));
}

bool SourceDialectIsCollidableKey(Isolate* isolate, Handle<JSReceiver> object,
                                  Handle<Name> name) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate) || !name->IsString() ||
      !object->IsJSObject() || object->IsJSGlobalObject()) {
    return false;
  }
  Handle<String> key = Handle<String>::cast(name);
  if (IsCustomKey(*key)) return true;
  if (key->length() > static_cast<int>(kCoreIdentifierMaxLength) ||
      !key->IsInternalizedString()) {
    return false;
  }
  for (SourceDialect source_dialect : kSourceDialects) {
    if (source_dialect == SourceDialect::kJsEng) continue;
    Object value;
    // The to-string table maps the dialect's spellings that are not
    // canonical names to their core identifiers.
    if (Lookup(isolate, source_dialect, TableKind::kToString, key, &value) &&
        value.IsSmi() &&
        IsCoreOn(isolate, object,
                 static_cast<CoreIdentifierIndex>(Smi::ToInt(value)),
                 source_dialect)) {
      return true;
    }
  }
  return false;
}

void SourceDialectNoteCollidableKey(Isolate* isolate,
                                    Handle<JSObject> object) {
  if constexpr (V8_ENABLE_SWISS_NAME_DICTIONARY_BOOL) {
    return;
  } else {
    DCHECK(!object->HasFastProperties());
    object->property_dictionary().set_may_have_dialect_collisions(true);
    // Handlers cached for the object's map load from its dictionary without
    // checking the flag.
    Handle<Map> old_map(object->map(), isolate);
    if (old_map->is_prototype_map()) {
      JSObject::InvalidatePrototypeChains(*old_map);
    }
    Handle<Map> new_map =
        Map::Copy(isolate, old_map, "SourceDialectCollidableKey");
    JSObject::MigrateToMap(isolate, object, new_map);
  }
}

void SourceDialectNoteKeys(Isolate* isolate, Handle<JSObject> object) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate) || object->IsJSGlobalObject()) {
    return;
  }
  Handle<FixedArray> keys;
  if (!KeyAccumulator::GetKeys(isolate, object, KeyCollectionMode::kOwnOnly,
                               SKIP_SYMBOLS, GetKeysConversion::kKeepNumbers)
           .ToHandle(&keys)) {
    isolate->clear_pending_exception();
    return;
  }
  bool collidable = false;
  for (int i = 0; i < keys->length() && !collidable; i++) {
    Object key = keys->get(i);
    if (!key.IsString()) continue;
    collidable = SourceDialectIsCollidableKey(
        isolate, object, handle(String::cast(key), isolate));
  }
  if (!collidable) return;
  if (object->HasFastProperties()) {
    JSObject::NormalizeProperties(isolate, object, KEEP_INOBJECT_PROPERTIES, 0,
                                  "SourceDialectCollidableKey");
  }
  SourceDialectNoteCollidableKey(isolate, object);
}

Maybe<bool> SourceDialectCheckAccess(Isolate* isolate,
                                     Handle<Object> lookup_start,
                                     Handle<Name> name,
                                     SourceDialectAccess access) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate) || !name->IsString() ||
      lookup_start->IsNullOrUndefined(isolate)) {
    return Just(true);
  }
  CoreIdentifierIndex index =
      CanonicalNameIndex(isolate, Handle<String>::cast(name));
  if (index == kNoCoreIdentifier) return Just(true);

  Handle<JSReceiver> start;
  if (lookup_start->IsJSReceiver()) {
    start = Handle<JSReceiver>::cast(lookup_start);
  } else {
    // Primitives have no own properties.
    if (access == SourceDialectAccess::kOwn) return Just(true);
    Map root_map =
        lookup_start->IsSmi()
            ? isolate->native_context()->number_function().initial_map()
            : HeapObject::cast(*lookup_start)
                  .map()
                  .GetPrototypeChainRootMap(isolate);
    start = handle(JSReceiver::cast(root_map.prototype()), isolate);
  }

  // The objects whose keys the access checks: on the prototype chain, up to
  // the first object that has |name| as its own property, or the object
  // itself. Of those, the ones that may hold keys that collide.
  {
    DisallowGarbageCollection no_gc;
    bool any = false;
    for (PrototypeIterator iter(isolate, *start, kStartAtReceiver);
         !iter.IsAtEnd(); iter.Advance()) {
      JSReceiver holder = iter.GetCurrent<JSReceiver>();
      if (holder.IsJSProxy()) break;
      if (MayHoldCollisionKeys(holder)) {
        any = true;
        break;
      }
      if (access == SourceDialectAccess::kOwn && !holder.IsJSGlobalProxy()) {
        break;
      }
    }
    if (!any) return Just(true);
  }
  std::vector<Handle<JSReceiver>> holders;
  for (PrototypeIterator iter(isolate, start, kStartAtReceiver);
       !iter.IsAtEnd(); iter.Advance()) {
    Handle<JSReceiver> holder = PrototypeIterator::GetCurrent<JSReceiver>(iter);
    if (holder->IsJSProxy()) break;
    // The global proxy's properties are on the global object, which comes
    // next.
    if (holder->IsJSGlobalProxy()) continue;
    if (MayHoldCollisionKeys(*holder)) holders.push_back(holder);
    if (access == SourceDialectAccess::kOwn) break;
    LookupIterator it(isolate, holder, name, holder,
                      LookupIterator::OWN_SKIP_INTERCEPTOR);
    if (it.state() == LookupIterator::DATA ||
        it.state() == LookupIterator::ACCESSOR) {
      break;
    }
  }
  if (holders.empty()) return Just(true);

  SourceDialect reader = SourceDialectOfCaller(isolate);
  Handle<String> reader_key = CollisionKey(isolate, reader, index);
  bool found = false;
  bool collides = false;
  for (SourceDialect source_dialect : kSourceDialects) {
    Handle<String> key = CollisionKey(isolate, source_dialect, index);
    for (Handle<JSReceiver> holder : holders) {
      if (HoldsKey(isolate, *holder, key)) {
        found = true;
        if (*key == *reader_key) collides = true;
      }
    }
  }
  if (!found || !IsCoreOn(isolate, lookup_start, index, reader)) {
    return Just(true);
  }
  if (!collides) return Just(false);
  ThrowCollision(isolate, reader, index);
  return Nothing<bool>();
}

namespace {

// Returns whether the global object of the current native context, or a
// global lexical binding, holds the internalized key |key|.
bool HoldsGlobalKey(Isolate* isolate, Handle<String> key) {
  Handle<JSGlobalObject> global = isolate->global_object();
  Handle<ScriptContextTable> script_contexts(
      global->native_context().script_context_table(), isolate);
  VariableLookupResult lookup_result;
  if (script_contexts->Lookup(key, &lookup_result)) return true;
  return HoldsKey(isolate, *global, key);
}

}  // namespace

Maybe<bool> SourceDialectCheckGlobal(Isolate* isolate, Handle<Name> name) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate) || !name->IsString()) {
    return Just(true);
  }
  CoreIdentifierIndex index =
      CanonicalNameIndex(isolate, Handle<String>::cast(name));
  // Dialect code reads only builtin global names as core names in binding
  // positions; it reads other words as written.
  if (index == kNoCoreIdentifier ||
      (CoreIdentifierCategories(index) & kCoreIdentifierGlobal) == 0) {
    return Just(true);
  }
  SourceDialect reader = SourceDialectOfCaller(isolate);
  if (!HoldsGlobalKey(isolate, CollisionKey(isolate, reader, index))) {
    return Just(true);
  }
  ThrowCollision(isolate, reader, index);
  return Nothing<bool>();
}

namespace {

// Calls |visit| with each core identifier that the internalized key |key|
// can collide with: the core identifier of a custom key, and those that a
// dialect spells as |key| where it is not their canonical name.
template <typename Visitor>
void ForEachCollidingCoreIdentifier(Isolate* isolate, Handle<String> key,
                                    Visitor visit) {
  if (IsCustomKey(*key)) {
    CoreIdentifierIndex index =
        CanonicalNameIndex(isolate, SourceDialectPlainKey(isolate, key));
    if (index != kNoCoreIdentifier) visit(index);
    return;
  }
  if (key->length() > static_cast<int>(kCoreIdentifierMaxLength)) return;
  for (SourceDialect source_dialect : kSourceDialects) {
    if (source_dialect == SourceDialect::kJsEng) continue;
    Object value;
    if (Lookup(isolate, source_dialect, TableKind::kToString, key, &value) &&
        value.IsSmi()) {
      visit(static_cast<CoreIdentifierIndex>(Smi::ToInt(value)));
    }
  }
}

// Resets the global IC feedback that holds the global lexical binding of
// |name| in |global|'s native context, if there is one: global ICs cache its
// slot, which nothing else invalidates, since lexical bindings cannot be
// deleted. Deoptimizes optimized code, which may hold the slot or its value,
// if any feedback held it. Feedback of other native contexts that holds the
// same slot indices is reset too, which only costs it a miss.
void InvalidateGlobalLexicalBinding(Isolate* isolate,
                                    Handle<JSGlobalObject> global,
                                    Handle<String> name) {
  Handle<ScriptContextTable> script_contexts(
      global->native_context().script_context_table(), isolate);
  VariableLookupResult lookup_result;
  if (!script_contexts->Lookup(name, &lookup_result)) return;
  std::vector<std::pair<Handle<FeedbackVector>, FeedbackSlot>> slots;
  {
    HeapObjectIterator iterator(isolate->heap());
    for (HeapObject object = iterator.Next(); !object.is_null();
         object = iterator.Next()) {
      if (!object.IsFeedbackVector()) continue;
      FeedbackVector vector = FeedbackVector::cast(object);
      FeedbackMetadataIterator slot_iterator(vector.metadata());
      while (slot_iterator.HasNext()) {
        FeedbackSlot slot = slot_iterator.Next();
        if (!IsGlobalICKind(slot_iterator.kind())) continue;
        // See FeedbackNexus::ConfigureLexicalVarMode.
        MaybeObject feedback = vector.Get(slot);
        if (!feedback->IsSmi()) continue;
        int config = feedback->ToSmi().value();
        if (static_cast<int>(FeedbackNexus::ContextIndexBits::decode(
                config)) == lookup_result.context_index &&
            static_cast<int>(FeedbackNexus::SlotIndexBits::decode(config)) ==
                lookup_result.slot_index) {
          slots.emplace_back(handle(vector, isolate), slot);
        }
      }
    }
  }
  if (slots.empty()) return;
  for (const auto& [vector, slot] : slots) {
    FeedbackNexus(vector, slot).ConfigureUninitialized();
  }
  DeoptimizeAllCode(isolate);
}

}  // namespace

void SourceDialectNoteGlobalKey(Isolate* isolate,
                                Handle<JSGlobalObject> global,
                                Handle<Name> name) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate) || !name->IsString()) {
    return;
  }
  Handle<String> key =
      isolate->factory()->InternalizeString(Handle<String>::cast(name));
  ForEachCollidingCoreIdentifier(
      isolate, key, [&](CoreIdentifierIndex index) {
        // Global ICs and optimized code that hold the cell or the global
        // lexical binding of the core name miss or deoptimize, and the next
        // access checks the key.
        Handle<String> canonical =
            InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index));
        JSGlobalObject::InvalidatePropertyCell(global, canonical);
        InvalidateGlobalLexicalBinding(isolate, global, canonical);
      });
}

bool SourceDialectIsRetiredTransition(Isolate* isolate, Map transition) {
  // The main thread stores the cell with a release store.
  Object cell =
      isolate->roots_table()
          .slot(RootIndex::kSourceDialectRetiredTransitionCell)
          .Acquire_Load();
  return cell.IsCell() && transition.prototype_validity_cell(kRelaxedLoad) == cell;
}

Handle<Name> SourceDialectMemberFunctionName(Isolate* isolate,
                                             Handle<JSFunction> function,
                                             Handle<Object> holder,
                                             Handle<Name> key) {
  if (Protectors::IsJsEngOnlyIntact(isolate) || !key->IsString()) return key;
  return Handle<Name>::cast(
      SourceDialectCallbackKey(isolate, function, holder, key));
}

void SourceDialectNoteResult(Isolate* isolate, Handle<JSObject> result) {
  Handle<Symbol> marker;
  Object symbol = isolate->heap()->source_dialect_result_symbol();
  if (symbol.IsSymbol()) {
    marker = handle(Symbol::cast(symbol), isolate);
  } else {
    marker = isolate->factory()->NewPrivateSymbol();
    isolate->heap()->SetSourceDialectResultSymbol(*marker);
  }
  // Private symbols are not property keys that code can see. The attributes
  // are those of NoteSourceDialectResult in Torque, so results share the
  // marker's map transition.
  JSObject::AddProperty(isolate, result, marker,
                        isolate->factory()->true_value(), NONE);
}

bool SourceDialectCanMarkCore(JSReceiver object) {
  return object.IsJSObject() && !object.IsJSGlobalProxy() &&
         !object.IsJSGlobalObject() && !object.IsJSModuleNamespace() &&
         !object.IsAlwaysSharedSpaceJSObject();
}

void SourceDialectMarkCore(Isolate* isolate, Handle<JSObject> object) {
  DCHECK(SourceDialectCanMarkCore(*object));
  if (IsMarkedCore(isolate, object)) return;
  Handle<Symbol> marker;
  Object symbol = isolate->heap()->source_dialect_core_symbol();
  if (symbol.IsSymbol()) {
    marker = handle(Symbol::cast(symbol), isolate);
  } else {
    marker = isolate->factory()->NewPrivateSymbol();
    isolate->heap()->SetSourceDialectCoreSymbol(*marker);
  }
  // Not enumerable, so that the fast path for cloning objects (spread), which
  // copies the descriptors of its source, leaves marked objects to the slow
  // path, which copies no private symbols: clones are plain data.
  JSObject::AddProperty(isolate, object, marker,
                        isolate->factory()->true_value(), DONT_ENUM);
  // Keys that the object already has can collide now that its core names are
  // core. Listing the keys of some objects would call into the embedder.
  Map map = object->map();
  if (map.has_named_interceptor() || map.is_access_check_needed()) return;
  SourceDialectNoteKeys(isolate, object);
}

namespace {

// Returns whether |index| is a language protocol name, the only core names
// on groups objects, which have no prototype.
bool IsProtocolName(CoreIdentifierIndex index) {
  return index != kNoCoreIdentifier &&
         (CoreIdentifierCategories(index) & kCoreIdentifierProtocol);
}

// Returns how a null-prototype object literal written in |source_dialect|
// stores the key |name|: kCanonicalName or kCustomKey for language protocol
// names, and kUnchanged otherwise.
template <typename Char>
SourceDialectView GroupNameView(SourceDialect source_dialect,
                                base::Vector<const Char> name) {
  SourceDialectView view = SourceDialectToKey(source_dialect, name);
  if (!IsProtocolName(view.index)) return {};
  return view;
}

// Returns whether the key |key| of a groups object collides in some
// dialect: a dialect would read it as a language protocol name.
template <typename Char>
bool GroupKeyMayCollide(base::Vector<const Char> key) {
  for (SourceDialect reader : kSourceDialects) {
    SourceDialectView shown = SourceDialectToString(reader, key);
    if (shown.kind == SourceDialectView::Kind::kCollision &&
        IsProtocolName(shown.index)) {
      return true;
    }
  }
  return false;
}

template <typename Char>
bool GroupNameIs(String key, SourceDialect source_dialect,
                 base::Vector<const Char> name) {
  SourceDialectView view = GroupNameView(source_dialect, name);
  if (view.kind == SourceDialectView::Kind::kUnchanged) {
    return key.IsEqualTo(name);
  }
  const char* canonical = CoreIdentifierCanonicalName(view.index);
  int length = static_cast<int>(std::strlen(canonical));
  if (view.kind == SourceDialectView::Kind::kCanonicalName) {
    return key.IsOneByteEqualTo(base::Vector<const char>(canonical, length));
  }
  DCHECK_EQ(view.kind, SourceDialectView::Kind::kCustomKey);
  if (key.length() != length + 1 ||
      key.Get(0) != kSourceDialectCustomKeyPrefix) {
    return false;
  }
  for (int i = 0; i < length; i++) {
    if (key.Get(i + 1) != static_cast<uint8_t>(canonical[i])) return false;
  }
  return true;
}

}  // namespace

Handle<String> SourceDialectGroupNameKey(Isolate* isolate, Handle<String> name,
                                         SourceDialect source_dialect,
                                         bool* may_collide) {
  name = String::Flatten(isolate, name);
  SourceDialectView view;
  {
    DisallowGarbageCollection no_gc;
    String::FlatContent content = name->GetFlatContent(no_gc);
    view = content.IsOneByte()
               ? GroupNameView(source_dialect, content.ToOneByteVector())
               : GroupNameView(source_dialect, content.ToUC16Vector());
  }
  Handle<String> key = name;
  if (view.kind == SourceDialectView::Kind::kCanonicalName) {
    key = InternalizeSpelling(isolate, CoreIdentifierCanonicalName(view.index));
  } else if (view.kind == SourceDialectView::Kind::kCustomKey) {
    key = NewCustomKey(isolate, view.index);
  }
  key = String::Flatten(isolate, key);
  DisallowGarbageCollection no_gc;
  String::FlatContent content = key->GetFlatContent(no_gc);
  *may_collide = content.IsOneByte()
                     ? GroupKeyMayCollide(content.ToOneByteVector())
                     : GroupKeyMayCollide(content.ToUC16Vector());
  return key;
}

bool SourceDialectGroupNameIs(String key, SourceDialect source_dialect,
                              base::Vector<const uint8_t> name) {
  return GroupNameIs(key, source_dialect, name);
}

bool SourceDialectGroupNameIs(String key, SourceDialect source_dialect,
                              base::Vector<const base::uc16> name) {
  return GroupNameIs(key, source_dialect, name);
}

Maybe<bool> SourceDialectCheckGroupNameAccess(
    Isolate* isolate, Handle<FixedArray> capture_name_map, Handle<String> key) {
  if (v8_flags.ignore_dialect_name_collisions ||
      Protectors::IsJsEngOnlyIntact(isolate)) {
    return Just(true);
  }
  CoreIdentifierIndex index = CanonicalNameIndex(isolate, key);
  if (!IsProtocolName(index)) return Just(true);
  SourceDialect reader = SourceDialectOfCaller(isolate);
  Handle<String> reader_key = CollisionKey(isolate, reader, index);
  // The format of the map is documented at
  // JSRegExp::kIrregexpCaptureNameMapIndex.
  for (int i = 0; i < capture_name_map->length(); i += 2) {
    if (capture_name_map->get(i) == *reader_key) {
      ThrowCollision(isolate, reader, index);
      return Nothing<bool>();
    }
  }
  return Just(true);
}

MaybeHandle<Object> SourceDialectCheckedCallerKey(Isolate* isolate,
                                                  Handle<Object> receiver,
                                                  Handle<Object> key,
                                                  SourceDialectAccess access) {
  if (!key->IsString()) return key;
  Handle<Object> resolved = SourceDialectCallerKey(isolate, receiver, key);
  Handle<Name> name =
      isolate->factory()->InternalizeName(Handle<Name>::cast(resolved));
  MAYBE_RETURN(SourceDialectCheckAccess(isolate, receiver, name, access),
               MaybeHandle<Object>());
  return name;
}

}  // namespace internal
}  // namespace v8
