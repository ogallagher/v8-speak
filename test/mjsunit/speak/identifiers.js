// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan

// Core identifiers (see "Core identifiers" in README.md). A dialect's
// spelling of a core identifier stands for the core name only where the core
// name means something the engine defines: a builtin global, the arguments
// object, a language protocol, or a property that the engine defined on the
// receiver or its prototype chain. Elsewhere, words are ordinary names, stored
// as written.

load('test/mjsunit/speak/dialect-case.js');

// Compiles |source| as a classic script, so that its top-level declarations
// are global.
function runScript(dialect, source) {
  return Realm.eval(Realm.current(),
                    `//# sourceDialect=${dialect}\n${source}`);
}

// Builtin globals, through each dialect's spellings.
for (const dialect of kSpeakDialects) {
  const [entero, arreglo, indefinido, tipo, global] =
      evalWithDialect(dialect, renderDialectSource(dialect, `
[${_core('parseInt')}('42'), ${_core('Array')}, ${_core('undefined')},
 ${_typeof} ${_core('JSON')}, ${_core('globalThis')}];
`));
  assertEquals(42, entero);
  assertSame(Array, arreglo);
  assertEquals(undefined, indefinido);
  assertEquals('object', tipo);
  assertSame(globalThis, global);
}

// A canonical name that js-spa spells differently is a custom name, so it is
// not the builtin.
assertThrows(() => evalWithDialect('js-spa', `parseInt('1');`), ReferenceError);
assertEquals('undefined', evalWithDialect('js-spa', `tipode Array;`));

// Locals, parameters and catch bindings are never core names: they are
// stored as written, and shadow only the name as written.
assertDialectResults([
  {
    expected: [7, 1, 2, 3, 4],
    dialect: 'js-spa',
    source: `
[(función (materializaEnt) { devuelve materializaEnt; })(7),
 (función () {
   sea parseInt = 1;
   devuelve parseInt;
 })(),
 (función () {
   sea parseInt = 1;
   devuelve materializaEnt('2');
 })(),
 (función () {
   prueba { lanza 3; } atrapa (materializaEnt) { devuelve materializaEnt; }
 })(),
 (() => { const Arreglo = 4; devuelve Arreglo; })()];
`,
  },
]);
{
  // js-eng eval code sees the js-spa local by its name as written.
  const [local, builtin] = evalWithDialect('js-spa', `
(función () {
  const Arreglo = 1;
  devuelve [eval('\\n//# sourceDialect=js-eng\\nArreglo'),
            eval('\\n//# sourceDialect=js-eng\\nArray')];
})();
`);
  assertEquals(1, local);
  assertSame(Array, builtin);
}

// Script-level declarations of builtin global names override the builtins, as
// they do in js-eng, through each dialect's spelling.
{
  const savedEscape = escape;
  runScript('js-spa', `
función escapa() { devuelve 'propia'; }
sea desescapa = 'propio';
var materializaFlot = 'var';
// Lazily compiled: looks the names up in the script scope's ScopeInfo.
función leeDesescapa() { devuelve desescapa; }
función tipoDeUnescape() { devuelve tipode unescape; }
`);
  assertEquals('propia', escape());
  // User function names are as written.
  assertEquals('escapa', escape.name);
  assertEquals('propio', unescape);
  assertEquals('var', parseFloat);
  assertEquals('propio', leeDesescapa());
  // js-spa "unescape" is a custom name, not the js-spa let.
  assertEquals('undefined', tipoDeUnescape());
  // Other scripts, in every dialect, see the overrides.
  assertEquals('propio', evalWithDialect('js-spa', `desescapa;`));
  assertEquals('propio', runScript('js-spa', `desescapa;`));
  assertEquals('propio', runScript('js-eng', `unescape;`));
  escape = savedEscape;
  parseFloat = Number.parseFloat;
}
{
  // A top-level js-spa var of a canonical name that js-spa spells differently
  // is a custom global (indirect eval code is global code).
  const parseIntBefore = parseInt;
  assertEquals(5, (0, eval)(`
//# sourceDialect=js-spa
var parseInt = 5;
parseInt;
`));
  assertEquals(42, evalWithDialect('js-spa', `materializaEnt('42');`));
  // js-eng reads parseInt as the builtin global, which the custom global
  // collides with.
  assertThrows(() => parseInt, TypeError);
  assertEquals(5, globalThis['\uFDD0parseInt']);
  delete globalThis['\uFDD0parseInt'];
  assertSame(parseIntBefore, parseInt);
}
{
  // Top-level function declarations in indirect eval code are global too.
  const savedEscape = escape;
  (0, eval)(`
//# sourceDialect=js-spa
función escapa() { devuelve 'eval'; }
`);
  assertEquals('eval', escape());
  assertEquals('escapa', escape.name);
  escape = savedEscape;
}

// Global names in functions that call sloppy direct eval.
assertDialectResults([
  {
    expected: 42,
    dialect: 'js-spa',
    source: `
(función () {
  eval('');
  devuelve materializaEnt('42');
})();
`,
  },
]);

// User function names are as written, also where the binding name differs.
{
  const [argumentos, personalizado, local, flecha] = evalWithDialect('js-spa', `
(función () {
  función argumentos() {}
  const personalizado = (función arguments() {});
  función materializaEnt() {}
  const nombre = () => 1;
  devuelve [argumentos, personalizado, materializaEnt, nombre];
})();
`);
  assertEquals('argumentos', argumentos.name);
  assertEquals('arguments', personalizado.name);
  assertEquals('materializaEnt', local.name);
  assertEquals('nombre', flecha.name);
}

// The js-spa spelling of arguments is the arguments object. js-spa
// "arguments" is a custom binding.
{
  const [objeto, tipo, personalizado, sombreado] = evalWithDialect('js-spa', `
[(función () { devuelve argumentos; })(1, 2),
 (función () { devuelve tipode arguments; })(1),
 (función () { sea arguments = 3; devuelve arguments; })(),
 (función () { sea arguments = 3; devuelve argumentos[0]; })(4)];
`);
  assertEquals(2, objeto.length);
  assertEquals('undefined', tipo);
  assertEquals(3, personalizado);
  assertEquals(4, sombreado);
}

// Language protocols written in each dialect, used by the engine and by js-eng
// code. (Symbol.iterator is a receiver-dependent name, so it is passed in.)
for (const dialect of kSpeakDialects) {
  const [iterable, descriptor, conJSON, conValor, punto] =
      evalWithDialect(dialect, renderDialectSource(dialect, `
(iterador) => {
${_let} cerrado = ${_false};
${_const} iterable = {
  [iterador]() {
    ${_let} i = 0;
    ${_return} {
      ${_core('next')}() {
        i++;
        ${_return} {${_core('done')}: i > 3, ${_core('value')}: i};
      },
      ${_core('return')}() {
        cerrado = ${_true};
        ${_return} {};
      },
    };
  },
  cerrado() { ${_return} cerrado; },
};
${_class} Punto {
  ${_core('toString')}() { ${_return} 'P'; }
}
${_return} [iterable,
 {${_core('value')}: 4, ${_core('writable')}: ${_false},
  ${_core('enumerable')}: ${_true}},
 {${_core('toJSON')}() { ${_return} 'j'; }},
 {${_core('valueOf')}() { ${_return} 41; }},
 ${_new} Punto()];
}
`))(Symbol.iterator);
  assertEquals([1, 2, 3], [...iterable]);
  for (const x of iterable) break;
  assertTrue(iterable.cerrado());
  const o = Object.defineProperty({}, 'x', descriptor);
  o.x = 5;
  assertEquals(4, o.x);
  assertEquals(['x'], Object.keys(o));
  assertEquals('"j"', JSON.stringify(conJSON));
  assertEquals(42, conValor + 1);
  assertEquals('P', String(punto));
}
for (const dialect of kSpeakDialects) {
  const thenable = evalWithDialect(dialect, renderDialectSource(dialect, `
${_async} ${_function} esperaThenable() {
  ${_return} ${_await} {${_core('then')}(resuelve) { resuelve(5); }};
}
esperaThenable();
`));
  assertPromiseResult(thenable, (value) => assertEquals(5, value));
}

// Protocols implemented by js-eng objects, used from each dialect: member
// access, destructuring, constant keys and "in".
for (const dialect of kSpeakDialects) {
  const f = evalWithDialect(dialect, renderDialectSource(dialect, `
(${_function} (it) {
  ${_const} paso = it.${_core('next')}();
  ${_const} {${_core('value')}: v, ${_core('done')}} = paso;
  ${_return} [v, ${_core('done')}, paso['${_core('value')}'],
          '${_core('next')}' ${_in} it, ${_typeof} it.${_core('toString')}];
});
`));
  assertEquals([1, false, 1, true, 'function'], f([1][Symbol.iterator]()));
}

// js-spa writing a protocol name that it spells differently gets a custom key,
// which collides with the protocol name in js-eng.
{
  const o = evalWithDialect('js-spa', `({value: 1, valor: 2})`);
  assertEquals(1, o['\uFDD0value']);
  assertEquals([2, 1], evalWithDialect('js-spa', `(o) => [o.valor, o.value]`)(o));
  assertThrows(() => o.value, TypeError);
  assertThrows(() => Object.keys(o), TypeError);
}

// Words that are core names only on some objects are as written on the
// properties of objects created by user code.
{
  // Plain data has no engine-defined "name": its keys are the same in every
  // dialect.
  const persona = evalWithDialect('js-spa', `({nombre: 'Ana', longitud: 2})`);
  assertEquals(['nombre', 'longitud'], Object.keys(persona));

  // js-eng "o.ArrayBuffer" does not mean the builtin class.
  const o = {};
  o.ArrayBuffer = 'ab';
  const [escrito, espanol] = evalWithDialect('js-spa', `
(o) => [o.ArrayBuffer, o.ColchónArreglo];
`)(o);
  assertEquals('ab', escrito);
  assertEquals(undefined, espanol);
}

// Other property names are resolved on the receiver: they are core names
// where the receiver or its prototype chain has an engine-defined property of
// the core name.
for (const dialect of kSpeakDialects) {
  const [desde, nombre, longitud, cadena, repite, base, iterador, global] =
      evalWithDialect(dialect, renderDialectSource(dialect, `
${_function} f() {}
[${_core('Array')}.${_core('from')}([1, 2]), f.${_core('name')},
 [1, 2, 3].${_core('length')}, 'abcd'.${_core('length')},
 'ab'.${_core('repeat')}(2), (5).${_core('toString')}(2),
 ${_core('Symbol')}.${_core('iterator')},
 ${_core('globalThis')}.${_core('parseInt')}];
`));
  assertEquals([1, 2], desde);
  assertEquals('f', nombre);
  assertEquals(3, longitud);
  assertEquals(4, cadena);
  assertEquals('abab', repite);
  assertEquals('101', base);
  assertSame(Symbol.iterator, iterador);
  assertSame(parseInt, global);
}
{
  const [
    datos, nulo, nuloClaves, arreglo, cuenta, error, subclase, enArreglo,
    enObjeto, desestructura, borrado
  ] = evalWithDialect('js-spa', `
const datos = {longitud: 5};
const sinProto = Objeto.crea(nulo);
sinProto.longitud = 1;
const arreglo = [1, 2, 3];
arreglo.longitud = 2;
const cuenta = [1];
cuenta.longitud++;
cuenta.longitud += 1;
clase Lista extiende Arreglo {}
const lista = nuevo Lista();
lista.pega(1, 2);
const {longitud, nombre: n} = función g() {};
const borrado = {longitud: 1};
borra borrado.longitud;
[datos.longitud, sinProto.longitud, Objeto.claves(sinProto), arreglo,
 cuenta.longitud,
 nuevo Error('m').mensaje, lista.longitud, 'longitud' en [], 'longitud' en {},
 [longitud, n], Objeto.claves(borrado)];
`);
  // Plain data and null-prototype objects: as written.
  assertEquals(5, datos);
  assertEquals(1, nulo);
  assertEquals(['longitud'], nuloClaves);
  // Builtin instances, including those of user subclasses.
  assertEquals([1, 2], arreglo);
  assertEquals(3, cuenta);
  assertEquals('m', error);
  assertEquals(2, subclase);
  assertTrue(enArreglo);
  assertFalse(enObjeto);
  assertEquals([0, 'g'], desestructura);
  assertEquals([], borrado);
}

// A canonical name that js-spa spells differently is a custom key on a
// receiver where the core name is engine-defined, and as written elsewhere.
{
  const [f, o] = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
const o = {};
o.name = 'n';
[f, o, f.name, f.nombre, o.name];
`);
  // js-eng code reads the custom key as the core name: a collision.
  assertThrows(() => f.name, TypeError);
  assertEquals('g', f['\uFDD0name']);
  assertEquals(['name'], Object.keys(o));
  assertEquals(['g', 'f', 'n'],
               evalWithDialect('js-spa', `(f, o) => [f.name, f.nombre, o.name]`)(
                   f, o));
}

// Dynamic keys are resolved on the receiver too.
{
  const lee = evalWithDialect('js-spa', `(o, k) => o[k]`);
  assertEquals(2, lee([1, 2], 'longitud'));
  assertEquals(5, lee({longitud: 5}, 'longitud'));
  assertEquals(undefined, lee([1, 2], 'length'));
  assertEquals(1, lee([1], 0));
  assertEquals(3, lee({[Symbol.iterator]: 3}, Symbol.iterator));
}

// Receiver-dependent names in every tier, with receivers on both sides.
{
  const f = evalWithDialect('js-spa', `
(función (o, k) { devuelve [o.longitud, o[k]]; });
`);
  const arreglo = [1, 2];
  const datos = {longitud: 7};
  %PrepareFunctionForOptimization(f);
  const check = () => {
    assertEquals([2, 2], f(arreglo, 'longitud'));
    assertEquals([7, 7], f(datos, 'longitud'));
  };
  check();
  %CompileBaseline(f);
  check();
  %OptimizeMaglevOnNextCall(f);
  check();
  %OptimizeFunctionOnNextCall(f);
  check();
}

// Stores, destructuring and "in" in every tier.
{
  const f = evalWithDialect('js-spa', `
(función (o, v) {
  o.longitud = v;
  const {longitud: l} = o;
  devuelve [l, 'longitud' en o];
});
`);
  %PrepareFunctionForOptimization(f);
  const check = () => {
    const arreglo = [1, 2, 3];
    assertEquals([1, true], f(arreglo, 1));
    assertEquals([1], arreglo);
    const datos = {};
    assertEquals([4, true], f(datos, 4));
    assertEquals(['longitud'], Object.keys(datos));
  };
  check();
  %CompileBaseline(f);
  check();
  %OptimizeMaglevOnNextCall(f);
  check();
  %OptimizeFunctionOnNextCall(f);
  check();
}

// Optimized code takes resolutions as constants, and gives them up when the
// prototype chain changes.
for (const tier of ['maglev', 'turbofan']) {
  const lee = evalWithDialect('js-spa', `(función (o) { devuelve o.longitud; })`);
  const proto = {};
  const o = Object.create(proto);
  o.longitud = 'escrito';
  %PrepareFunctionForOptimization(lee);
  assertEquals('escrito', lee(o));
  assertEquals('escrito', lee(o));
  if (tier === 'maglev') {
    %OptimizeMaglevOnNextCall(lee);
  } else {
    %OptimizeFunctionOnNextCall(lee);
  }
  assertEquals('escrito', lee(o));
  Object.setPrototypeOf(proto, Array.prototype);
  // Array.prototype.length
  assertEquals(0, lee(o));
  // A receiver with another map.
  assertEquals(2, lee([1, 2]));
}

// Resolutions follow changes to the prototype chain.
{
  const lee = evalWithDialect('js-spa', `(o) => o.longitud`);
  const pega = evalWithDialect('js-spa', `(o) => o.pega`);
  const proto = {};
  const o = Object.create(proto);
  o.longitud = 'escrito';
  for (let i = 0; i < 3; i++) assertEquals('escrito', lee(o));
  Object.setPrototypeOf(proto, Array.prototype);
  // Array.prototype.length
  assertEquals(0, lee(o));

  const push = Array.prototype.push;
  const pushDescriptor =
      Object.getOwnPropertyDescriptor(Array.prototype, 'push');
  for (let i = 0; i < 3; i++) assertSame(push, pega([]));
  delete Array.prototype.push;
  try {
    assertEquals(undefined, pega([]));
  } finally {
    Object.defineProperty(Array.prototype, 'push', pushDescriptor);
  }
  assertSame(push, pega([]));
}

// Static class members named after properties of functions override them.
{
  const C = evalWithDialect('js-spa', `
(clase { estático nombre() { devuelve 'n'; } estático prototype() {} })
`);
  assertEquals('function', typeof C.name);
  assertEquals('n', C.name());
  assertEquals('function', typeof C['\uFDD0prototype']);
}
assertDialectSyntaxError('js-spa', `clase C { estático prototipo() {} }`);
assertDialectSyntaxError('js-spa', `clase C { estático prototipo = 1; }`);

// Other class member names are resolved when the class is defined, from its
// parent: on the parent's prototype for instance members, and on the parent
// constructor for static members.
{
  const [MiArreglo, MiError, Simple, Nula] = evalWithDialect('js-spa', `
[clase extiende Arreglo {
  pega(x) { devuelve super.pega(x * 10); }
  une() { devuelve 'unido'; }
  estático desde() { devuelve 'propio'; }
  estático de = 'estático';
},
clase extiende Error {
  lee mensaje() { devuelve 'leído'; }
  pega = 'campo';
},
clase { pega() {} estático desde() {} },
clase extiende nulo { pega() {} }]
`);
  // Array.prototype.push and join, Array.from and Array.of.
  assertEquals(['constructor', 'join', 'push'],
               Object.getOwnPropertyNames(MiArreglo.prototype).sort());
  const a = new MiArreglo();
  assertEquals(1, a.push(1));
  assertEquals(10, a[0]);
  assertEquals('unido', a.join());
  assertEquals('propio', MiArreglo.from());
  assertEquals('estático', MiArreglo.of);
  // Functions are named as written.
  assertEquals('pega', MiArreglo.prototype.push.name);
  assertEquals('desde', MiArreglo.from.name);
  // Error.prototype.message; "pega" is not engine-defined on errors.
  const e = new MiError();
  assertEquals('leído', e.message);
  assertEquals('campo', e.pega);
  assertEquals(undefined, e.push);
  assertEquals('get mensaje',
               Object.getOwnPropertyDescriptor(MiError.prototype, 'message')
                   .get.name);
  // Without a builtin parent, as written.
  assertEquals(['constructor', 'pega'],
               Object.getOwnPropertyNames(Simple.prototype).sort());
  assertTrue(Simple.hasOwnProperty('desde'));
  assertEquals(['constructor', 'pega'],
               Object.getOwnPropertyNames(Nula.prototype).sort());
}

// Constant string keys in brackets are viewed as the same keys written
// without brackets, and stay computed keys.
{
  const [B, o, l, leidos] = evalWithDialect('js-spa', `
const a = [1, 2];
const {['longitud']: l} = a;
clase B extiende Arreglo {
  ['pega'](x) { devuelve 'propio'; }
  estático ['desde']() { devuelve 'estático'; }
}
const f = función () {};
[B, {['valor']: 1, ['longitud']: 2, ['aCadena']() { devuelve 'cadena'; }}, l,
 [a['longitud'], f['nombre'], 'longitud' en a]]
`);
  assertEquals(['constructor', 'push'],
               Object.getOwnPropertyNames(B.prototype).sort());
  assertEquals('propio', new B().push(1));
  assertEquals('estático', B.from());
  assertEquals('pega', B.prototype.push.name);
  assertEquals('desde', B.from.name);
  // Object literals convert language protocol and Object.prototype names, and
  // store other words as written.
  assertEquals(['longitud', 'toString', 'value'], Object.keys(o).sort());
  assertEquals('cadena', String(o));
  assertEquals(2, l);
  assertEquals([2, 'f', true], leidos);
  // Computed keys keep their meaning: a computed "constructor" is a method.
  const C = evalWithDialect('js-spa', `
(clase { ['constructor']() { devuelve 'método'; } })
`);
  assertEquals('método', new C().constructor());
}
assertThrows(() => evalWithDialect('js-spa', `
(clase { estático ['prototipo']() {} })
`), TypeError);

// Computed class member keys are resolved like other class member names,
// when the class is defined, from its parent. Their functions are named after
// the keys as the class's dialect shows them.
{
  const [MiArreglo, ConCampos, MiError, Simple, Propio] =
      evalWithDialect('js-spa', `
const pega = 'pega', une = 'une', desde = 'desde', de = 'de',
    mensaje = 'mensaje', push = 'push';
[clase extiende Arreglo {
  [pega](x) { devuelve super.pega(x * 10); }
  [une]() { devuelve 'unido'; }
  estático [desde]() { devuelve 'propio'; }
},
clase extiende Arreglo {
  [une] = () => 'campo';
  estático [de] = () => 'estático';
},
clase extiende Error {
  lee [mensaje]() { devuelve 'leído'; }
},
clase { [pega]() {} estático [desde]() {} },
clase extiende Arreglo { [push]() { devuelve 'propio'; } }]
`);
  // Array.prototype.push and join, and Array.from.
  assertEquals(['constructor', 'join', 'push'],
               Object.getOwnPropertyNames(MiArreglo.prototype).sort());
  const a = new MiArreglo();
  assertEquals(1, a.push(1));
  assertEquals(10, a[0]);
  assertEquals('unido', a.join());
  assertEquals('propio', MiArreglo.from());
  assertEquals('pega', MiArreglo.prototype.push.name);
  assertEquals('une', MiArreglo.prototype.join.name);
  assertEquals('desde', MiArreglo.from.name);
  // Fields, on instances and on the class.
  const c = new ConCampos();
  assertTrue(c.hasOwnProperty('join'));
  assertEquals('campo', c.join());
  assertEquals('une', c.join.name);
  assertEquals('estático', ConCampos.of());
  assertEquals('de', ConCampos.of.name);
  // Error.prototype.message.
  assertEquals('leído', new MiError().message);
  assertEquals('get mensaje',
               Object.getOwnPropertyDescriptor(MiError.prototype, 'message')
                   .get.name);
  // Without a builtin parent, as written.
  assertEquals(['constructor', 'pega'],
               Object.getOwnPropertyNames(Simple.prototype).sort());
  assertTrue(Simple.hasOwnProperty('desde'));
  // A canonical name that js-spa spells differently is a custom key where the
  // core name is engine-defined, and its function is named as written. It
  // collides where js-eng code reads or lists the core name.
  assertEquals([['constructor', 'push'], 'push', 'propio', 1],
               evalWithDialect('js-spa', `
(C) => [Objeto.leeNombresPropiedadesPropias(C.prototipo).ordena(),
        C.prototipo.push.nombre, nuevo C().push(), nuevo C().pega(1)]
`)(Propio));
  assertThrows(() => Object.getOwnPropertyNames(Propio.prototype), TypeError);
  assertThrows(() => new Propio().push, TypeError);
  // Symbols are keys as they are.
  const C = evalWithDialect('js-spa', `
(s) => clase { [s]() { devuelve 'símbolo'; } }
`)(Symbol.iterator);
  assertEquals('símbolo', new C()[Symbol.iterator]());
}
// A computed static key that stands for "prototype" throws, as in js-eng.
assertThrows(() => evalWithDialect('js-spa', `
const p = 'prototipo';
(clase { estático [p]() {} })
`), TypeError);

// Super property names are resolved on the object where the lookup starts.
{
  const o = evalWithDialect('js-spa', `
({
  __proto__: [],
  une() { devuelve super.une; },
  porClave(k) { devuelve super[k]; },
  pega() { devuelve super.pega; },
})
`);
  assertSame(Array.prototype.join, o.une());
  assertSame(Array.prototype.join, o.porClave('une'));
  assertSame(Array.prototype.push, o.pega());
  assertEquals(undefined, o.porClave('join'));
}

// for-in shows each key as the dialect sees it on the object.
{
  const claves = evalWithDialect('js-spa', `
(o) => { const ks = []; por (const k en o) ks.pega(k); devuelve ks; }
`);
  // Match results: index, input, groups.
  assertEquals(['0', '1', 'índice', 'entrada', 'grupos'],
               claves(/a(b)/.exec('ab')));
  // Plain data, written in either dialect.
  assertEquals(['longitud', 'length'], claves({longitud: 1, length: 2}));
  // Protocol names, and custom keys by their names.
  const f = function() {};
  f['﷐name'] = 'n';
  assertEquals(['luego', 'name'], claves({then: 1, __proto__: f}));
  assertEquals(['name'], claves(f));

  // In every tier.
  const check = () => {
    assertEquals(['0', 'índice', 'entrada', 'grupos'], claves(/a/.exec('a')));
    assertEquals(['0', '1'], claves([5, 6]));
  };
  %PrepareFunctionForOptimization(claves);
  check();
  %CompileBaseline(claves);
  check();
  %OptimizeMaglevOnNextCall(claves);
  check();
  %OptimizeFunctionOnNextCall(claves);
  check();
}

// Names in with blocks: the subject of a with is a receiver, where a word
// stands for a core name if the object has it, and the global scope beyond it
// keeps its global names.
{
  const [lee, ponLongitud, ponValor, llama, borra] = evalWithDialect('js-spa', `
[función (o) { con (o) devuelve [longitud, tipode Arreglo, materializaEnt('7')]; },
 función (o) { con (o) longitud = 0; },
 función (o) { con (o) valor = 1; },
 función (o) { con (o) devuelve aCadena(); },
 función (o) { con (o) devuelve borra longitud; }]
`);
  // Array.prototype.length; Array and parseInt from the global object.
  assertEquals([2, 'function', 7], lee([1, 2]));
  // Plain data, as written.
  assertEquals([5, 'function', 7], lee({longitud: 5}));
  assertEquals([5, 'number', 7], lee({longitud: 5, Arreglo: 1}));
  // A key equal to the global name is not the binding the word stands for.
  assertEquals([5, 'function', 7], lee({longitud: 5, Array: 1}));
  // Unscopable properties are skipped.
  const conValores = evalWithDialect('js-spa', `
(o) => { con (o) devuelve tipode valores; }
`);
  assertEquals('undefined', conValores([]));
  assertEquals('number', conValores({valores: 1}));

  const a = [1, 2, 3];
  ponLongitud(a);
  assertEquals([], a);
  const datos = {longitud: 5};
  ponLongitud(datos);
  assertEquals({longitud: 0}, datos);
  // Protocol names are core on every object.
  const resultado = {value: 0};
  ponValor(resultado);
  assertEquals({value: 1}, resultado);
  // Calls take the subject as receiver.
  assertEquals('1,2', llama([1, 2]));
  assertEquals('aquí', llama({toString() { return 'aquí'; }}));
  // Array length is not configurable.
  assertFalse(borra([1]));
  const borrable = {longitud: 1};
  assertTrue(borra(borrable));
  assertEquals({}, borrable);

  // In every tier.
  const check = () => {
    assertEquals([2, 'function', 7], lee([1, 2]));
    assertEquals([5, 'function', 7], lee({longitud: 5, Array: 1}));
    assertEquals('1,2', llama([1, 2]));
  };
  for (const f of [lee, llama]) %PrepareFunctionForOptimization(f);
  check();
  for (const f of [lee, llama]) %CompileBaseline(f);
  check();
  for (const f of [lee, llama]) %OptimizeMaglevOnNextCall(f);
  check();
  for (const f of [lee, llama]) %OptimizeFunctionOnNextCall(f);
  check();
}

// Bindings that sloppy direct eval declares shadow builtin globals under their
// names as written, like other local bindings.
{
  const [sombra, deEval, asigna, sinSombra] = evalWithDialect('js-spa', `
[función () {
   eval('var Arreglo = 1');
   devuelve [Arreglo, tipode Arreglo, materializaEnt('7')];
 },
 función () { eval('var Arreglo = 2'); devuelve eval('Arreglo'); },
 función () { eval('var Arreglo'); Arreglo = 3; devuelve Arreglo; },
 función () { eval(''); devuelve [Arreglo, esteGlobal]; }]
`);
  assertEquals([1, 'number', 7], sombra());
  assertEquals(2, deEval());
  assertEquals(3, asigna());
  assertEquals([Array, globalThis], sinSombra());
  assertSame(Array, globalThis.Array);
  assertFalse(globalThis.hasOwnProperty('Arreglo'));
}

// Lazily compiled inner functions resolve names the same way as their outer
// functions.
assertTemplateResultsForDialects([
  {
    expected: [7, 'n', 42, 3, 1],
    template: `
${_function} exterior() {
  ${_let} nombre = 'n';
  ${_function} interior() {
    ${_const} flecha = () => ${_arguments}[0];
    ${_const} {${_core('value')}: valor} = {${_core('value')}: 3};
    ${_return} [flecha(), nombre, ${_core('parseInt')}('42'), valor,
            ${_core('Object')}.${_core('getPrototypeOf')}({}) ===
                ${_core('Object')}.${_core('getPrototypeOf')}({}) ? 1 : 0];
  }
  ${_return} interior;
}
exterior()(7, 8, 9);
`,
  },
]);

// Protocol names and global names in every tier.
for (const dialect of kSpeakDialects) {
  const f = evalWithDialect(dialect, renderDialectSource(dialect, `
(${_function} (o) {
  ${_return} o.${_core('value')} + o['${_core('done')}'] +
      ${_core('parseInt')}('4');
});
`));
  const o = {value: 1, done: 2};
  %PrepareFunctionForOptimization(f);
  assertEquals(7, f(o));
  %CompileBaseline(f);
  assertEquals(7, f(o));
  %OptimizeMaglevOnNextCall(f);
  assertEquals(7, f(o));
  %OptimizeFunctionOnNextCall(f);
  assertEquals(7, f(o));
}

// Prototypes that only their constructors reach are builtin objects too.
assertEquals([2, 1970, 'function'], evalWithDialect('js-spa', `
[nuevo Mapa([[1, 2], [3, 4]]).tamaño, nuevo Fecha(0).leeAñoCompletoUTC(),
 tipode nuevo Mapa().claves]
`));

// Builtins that turn property keys into strings show each key to the code
// that called them as that code's dialect sees it on the object, like for-in.
{
  const ver = evalWithDialect('js-spa', `
(o) => [Objeto.leeNombresPropiedadesPropias(o), Refleja.clavesPropias(o),
        Objeto.claves(o), Objeto.entradas(o)]
`);
  class A { static m = 1; }
  assertEquals([['longitud', 'nombre', 'prototipo', 'm'],
                ['longitud', 'nombre', 'prototipo', 'm'], ['m'], [['m', 1]]],
               ver(A));
  assertEquals([['0', 'longitud'], ['0', 'longitud'], ['0'], [['0', 5]]],
               ver([5]));
  // Plain data, written in either dialect; protocol names; Object.prototype
  // names; custom keys by their names.
  const datos = {longitud: 1, length: 2, value: 3, toString: 4};
  datos['﷐name'] = 5;
  const vistas = ['longitud', 'length', 'valor', 'aCadena', 'name'];
  assertEquals([vistas, vistas, vistas,
                [['longitud', 1], ['length', 2], ['valor', 3], ['aCadena', 4],
                 ['name', 5]]],
               ver(datos));
  // Builtin objects.
  const prototipo = ver(Array.prototype)[0];
  assertTrue(prototipo.includes('pega'));
  assertTrue(prototipo.includes('longitud'));
  assertFalse(prototipo.includes('push'));
  // js-eng code sees the keys as they are.
  assertEquals(['length', 'name', 'prototype', 'm'],
               Object.getOwnPropertyNames(A));
  assertEquals(['value'], Object.keys({value: 1}));

  // Descriptors are read under the names the caller sees the keys by.
  const descriptores = evalWithDialect('js-spa', `
(o) => Objeto.leeDescriptoresPropiedadesPropias(o)
`)(A);
  assertEquals(['longitud', 'nombre', 'prototipo', 'm'],
               Object.keys(descriptores));
  assertEquals('A', descriptores.nombre.value);
}

// Builtins that turn strings into property keys resolve them on the object for
// the code that called them, like o[k].
{
  const [lecturas, escrituras] = evalWithDialect('js-spa', `
función f() {}
const datos = {longitud: 1, valor: 2};
[[f.tienePropiedadPropia('nombre'), f.tienePropiedadPropia('name'),
  Objeto.tienePropia(f, 'longitud'), Objeto.tienePropia(datos, 'longitud'),
  datos.tienePropiedadPropia('length'), datos.propiedadEsEnumerable('valor'),
  Refleja.lee(f, 'nombre'), Refleja.tiene([], 'longitud'),
  Refleja.tiene({}, 'aCadena'), Refleja.tiene({}, 'toString'),
  Objeto.leeDescriptorPropiedadPropia(f, 'nombre').valor,
  Refleja.leeDescriptorPropiedadPropia(f, 'longitud').valor,
  Mapa.prototipo.__buscaLector__('tamaño') ===
      Objeto.leeDescriptorPropiedadPropia(Mapa.prototipo, 'tamaño').lee],
 (función () {
   const o = {};
   const arr = [1, 2, 3];
   Objeto.definePropiedad(o, 'valor', {valor: 1, enumerable: cierto});
   Refleja.definePropiedad(o, 'luego', {valor: 2, enumerable: cierto});
   Refleja.pon(arr, 'longitud', 1);
   o.__defineLector__('hecho', () => 3);
   const borrado = {valor: 4, otro: 5};
   Refleja.borraPropiedad(borrado, 'valor');
   devuelve [o, arr, borrado,
             Objeto.desdeEntradas([['valor', 6], ['nombre', 7]]),
             Objeto.desdeEntradas(nuevo Mapa([['hecho', 8]]))];
 })()];
`);
  assertEquals([true, false, true, true, false, true, 'f', true, true, false,
                'f', 0, true],
               lecturas);
  const [o, arr, borrado, deEntradas, deMapa] = escrituras;
  assertEquals(['value', 'then', 'done'], Object.keys(o));
  assertEquals(3, o.done);
  assertEquals([1], arr);
  assertEquals(['otro'], Object.keys(borrado));
  assertEquals({value: 6, nombre: 7}, deEntradas);
  assertEquals({done: 8}, deMapa);
  // js-eng code passes keys as they are.
  assertEquals(undefined, Reflect.get(function g() {}, 'nombre'));
  assertFalse(Object.hasOwn([], 'longitud'));
  assertEquals({nombre: 1}, Object.fromEntries([['nombre', 1]]));
}

// The names of builtin functions show in the caller's spelling; the names of
// user functions are as written.
{
  assertEquals(['desde', 'Arreglo', 'repite', 'g', 'length'],
               evalWithDialect('js-spa', `
[Arreglo.desde.nombre, Arreglo.nombre, Cadena.prototipo.repite.nombre,
 (función g() {}).nombre, (función length() {}).nombre]
`));
  assertEquals('from', Array.from.name);
  assertEquals('Array', Array.name);
}

// Builtin boundaries in every tier.
{
  const usa = evalWithDialect('js-spa', `
(o, k) => [Refleja.lee(o, k), Refleja.tiene(o, k), o.tienePropiedadPropia(k),
           Objeto.claves(o), Refleja.clavesPropias(o), Arreglo.desde.nombre]
`);
  const check = () => {
    assertEquals([5, true, true, ['valor'], ['valor'], 'desde'],
                 usa({value: 5}, 'valor'));
    assertEquals([1, true, true, ['0'], ['0', 'longitud'], 'desde'],
                 usa([7], 'longitud'));
  };
  %PrepareFunctionForOptimization(usa);
  check();
  %CompileBaseline(usa);
  check();
  %OptimizeMaglevOnNextCall(usa);
  check();
  %OptimizeFunctionOnNextCall(usa);
  check();
}

// JSON text holds property keys as they are stored, in every dialect, so JSON
// data round-trips and passes between dialects unchanged. Custom keys are
// written as their names. Callbacks (revivers, replacers, toJSON) see keys in
// their own dialect, and a replacer's list of names is resolved like o[k].
{
  const texto = '{"name":"Ana","value":1,"toString":2,"longitud":3}';
  const [vuelta, lecturas, escritos, revividos, reemplazados] =
      evalWithDialect('js-spa', `
const datos = JSON.materializa('${texto}');
[JSON.serializa(datos),
 [datos.name, datos.nombre, datos.valor, datos.aCadena, datos.longitud],
 [JSON.serializa({valor: 1, nombre: 'x', longitud: 2}),
  JSON.serializa({value: 1})],
 JSON.materializa('{"value":1,"name":2}',
                  (k, v) => k === '' ? v : k),
 [JSON.serializa({valor: 1, otro: 2}, (k, v) => k === 'valor' ? 10 : v),
  JSON.serializa({valor: 1, nombre: 2, otro: 3}, ['valor', 'nombre']),
  JSON.serializa({valor: {aJSON(k) { devuelve k; }}}),
  JSON.serializa(nuevo Proxy([1, 2], {}))]];
`);
  assertEquals(texto, vuelta);
  assertEquals(['Ana', undefined, 1, 2, 3], lecturas);
  assertEquals(['{"value":1,"nombre":"x","longitud":2}', '{"value":1}'],
               escritos);
  assertEquals({value: 'valor', name: 'name'}, revividos);
  assertEquals(['{"value":10,"otro":2}', '{"value":1,"nombre":2}',
                '{"value":"valor"}', '[1,2]'],
               reemplazados);
  // js-eng code reads and writes the same text, and its callbacks see keys
  // as they are.
  assertEquals({name: 'Ana', value: 1, toString: 2, longitud: 3},
               JSON.parse(texto));
  assertEquals('{"value":1}',
               JSON.stringify(evalWithDialect('js-spa', `({value: 1})`)));
  assertEquals({value: 'value'},
               JSON.parse('{"value":1}', (k, v) => k === '' ? v : k));
}

// Builtins read the keys of objects that the caller passes for their
// contents (options, array-like lengths, String.raw's strings, wasm
// descriptors) in the caller's spelling only.
{
  const leidos = evalWithDialect('js-spa', `
const error = nuevo Error('x', {causa: 1});
const pila = {longitud: 0};
Arreglo.prototipo.pega.llama(pila, 'x', 'y');
[Arreglo.desde({longitud: 2, 0: 'a'}),
 Arreglo.prototipo.une.llama({longitud: 2, 0: 'a', 1: 'b'}, '-'),
 pila,
 nuevo ArregloEnt8({longitud: 2}).longitud,
 ((a, b) => a + b).aplica(nulo, {longitud: 2, 0: 1, 1: 2}),
 [error.causa, error.tienePropiedadPropia('causa')],
 Cadena.crudo({crudo: ['a', 'b']}, 1),
 nuevo Intl.FormatoNúmero('en', {mínimoDígitosFracción: 2}).formatea(1),
 nuevo Intl.FormatoFechaHora('en', {zonaHoraria: 'UTC', año: 'numeric'})
     .formatea(0),
 nuevo Intl.FormatoFechaHora('en', {zonaHoraria: 'UTC'}).formatea(0),
 nuevo EnsambladorWeb.Global({valor: 'i32', mutable: cierto}, 5).valor,
 nuevo EnsambladorWeb.Memoria({inicial: 1}).colchón.longitudBytes,
 // js-eng spellings are not read.
 Arreglo.desde({length: 2}),
 nuevo Error('x', {cause: 1}).tienePropiedadPropia('causa')];
`);
  assertEquals([['a', undefined], 'a-b', {longitud: 2, 0: 'x', 1: 'y'}, 2, 3,
                [1, true], 'a1b', '1.00', '1970', '1/1/1970', 5, 65536, [],
                false],
               leidos);
  // Tagged templates pass template objects, whose raw is engine-defined.
  assertEquals('a\\n1', evalWithDialect('js-spa', 'Cadena.crudo`a\\n${1}`'));
  // js-eng code passes js-eng spellings.
  assertEquals([undefined, undefined], Array.from({length: 2}));
  assertEquals([], Array.from({longitud: 2}));
}

// Objects that builtins create as their results have engine-defined
// properties: dialect code reads them through its spellings, and lists them
// in its spellings. Properties that code adds to them later are as written.
{
  let asentadas;
  evalWithDialect('js-spa', `
Promesa.todasAsentadas([Promesa.resuelve(1), Promesa.rechaza(2)])
`).then((r) => { asentadas = r; });
  %PerformMicrotaskCheckpoint();
  assertEquals(
      ['fulfilled', 1, 'rejected', 2, ['estado', 'razón']],
      evalWithDialect('js-spa', `
(r) => [r[0].estado, r[0].valor, r[1].estado, r[1].razón, Objeto.claves(r[1])]
`)(asentadas));
  // js-eng reads them by their canonical names.
  assertEquals('fulfilled', asentadas[0].status);
  assertEquals(['status', 'value'], Object.keys(asentadas[0]));

  const exportaciones = WebAssembly.Module.exports(new WebAssembly.Module(
      new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 5, 3, 1, 0, 1, 7, 5, 1, 1,
                      109, 2, 0])));
  const espera = Atomics.waitAsync(new Int32Array(new SharedArrayBuffer(4)), 0, 1);
  const leidos = evalWithDialect('js-spa', `
(exportaciones, espera) => {
  const opciones = nuevo Intl.FormatoNúmero('en').opcionesResueltas();
  const parte = nuevo Intl.FormatoNúmero('en').formateaAPartes(1)[0];
  const segmento = nuevo Intl.Segmentador('en').segmenta('ab').containing(0);
  const revocable = Proxy.revocable({}, {});
  const semana = nuevo Intl.Local('en').infoSemana;
  devuelve [
    opciones.estilo, opciones.local, Objeto.claves(opciones).incluye('estilo'),
    parte.tipo, parte.valor,
    segmento.segmenta, segmento.índice, segmento.entrada,
    tipode revocable.proxy, tipode revocable.revoca,
    nuevo Intl.Local('en').infoTexto.dirección, semana.primerDía,
    nuevo ErrorAgregado([1]).errores,
    exportaciones[0].nombre, exportaciones[0].categoría,
    espera.asinc, espera.valor];
}
`)(exportaciones, espera);
  assertEquals(
      ['decimal', 'en', true, 'integer', '1', 'a', 0, 'ab', 'object',
       'function', 'ltr', 7, [1], 'm', 'memory', false, 'not-equal'],
      leidos);

  const opciones = new Intl.NumberFormat('en').resolvedOptions();
  opciones.name = 'añadido';
  assertEquals(['decimal', undefined, 'añadido'],
               evalWithDialect('js-spa', `
(o) => [o.estilo, o.nombre, o['name']]
`)(opciones));
}

// Proxy traps see keys in their own dialect, and the keys an ownKeys trap
// returns are resolved back on the target. A word resolves on a proxy as on
// its target.
{
  const registro = [];
  const manejador = evalWithDialect('js-spa', `
(registro) => ({
  lee(objetivo, clave, receptor) {
    registro.pega(clave);
    devuelve Refleja.lee(objetivo, clave, receptor);
  },
  pon(objetivo, clave, valor) {
    registro.pega(clave);
    devuelve Refleja.pon(objetivo, clave, valor);
  },
  tiene(objetivo, clave) {
    registro.pega(clave);
    devuelve clave en objetivo;
  },
  leeDescriptorPropiedadPropia(objetivo, clave) {
    registro.pega(clave);
    devuelve Refleja.leeDescriptorPropiedadPropia(objetivo, clave);
  },
  clavesPropias(objetivo) { devuelve Refleja.clavesPropias(objetivo); },
})
`)(registro);
  const p = new Proxy([1, 2, 3], manejador);
  assertEquals(3, p.length);
  assertTrue('length' in p);
  assertEquals(3, Object.getOwnPropertyDescriptor(p, 'length').value);
  assertEquals(['0', '1', '2', 'length'], Reflect.ownKeys(p));
  p.length = 1;
  assertEquals(['longitud', 'longitud', 'longitud', 'longitud'], registro);
  assertEquals(1, evalWithDialect('js-spa', `(p) => p.longitud`)(p));
  assertEquals('longitud', registro.at(-1));

  const log = [];
  const q = new Proxy([1, 2, 3], {
    get(target, key, receiver) {
      log.push(key);
      return Reflect.get(target, key, receiver);
    }
  });
  // js-spa length is a custom key where length is a core name, and js-eng
  // code sees custom keys as they are.
  assertEquals([3, undefined],
               evalWithDialect('js-spa', `(q) => [q.longitud, q.length]`)(q));
  assertEquals(['length', '\uFDD0length'], log);
}

// Option keys, callbacks and Proxy traps in every tier.
{
  const usa = evalWithDialect('js-spa', `
(o, p) => [Arreglo.desde(o), ((a, b) => a + b).aplica(nulo, o),
           JSON.serializa({valor: 1}, (k, v) => k === 'valor' ? 2 : v),
           p.longitud]
`);
  const p = new Proxy([1], {});
  const check = () => {
    assertEquals([[1, 2], 3, '{"value":2}', 1],
                 usa({longitud: 2, 0: 1, 1: 2}, p));
  };
  %PrepareFunctionForOptimization(usa);
  check();
  %CompileBaseline(usa);
  check();
  %OptimizeMaglevOnNextCall(usa);
  check();
  %OptimizeFunctionOnNextCall(usa);
  check();
}

// Collisions: a key that one dialect defined, which another dialect would read
// as a core name on that object. Defining such a key never throws; loading the
// core name, or listing the key, in the other dialect does.
{
  // A js-spa custom "name" on a function, read in js-eng.
  const f = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
f;
`);
  assertThrows(() => f.name, TypeError);
  assertThrows(() => f['name'], TypeError);
  assertThrows(() => Object.getOwnPropertyNames(f), TypeError);
  assertEquals(['g', 'f'],
               evalWithDialect('js-spa', `(f) => [f.name, f.nombre]`)(f));
  // Other names of the object do not collide.
  assertEquals(0, f.length);

  // A js-eng "nombre" on a function, read in js-spa.
  function g() {}
  g.nombre = 1;
  assertEquals(1, g.nombre);
  assertThrows(() => evalWithDialect('js-spa', `(g) => g.nombre`)(g),
               TypeError);
  assertThrows(() => evalWithDialect('js-spa', `(g) => Objeto.claves(g)`)(g),
               TypeError);
  assertEquals(0, evalWithDialect('js-spa', `(g) => g.longitud`)(g));

  // A language protocol spelling, written as data in js-eng.
  const datos = {valor: 1};
  assertEquals(1, datos.valor);
  assertThrows(() => evalWithDialect('js-spa', `(o) => o.valor`)(datos),
               TypeError);
  assertThrows(
      () => evalWithDialect('js-spa', `(o) => Objeto.claves(o)`)(datos),
      TypeError);

  // Words that are not core names on the object do not collide.
  const persona = {nombre: 'Ana'};
  assertEquals(['Ana', ['nombre']],
               evalWithDialect('js-spa', `(o) => [o.nombre, Objeto.claves(o)]`)(
                   persona));

  // Inherited keys collide too: a js-spa class member that overrides a
  // canonical name it spells differently is a custom key on the prototype.
  const A = evalWithDialect('js-spa', `
clase A { toString() { devuelve 'propio'; } }
A;
`);
  const a = new A();
  assertThrows(() => a.toString(), TypeError);
  assertEquals('propio', evalWithDialect('js-spa', `(a) => a.toString()`)(a));
  // The engine's own protocol lookups read the core name.
  assertEquals('[object Object]', `${a}`);
}

// Collisions in every tier, and at megamorphic sites.
{
  const f = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
f;
`);
  function h() {}
  const leeEng = (o) => o.name;
  const leeEngClave = (o, k) => o[k];
  const leeSpa = evalWithDialect('js-spa', `(o) => o.nombre`);
  const k = function k() {};
  k.nombre = 1;
  const check = () => {
    assertEquals('h', leeEng(h));
    assertThrows(() => leeEng(f), TypeError);
    assertEquals('h', leeEngClave(h, 'name'));
    assertThrows(() => leeEngClave(f, 'name'), TypeError);
    assertEquals('h', leeSpa(h));
    assertThrows(() => leeSpa(k), TypeError);
  };
  for (const fn of [leeEng, leeEngClave, leeSpa]) {
    %PrepareFunctionForOptimization(fn);
  }
  check();
  for (const fn of [leeEng, leeEngClave, leeSpa]) %CompileBaseline(fn);
  check();
  for (const fn of [leeEng, leeEngClave, leeSpa]) {
    %OptimizeMaglevOnNextCall(fn);
  }
  check();
  for (const fn of [leeEng, leeEngClave, leeSpa]) {
    %OptimizeFunctionOnNextCall(fn);
  }
  check();

  const megamorfico = (o) => o.name;
  const megamorficoClave = (o, k) => o[k];
  for (let i = 0; i < 10; i++) {
    const o = {['p' + i]: i, name: i};
    assertEquals(i, megamorfico(o));
    assertEquals(i, megamorficoClave(o, 'name'));
  }
  assertThrows(() => megamorfico(f), TypeError);
  assertThrows(() => megamorficoClave(f, 'name'), TypeError);
}

// `in`, stores, deletes, and builtins that take keys check collisions as loads
// do. Stores and deletes check the object itself for own-property builtins.
{
  const f = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
f;
`);
  assertThrows(() => 'name' in f, TypeError);
  assertThrows(() => { f.name = 'h'; }, TypeError);
  assertThrows(() => delete f.name, TypeError);
  assertThrows(() => Reflect.get(f, 'name'), TypeError);
  assertThrows(() => Reflect.has(f, 'name'), TypeError);
  assertThrows(() => Reflect.set(f, 'name', 'h'), TypeError);
  assertThrows(() => Reflect.deleteProperty(f, 'name'), TypeError);
  assertThrows(() => Reflect.getOwnPropertyDescriptor(f, 'name'), TypeError);
  assertThrows(() => Object.getOwnPropertyDescriptor(f, 'name'), TypeError);
  assertThrows(() => f.hasOwnProperty('name'), TypeError);
  assertThrows(() => Object.hasOwn(f, 'name'), TypeError);
  assertThrows(() => f.propertyIsEnumerable('name'), TypeError);
  assertThrows(() => f.__lookupGetter__('name'), TypeError);
  // for-in in js-eng shows keys as they are, so it throws where one of them
  // collides.
  assertThrows(() => { for (const k in f) {} }, TypeError);
  // Other names do not collide.
  assertTrue('length' in f);
  f.otro = 1;
  assertTrue(f.hasOwnProperty('otro'));
  assertTrue(delete f.otro);
  // Defining never throws.
  Object.defineProperty(f, 'name', {value: 'h'});
  assertEquals('g', evalWithDialect('js-spa', `(f) => f.name`)(f));

  // A js-eng "nombre" on a function, in js-spa.
  function g() {}
  g.nombre = 1;
  const enSpa = (template) =>
      evalWithDialect('js-spa', renderDialectSource('js-spa', template));
  assertThrows(() => enSpa(`(g) => 'nombre' ${_in} g`)(g), TypeError);
  assertThrows(() => enSpa(`(g) => { g.nombre = 2; }`)(g), TypeError);
  assertThrows(() => enSpa(`(g) => ${_delete} g.nombre`)(g), TypeError);
  assertThrows(
      () => enSpa(`(g) => ${_core('Reflect')}.${_core('has')}(g, 'nombre')`)(g),
      TypeError);
  assertThrows(
      () => enSpa(`(g) => g.${_core('hasOwnProperty')}('nombre')`)(g),
      TypeError);
  assertThrows(
      () => enSpa(`(g) => { ${_for} (${_const} k ${_in} g) {} }`)(g),
      TypeError);
  assertEquals(1, g.nombre);
  assertTrue('nombre' in g);

  // A js-eng object with a language protocol spelling as data lists it in
  // js-eng for-in.
  const datos = {valor: 1};
  const claves = [];
  for (const k in datos) claves.push(k);
  assertEquals(['valor'], claves);
}

// `in`, stores and deletes in every tier, and at megamorphic sites.
{
  const f = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
f;
`);
  const tieneEng = (o) => 'name' in o;
  const tieneEngClave = (o, k) => k in o;
  const escribeEng = (o) => { o.name = 1; };
  const escribeEngClave = (o, k) => { o[k] = 1; };
  const borraEng = (o) => delete o.name;
  const borraEngClave = (o, k) => delete o[k];
  const fns =
      [tieneEng, tieneEngClave, escribeEng, escribeEngClave, borraEng,
       borraEngClave];
  const check = () => {
    function h() {}
    assertTrue(tieneEng(h));
    assertTrue(tieneEngClave(h, 'name'));
    escribeEng(h);
    escribeEngClave(h, 'name');
    assertEquals('h', h.name);
    assertTrue(borraEng(h));
    assertFalse(h.hasOwnProperty('name'));
    function i() {}
    assertTrue(borraEngClave(i, 'name'));
    assertFalse(i.hasOwnProperty('name'));
    assertThrows(() => tieneEng(f), TypeError);
    assertThrows(() => tieneEngClave(f, 'name'), TypeError);
    assertThrows(() => escribeEng(f), TypeError);
    assertThrows(() => escribeEngClave(f, 'name'), TypeError);
    assertThrows(() => borraEng(f), TypeError);
    assertThrows(() => borraEngClave(f, 'name'), TypeError);
  };
  for (const fn of fns) %PrepareFunctionForOptimization(fn);
  check();
  for (const fn of fns) %CompileBaseline(fn);
  check();
  for (const fn of fns) %OptimizeMaglevOnNextCall(fn);
  check();
  for (const fn of fns) %OptimizeFunctionOnNextCall(fn);
  check();

  const tieneMega = (o, k) => k in o;
  const escribeMega = (o) => { o.name = 1; };
  const escribeMegaClave = (o, k) => { o[k] = 1; };
  const borraMegaClave = (o, k) => delete o[k];
  for (let i = 0; i < 10; i++) {
    const o = {['p' + i]: i, name: i};
    assertTrue(tieneMega(o, 'name'));
    escribeMega(o);
    escribeMegaClave(o, 'name');
    assertTrue(borraMegaClave(o, 'name'));
  }
  assertThrows(() => tieneMega(f, 'name'), TypeError);
  assertThrows(() => escribeMega(f), TypeError);
  assertThrows(() => escribeMegaClave(f, 'name'), TypeError);
  assertThrows(() => borraMegaClave(f, 'name'), TypeError);
}

// Global bindings: a js-spa global under a canonical name that js-spa spells
// differently is a custom key, which collides where js-eng code reads the
// builtin global; and a js-eng global under a js-spa spelling of a builtin
// global collides where js-spa code reads it. Each realm has its own globals.
{
  const realm = Realm.create();
  const run = (dialect, source) =>
      Realm.eval(realm, `//# sourceDialect=${dialect}\n${source}`);
  const RealmTypeError = run('js-eng', 'TypeError');

  // Loads that ICs and optimized code cached before the key was declared.
  const leeEng = run('js-eng', '(function lee() { return parseFloat("1.5"); })');
  %PrepareFunctionForOptimization(leeEng);
  assertEquals(1.5, leeEng());
  %OptimizeFunctionOnNextCall(leeEng);
  assertEquals(1.5, leeEng());
  run('js-spa', 'var parseFloat = 2;');
  assertEquals(2, run('js-spa', 'parseFloat'));
  assertThrows(() => leeEng(), RealmTypeError);
  assertThrows(() => run('js-eng', 'parseFloat'), RealmTypeError);
  assertThrows(() => run('js-eng', 'typeof parseFloat'), RealmTypeError);
  assertThrows(() => run('js-eng', 'parseFloat = 1'), RealmTypeError);
  assertThrows(() => run('js-eng', 'globalThis.parseFloat'), RealmTypeError);
  // js-spa reads its own spelling of the builtin as the builtin.
  assertEquals(1.5, run('js-spa', 'materializaFlot("1.5")'));

  run('js-eng', 'var materializaEnt = 3;');
  assertEquals(3, run('js-eng', 'materializaEnt'));
  assertThrows(() => run('js-spa', 'materializaEnt("1")'), RealmTypeError);
  assertEquals(1, run('js-eng', 'parseInt("1")'));

  // Global lexical bindings.
  run('js-spa', 'sea Array = 6;');
  assertEquals(6, run('js-spa', 'Array'));
  assertThrows(() => run('js-eng', 'Array'), RealmTypeError);
  run('js-eng', 'let Objeto = 7;');
  assertEquals(7, run('js-eng', 'Objeto'));
  assertThrows(() => run('js-spa', 'Objeto'), RealmTypeError);
  // Other globals do not collide.
  assertEquals('function', run('js-eng', 'typeof String'));
  assertEquals('function', run('js-spa', 'tipode Cadena'));
}

// A global lexical binding that reads cached before a colliding global was
// declared collides like an uncached read.
{
  const realm = Realm.create();
  const run = (dialect, source) =>
      Realm.eval(realm, `//# sourceDialect=${dialect}\n${source}`);
  const RealmTypeError = run('js-eng', 'TypeError');
  run('js-eng', 'let parseInt = (s) => 9; let otra = 4;');
  const lee = run('js-eng', '(function lee() { return parseInt("1"); })');
  const leeOtra = run('js-eng', '(function leeOtra() { return otra; })');
  const escribe = run('js-eng', '(function escribe(v) { parseInt = v; })');
  for (const f of [lee, leeOtra, escribe]) %PrepareFunctionForOptimization(f);
  const sinOptimizar = run('js-eng', '(function () { return parseInt("1"); })');
  for (let i = 0; i < 2; i++) {
    assertEquals(9, lee());
    assertEquals(4, leeOtra());
    escribe((s) => 9);
    assertEquals(9, sinOptimizar());
    for (const f of [lee, leeOtra, escribe]) %OptimizeFunctionOnNextCall(f);
  }
  run('js-spa', 'var parseInt = 2;');
  assertThrows(() => lee(), RealmTypeError);
  assertThrows(() => sinOptimizar(), RealmTypeError);
  assertThrows(() => escribe(1), RealmTypeError);
  assertThrows(() => run('js-eng', 'parseInt'), RealmTypeError);
  assertEquals(4, leeOtra());
  assertEquals(2, run('js-spa', 'parseInt'));
}
