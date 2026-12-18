# v8-speak JavaScript Engine

An augmentation of the v8 JS compiler to explore support for JS dialects. \
These interpreted languages derived from JS in aggregate are currently called **jspeak**.

We already internationalize and localize applications written with JavaScript. \
Why not do the same for the JavaScript language itself also? _(Rhetorical question; don't answer that here..)_

## Relation to v8

v8-speak is a fork of [v8](https://v8.dev), Google's open source JavaScript engine, taken from `branch-heads/11.3` (chosen with `tools/probe_v8_sdk_versions.sh` for compatibility with older macOS SDK 13). It is developed separately and does not track or merge back into upstream v8.

Upstream v8 material is external context only: the [v8.dev docs](https://v8.dev/docs) and inherited files (`docs/`, subdirectory READMEs, etc.) describe the inherited engine internals and build tooling. Upstream process (code review, commit format, bug tracker, owners, release schedule) does not apply to this repo. Issues and changes for this fork are tracked in the v8-speak GitHub repo (the `origin` remote below).

# Environment

Install [depot_tools](https://commondatastorage.googleapis.com/chrome-infra-docs/flat/depot_tools/docs/html/depot_tools_tutorial.html#_setting_up) and put it on your `PATH`. Its `gclient` tool clones the project and fetches the external dependencies pinned in `DEPS` (toolchains, `build/`, `third_party/`, etc.). These are upstream Chromium repos, except `build/`, which comes from the patched fork [build-speak](https://github.com/ogallagher/build-speak).

```shell
# gclient root directory; holds the .gclient config
mkdir jspeak && cd jspeak
gclient config --name v8-speak --unmanaged https://github.com/<gh-host-account>/v8-speak.git
# clone the fork, fetch its pinned dependencies, run setup hooks
gclient sync
cd v8-speak
# a fresh gclient clone is on a detached HEAD
git checkout speak-main
```

Optionally add upstream v8 as a remote for reference:

```shell
git remote add root https://chromium.googlesource.com/v8/v8.git
```

Run `gclient sync` again from the project dir whenever `DEPS` changes.

# Dialects

A script selects its dialect with a magic comment, in the same style as `sourceURL`, placed before any code:

```js
//# sourceDialect=js-spa
```

Without one, the dialect is the default set by the `--source-dialect` v8 flag, which is `js-eng` (standard JavaScript) unless given. The flag is useful where a magic comment can't reach, such as the interactive d8 shell, which compiles each line as its own script. Embedders such as node accept it as a v8 option:

```shell
out/x64.debug/d8-speak --source-dialect=js-spa
```

An embedder can instead choose the default for one compile, with the `default_source_dialect` argument of `v8::ScriptOrigin`: a dialect name as the magic comment spells it, which takes the place of `--source-dialect` for that script. A magic comment in the source still takes precedence. node-speak uses it to keep its own builtins in js-eng. Streamed compiles take only the flag's default, since streaming starts before the origin is known.

An embedder reads the flag default with `v8::V8::GetDefaultSourceDialect()`, which names it as the magic comment spells it, so that a REPL like that of node-speak can show the dialect that its lines are parsed in.

Code compiled at runtime with `eval` or `Function` (and its async and generator variants) has no default of its own: without a magic comment in the string, it is parsed in the dialect of the script that calls it. Only when no user script is calling, such as a compile from the embedder, does it fall back to `--source-dialect`.

The supported dialect names are defined in [src/parsing/source-dialect.h](src/parsing/source-dialect.h).

Each dialect's words are listed in plain text files, one `word, token` entry per line:

- [src/parsing/keywords/](src/parsing/keywords/): reserved words (`if`, `function`, ...).
- [src/parsing/pseudokeywords/](src/parsing/pseudokeywords/): contextual identifiers the parser treats specially (`of`, `from`, `eval`, ...), and the directives (`use strict`, `use asm`). A directive is a string in a directive prologue spelled exactly as listed, without escape sequences or line continuations; in other dialects, the js-eng spelling is an ordinary string. The asm.js validator reads only js-eng, so an asm.js module in another dialect runs as plain JavaScript.
- [src/parsing/identifiers/](src/parsing/identifiers/): core identifiers, the names of builtin globals, properties and protocols (`parseInt`, `Array.from`, `toString`, `length`, `then`, ...), one `spelling, canonical` entry per line. See [Core identifiers](#core-identifiers).

The generators in [tools/gen-keywords/](tools/gen-keywords/) turn those lists into the checked-in headers `src/parsing/keywords-*-gen.h`, `src/parsing/pseudokeywords-gen.h` and `src/parsing/identifiers-gen.h`, and the identifier generator also makes `src/d8/embedder-identifiers-gen.h`, for [tests](#embedder-vocabulary). After editing a list, regenerate rather than editing the headers:

```shell
python3 tools/gen-keywords/gen-keywords-gen-h.py --dialect <dialect> [<dialect> ...]
python3 tools/gen-keywords/gen-pseudokeywords-gen-h.py  # --check only verifies the header is current
python3 tools/gen-keywords/gen-identifiers-gen-h.py     # --check likewise
```

The canonical core identifier list is `identifiers-eng.txt`. Most of it is generated by walking the builtin object graph under d8-speak; the `# protocol` section at its end is maintained by hand, for names no builtin object owns (keys the engine reads from user objects, such as `localeMatcher` or `prepareStackTrace`). `categories.txt`, also maintained by hand, flags names by where they are core. After a change to the builtins, refresh it with a current build:

```shell
python3 tools/gen-keywords/gen-identifiers-gen-h.py --dump out/x64.debug/d8-speak
```

Every other dialect's identifier list has one entry per canonical name, in the same order. Canonical names that are also js-eng keywords (`return`, `get`, `with`, ...) take their spellings from the dialect's keyword list and are not repeated. The generator rejects a list unless:

- every spelling is an IdentifierName (any script, in UTF-8), and unique within its dialect
- no global or pseudokeyword is spelled as a keyword of the dialect. Other names can be, since a property name can be a keyword (`o.if` in js-eng)
- no spelling equals the canonical name of a different core identifier, since canonical names are also the stored keys
- the core identifiers that are also pseudokeywords (`arguments`, `eval`, `constructor`, `__proto__`, `assert`) use their pseudokeyword spelling

## Core identifiers

A word is a core identifier only where its canonical (js-eng) name means something the engine defines: a builtin global, the arguments object, a language protocol, or a property the engine defined on the object. There, each dialect uses its own spelling, and v8 stores the canonical name: in js-spa, `materializaEnt` is the global `parseInt`, and a method written as `aCadena` is stored as `toString`, so string conversion finds it. Everywhere else, words are ordinary names, stored as written and read the same in every dialect: a js-spa object `{nombre: 'Ana'}` has the key `nombre`, and a js-eng module's export `length` is imported by js-spa code as `length`.

A canonical name that a dialect spells differently is a custom name in that dialect where it would be core: js-spa `parseInt` is a global of its own, distinct from the builtin `materializaEnt`. It is stored under a custom key, the name prefixed with the Unicode noncharacter U+FDD0, which cannot occur in an identifier.

String values, template strings and private names are never converted.

### Names known when parsing

Names that the parser can place are converted when the script is parsed. [src/parsing/identifiers/categories.txt](src/parsing/identifiers/categories.txt) says which names are core where:

- bindings: references that resolve to the global scope, and script-level declarations, use the names of builtin globals; locals, parameters, module bindings and labels are as written. The dialect spellings of `arguments` and `eval` are always the canonical names, since they have syntactic meaning.
- property keys: language protocol names (`then`, `next`, `value`, descriptor fields, Proxy traps, ...) in every property position: member access, object and class literal keys, destructuring keys and constant string keys (`o['valor']`, `'valor' in o`, `{['valor']: 1}`). A constant string key in brackets is the same key as without brackets, and stays a computed key (`['constructor']() {}` is a method). Object and class literal keys also convert `Object.prototype` names (`aCadena() {}`), and static class keys the properties of functions (`static nombre() {}`).
- module export names are as written, except `default` and language protocol names, since they are keys of namespace objects. A namespace has its default export under the dialect's spelling of `default` (`espacio.defecto`). The exports of [modules that an embedder marks](#embedder-modules) are core too, which is known when modules are linked.
- user function names are as written (`función argumentos() {}` is named `argumentos`).

### Names resolved at runtime

Other property names are resolved on the receiver when the code runs, in member access, `super` access (on the object where the lookup starts), destructuring, `in`, `delete` and keys computed at runtime (`o[k]`). A word is the core name where the receiver or its prototype chain has an engine-defined property of that name: a property of a builtin object, one the engine creates on builtin instances (function `name` and `length`, array and string `length`, error `message`, ...), or one a builtin creates on an object it returns as a result (`opcionesResueltas()`, `Promesa.todasAsentadas` entries, `formateaAPartes` parts: `r.estado` is `r.status`), whichever dialect called the builtin. So in js-spa, `Arreglo.desde` is `Array.from`, `f.nombre` is the function's name and `arr.longitud` the array's length, while on plain data and null-prototype objects `longitud` is as written.

Object literals store such words as written. Class members are resolved when the class is defined, on its parent: `clase extiende Arreglo { pega(x) {} }` overrides `Array.prototype.push`, and its `estático desde() {}` overrides `Array.from`. Computed member keys (`[k]() {}`) are resolved the same way, when the class is defined, and a member function is named after its key as the class's dialect shows it.

for-in shows each key as the dialect sees it on the object (`índice` for the `index` of a match result). In a `with` block, the object is a receiver like any other: in js-spa, `con (arr) longitud` is the array's length, and names it does not have fall through to the bindings outside, so `Arreglo` there is still `Array`. Bindings that sloppy direct `eval` declares in a function are local bindings, as written, and shadow builtin globals of the same spelling.

Resolutions are cached per receiver map, and optimized code (Maglev, TurboFan) uses them as constants for the receiver maps it has seen, until the prototype chain changes.

### Keys in builtins

Builtins that turn strings into property keys, or keys into strings, do so for the code that calls them, in its dialect (the dialect of the script of the topmost JavaScript frame; js-eng without one).

Keys listed by `Object.keys`, `Object.getOwnPropertyNames`, `Object.entries`, `Object.getOwnPropertyDescriptors` and `Reflect.ownKeys` show as for-in shows them: in js-spa, `Objeto.tenNombresPropiedadesPropias([])` is `['longitud']`, and a custom key shows as its name.

Keys passed to `Reflect` and `Object` property methods (`Refleja.ten(f, 'nombre')`, `Objeto.definePropiedad`, `tienePropiedadPropia`, `Objeto.tienePropia`, `propiedadEsEnumerable`, `__buscaLector__`, ...) are resolved on the object like `o[k]`, and `Objeto.desdeEntradas` resolves its keys on the new object like an object literal.

The names of builtin functions show in the caller's spelling (`Arreglo.desde.nombre` is `'desde'`). Until the first script in a dialect other than js-eng is compiled, these builtins skip finding their caller.

### Options and array-likes

Builtins read the keys of objects passed for their contents in the caller's spelling only: options (`nuevo Intl.FormatoFechaHora('es', {zonaHoraria: 'UTC'})`, `nuevo Error('x', {causa: e})`, WebAssembly descriptors), the length of array-likes (`Arreglo.desde({longitud: 2})`) and the strings of `Cadena.crudo`. Import attributes are read in the importing script's dialect too: `afirma { tipo: 'json' }`, and `{afirma: {tipo: 'json'}}` in a dynamic `importa()`. The spelling is resolved on the object like `o[k]`, so an array has its length under either spelling, while an options object built in another dialect must be rebuilt in the caller's spelling.

### JSON and callbacks

JSON text holds keys as they are stored, in every dialect, so JSON data round-trips and passes between dialects unchanged: `JSON.materializa('{"value": 1}').valor` is `1`, `JSON.serializa({valor: 1})` is `'{"value":1}'`, and a custom key is written as its name.

Revivers, replacers, `toJSON` methods and Proxy traps see keys in the dialect of their own script, and the keys an `ownKeys` trap returns are resolved on its target. A word resolves on a proxy as on its target, where traps that forward to the target find it.

### RegExp groups

`RegExp` named capture groups take their keys from the pattern's dialect, as the keys of a null-prototype object literal would, since groups objects have no prototype: a language protocol spelling is the canonical name (js-spa `/(?<valor>\d)/` names its group `value`, which js-spa code reads as `m.grupos.valor`), a canonical protocol name that the dialect spells differently is a custom key, and other names are as written (`(?<longitud>\d)` is `longitud` in every dialect).

A regexp literal is in the dialect of its script, a pattern string passed to a builtin (`nuevo ExpReg('(?<valor>.)')`, `coincide`, `coincideTodos`) is in the caller's dialect, and a regexp built from another regexp keeps the other's dialect (`new RegExp(re)`, `compile`, and the copies that `matchAll` and `split` make).

`$<name>` in a replacement string reads the group like `groups[name]` in the dialect of the code that calls `replace`.

### Collisions

A key that one dialect defines can collide in another dialect, which would read it as a core name on that object: a custom key read in a dialect that spells the name canonically (js-spa `f.name = 'g'`, read as `f.name` in js-eng), or a plain key that is a dialect's spelling of a core name (js-eng `f.nombre = 1`, or a language protocol spelling as data such as js-eng `{valor: 1}`, read in js-spa).

Defining such a key never throws. Reading or writing the core name in the other dialect on an object that holds the key, on the object or on its prototype chain up to the object that has the core name, throws a `TypeError`: loads, stores, `in`, and builtins that take a key (`Reflect.get`, `hasOwnProperty`). Deletes and own-property builtins check the object itself. Listing the key there throws too (`Object.keys`, for-in).

Global bindings collide the same way: a js-spa `var parseInt` is a custom global, which js-eng `parseInt` collides with, and a js-eng `var materializaEnt` collides with js-spa `materializaEnt`. Words that are not core names on the object never collide: `{nombre: 'Ana'}` reads the same in every dialect. The engine's own protocol lookups, such as `toString` in string conversion, read the core name without checks.

Objects that hold keys that can collide are kept in dictionary mode, and accesses to them are not cached, so other objects keep their fast paths. Keys that js-eng code added before the first script in another dialect was compiled are found when it is, and the cached transitions that added them are retired, so object literals, spread, `Objeto.desdeEntradas` and `JSON.parse` add them again through the checked path.

Declaring a global that collides invalidates the global reads and writes that ICs and optimized code cached for the core name, whether a builtin global or a global lexical binding (a js-eng `let parseInt`).

The read-only flag `--ignore-dialect-name-collisions` turns all checks off.

### Embedder objects

An embedder can mark one of its own objects as core with `v8::Object::MarkSourceDialectCore()`, such as a console that replaces V8's. Every property of a marked object, present or added later, then counts as engine-defined, as on a builtin object: in js-spa, `consola.reg` is the marked console's `log`, and `consola.log` is a custom name. The mark applies to the object and to what inherits from it, but not to its prototype or to the objects it holds, and copies (`{...consola}`) are plain data. Mark an object before user code sees it. In d8-speak, `d8.dialect.markCore(object)` does the same, for tests.

### Embedder vocabulary

An embedder can also give V8 a vocabulary of its own, the names of its globals and of its objects' properties, with `v8::V8::SetEmbedderIdentifiers()`, which it calls once, before `v8::V8::Initialize()`. Its words are core in these places: its globals in bindings that resolve to the global scope and on the global object, all of its words on marked objects that have the property and as exports of [marked modules](#embedder-modules), and its wrapper parameters in [functions wrapped around source](#embedder-apis). So where an embedder lists `process` and `argv`, spelled `proceso` and `argumentosLínea` in js-spa, marks its process object and defines it as a global, js-spa code reads `proceso.argumentosLínea`. Everywhere else, V8's own objects included, the words are ordinary names. V8's core identifiers keep V8's spellings on marked objects, and the embedder can make one of them a global too, such as `module`. A dialect that the embedder has no spellings for uses its canonical names.

The generator makes the vocabulary from lists in the embedder's source tree, in the format of V8's own: `identifiers-eng.txt` with the canonical names, where the `# global` section lists the globals, an `identifiers-<dialect>.txt` per dialect, and optionally `categories.txt`, whose `global, <name>` lines make V8's identifiers globals too, and whose `wrapper, <name>` lines make identifiers of either list wrapper parameters. [test/mjsunit/speak/embedder/](test/mjsunit/speak/embedder/) is an example, which d8-speak registers with `--test-embedder-identifiers`.

```shell
python3 tools/gen-keywords/gen-identifiers-gen-h.py --embedder <lists directory> --output <header>
```

The header defines `embedder_identifiers::kEmbedderIdentifiers`. The rules for V8's lists apply to the embedder's too, where wrapper parameters, like globals, cannot be spelled as keywords. Between the two, the generator rejects:

- a canonical name that V8 already lists, since marked objects already use V8's spellings of it
- a spelling that is already V8's in that dialect, or that is one of V8's canonical names
- a canonical name that is V8's spelling of another core identifier in some dialect

A property spelled as a keyword follows the usual JavaScript rules for keywords: it needs another name where it would become a binding. Where an embedder spells `empty` as `vacío`, which is `void` in js-spa, code can write `o.vacío` and `{vacío: v} = o`, but not `{vacío} = o`, and imports it as `importa { vacío como v }`.

Spellings are at most 64 bytes of UTF-8. Regenerate the header after updating V8, whose lists may have changed: V8 checks the same rules at registration, and aborts if one is broken.

Code caches made with another vocabulary are rejected. A custom startup snapshot in which dialect code ran, or objects were marked, must be loaded with the vocabulary it was made with.

### Embedder modules

An embedder can mark a synthetic module as core with `v8::Module::MarkSourceDialectCore()`, before it is instantiated, such as the modules of a standard library. Each dialect then imports the module's exports, and reads them from its namespace object, by its own spellings: where `fs` is marked and the embedder lists `readFile` as `leeArchivo`, js-spa code writes `importa { leeArchivo } desde 'fs'`. As on marked objects, the canonical name is a custom name there, so js-spa `importa { readFile } desde 'fs'` is a `SyntaxError`.

The same names are core where another module reexports a marked module with `export *`. Names that a module exports itself are as written: js-spa `exporta { leeArchivo } desde 'fs'` imports `readFile`, and exports `leeArchivo` to every dialect. Where a module exports both a core name, through `export *`, and the dialect's spelling of it as a name of its own, both are as written in that dialect.

The mark covers the export names. Objects that the module exports, its default export included, are marked separately.

### Embedder APIs

Embedders write much of their API in js-eng scripts of their own. The last argument of `v8::ScriptOrigin`, `is_embedder_core`, tells V8 that a script is one of those. The names of its functions then show in the reader's spelling, like those of builtin functions (`fs.leeArchivo.nombre` is `'leeArchivo'`), if the functions have the native `name` property: one that the script redefines shows as stored.

V8 cannot know which of an API's arguments are options, so the embedder converts those with `v8::Object::SourceDialectOptions()` while the call is running. It finds the dialect of the topmost JavaScript frame that is not the embedder's own, and returns an object that js-eng code can read by canonical names: for js-spa `{codificación: 'utf8'}`, where the embedder lists `encoding`, one with `encoding`. As for V8's own options, only the caller's spelling counts, so an own property written `encoding` in js-spa is left out. An object whose keys need no change, and any object from js-eng code, is returned itself. Options objects inside it are converted separately.

A function that the embedder wraps around source with `v8::ScriptCompiler::CompileFunction()`, such as a CommonJS module, has parameters that the source does not declare. Where the embedder lists their names as wrapper parameters (`EmbedderIdentifiers::kWrapperParameter`), it passes the canonical names, and the source refers to them by its dialect's spellings: js-spa code calls `requiere('fs')`, and `require` is not bound.

# Compile

Use `tools/dev/gm.py`, a wrapper around GN and Ninja. See [v8.dev/docs/build-gn](https://v8.dev/docs/build-gn) for the underlying tooling.

```shell
# list build configurations and targets
tools/dev/gm.py
# build the shell and test binaries into out/x64.debug/
tools/dev/gm.py x64.debug tests
```

On macOS, `gm.py` defaults to the host architecture when none is given. Build modes:

- **release:** Optimized for performance, with debug information stripped. Use for benchmarking.
- **debug:** Contains full debug information and enables assertions. Slower, but essential for debugging.
- **optdebug:** A compromise with optimizations enabled and debug information included. Good for general development.

The main executable target is `d8`, built as `d8-speak`: the shell jspeak interpreter.

```shell
out/x64.debug/d8-speak script.js
```

# Test

`tools/run-tests.py` runs test suites against a build directory. Run it against the same build mode you compiled.

```shell
# all standard suites
tools/run-tests.py --outdir=out/x64.debug
# one suite, or one test
tools/run-tests.py --outdir=out/x64.debug unittests
tools/run-tests.py --outdir=out/x64.debug mjsunit/speak/keywords
```

Key suites:

- **mjsunit:** JavaScript tests for language features and builtins. Dialect tests are in [test/mjsunit/speak/](test/mjsunit/speak/).
- **unittests:** C++ unit tests for internal components (scanner tests: [test/unittests/parser/scanner-unittest.cc](test/unittests/parser/scanner-unittest.cc)).
- **cctest:** Older format of C++ tests.
- **test262:** The ECMAScript conformance suite.

js-eng code runs differently once a script in another dialect exists: builtins look up their caller's dialect and property accesses check for collisions. The `speak_dialects` variant runs tests in that state, through the d8 flag `--preload-dialect-script`, which compiles an empty script in another dialect at startup:

```shell
tools/run-tests.py --outdir=out/x64.release --variants=speak_dialects mjsunit test262
```

[test/js-perf-test/SourceDialects/](test/js-perf-test/SourceDialects/) benchmarks the same workloads written in each dialect, and js-eng with and without `--preload-dialect-script`. Run it on a release build:

```shell
tools/run_perf.py --arch=x64 --binary-override-path=out/x64.release/d8-speak test/js-perf-test/SourceDialects.json
# or one dialect's workloads directly
cd test/js-perf-test/SourceDialects && ../../../out/x64.release/d8-speak run.js -- eng
```

See [v8.dev/docs/test](https://v8.dev/docs/test) for the underlying test tooling.

# Benchmark performance

Measured using compiled release version of `d8-speak` cli interpreter on a machine with mac os 12.7 (2015), 8GB memory, 4 core cpu.
Table shows each variant's score as a ratio of Eng (higher is faster). Deviation between runs is about 5%.

| Workload | Eng score | EngWithDialects / Eng | Spa / Eng |
|---|---|---|---|
| PropertyAccess | 3677 | 1.04 | 0.90 |
| PolymorphicAccess | 10350 | 1.02 | 0.20 |
| BuiltinMethods | 30356 | 1.02 | 0.22 |
| BuiltinGlobals | 23956 | 1.01 | 0.26 |
| DynamicKeys | 8396 | 1.04 | 0.71 |
| ClassDefinition | 1478 | 0.74 | 0.60 |
| Protocols | 26248 | 0.99 | 0.74 |
| BoundaryBuiltins | 2677 | 0.15 | 0.11 |
| ResultObjects | 472 | 0.98 | 0.98 |
| **Total (geomean)** | 6079 | **0.79** | **0.41** |
