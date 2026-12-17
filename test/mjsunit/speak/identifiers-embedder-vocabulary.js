// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan
// Flags: --test-embedder-identifiers

// Identifiers that the embedder registered (v8::V8::SetEmbedderIdentifiers)
// take its spellings in each dialect, on objects that it marks as core, and for
// its globals, in the global scope. The vocabulary is in
// test/mjsunit/speak/embedder/.

load('test/mjsunit/speak/dialect-case.js');

const {markCore} = d8.dialect;

// Evaluates a script in the current realm.
function evalScript(dialect, source) {
  return Realm.eval(Realm.current(),
                    `//# sourceDialect=${dialect}\n${source}`);
}

function nuevoProceso() {
  return {
    argv: ['d8'],
    exitCode: 3,
    pid: 7,
    readFile(x) { return 'file ' + x; },
    export: 'exported',
    diagnosticReportExcludesNetworkInterfaces: true,
    log: 'log',
    propio: 1,
  };
}

const leeArgv = evalWithDialect('js-spa', `(o) => o.argumentosLínea`);
const leeCanonico = evalWithDialect('js-spa', `(o) => o.argv`);

// On objects that are not marked, the words are as written.
{
  const o = nuevoProceso();
  assertEquals(undefined, leeArgv(o));
  assertEquals(['d8'], leeCanonico(o));
  assertEquals(1, evalWithDialect('js-spa', `({argumentosLínea: 1})`)
                      ['argumentosLínea']);
}

// Nor are they core on the engine's own objects, which the embedder's words do
// not describe.
{
  Math.argv = 'plano';
  assertEquals('plano', evalWithDialect('js-spa', `Mat.argv`));
  assertEquals(undefined, evalWithDialect('js-spa', `Mat.argumentosLínea`));
  delete Math.argv;
  function f() {}
  f.argv = 'plano';
  assertEquals('plano', leeCanonico(f));
}

// On marked objects, the spelling stands for the canonical name, which is a
// custom name, next to V8's own words.
{
  const o = nuevoProceso();
  markCore(o);
  const r = evalWithDialect('js-spa', `
(función (o, k) {
  const {argumentosLínea, argv, reg} = o;
  const claves = [];
  por (const clave en o) claves.pega(clave);
  devuelve [
    argumentosLínea[0], argv, reg, o[k], o['códigoSalida'], o.leeArchivo('x'),
    o.exporta, o.informeDiagnósticoExcluyeInterfacesDeRed, o.pid, o.propio,
    'argumentosLínea' en o, 'argv' en o, claves, Objeto.claves(o)];
})
`)(o, 'códigoSalida');
  const claves = [
    'argumentosLínea', 'códigoSalida', 'pid', 'leeArchivo', 'exporta',
    'informeDiagnósticoExcluyeInterfacesDeRed', 'reg', 'propio'
  ];
  assertEquals(
      ['d8', undefined, 'log', 3, 3, 'file x', 'exported', true, 7, 1, true,
       false, claves, claves],
      r);
  assertEquals(
      ['argv', 'exitCode', 'pid', 'readFile', 'export',
       'diagnosticReportExcludesNetworkInterfaces', 'log', 'propio'],
      Object.keys(o));

  evalWithDialect('js-spa',
                  `(o) => { o.códigoSalida = 4; borra o.leeArchivo; }`)(o);
  assertEquals(4, o.exitCode);
  assertFalse('readFile' in o);

  // A custom name collides in js-eng, and a js-eng key with the spelling
  // collides in js-spa.
  evalWithDialect('js-spa', `(o) => { o.argv = 'mío'; }`)(o);
  assertEquals('mío', leeCanonico(o));
  assertEquals(['d8'], leeArgv(o));
  assertThrows(() => o.argv, TypeError);
  const p = nuevoProceso();
  markCore(p);
  p['argumentosLínea'] = 'eng';
  assertEquals('eng', p['argumentosLínea']);
  assertThrows(() => leeArgv(p), TypeError);
}

// A property can have the spelling of a keyword: js-spa vacío is both void and
// empty. As for any keyword, it cannot be a binding.
{
  const o = {empty: 1};
  markCore(o);
  assertEquals(
      [1, 1, 1, true, undefined, ['vacío'], undefined],
      evalWithDialect('js-spa', `
(o) => {
  const {vacío: v} = o;
  devuelve [o.vacío, o['vacío'], v, 'vacío' en o, o.empty, Objeto.claves(o),
            vacío 0];
}
`)(o));
  evalWithDialect('js-spa', `(o) => { o.vacío = 2; }`)(o);
  assertEquals(2, o.empty);
  assertThrows(() => evalWithDialect('js-spa', `({vacío}) => 1`), SyntaxError);
  assertThrows(() => evalWithDialect('js-spa', `const vacío = 1;`),
               SyntaxError);
}

// Classes that extend a marked one.
{
  class Lector {
    readFile(x) { return 'base ' + x; }
  }
  markCore(Lector.prototype);
  const Derivada = evalWithDialect('js-spa', `
(Lector) => clase extiende Lector {
  leeArchivo(x) { devuelve 'derivada ' + super.leeArchivo(x); }
}
`)(Lector);
  assertEquals('derivada base x', new Derivada().readFile('x'));
}

// In every tier, marking after the site is warm.
for (const tier of ['ignition', 'sparkplug', 'maglev', 'turbofan']) {
  const lee =
      evalWithDialect('js-spa', `(función (o) { devuelve o.argumentosLínea; })`);
  const sube = () => {
    if (tier === 'sparkplug') %CompileBaseline(lee);
    if (tier === 'maglev') %OptimizeMaglevOnNextCall(lee);
    if (tier === 'turbofan') %OptimizeFunctionOnNextCall(lee);
  };
  const o = {argv: 1};
  %PrepareFunctionForOptimization(lee);
  assertEquals(undefined, lee(o));
  assertEquals(undefined, lee(o));
  sube();
  assertEquals(undefined, lee(o));
  markCore(o);
  assertEquals(1, lee(o));
  %PrepareFunctionForOptimization(lee);
  assertEquals(1, lee(o));
  sube();
  assertEquals(1, lee(o));
  assertEquals(undefined, lee({argv: 1}));
}

// The embedder's globals, before and after it defines them.
assertEquals('undefined', evalScript('js-spa', `tipode proceso`));
assertThrows(() => evalScript('js-spa', `proceso`), ReferenceError);
globalThis.process = nuevoProceso();
markCore(process);
globalThis.Buffer = function Buffer() {};
{
  const esperado = process;
  assertSame(esperado, evalScript('js-spa', `proceso`));
  assertSame(esperado, evalScript('js-spa', `esteGlobal.proceso`));
  assertSame(Buffer, evalScript('js-spa', `Búfer`));
  assertEquals('undefined', evalScript('js-spa', `tipode process`));
  assertEquals(undefined, evalScript('js-spa', `esteGlobal.process`));
  assertTrue(evalScript('js-spa', `'proceso' en esteGlobal`));
  // Words that are not globals are as written there.
  globalThis.argv = 'global';
  assertEquals(['global', 'global'],
               evalScript('js-spa', `[argv, esteGlobal.argv]`));
  delete globalThis.argv;
  assertEquals('undefined', evalScript('js-spa', `tipode argumentosLínea`));

  // Functions that are compiled lazily, eagerly, or in an eval.
  assertSame(esperado, evalScript('js-spa', `
función perezosa() { devuelve (() => proceso)(); }
perezosa()`));
  assertSame(esperado,
             evalScript('js-spa', `(función () { devuelve proceso; })()`));
  assertSame(esperado, evalWithDialect('js-spa', `proceso`));
  // Local bindings are as written.
  assertEquals(1, evalScript('js-spa',
                             `(función (proceso) { devuelve proceso; })(1)`));
  assertEquals(['object', 1], evalScript('js-spa', `
(función () { const process = 1; devuelve [tipode proceso, process]; })()`));
}

// The embedder made one of V8's words, module, a global too. V8's spelling
// stays.
{
  globalThis.module = 'módulo del anfitrión';
  assertEquals('módulo del anfitrión', evalScript('js-spa', `módulo`));
  assertEquals('undefined', evalScript('js-spa', `tipode module`));
}

// Declarations at the script level.
{
  evalScript('js-spa', `var Búfer = 'nuevo';`);
  assertEquals('nuevo', Buffer);
  evalScript('js-spa', `var process = 'mío';`);
  assertEquals('mío', evalScript('js-spa', `process`));
  assertThrows(() => process, TypeError);
}
