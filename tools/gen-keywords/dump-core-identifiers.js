// Prints the core identifier names reachable from the builtin object graph,
// one "name, name" line each, grouped by category. Run it under d8-speak with
// default flags; gen-identifiers-gen-h.py --dump does this and splices the
// output into src/parsing/identifiers/identifiers-eng.txt.
//
// Each name is listed once, under the first category that reaches it:
//   global     own keys of globalThis
//   static     own keys of builtin constructors and namespace objects
//   prototype  own keys of prototype objects
//   instance   own keys of objects that builtins create
// Symbol keys, index keys and d8 shell globals are skipped.

(function() {
  'use strict';

  // Globals installed by the d8 shell, not by V8 itself.
  const kShellGlobals = new Set([
    'version', 'print', 'printErr', 'write', 'writeFile', 'read', 'readbuffer',
    'readline', 'load', 'setTimeout', 'quit', 'testRunner', 'Realm',
    'performance', 'Worker', 'os', 'd8', 'arguments',
  ]);

  const kCategories = ['global', 'static', 'prototype', 'instance'];
  const kIdentifierName = /^[A-Za-z_$][A-Za-z0-9_$]*$/;

  const getOwnPropertyNames = Object.getOwnPropertyNames;
  const getOwnPropertyDescriptor = Object.getOwnPropertyDescriptor;
  const getPrototypeOf = Object.getPrototypeOf;

  const categoryOf = new Map();  // name -> category
  const visited = new Set();     // objects
  const queue = [];              // [object, category]

  function isObject(value) {
    return (typeof value === 'object' && value !== null) ||
        typeof value === 'function';
  }

  function addName(name, category) {
    if (!kIdentifierName.test(name)) return;
    const previous = categoryOf.get(name);
    if (previous === undefined ||
        kCategories.indexOf(category) < kCategories.indexOf(previous)) {
      categoryOf.set(name, category);
    }
  }

  function enqueue(object, category) {
    if (isObject(object) && !visited.has(object)) {
      visited.add(object);
      queue.push([object, category]);
    }
  }

  function visit(object, category) {
    for (const name of getOwnPropertyNames(object)) {
      if (object === globalThis && kShellGlobals.has(name)) continue;
      addName(name, category);
      const descriptor = getOwnPropertyDescriptor(object, name);
      if (descriptor === undefined) continue;
      if ('value' in descriptor) {
        const value = descriptor.value;
        if (name === 'prototype' || name === 'constructor') {
          enqueue(value, name === 'prototype' ? 'prototype' : 'static');
        } else {
          enqueue(value, object === globalThis ? 'static' : category);
        }
      } else {
        enqueue(descriptor.get, category);
        enqueue(descriptor.set, category);
      }
    }
    const proto = getPrototypeOf(object);
    if (proto !== null) enqueue(proto, 'prototype');
  }

  // Objects that builtins create, whose own keys and prototype chains are not
  // reachable from globalThis by property access alone.
  function instanceSeeds() {
    const seeds = [];
    const add = (make) => {
      try {
        seeds.push(make());
      } catch (e) {
        // A seed the build does not support (e.g. no Intl).
      }
    };
    add(() => function f() {});
    add(() => function* g() {});
    add(() => async function h() {});
    add(() => async function* i() {});
    add(() => (function* () {})());
    add(() => (async function* () {})());
    add(() => (function() { return arguments; })());
    add(() => (function() { 'use strict'; return arguments; })());
    add(() => class C {});
    add(() => (() => {}).bind(null));
    add(() => []);
    add(() => [].values());
    add(() => [].values().next());
    add(() => new Map().entries());
    add(() => new Set().values());
    add(() => ''[Symbol.iterator]());
    add(() => 'a'.matchAll(/a/g));
    add(() => /a/);
    add(() => /a/d.exec('a'));
    add(() => new String('a'));
    add(() => ((strings) => strings)`a`);
    add(() => new Error('e', {cause: 0}));
    add(() => new AggregateError([]));
    add(() => {
      // V8 call sites, as passed to Error.prepareStackTrace.
      const hadHook = Object.hasOwn(Error, 'prepareStackTrace');
      const hook = Error.prepareStackTrace;
      Error.prepareStackTrace = (error, callSites) => callSites[0];
      try {
        return new Error().stack;
      } finally {
        if (hadHook) {
          Error.prepareStackTrace = hook;
        } else {
          delete Error.prepareStackTrace;
        }
      }
    });
    add(() => getOwnPropertyDescriptor({a: 0}, 'a'));
    add(() => getOwnPropertyDescriptor({get a() {}, set a(v) {}}, 'a'));
    add(() => Proxy.revocable({}, {}));
    add(() => new Uint8Array(1));
    add(() => new WebAssembly.Memory({initial: 1}));
    add(() => Atomics.waitAsync(new Int32Array(new SharedArrayBuffer(4)), 0, 1));

    if (typeof Intl === 'object') {
      for (const name of getOwnPropertyNames(Intl)) {
        const ctor = Intl[name];
        if (typeof ctor !== 'function') continue;
        add(() => {
          const instance = name === 'DisplayNames' ?
              new ctor('en', {type: 'region'}) :
              name === 'Locale' ? new ctor('en') : new ctor('en');
          return instance.resolvedOptions ? instance.resolvedOptions() :
                                            instance;
        });
      }
      // Options that resolvedOptions() reports only when they are given.
      const options = (ctor, ...optionBags) => {
        for (const bag of optionBags) {
          add(() => new Intl[ctor]('en', bag).resolvedOptions());
        }
      };
      options('NumberFormat', {style: 'currency', currency: 'USD'},
              {style: 'unit', unit: 'meter'},
              {notation: 'compact', compactDisplay: 'long'},
              {minimumSignificantDigits: 1});
      options('DateTimeFormat', {dateStyle: 'short', timeStyle: 'short'},
              {era: 'short', weekday: 'short', hour: 'numeric',
               minute: 'numeric', second: 'numeric', hour12: true,
               timeZoneName: 'short', fractionalSecondDigits: 1},
              {dayPeriod: 'short'});
      options('DisplayNames', {type: 'language', languageDisplay: 'dialect'});
      add(() => new Intl.NumberFormat('en').formatToParts(1)[0]);
      add(() => new Intl.DateTimeFormat('en').formatRangeToParts(0, 1)[0]);
      add(() => new Intl.Segmenter('en').segment('a').containing(0));
      add(() => new Intl.Segmenter('en', {granularity: 'word'})
                    .segment('a').containing(0));
      add(() => new Intl.Locale('en').textInfo);
      add(() => new Intl.Locale('en').weekInfo);
    }
    return seeds;
  }

  enqueue(globalThis, 'global');
  for (const seed of instanceSeeds()) enqueue(seed, 'instance');

  while (queue.length > 0) {
    const [object, category] = queue.shift();
    visit(object, category);
  }

  const lines = [];
  for (const category of kCategories) {
    const names = [...categoryOf].filter(([, c]) => c === category)
                      .map(([name]) => name)
                      .sort();
    lines.push(`# ${category}`);
    for (const name of names) lines.push(`${name}, ${name}`);
    lines.push('');
  }
  print(lines.join('\n').trimEnd());
})();
