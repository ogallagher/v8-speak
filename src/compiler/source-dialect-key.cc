#include "src/compiler/source-dialect-key.h"

#include "src/compiler/compilation-dependencies.h"
#include "src/compiler/feedback-source.h"
#include "src/compiler/js-heap-broker.h"
#include "src/objects/feedback-vector.h"
#include "src/objects/name-inl.h"
#include "src/objects/string-inl.h"
#include "src/parsing/source-dialect-view.h"

namespace v8 {
namespace internal {
namespace compiler {

namespace {

// Returns whether the prototype chain of receivers with |map| is one whose
// changes stable map dependencies catch: fast-mode, stable prototype maps up
// to null.
bool HasStablePrototypeChain(JSHeapBroker* broker, MapRef map) {
  // Primitive receivers are cached only where the result does not depend on
  // their prototypes (a string's length).
  if (map.IsPrimitiveMap()) return true;
  HeapObjectRef prototype = map.prototype(broker);
  while (prototype.IsJSObject()) {
    MapRef prototype_map = prototype.map(broker);
    if (prototype_map.is_dictionary_map() || !prototype_map.is_stable()) {
      return false;
    }
    prototype = prototype_map.prototype(broker);
  }
  return prototype.IsNull();
}

}  // namespace

OptionalNameRef TryFoldSourceDialectKey(JSHeapBroker* broker,
                                        FeedbackSource const& source,
                                        NameRef key,
                                        SourceDialect source_dialect,
                                        ZoneVector<MapRef>* maps) {
  // The cache lookup checks that the key is internalized.
  if (!source.IsValid() || !key.IsString()) return {};
  FeedbackSlotKind kind = broker->GetFeedbackSlotKind(source);
  AccessMode mode;
  if (IsKeyedLoadICKind(kind)) {
    mode = AccessMode::kLoad;
  } else if (IsKeyedStoreICKind(kind)) {
    mode = AccessMode::kStore;
  } else if (IsKeyedHasICKind(kind)) {
    mode = AccessMode::kHas;
  } else {
    return {};
  }
  ProcessedFeedback const& feedback =
      broker->GetFeedbackForPropertyAccess(source, mode, OptionalNameRef());
  if (feedback.kind() != ProcessedFeedback::kNamedAccess) return {};
  NamedAccessFeedback const& named = feedback.AsNamedAccess();
  if (named.maps().empty()) return {};

  for (MapRef map : named.maps()) {
    OptionalNameRef result;
    {
      DisallowGarbageCollection no_gc;
      Object cached = SourceDialectLookupKeyCache(
          broker->isolate(), *map.object(), String::cast(*key.object()),
          source_dialect);
      if (cached.ptr() == kNullAddress) return {};
      result = TryMakeRef(broker, Name::cast(cached), kAssumeMemoryFence);
    }
    if (!result.has_value() || !result->equals(named.name())) return {};
    if (!HasStablePrototypeChain(broker, map)) return {};
  }
  for (MapRef map : named.maps()) {
    if (!map.IsPrimitiveMap()) {
      broker->dependencies()->DependOnStablePrototypeChain(map,
                                                           kStartAtPrototype);
    }
    maps->push_back(map);
  }
  return named.name();
}

}  // namespace compiler
}  // namespace internal
}  // namespace v8
