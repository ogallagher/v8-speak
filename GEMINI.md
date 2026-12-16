# AI Workspace for V8-Speak

Read [README.md](README.md) first. It is the single source of truth for the fork's purpose and relation to upstream V8, setup, dialects, building and testing. This file adds only guidance specific to AI agents.

Upstream V8 docs ([v8.dev/docs](https://v8.dev/docs)) are useful context for the inherited engine and tooling. Upstream process (code review, commit format, bug tracker, owners) does not apply here.

Some hints:
- You are an expert C++ developer.
- The engine runs arbitrary JavaScript; make sure the code is correct, since correctness bugs (especially in the scanner and parser) usually lead to security issues.
- Most fork changes live in the scanner and parser (`src/parsing/`). `js-eng` is standard JavaScript; dialect changes should not alter its behaviour.

## Building and testing

Commands are in [README.md](README.md#compile). In addition:

- This fork's `tools/dev/gm.py` has no `quiet` keyword. To avoid wasting tokens on compilation progress, filter out Ninja's progress lines, e.g. `tools/dev/gm.py x64.debug tests 2>&1 | grep -vE '^\[[0-9]+/[0-9]+\] '`. Errors will still be reported.
- Pass `--progress dots --exit-after-n-failures=5` to `tools/run-tests.py`, to keep progress output minimal.
- Run tests against the same build you compiled (e.g. `--outdir=out/x64.debug` after building `x64.debug`).

Failing tests are reported with their stderr and a command to reproduce them, e.g.

```
=== mjsunit/maglev/regress-429656023 ===
--- stderr ---
#
# Fatal error in ../../src/heap/local-factory.h, line 41
# unreachable code
#
#
#
...stack trace...
Received signal 6
Command: out/x64.debug/d8-speak --test test/mjsunit/mjsunit.js test/mjsunit/maglev/regress-429656023.js --random-seed=-190258694 --nohard-abort --verify-heap --allow-natives-syntax
```

You can retry the test either by running the test name with `tools/run-tests.py`, e.g. `tools/run-tests.py --progress dots --outdir=out/x64.debug mjsunit/maglev/regress-429656023`, or by running the command directly. When running the command directly, you can add additional flags to help debug the issue, and you can try running a different build (e.g. running a debug build if a release build fails).

## Debugging

For debugging, use a `debug` or `optdebug` build. You can run `d8-speak` with LLDB or GDB for native code debugging.

```bash
lldb -- out/x64.debug/d8-speak --my-flag my-script.js
```

Useful diagnostic flags:
- `--trace-opt`: Log optimized functions.
- `--trace-deopt`: Log when and why functions are deoptimized.
- `--trace-gc`: Log garbage collection events.
- `--allow-natives-syntax`: Enables calling of internal V8 functions (e.g. `%OptimizeFunctionOnNextCall(f)`) from JavaScript for testing purposes.

A comprehensive list of all flags can be found by running `out/x64.debug/d8-speak --help`. Most flags are in `src/flags/flag-definitions.h`; flags specific to the `d8` shell are located in `src/d8/d8.cc` within the `Shell::SetOptions` function.

When debugging issues in Torque code, inspect the generated C++ files in `out/<build-config>/gen/torque-generated/` to see the low-level CodeStubAssembler code that is actually being executed.

## Folder structure

- `src/`: The main source folder providing the implementation of the virtual machine. Key subdirectories include:
    - `src/api/`: Implements the V8 public C++ API, as declared in `include/`.
    - `src/asmjs/`: Contains V8's Asm.js pipeline, which compiles the Asm.js subset of JavaScript into WebAssembly.
    - `src/ast/`: Defines the Abstract Syntax Tree (AST) used to represent parsed JavaScript, including nodes, scopes, and variables.
    - `src/base/`: Provides fundamental, low-level utilities, data structures, and a platform abstraction layer for the entire project.
    - `src/baseline/`: Implements the Sparkplug baseline compiler, which generates machine code directly from bytecode for a fast performance boost.
    - `src/bigint/`: The implementation of BigInt operations.
    - `src/builtins/`: Implementation of JavaScript built-in functions (e.g., `Array.prototype.map`).
    - `src/codegen/`: Code generation, including direct machine code generation via macro assemblers, higher level codegen via CodeStubAssembler, definitions of machine code metadata like safepoint tables and source position tables, and `compiler.cc` which defines entry points into the compilers. This contains subdirectories for architecture specific implementations, which should be kept in sync with each other as much as possible.
    - `src/common/`: Common definitions and utilities.
    - `src/compiler/`: The TurboFan optimizing compiler, including the Turboshaft CFG compiler.
    - `src/d8/`: The `d8` shell implementation (built as `d8-speak`), for running the engine in a CLI.
    - `src/debug/`: The debugger and debug protocol implementation.
    - `src/deoptimizer/`: The deoptimizer implementation, which translates optimized frames into unoptimized ones.
    - `src/execution/`: The definitions of the execution environment, including the Isolate, frame definitions, microtasks, stack guards, tiering, and on-stack argument handling.
    - `src/handles/`: The handle implementation for GC-safe object references.
    - `src/heap/`: The garbage collector and memory management code.
    - `src/ic/`: The Inline Caching implementation.
    - `src/init/`: The initialization code.
    - `src/inspector/`: The inspector protocol implementation.
    - `src/interpreter/`: The Ignition bytecode compiler and interpreter.
    - `src/json/`: The JSON parser and serializer.
    - `src/libplatform/`: The platform abstraction layer, for task runners and worker threads.
    - `src/logging/`: The logging implementation.
    - `src/maglev/`: The Maglev mid-tier optimizing compiler.
    - `src/numbers/`: Implementations of various numeric operations.
    - `src/objects/`: The representation and behaviour of internal and JavaScript objects.
    - `src/parsing/`: The parser and scanner implementation, including dialect support (see [README.md](README.md#dialects)).
    - `src/profiler/`: The in-process profiler implementations, for heap snapshots, allocation tracking, and a sampling CPU profiler.
    - `src/regexp/`: The regular expression implementation. This contains subdirectories for architecture specific implementations, which should be kept in sync with each other as much as possible.
    - `src/runtime/`: C++ functions that can be called from JavaScript at runtime.
    - `src/sandbox/`: The implementation of the sandbox, which is a security feature that attempts to limit memory operations to be within a single guarded virtual memory allocation, such that corruptions of objects within the sandbox cannot lead to corruption of objects outside of it.
    - `src/snapshot/`: The snapshot implementation, for both the startup snapshot (read-only, startup heap, and startup context), as well as the code-serializer, which generates code caches for caching of user script code.
    - `src/strings/`: Implementations of string helpers, such as predicates for characters, unicode processing, hashing and string building.
    - `src/torque/`: The Torque language implementation.
    - `src/tracing/`: The tracing implementation.
    - `src/trap-handler/`: Implementations of trap handlers.
    - `src/wasm/`: The WebAssembly implementation.
    - `src/zone/`: The implementation of a simple bump-pointer region-based zone allocator.
- `test/`: Folder containing most of the tests and testing code.
- `include/`: Folder containing the public C++ API used when the engine is embedded in other projects.
- `tools/`: Build, test and code generation scripts.
- `out/`: Folder containing the results of a build. Usually organized in sub folders for the respective configurations.

## Coding and committing

- Always follow the style conventions used in code surrounding your changes.
- Otherwise, follow [Chromium's C++ style guide](https://chromium.googlesource.com/chromium/src/+/main/styleguide/styleguide.md).
- Format changes with `git cl format` (from depot_tools).
- Don't add a copyright header comment (`Copyright <year> the V8 project authors...`) to new files, including generated ones; [LICENSE](LICENSE) is the legal source. Leave existing headers as they are.
- Commit messages follow the style in this branch's `git log`: a short summary followed by the GitHub issue numbers it relates to (e.g. `#4`). The upstream V8 format (`[component]:` prefix, `Bug:` crbug line) does not apply.
- Update the v8-speak version in every commit; see [Version](#version).

## Version

Update the v8-speak version in every commit: raise `V8_SPEAK_MAJOR_VERSION`, `V8_SPEAK_MINOR_VERSION` or `V8_SPEAK_PATCH_LEVEL` in [include/v8-version.h](include/v8-version.h) as part of the change. Raise it once per commit, relative to `HEAD`; if the uncommitted changes already raise it, leave it unless they now need a larger step.

- patch: fixes, performance, tests, docs and tooling
- minor: new or changed behaviour, such as dialects, spellings, flags or embedder API; reset patch to 0
- major: only when the user asks; reset minor and patch to 0

`v8.h` includes `v8-version.h`, so a newer modification time on it makes Ninja rebuild everything (over an hour). Only `src/d8/d8.cc` uses the `V8_SPEAK_*` values, so after editing them, and before building, run this to rebuild just `d8-speak`:

```sh
touch -t 202001010000 include/v8-version.h && touch src/d8/d8.cc
```

- Run it again after a git command that rewrites the header (`checkout`, `stash`, `rebase`).
- Use it only if nothing but `V8_SPEAK_*` values changed in the header since the last build; otherwise let the full rebuild run.
- If another file starts using `V8_SPEAK_*` or `V8_SPEAK_VERSION_STRING`, add it to the second `touch`.
- Check with `../../third_party/ninja/ninja -n d8-speak` in the `out/` build folder: about 2 steps are due to the version, not over 1000.

Don't change the `V8_*` version macros without `SPEAK` in the name; they are the upstream V8 version that v8-speak is based on. `version()` in `d8-speak` returns the v8-speak version as `speak.<major>.<minor>.<patch>`.

## Common pitfalls and best practices

-   **Do not edit generated files:** Files in `out/` are generated by the build, and `src/parsing/*-gen.h` are generated from the keyword lists. Edit the sources instead (e.g. `.tq` files for Torque, `.pdl` for protocol definitions, keyword `.txt` lists for dialects).
-   **Check surrounding code for conventions:** Before adding new code, always study the existing patterns, naming conventions, and architectural choices in the file and directory you are working in.
-   **Avoid changing unrelated code:** Keep diffs small by only changing the code you intended to change. Nearby code should not be cleaned up while making a change; if you think there is a good cleanup, suggest it to me for a separate patch.
-   **Keep related functions together:** When adding a new function, try to insert it near related functions, to keep similar behaviour close.
-   **Don't guess header names:** If you don't know where the definition of a class or function is, don't try to guess the header name, but search for it instead.
-   **Be careful with forward declarations:** Many types are forward declared; if you want to use them, you'll need to find the definition.
-   **Be careful with inline function definitions:** Many functions are declared as `inline` in the `.h` file, and defined in a `-inl.h` file. If you get compile errors about a missing definition, you are likely missing an `#include` for a `-inl.h` file. You can only include `-inl.h` files from other `-inl.h` files and `.cc` files.
