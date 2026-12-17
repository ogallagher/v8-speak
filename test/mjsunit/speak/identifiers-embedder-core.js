// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan

// Objects that the embedder marks as core take the dialect spellings of core
// identifiers, as builtin objects do (see "Core identifiers" in README.md).
// d8.dialect.markCore calls v8::Object::MarkSourceDialectCore.

load('test/mjsunit/speak/dialect-case.js');

const {markCore} = d8.dialect;

// An object that stands in for a builtin, such as an embedder's console.
function nuevaConsola() {
  return {
    log(x) { return 'log ' + x; },
    warn(x) { return 'warn ' + x; },
    propio: 1,
  };
}

// Marked before any script in another dialect is compiled: one without keys
// that collide, and one with such a key.
const temprana = nuevaConsola();
markCore(temprana);
const tempranaConReg = nuevaConsola();
tempranaConReg.reg = 'eng';
markCore(tempranaConReg);

const llamaReg = evalWithDialect('js-spa', `(o) => o.reg('x')`);
const leeReg = evalWithDialect('js-spa', `(o) => o.reg`);
const leeLog = evalWithDialect('js-spa', `(o) => o.log`);

assertEquals('log x', llamaReg(temprana));
assertThrows(() => leeReg(tempranaConReg), TypeError);
assertEquals('eng', tempranaConReg.reg);
assertEquals('log x', tempranaConReg.log('x'));

// Unmarked objects hold words as written.
{
  const o = nuevaConsola();
  assertEquals(undefined, leeReg(o));
  assertEquals('log x', leeLog(o)('x'));
}

// The spelling stands for the core name, and the canonical name is a custom
// name, at every kind of property site.
{
  const o = nuevaConsola();
  markCore(o);
  markCore(o);  // No effect.
  const r = evalWithDialect('js-spa', `
(función (o, k) {
  const {reg, log} = o;
  const claves = [];
  por (const clave en o) claves.pega(clave);
  devuelve [
    reg('a'), log, o[k]('b'), o['reg']('c'), 'reg' en o, 'log' en o,
    o.propio, claves, Objeto.claves(o), Objeto.tenNombresPropiedadesPropias(o)];
})
`)(o, 'reg');
  const claves = ['reg', 'advierte', 'propio'];
  assertEquals(
      ['log a', undefined, 'log b', 'log c', true, false, 1, claves, claves,
       claves],
      r);
  // js-eng sees the canonical names, and nobody sees the mark.
  assertEquals(['log', 'warn', 'propio'], Object.keys(o));
  assertEquals(['log', 'warn', 'propio'], Reflect.ownKeys(o));
  assertEquals([], Object.getOwnPropertySymbols(o));

  evalWithDialect('js-spa', `(o) => { o.reg = 1; borra o.advierte; }`)(o);
  assertEquals(1, o.log);
  assertFalse('warn' in o);
  assertEquals(['log', 'propio'], Object.keys(o));

  // Properties added later are core too.
  o.error = 2;
  o.count = 3;
  assertEquals(3, evalWithDialect('js-spa', `(o) => o.cuenta`)(o));

  // A custom name collides in js-eng, which would read it as the core name.
  evalWithDialect('js-spa', `(o) => { o.log = 'mío'; }`)(o);
  assertEquals('mío', leeLog(o));
  assertEquals(1, leeReg(o));
  assertThrows(() => o.log, TypeError);
}

// Objects that inherit from a marked object, and classes that extend one.
{
  class Consola {
    log(x) { return 'base ' + x; }
    static from(x) { return 'from ' + x; }
  }
  assertEquals(undefined, leeReg(new Consola()));
  markCore(Consola.prototype);
  markCore(Consola);
  assertEquals('base x', llamaReg(new Consola()));
  const Derivada = evalWithDialect('js-spa', `
(Consola) => clase extiende Consola {
  reg(x) { devuelve 'derivada ' + super.reg(x); }
  estático desde(x) { devuelve 'derivada ' + super.desde(x); }
}
`)(Consola);
  assertEquals('derivada base x', new Derivada().log('x'));
  assertEquals('derivada from x', Derivada.from('x'));
  assertEquals(['constructor', 'log'],
               Object.getOwnPropertyNames(Derivada.prototype));
}

// Clones are plain data.
for (let i = 0; i < 3; i++) {
  const o = {log: 1, warn: 2};
  markCore(o);
  for (const clon of [{...o}, Object.assign({}, o)]) {
    assertEquals(1, leeLog(clon));
    assertEquals(undefined, leeReg(clon));
  }
  assertEquals([1, undefined], evalWithDialect('js-spa', `
(o) => { const c = {...o}; devuelve [c.log, c.reg]; }
`)(o));
}

// Marking a receiver, or its prototype, after its call sites are warm.
for (const tier of ['ignition', 'sparkplug', 'maglev', 'turbofan']) {
  for (const enPrototipo of [false, true]) {
    for (const diccionario of [false, true]) {
      const lee = evalWithDialect('js-spa', `(función (o) { devuelve o.reg; })`);
      const holder = {log: 'log', otro: 1};
      const o = enPrototipo ? Object.create(holder) : holder;
      if (diccionario) {
        // Deleting a property that is not the last one.
        holder.temporal = 1;
        delete holder.otro;
        assertFalse(%HasFastProperties(holder));
      }
      %PrepareFunctionForOptimization(lee);
      assertEquals(undefined, lee(o));
      assertEquals(undefined, lee(o));
      const sube = () => {
        if (tier === 'sparkplug') %CompileBaseline(lee);
        if (tier === 'maglev') %OptimizeMaglevOnNextCall(lee);
        if (tier === 'turbofan') %OptimizeFunctionOnNextCall(lee);
      };
      sube();
      assertEquals(undefined, lee(o));
      markCore(holder);
      assertEquals('log', lee(o));
      assertEquals('log', lee(o));
      %PrepareFunctionForOptimization(lee);
      assertEquals('log', lee(o));
      sube();
      assertEquals('log', lee(o));
      // Another object, with the properties and without the mark.
      assertEquals(undefined, lee({log: 'log', otro: 1}));
    }
  }
}

// Keys that collide, added before and after marking.
{
  const antes = {log: 1, reg: 'eng'};
  assertEquals('eng', leeReg(antes));
  markCore(antes);
  assertThrows(() => leeReg(antes), TypeError);
  assertThrows(() => evalWithDialect('js-spa', `(o) => Objeto.claves(o)`)(antes),
               TypeError);
  assertEquals('eng', antes.reg);

  const despues = {log: 1};
  markCore(despues);
  assertEquals(1, leeReg(despues));
  despues.reg = 'eng';
  assertThrows(() => leeReg(despues), TypeError);
}

// Frozen objects and functions can be marked.
{
  const helado = Object.freeze({log: 'log'});
  markCore(helado);
  assertTrue(Object.isFrozen(helado));
  assertEquals('log', leeReg(helado));

  const f = function() {};
  f.log = 'log';
  markCore(f);
  assertEquals('log', leeReg(f));
}

// A proxy resolves words on its target, so the target is what is marked.
{
  const objetivo = {log: 'log'};
  const proxy = new Proxy(objetivo, {});
  assertThrows(() => markCore(proxy), TypeError);
  assertEquals(undefined, leeReg(proxy));
  markCore(objetivo);
  assertEquals('log', leeReg(proxy));
}

assertThrows(() => markCore(), TypeError);
assertThrows(() => markCore(1), TypeError);
assertThrows(() => markCore(globalThis), TypeError);
