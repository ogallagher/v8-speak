# V8-Speak JavaScript Engine

An augmentation of the V8 JS compiler to explore support for JS dialects. \
These interpreted languages derived from JS in aggregate are currently called **jspeak**.

We already internationalize and localize applications written with JavaScript. \
Why not do the same for the JavaScript language itself also? _(Rhetorical question; don't answer that here..)_

## Relation to V8

V8-Speak is a fork of [V8](https://v8.dev), Google's open source JavaScript engine, taken from `branch-heads/11.3` (chosen with `tools/probe_v8_sdk_versions.sh` for compatibility with older macOS SDK 13). It is developed separately and does not track or merge back into upstream V8.

Upstream V8 material is external context only: the [v8.dev docs](https://v8.dev/docs) and inherited files (`docs/`, `OWNERS`, `CODE_OF_CONDUCT.md`, subdirectory READMEs, etc.) describe the inherited engine internals and build tooling. Upstream process (code review, commit format, bug tracker, owners, release schedule) does not apply to this repo. Issues and changes for this fork are tracked in the v8-speak GitHub repo (the `origin` remote below).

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

Optionally add upstream V8 as a remote for reference:

```shell
git remote add root https://chromium.googlesource.com/v8/v8.git
```

Run `gclient sync` again from the project dir whenever `DEPS` changes.

# Dialects

A script selects its dialect with a magic comment, in the same style as `sourceURL`, placed before any code:

```js
//# sourceDialect=js-spa
```

Without one, the dialect is the default set by the `--source-dialect` V8 flag, which is `js-eng` (standard JavaScript) unless given. The flag is useful where a magic comment can't reach, such as the interactive d8 shell, which compiles each line as its own script. Embedders such as node accept it as a V8 option:

```shell
out/x64.debug/d8-speak --source-dialect=js-spa
```

Code compiled at runtime with `eval` or `Function` (and its async and generator variants) has no default of its own: without a magic comment in the string, it is parsed in the dialect of the script that calls it. Only when no user script is calling, such as a compile from the embedder, does it fall back to `--source-dialect`.

The supported dialect names are defined in [src/parsing/source-dialect.h](src/parsing/source-dialect.h).

Each dialect's words are listed in plain text files, one `word, token` entry per line:

- [src/parsing/keywords/](src/parsing/keywords/): reserved words (`if`, `function`, ...).
- [src/parsing/pseudokeywords/](src/parsing/pseudokeywords/): contextual identifiers the parser treats specially (`of`, `from`, `eval`, ...).

The generators in [tools/gen-keywords/](tools/gen-keywords/) turn those lists into the checked-in headers `src/parsing/keywords-*-gen.h` and `src/parsing/pseudokeywords-gen.h`. After editing a list, regenerate rather than editing the headers:

```shell
python3 tools/gen-keywords/gen-keywords-gen-h.py --dialect <dialect> [<dialect> ...]
python3 tools/gen-keywords/gen-pseudokeywords-gen-h.py  # --check only verifies the header is current
```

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

See [v8.dev/docs/test](https://v8.dev/docs/test) for the underlying test tooling.
