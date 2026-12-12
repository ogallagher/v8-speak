// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan

// Keys that can collide between source dialects, added by js-eng code before
// any script in another dialect is compiled, are found when the first such
// script is compiled: accesses then collide as they would if the keys had
// been added later (see "Core identifiers" in README.md). This test compiles
// no other dialect until the marked point below.

load('test/mjsunit/speak/dialect-case.js');

// A js-spa spelling of a core name, on objects where it is core.
function g() {}
g.nombre = 1;
const datos = {valor: 1};
// Object literal boilerplates, store transitions that ICs, the generic keyed
// store and optimized code hold, and a global under a js-spa spelling of a
// builtin global.
function conValor(v) {
  return {valor: v};
}
const antes = conValor(1);
conValor(2);
function agregaValor(o, v) {
  o.valor = v;
  return o;
}
%PrepareFunctionForOptimization(agregaValor);
agregaValor({}, 1);
agregaValor({}, 2);
%OptimizeFunctionOnNextCall(agregaValor);
agregaValor({}, 3);
assertOptimized(agregaValor);
function agregaClave(o, k, v) {
  o[k] = v;
  return o;
}
for (let i = 0; i < 10; i++) agregaClave({}, 'p' + i, i);
agregaClave({}, 'valor', 1);
var materializaEnt = 3;
// Stores that define own properties follow the same transitions without
// checking the prototype chain: Object.fromEntries, spread, JSON.parse and
// class fields, in ICs and optimized code.
function desdeEntradas(v) {
  return Object.fromEntries([['valor', v]]);
}
function esparce(o) {
  return {...o, valor: 1};
}
function analiza(v) {
  return JSON.parse(`{"p": 0, "valor": ${v}}`);
}
class ConCampo {
  valor = 1;
}
function nuevoConCampo() {
  return new ConCampo();
}
for (const f of [desdeEntradas, esparce, analiza, nuevoConCampo]) {
  %PrepareFunctionForOptimization(f);
}
for (let i = 0; i < 3; i++) {
  desdeEntradas(i);
  esparce({p: i});
  analiza(i);
  nuevoConCampo();
  if (i == 1) {
    for (const f of [desdeEntradas, esparce, analiza, nuevoConCampo]) {
      %OptimizeFunctionOnNextCall(f);
    }
  }
}
// Objects that builtins return as their results.
let asentadas;
Promise.allSettled([1]).then((r) => { asentadas = r; });
%PerformMicrotaskCheckpoint();
const opciones = new Intl.NumberFormat('en').resolvedOptions();
// A word that is not a core name on plain objects.
const persona = {nombre: 'Ana'};

// The first script in another dialect.
const leeNombre = evalWithDialect('js-spa', `(o) => o.nombre`);
const leeValor = evalWithDialect('js-spa', `(o) => o.valor`);

assertThrows(() => leeNombre(g), TypeError);
assertThrows(() => leeValor(datos), TypeError);
assertThrows(() => leeValor(antes), TypeError);
assertThrows(() => leeValor(conValor(4)), TypeError);
assertThrows(() => leeValor(agregaValor({}, 5)), TypeError);
assertThrows(() => leeValor(agregaClave({}, 'valor', 6)), TypeError);
assertThrows(() => evalWithDialect('js-spa', `materializaEnt`), TypeError);
for (let i = 0; i < 2; i++) {
  assertThrows(() => leeValor(desdeEntradas(7)), TypeError);
  assertThrows(() => leeValor(esparce({p: 1})), TypeError);
  assertThrows(() => leeValor(analiza(8)), TypeError);
  assertThrows(() => leeValor(nuevoConCampo()), TypeError);
  // Transitions that add other keys stay in use.
  assertEquals(1, Object.fromEntries([['p', 1]]).p);
  assertEquals(0, JSON.parse('{"p": 0}').p);
}
// Results made before are read through the dialect's spellings.
assertEquals(['fulfilled', 'decimal'], evalWithDialect('js-spa', `
(r, o) => [r[0].estado, o.estilo]
`)(asentadas, opciones));
// js-eng reads its own keys.
assertEquals(1, g.nombre);
assertEquals(1, datos.valor);
assertEquals(5, agregaValor({}, 5).valor);
assertEquals(3, materializaEnt);
// Words that are not core names on the object do not collide.
assertEquals('Ana', leeNombre(persona));
assertEquals('Ana', leeNombre({nombre: 'Ana'}));
