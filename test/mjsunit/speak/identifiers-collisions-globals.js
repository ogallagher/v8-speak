// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan

// A global under a js-spa spelling of a core name replaces the property cell
// of the global with the core name. Globals declared with var and function are
// not configurable; their readers and writers must move to the new cell in
// every tier (see "Core identifiers" in README.md).

load('test/mjsunit/speak/dialect-case.js');

evalWithDialect('js-spa', '1;');

const tiers = [
  () => {},
  (f) => %CompileBaseline(f),
  (f) => %OptimizeMaglevOnNextCall(f),
  (f) => %OptimizeFunctionOnNextCall(f),
];

// length and name are not names of builtin globals, so their spellings do not
// collide in binding positions. The globals keep their values.
var length = 'a';
length = {};
length = 0;
function name() { return 'name'; }

function makeReaders() {
  return tiers.map((tier) => {
    // Each tier has its own feedback.
    const [read, call, write] = (0, eval)(`[
      function() { return length; },
      function() { return name(); },
      function(v) { length = v; },
    ]`);
    for (const f of [read, call, write]) {
      %PrepareFunctionForOptimization(f);
      f(1);
      f(2);
      tier(f);
      f(3);
    }
    return {read, call, write};
  });
}

function check(readers, start) {
  for (const {read, call, write} of readers) {
    write(++start);
    assertEquals(start, length);
    for (const other of readers) assertEquals(start, other.read());
    assertEquals('name', call());
  }
}

const readers = makeReaders();
check(readers, 10);
(0, eval)('var longitud = 1;');
for (const {read} of readers) assertEquals(14, read());
check(readers, 20);
(0, eval)('var nombre = 1;');
check(readers, 30);

// Infinity is also read-only, so optimized code holds its value. Its js-spa
// spelling collides in js-spa code once js-eng code defines it as a global.
const infinity = tiers.map((tier) => {
  const eng = (0, eval)('(function() { return Infinity; })');
  const spa = evalWithDialect('js-spa', '(función() { devuelve Infinito; })');
  for (const f of [eng, spa]) {
    %PrepareFunctionForOptimization(f);
    f();
    f();
    tier(f);
    assertEquals(1 / 0, f());
  }
  return {eng, spa};
});
globalThis.Infinito = 1;
for (const {eng, spa} of infinity) {
  assertEquals(1 / 0, eng());
  assertThrows(spa, TypeError);
}
