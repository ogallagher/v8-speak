#ifndef INCLUDE_V8_SOURCE_DIALECT_H_
#define INCLUDE_V8_SOURCE_DIALECT_H_

#include <stddef.h>
#include <stdint.h>

namespace v8 {

/**
 * The vocabulary of an embedder: the names of its globals and of the
 * properties of its objects, with their spellings in each source dialect. See
 * V8::SetEmbedderIdentifiers.
 *
 * tools/gen-keywords/gen-identifiers-gen-h.py --embedder generates one from
 * lists like V8's own.
 *
 * All strings are null-terminated UTF-8 of at most 64 bytes. V8 keeps pointers
 * to the tables and the strings, which must outlive it.
 */
struct EmbedderIdentifiers {
  /**
   * Where an identifier is core, besides on marked objects and as an export of
   * marked modules (see Module::MarkSourceDialectCore).
   */
  enum Category : uint8_t {
    /** Nowhere else. */
    kProperty = 0,
    /** In bindings of the global scope, and on the global object. */
    kGlobal = 1 << 0,
    /**
     * As a parameter of functions that the embedder compiles from a body with
     * ScriptCompiler::CompileFunction, such as a module wrapper's. The
     * embedder passes the canonical name, and the body's code refers to the
     * parameter by its dialect's spelling.
     */
    kWrapperParameter = 1 << 1,
  };

  struct Identifier {
    /** The canonical (js-eng) name, an ASCII identifier. */
    const char* name;
    /** Category flags. */
    uint8_t categories;
  };

  struct Dialect {
    /** The dialect's name, as in a sourceDialect magic comment. */
    const char* source_dialect;
    /** The dialect's spelling of each entry of |identifiers|, in order. */
    const char* const* spellings;
  };

  /** The embedder's own identifiers: none that V8 has. */
  const Identifier* identifiers;
  size_t identifier_count;

  /**
   * The spellings in dialects other than js-eng. A dialect that is not listed
   * uses the canonical names.
   */
  const Dialect* dialects;
  size_t dialect_count;

  /**
   * Identifiers that V8 has, with categories to add. Their spellings are V8's.
   */
  const Identifier* builtin_identifiers;
  size_t builtin_identifier_count;
};

}  // namespace v8

#endif  // INCLUDE_V8_SOURCE_DIALECT_H_
