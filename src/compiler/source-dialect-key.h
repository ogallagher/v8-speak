#ifndef V8_COMPILER_SOURCE_DIALECT_KEY_H_
#define V8_COMPILER_SOURCE_DIALECT_KEY_H_

#include "src/compiler/heap-refs.h"
#include "src/parsing/source-dialect.h"
#include "src/zone/zone-containers.h"

namespace v8 {
namespace internal {
namespace compiler {

struct FeedbackSource;
class JSHeapBroker;

// Tries to fold %_SourceDialectKey(receiver, key, dialect, slot) to a
// constant, for a constant |key| and |source_dialect|, where |source| is the
// feedback slot of the property access that uses the result. The result is
// the key cache's entry for each receiver map in that feedback (see
// SourceDialectLookupKeyCache), if all agree with the feedback's name.
//
// On success, appends those maps to |maps|, which the caller must check the
// receiver against, and records dependencies on the stability of their
// prototype chains, whose changes can change the result.
OptionalNameRef TryFoldSourceDialectKey(JSHeapBroker* broker,
                                        FeedbackSource const& source,
                                        NameRef key,
                                        SourceDialect source_dialect,
                                        ZoneVector<MapRef>* maps);

}  // namespace compiler
}  // namespace internal
}  // namespace v8

#endif  // V8_COMPILER_SOURCE_DIALECT_KEY_H_
