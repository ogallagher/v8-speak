#include "src/parsing/source-dialect-view.h"

#include <vector>

#include "src/base/bits.h"
#include "src/execution/isolate.h"
#include "src/heap/factory.h"
#include "src/heap/heap-inl.h"
#include "src/objects/contexts-inl.h"
#include "src/objects/fixed-array-inl.h"
#include "src/objects/hash-table-inl.h"
#include "src/objects/js-function-inl.h"
#include "src/objects/js-objects-inl.h"
#include "src/objects/lookup-inl.h"
#include "src/objects/prototype-inl.h"
#include "src/objects/string-inl.h"
#include "src/roots/roots-inl.h"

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

Handle<FixedArray> BuildTables(Isolate* isolate) {
  Factory* factory = isolate->factory();
  std::vector<Handle<String>> canonical_names;
  std::vector<Handle<String>> custom_keys;
  canonical_names.reserve(kCoreIdentifierCount);
  custom_keys.reserve(kCoreIdentifierCount);
  for (CoreIdentifierIndex index = 0; index < kCoreIdentifierCount; index++) {
    canonical_names.push_back(
        InternalizeSpelling(isolate, CoreIdentifierCanonicalName(index)));
    custom_keys.push_back(NewCustomKey(isolate, index));
  }

  constexpr int kDialectCount = static_cast<int>(arraysize(kSourceDialects));
  Handle<FixedArray> tables = factory->NewFixedArray(
      kDialectCount * kTableKindCount, AllocationType::kOld);
  for (SourceDialect source_dialect : kSourceDialects) {
    TableBuilder to_key;
    TableBuilder to_string;
    for (CoreIdentifierIndex index = 0; index < kCoreIdentifierCount;
         index++) {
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
  return tables;
}

FixedArray EnsureTables(Isolate* isolate) {
  FixedArray tables = isolate->heap()->source_dialect_view_tables();
  if (tables.length() == 0) {
    HandleScope scope(isolate);
    Handle<FixedArray> built = BuildTables(isolate);
    isolate->heap()->SetSourceDialectViewTables(*built);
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

// Returns whether |holder|'s own property |name|, which |it| found, is one
// the engine defined.
bool IsEngineDefined(Isolate* isolate, Handle<JSReceiver> holder,
                     Handle<String> name, uint8_t categories,
                     LookupIterator* it) {
  // Properties of builtin objects. The global object also holds user
  // globals, so only builtin global names count there.
  Handle<NativeContext> native_context;
  if (!holder->GetCreationContext().ToHandle(&native_context)) {
    native_context = isolate->native_context();
  }
  Object builtin_objects = native_context->source_dialect_builtin_objects();
  if (builtin_objects.IsObjectHashSet() &&
      ObjectHashSet::cast(builtin_objects).Has(isolate, holder) &&
      (!holder->IsJSGlobalObject() || (categories & kCoreIdentifierGlobal))) {
    return true;
  }
  // Native accessors: function name and length, array and string length,
  // error stack. Module namespace entries are user exports.
  if (it->state() == LookupIterator::ACCESSOR &&
      it->GetAccessors()->IsAccessorInfo() && !holder->IsJSModuleNamespace()) {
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
    return name->Equals(*factory->message_string()) ||
           name->Equals(*factory->stack_string()) ||
           name->Equals(*factory->cause_string());
  }
  if (holder->IsJSRegExp()) return name->Equals(*factory->lastIndex_string());
  if (holder->IsJSArgumentsObject()) {
    return name->Equals(*factory->length_string()) ||
           name->Equals(*factory->callee_string());
  }
  if (holder->IsJSArray()) {
    Map map = holder->map();
    if (map == native_context->regexp_result_map() ||
        map == native_context->regexp_result_with_indices_map()) {
      return name->Equals(*factory->index_string()) ||
             name->Equals(*factory->input_string()) ||
             name->Equals(*factory->groups_string()) ||
             name->Equals(*factory->indices_string());
    }
  }
  return false;
}

}  // namespace

Handle<Object> SourceDialectResolveKey(Isolate* isolate,
                                       Handle<Object> receiver,
                                       Handle<Object> key,
                                       SourceDialect source_dialect) {
  if (source_dialect == SourceDialect::kJsEng || !key->IsString()) return key;
  Handle<String> written =
      isolate->factory()->InternalizeString(Handle<String>::cast(key));
  Object value;
  if (!Lookup(isolate, source_dialect, TableKind::kToKey, written, &value)) {
    return written;
  }
  Handle<String> core_key(String::cast(value), isolate);
  // A canonical name that the dialect spells differently has a custom key.
  Handle<String> canonical = IsCustomKey(*core_key) ? written : core_key;
  CoreIdentifierIndex index = CanonicalNameIndex(isolate, canonical);
  DCHECK_NE(index, kNoCoreIdentifier);
  uint8_t categories = CoreIdentifierCategories(index);
  if (categories & kCoreIdentifierProtocol) return core_key;

  if (receiver->IsNullOrUndefined(isolate)) return written;
  Handle<JSReceiver> start;
  if (receiver->IsJSReceiver()) {
    start = Handle<JSReceiver>::cast(receiver);
  } else {
    if (receiver->IsString() &&
        canonical->Equals(*isolate->factory()->length_string())) {
      return core_key;
    }
    // A primitive's properties are on the prototype of its wrapper.
    Map root_map =
        receiver->IsSmi()
            ? isolate->native_context()->number_function().initial_map()
            : HeapObject::cast(*receiver).map().GetPrototypeChainRootMap(
                  isolate);
    start = handle(JSReceiver::cast(root_map.prototype()), isolate);
  }
  for (PrototypeIterator iter(isolate, start, kStartAtReceiver);
       !iter.IsAtEnd(); iter.Advance()) {
    Handle<JSReceiver> holder = PrototypeIterator::GetCurrent<JSReceiver>(iter);
    // Proxies have no engine-defined properties; the global proxy's are on
    // the global object, which comes next.
    if (holder->IsJSProxy()) break;
    if (holder->IsJSGlobalProxy()) continue;
    LookupIterator it(isolate, holder, canonical, holder,
                      LookupIterator::OWN_SKIP_INTERCEPTOR);
    if (it.state() != LookupIterator::DATA &&
        it.state() != LookupIterator::ACCESSOR) {
      continue;
    }
    if (IsEngineDefined(isolate, holder, canonical, categories, &it)) {
      return core_key;
    }
  }
  return written;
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
  DCHECK_LT(index, kCoreIdentifierCount);
  return NewCustomKey(isolate, index);
}

}  // namespace internal
}  // namespace v8
