// Tests where an embedder's vocabulary (v8::V8::SetEmbedderIdentifiers) is
// core besides on marked objects: imports from marked modules, options
// objects, wrapper parameters, and the names of the embedder's functions.

#include <map>
#include <string>
#include <vector>

#include "include/v8-container.h"
#include "include/v8-exception.h"
#include "include/v8-function.h"
#include "include/v8-initialization.h"
#include "include/v8-message.h"
#include "include/v8-script.h"
#include "include/v8-source-dialect.h"
#include "src/api/api-inl.h"
#include "src/objects/synthetic-module-inl.h"
#include "src/parsing/source-dialect.h"
#include "src/snapshot/code-serializer.h"
#include "test/unittests/test-utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace v8 {

namespace {

constexpr EmbedderIdentifiers::Identifier kIdentifiers[] = {
    {"readFile", EmbedderIdentifiers::kProperty},
    {"encoding", EmbedderIdentifiers::kProperty},
    {"pid", EmbedderIdentifiers::kProperty},
    {"require", EmbedderIdentifiers::kWrapperParameter},
};
constexpr const char* kSpaSpellings[] = {
    "leeArchivo",
    "codificaci\xC3\xB3n",
    "pid",
    "requiere",
};
constexpr EmbedderIdentifiers::Dialect kDialects[] = {
    {"js-spa", kSpaSpellings}};
constexpr EmbedderIdentifiers::Identifier kBuiltinIdentifiers[] = {
    {"exports", EmbedderIdentifiers::kWrapperParameter},
    {"module", EmbedderIdentifiers::kWrapperParameter},
};
constexpr EmbedderIdentifiers kEmbedderIdentifiers = {
    kIdentifiers,        arraysize(kIdentifiers),
    kDialects,           arraysize(kDialects),
    kBuiltinIdentifiers, arraysize(kBuiltinIdentifiers)};

// Registers the vocabulary before the fixtures that initialize V8.
class RegistersEmbedderIdentifiers : public ::testing::Test {
 public:
  RegistersEmbedderIdentifiers() {
    V8::SetEmbedderIdentifiers(&kEmbedderIdentifiers);
  }
};

constexpr const char* kEng = "js-eng";
constexpr const char* kSpa = "js-spa";

// Whether a script is part of the embedder.
enum class Owner { kUser, kEmbedder };

class SourceDialectEmbedderTest
    : public WithContextMixin<WithIsolateScopeMixin<WithIsolateMixin<
          WithDefaultPlatformMixin<RegistersEmbedderIdentifiers>>>> {
 public:
  SourceDialectEmbedderTest() { modules_ = &module_map_; }
  ~SourceDialectEmbedderTest() override { modules_ = nullptr; }

 protected:
  Local<String> Str(const char* utf8) {
    return String::NewFromUtf8(v8_isolate(), utf8).ToLocalChecked();
  }

  std::string ToStd(Local<Value> value) {
    return *String::Utf8Value(v8_isolate(), value);
  }

  ScriptOrigin Origin(const char* name, const char* dialect, Owner owner,
                      bool is_module = false) {
    return ScriptOrigin(v8_isolate(), Str(name), 0, 0, false, -1,
                        Local<Value>(), false, false, is_module, Local<Data>(),
                        Str(dialect), owner == Owner::kEmbedder);
  }

  // Runs |source|, and returns its value, or the exception, as a string.
  std::string Run(const char* dialect, const char* source,
                  Owner owner = Owner::kUser) {
    TryCatch try_catch(v8_isolate());
    ScriptOrigin origin = Origin("script.js", dialect, owner);
    ScriptCompiler::Source script_source(Str(source), origin);
    Local<Script> script;
    Local<Value> result;
    if (!ScriptCompiler::Compile(context(), &script_source).ToLocal(&script) ||
        !script->Run(context()).ToLocal(&result)) {
      return ToStd(try_catch.Exception());
    }
    return ToStd(result);
  }

  // Modules, by the specifier that others import them with.

  Local<Module> AddModule(const char* specifier, const char* dialect,
                          const char* source) {
    ScriptOrigin origin = Origin(specifier, dialect, Owner::kUser, true);
    ScriptCompiler::Source script_source(Str(source), origin);
    Local<Module> module =
        ScriptCompiler::CompileModule(v8_isolate(), &script_source)
            .ToLocalChecked();
    module_map_[specifier] = module;
    return module;
  }

  // The value of each export is its name after "core ".
  Local<Module> AddSyntheticModule(const char* specifier,
                                   const std::vector<const char*>& names) {
    std::vector<Local<String>> export_names;
    for (const char* name : names) export_names.push_back(Str(name));
    Local<Module> module = Module::CreateSyntheticModule(
        v8_isolate(), Str(specifier), export_names, EvaluateSyntheticModule);
    module_map_[specifier] = module;
    return module;
  }

  // Runs a module with |source|, and returns its export x, or the exception,
  // as a string.
  std::string Import(const char* dialect, const char* source) {
    TryCatch try_catch(v8_isolate());
    Local<Module> module = AddModule("main", dialect, source);
    if (module->InstantiateModule(context(), ResolveModule).IsNothing()) {
      return ToStd(try_catch.Exception());
    }
    Local<Promise> promise =
        module->Evaluate(context()).ToLocalChecked().As<Promise>();
    v8_isolate()->PerformMicrotaskCheckpoint();
    if (promise->State() != Promise::kFulfilled) {
      return ToStd(promise->Result());
    }
    Local<Value> x = module->GetModuleNamespace()
                         .As<Object>()
                         ->Get(context(), Str("x"))
                         .ToLocalChecked();
    return ToStd(x);
  }

  static MaybeLocal<Module> ResolveModule(Local<Context> context,
                                          Local<String> specifier,
                                          Local<FixedArray> import_assertions,
                                          Local<Module> referrer) {
    auto it = modules_->find(
        *String::Utf8Value(context->GetIsolate(), specifier));
    CHECK(it != modules_->end());
    return it->second;
  }

  static MaybeLocal<Promise> ImportDynamically(
      Local<Context> context, Local<Data> host_defined_options,
      Local<Value> resource_name, Local<String> specifier,
      Local<FixedArray> import_assertions) {
    Local<Module> module = ResolveModule(context, specifier, import_assertions,
                                         Local<Module>())
                               .ToLocalChecked();
    CHECK(module->InstantiateModule(context, ResolveModule).FromJust());
    USE(module->Evaluate(context).ToLocalChecked());
    Local<Promise::Resolver> resolver =
        Promise::Resolver::New(context).ToLocalChecked();
    CHECK(resolver->Resolve(context, module->GetModuleNamespace()).FromJust());
    return resolver->GetPromise();
  }

  // Defines the embedder's function convert, which returns the options object
  // that it receives as the embedder would read it.
  void DefineConvert() {
    SetGlobalProperty(
        "convert",
        Function::New(context(),
                      [](const FunctionCallbackInfo<Value>& info) {
                        Local<Object> options;
                        if (info[0]
                                .As<Object>()
                                ->SourceDialectOptions(
                                    info.GetIsolate()->GetCurrentContext())
                                .ToLocal(&options)) {
                          info.GetReturnValue().Set(options);
                        }
                      })
            .ToLocalChecked());
  }

  Local<Function> CompileWrapped(
      const char* dialect, const char* source,
      ScriptCompiler::CachedData* cached_data = nullptr) {
    ScriptOrigin origin = Origin("module.cjs", dialect, Owner::kUser);
    ScriptCompiler::Source script_source(Str(source), origin, cached_data);
    Local<String> parameters[] = {Str("exports"), Str("require"), Str("module"),
                                  Str("other")};
    Local<Function> function =
        ScriptCompiler::CompileFunction(
            context(), &script_source, arraysize(parameters), parameters, 0,
            nullptr,
            cached_data == nullptr ? ScriptCompiler::kNoCompileOptions
                                   : ScriptCompiler::kConsumeCodeCache)
            .ToLocalChecked();
    if (cached_data != nullptr) EXPECT_FALSE(cached_data->rejected);
    return function;
  }

  // Calls a function from CompileWrapped, and returns exports.x as a string.
  std::string CallWrapped(Local<Function> function) {
    Run(kEng,
        "var exports_ = {}, module_ = {exports: exports_};"
        "function require_(name) { return 'required ' + name; }");
    Local<Object> global = context()->Global();
    auto get = [&](const char* name) {
      return global->Get(context(), Str(name)).ToLocalChecked();
    };
    Local<Value> arguments[] = {get("exports_"), get("require_"),
                                get("module_"), Str("other")};
    arguments[2].As<Object>()->MarkSourceDialectCore();
    function->Call(context(), global, arraysize(arguments), arguments)
        .ToLocalChecked();
    return Run(kEng, "exports_.x");
  }

 private:
  static MaybeLocal<Value> EvaluateSyntheticModule(Local<Context> context,
                                                   Local<Module> module) {
    Isolate* isolate = context->GetIsolate();
    i::Handle<i::FixedArray> names(
        i::SyntheticModule::cast(*Utils::OpenHandle(*module)).export_names(),
        reinterpret_cast<i::Isolate*>(isolate));
    for (int i = 0; i < names->length(); i++) {
      Local<String> name = Utils::ToLocal(
          i::handle(i::String::cast(names->get(i)),
                    reinterpret_cast<i::Isolate*>(isolate)));
      Local<String> value = String::Concat(
          isolate, String::NewFromUtf8Literal(isolate, "core "), name);
      CHECK(module->SetSyntheticModuleExport(isolate, name, value).FromJust());
    }
    Local<Promise::Resolver> resolver =
        Promise::Resolver::New(context).ToLocalChecked();
    CHECK(resolver->Resolve(context, Undefined(isolate)).FromJust());
    return resolver->GetPromise();
  }

  using ModuleMap = std::map<std::string, Local<Module>>;
  ModuleMap module_map_;
  static ModuleMap* modules_;
};

// static
SourceDialectEmbedderTest::ModuleMap* SourceDialectEmbedderTest::modules_ =
    nullptr;

std::string NoExport(const char* specifier, const char* name) {
  return std::string("SyntaxError: The requested module '") + specifier +
         "' does not provide an export named '" + name + "'";
}

}  // namespace

TEST_F(SourceDialectEmbedderTest, ImportsFromMarkedModule) {
  AddSyntheticModule("fs", {"readFile", "log", "pid"})->MarkSourceDialectCore();

  EXPECT_EQ("core readFile",
            Import(kSpa, "importa {leeArchivo} desde 'fs';"
                         "exporta const x = leeArchivo;"));
  EXPECT_EQ("core readFile",
            Import(kSpa, "importa {leeArchivo como f} desde 'fs';"
                         "exporta const x = f;"));
  // V8's own core identifiers, and a name that js-spa spells canonically.
  EXPECT_EQ("core log core pid",
            Import(kSpa, "importa {reg, pid} desde 'fs';"
                         "exporta const x = reg + ' ' + pid;"));
  // The canonical name is a custom name.
  EXPECT_EQ(NoExport("fs", "readFile"),
            Import(kSpa, "importa {readFile} desde 'fs';"));

  EXPECT_EQ("core readFile", Import(kEng, "import {readFile} from 'fs';"
                                          "export const x = readFile;"));
  EXPECT_EQ(NoExport("fs", "leeArchivo"),
            Import(kEng, "import {leeArchivo} from 'fs';"));
}

TEST_F(SourceDialectEmbedderTest, ImportsFromUnmarkedModule) {
  AddSyntheticModule("fs", {"readFile", "log"});
  EXPECT_EQ("core readFile", Import(kSpa, "importa {readFile} desde 'fs';"
                                          "exporta const x = readFile;"));
  EXPECT_EQ(NoExport("fs", "leeArchivo"),
            Import(kSpa, "importa {leeArchivo} desde 'fs';"));
  EXPECT_EQ("undefined core log",
            Import(kSpa, "importa * como fs desde 'fs';"
                         "exporta const x = fs.reg + ' ' + fs.log;"));
}

TEST_F(SourceDialectEmbedderTest, ImportsThroughStarExports) {
  AddSyntheticModule("fs", {"readFile", "log"})->MarkSourceDialectCore();
  const char* spa_import =
      "importa {leeArchivo} desde 'star'; exporta const x = leeArchivo;";
  const char* eng_import =
      "import {readFile} from 'star'; export const x = readFile;";
  // Each importer resolves the same name, whichever comes first.
  for (bool spa_first : {true, false}) {
    AddModule("star", kEng, "export * from 'fs';");
    if (spa_first) EXPECT_EQ("core readFile", Import(kSpa, spa_import));
    EXPECT_EQ("core readFile", Import(kEng, eng_import));
    EXPECT_EQ("core readFile", Import(kSpa, spa_import));
    EXPECT_EQ(NoExport("star", "leeArchivo"),
              Import(kEng, "import {leeArchivo} from 'star';"));
    EXPECT_EQ(NoExport("star", "readFile"),
              Import(kSpa, "importa {readFile} desde 'star';"));
    EXPECT_EQ("log,readFile",
              Import(kEng, "import * as ns from 'star';"
                           "export const x = Object.keys(ns).join();"));
  }

  // Through two modules that also export each other.
  AddModule("a", kEng, "export * from 'b'; export * from 'fs';");
  AddModule("b", kSpa, "exporta * desde 'a';");
  EXPECT_EQ("core readFile", Import(kSpa, "importa {leeArchivo} desde 'b';"
                                          "exporta const x = leeArchivo;"));
}

TEST_F(SourceDialectEmbedderTest, UserExportsAreAsWritten) {
  AddSyntheticModule("fs", {"readFile", "log"})->MarkSourceDialectCore();

  // An indirect export imports in the module's dialect, and exports its name.
  AddModule("named", kSpa,
            "exporta {leeArchivo, reg como otro} desde 'fs';");
  EXPECT_EQ("core readFile core log",
            Import(kEng, "import {leeArchivo, otro} from 'named';"
                         "export const x = leeArchivo + ' ' + otro;"));
  EXPECT_EQ("core readFile", Import(kSpa, "importa {leeArchivo} desde 'named';"
                                          "exporta const x = leeArchivo;"));
  EXPECT_EQ(NoExport("named", "readFile"),
            Import(kEng, "import {readFile} from 'named';"));

  // A module's own export replaces the core export of the same name.
  AddModule("own", kEng,
            "export * from 'fs'; export const readFile = 'own';");
  EXPECT_EQ("own", Import(kSpa, "importa {readFile} desde 'own';"
                                "exporta const x = readFile;"));
  EXPECT_EQ(NoExport("own", "leeArchivo"),
            Import(kSpa, "importa {leeArchivo} desde 'own';"));
  EXPECT_EQ("core log", Import(kSpa, "importa {reg} desde 'own';"
                                     "exporta const x = reg;"));

  // Where a module also exports the spelling, both names are as written.
  AddModule("both", kEng,
            "export * from 'fs'; export const leeArchivo = 'own';");
  EXPECT_EQ("own core readFile",
            Import(kSpa, "importa {leeArchivo, readFile} desde 'both';"
                         "exporta const x = leeArchivo + ' ' + readFile;"));
  EXPECT_EQ("own core readFile",
            Import(kSpa, "importa * como ns desde 'both';"
                         "exporta const x = ns.leeArchivo + ' ' + "
                         "ns.readFile;"));
  // In the order of the stored names.
  EXPECT_EQ("leeArchivo,reg,readFile,",
            Import(kSpa, "importa * como ns desde 'both'; sea x = '';"
                         "por (const k en ns) x += k + ',';"
                         "exporta {x};"));
}

TEST_F(SourceDialectEmbedderTest, MarkedModuleNamespace) {
  AddSyntheticModule("fs", {"readFile", "log"})->MarkSourceDialectCore();
  AddModule("star", kEng, "export * from 'fs';");
  for (const char* specifier : {"fs", "star"}) {
    std::string import =
        std::string("importa * como ns desde '") + specifier + "';";
    // Often enough for inline caches to take part.
    EXPECT_EQ("core readFile undefined",
              Import(kSpa, (import + "sea x;"
                                     "función f() {"
                                     "  devuelve ns.leeArchivo + ' ' + "
                                     "ns.readFile;"
                                     "}"
                                     "por (sea i = 0; i < 2000; i++) x = f();"
                                     "exporta {x};")
                               .c_str()));
    EXPECT_EQ("core readFile true false",
              Import(kSpa, (import + "const {leeArchivo} = ns;"
                                     "exporta const x = leeArchivo + ' ' + "
                                     "('leeArchivo' en ns) + ' ' + "
                                     "('readFile' en ns);")
                               .c_str()));
    // In the order of the stored names, log and readFile.
    EXPECT_EQ("reg,leeArchivo,",
              Import(kSpa, (import + "sea x = '';"
                                     "por (const k en ns) x += k + ',';"
                                     "exporta {x};")
                               .c_str()));
  }

  v8_isolate()->SetHostImportModuleDynamicallyCallback(ImportDynamically);
  EXPECT_EQ("core readFile",
            Import(kSpa, "const ns = espera importa('fs');"
                         "exporta const x = ns.leeArchivo;"));
}

TEST_F(SourceDialectEmbedderTest, MarksOnlyNewSyntheticModules) {
  Local<Module> source_text = AddModule("m", kEng, "");
  EXPECT_DEATH_IF_SUPPORTED(source_text->MarkSourceDialectCore(),
                            "Only a SyntheticModule");
  Local<Module> fs = AddSyntheticModule("fs", {"readFile"});
  fs->MarkSourceDialectCore();
  fs->MarkSourceDialectCore();
  CHECK(fs->InstantiateModule(context(), ResolveModule).FromJust());
  EXPECT_DEATH_IF_SUPPORTED(fs->MarkSourceDialectCore(),
                            "already instantiated");
}

TEST_F(SourceDialectEmbedderTest, ScriptOriginFlag) {
  Run(kEng, "function user() {}");
  Run(kEng, "function core() {} var evaluated = eval('(function() {})');",
      Owner::kEmbedder);
  auto is_embedder_core = [&](const char* name) {
    return context()
        ->Global()
        ->Get(context(), Str(name))
        .ToLocalChecked()
        .As<Function>()
        ->GetScriptOrigin()
        .Options()
        .IsEmbedderCore();
  };
  EXPECT_FALSE(is_embedder_core("user"));
  EXPECT_TRUE(is_embedder_core("core"));
  EXPECT_TRUE(is_embedder_core("evaluated"));

  // The compilation cache keeps the two apart.
  for (Owner owner : {Owner::kUser, Owner::kEmbedder, Owner::kUser}) {
    Run(kEng, "function same() {}", owner);
    EXPECT_EQ(owner == Owner::kEmbedder, is_embedder_core("same"));
  }

  // So do code caches.
  i::Handle<i::String> source = Utils::OpenHandle(*Str("x"));
  EXPECT_NE(
      i::SerializedCodeData::SourceHash(source, ScriptOriginOptions(),
                                        i::SourceDialect::kJsEng),
      i::SerializedCodeData::SourceHash(
          source, ScriptOriginOptions(false, false, false, false, true),
          i::SourceDialect::kJsEng));
}

TEST_F(SourceDialectEmbedderTest, FunctionNames) {
  const char* source = "function readFile() {} function log() {} "
                       "function other() {}";
  const char* spa_names =
      "leeArchivo.nombre + ' ' + reg.nombre + ' ' + otra.nombre";
  Run(kEng, source, Owner::kEmbedder);
  Run(kEng, "var leeArchivo = readFile, reg = log, otra = other;");
  EXPECT_EQ("leeArchivo reg other", Run(kSpa, spa_names));
  EXPECT_EQ("readFile log", Run(kEng, "readFile.name + ' ' + log.name"));

  // The names of user functions are as written.
  Run(kEng, source, Owner::kUser);
  Run(kEng, "leeArchivo = readFile, reg = log, otra = other;");
  EXPECT_EQ("readFile log other", Run(kSpa, spa_names));
}

TEST_F(SourceDialectEmbedderTest, Options) {
  DefineConvert();
  Run(kEng,
      "function encodingOf(o) { return String(convert(o).encoding); }"
      "function isSame(o) { return convert(o) === o; }"
      "function keysOf(o) { return Object.keys(convert(o)).join(); }"
      "function nested(o) { return [o].map((o) => encodingOf(o))[0]; }",
      Owner::kEmbedder);
  Run(kEng, "function engUser(o) { return encodingOf(o); }");

  const char* kOwn = "encodingOf({codificación: 'utf8'})";
  EXPECT_EQ("utf8", Run(kSpa, kOwn));
  EXPECT_EQ("utf8", Run(kSpa, "nested({codificación: 'utf8'})"));
  // Only the caller's spelling counts.
  EXPECT_EQ("undefined", Run(kSpa, "encodingOf({encoding: 'utf8'})"));
  EXPECT_EQ("utf8", Run(kEng, "encodingOf({encoding: 'utf8'})"));
  EXPECT_EQ("undefined", Run(kEng, kOwn));
  // The caller is the nearest code that is not the embedder's.
  EXPECT_EQ("undefined", Run(kSpa, "engUser({codificación: 'utf8'})"));

  // Other keys stay, in order. value is a custom name in js-spa.
  EXPECT_EQ("a,encoding,value,b",
            Run(kSpa, "keysOf({a: 1, codificación: 2, encoding: 3, valor: 4, "
                      "value: 5, b: 6})"));
  EXPECT_EQ("true", Run(kEng, "isSame({encoding: 1})"));
  EXPECT_EQ("true", Run(kSpa, "isSame({a: 1, pid: 2, valor: 3})"));
  EXPECT_EQ("false", Run(kSpa, "isSame({codificación: 1})"));

  // Inherited spellings.
  EXPECT_EQ("heredada", Run(kSpa, "encodingOf({__proto__: {codificación: "
                                  "'heredada'}})"));
  EXPECT_EQ("propia", Run(kSpa, "encodingOf({codificación: 'propia', "
                                "__proto__: {codificación: 'heredada'}})"));
  EXPECT_EQ("a", Run(kSpa, "keysOf({a: 1, __proto__: {codificación: 1}})"));
  EXPECT_EQ("de clase",
            Run(kSpa, "clase Opciones { ten codificación() { devuelve "
                      "'de clase'; } } encodingOf(nuevo Opciones())"));

  // The prototype stays.
  Run(kEng, "function convertedIs(o, c) { return convert(o) instanceof c; }",
      Owner::kEmbedder);
  EXPECT_EQ("true", Run(kSpa, "convertedIs(nuevo Opciones(), Opciones)"));

  // Getters run once, when the object is converted.
  Run(kEng,
      "function readTwice(o) { o = convert(o); return o.encoding + o.encoding; "
      "}",
      Owner::kEmbedder);
  EXPECT_EQ("11", Run(kSpa, "var n = 0; readTwice({ten codificación() { "
                            "devuelve '' + ++n; }})"));
  EXPECT_EQ("no", Run(kSpa, "encodingOf({ten codificación() { lanza 'no'; "
                            "}})"));

  // A proxy's target decides what its keys are.
  Run(kEng, "var ProxyOf = (o) => new Proxy(o, {});");
  EXPECT_EQ("utf8", Run(kSpa, "encodingOf(ProxyOf({codificación: 'utf8'}))"));
  EXPECT_EQ("heredada", Run(kSpa, "encodingOf(ProxyOf({__proto__: "
                                  "{codificación: 'heredada'}}))"));

  // The keys of a marked object are already canonical.
  Run(kEng, "var marked = {encoding: 'core'};");
  context()
      ->Global()
      ->Get(context(), Str("marked"))
      .ToLocalChecked()
      .As<Object>()
      ->MarkSourceDialectCore();
  EXPECT_EQ("core true",
            Run(kSpa, "encodingOf(marked) + ' ' + isSame(marked)"));

  // Without JavaScript on the stack.
  Local<Object> options = Object::New(v8_isolate());
  EXPECT_TRUE(options->StrictEquals(
      options->SourceDialectOptions(context()).ToLocalChecked()));
}

TEST_F(SourceDialectEmbedderTest, WrapperParameters) {
  const char* spa_source =
      "función interna() { devuelve requiere('a') + ' ' + tipode require; }"
      "expos.x = interna() + ' ' + (módulo.expos === expos) + ' ' + other;";
  Local<Function> spa = CompileWrapped(kSpa, spa_source);
  EXPECT_EQ("required a undefined true other", CallWrapped(spa));
  std::string text = ToStd(spa);
  EXPECT_EQ(0u, text.find("function (expos, requiere, m\xC3\xB3"
                          "dulo, other) {"))
      << text;

  // A magic comment selects the dialect too.
  EXPECT_EQ("required a",
            CallWrapped(CompileWrapped(
                kEng, "//# sourceDialect=js-spa\nexpos.x = requiere('a');")));

  const char* eng_source =
      "exports.x = require('a') + ' ' + typeof requiere + ' ' + "
      "(module.exports === exports);";
  Local<Function> eng = CompileWrapped(kEng, eng_source);
  EXPECT_EQ("required a undefined true", CallWrapped(eng));
  text = ToStd(eng);
  EXPECT_EQ(0u, text.find("function (exports, require, module, other) {"))
      << text;

  // From a code cache.
  ScriptCompiler::CachedData* cache =
      ScriptCompiler::CreateCodeCacheForFunction(spa);
  Local<Function> cached = CompileWrapped(
      kSpa, spa_source,
      new ScriptCompiler::CachedData(cache->data, cache->length));
  EXPECT_EQ("required a undefined true other", CallWrapped(cached));
  EXPECT_EQ(ToStd(spa), ToStd(cached));
  delete cache;
}

}  // namespace v8
