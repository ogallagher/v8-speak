// Flags: --allow-natives-syntax --sparkplug --maglev --no-always-turbofan

// RegExp named capture groups (see "Core identifiers" in README.md). The name
// of a group is the key of its property on groups objects, which have no
// prototype: the key that a null-prototype object literal written in the
// pattern's source dialect stores. Language protocol names convert, and other
// words are as written. $<name> in a replacement reads groups[name] in the
// dialect of the code that passes the replacement.

load('test/mjsunit/speak/dialect-case.js');

// js-spa patterns: a protocol spelling is stored as the canonical name, a
// canonical protocol name as a custom key, and other words as written.
{
  const [m, lecturas] = evalWithDialect('js-spa', `
const m = /(?<valor>\\d)(?<value>\\d)(?<longitud>\\d)/.ejecuta('123');
const {valor, value, longitud} = m.grupos;
[m, [m.grupos.valor, m.grupos['valor'], m.grupos.value, m.grupos.longitud,
     valor, value, longitud, Objeto.claves(m.grupos), m.groups,
     /(?<valor>a)\\k<valor>/.comprueba('aa')]];
`);
  assertEquals(
      ['1', '1', '2', '3', '1', '2', '3', ['valor', 'value', 'longitud'],
       undefined, true],
      lecturas);
  // In js-eng, the js-spa custom key collides with the protocol name.
  assertThrows(() => m.groups.value, TypeError);
  assertThrows(() => Object.keys(m.groups), TypeError);
  assertEquals('3', m.groups.longitud);
  assertEquals(undefined, m.groups.valor);
}

// js-eng reads a js-spa protocol spelling under its canonical name.
const spaRe = evalWithDialect('js-spa', `/(?<valor>\\d)(?<longitud>\\d)/`);
{
  const m = spaRe.exec('12');
  assertEquals('1', m.groups.value);
  assertEquals('2', m.groups.longitud);
  assertEquals(['value', 'longitud'], Object.keys(m.groups));
  assertEquals(undefined, m.groups.valor);
}

// The source dialect is part of the regexp compilation cache key: the same
// pattern in js-eng keeps its group names as written.
{
  const m = /(?<valor>\d)(?<longitud>\d)/.exec('12');
  assertEquals(['valor', 'longitud'], Object.keys(m.groups));
  assertEquals('1',
               evalWithDialect('js-spa', `(re) => re.ejecuta('12').grupos.valor`)(
                   spaRe));
}

// Patterns compiled at runtime: a string is in the dialect of the code that
// passes it; a regexp keeps the dialect of its pattern.
{
  assertEquals('7', evalWithDialect('js-spa', `
nuevo ExpReg('(?<valor>\\\\d)').ejecuta('7').grupos.valor;
`));
  assertEquals('7', evalWithDialect('js-spa', `
'7'.coincide('(?<valor>\\\\d)').grupos.valor;
`));
  assertEquals('1', new RegExp(spaRe).exec('12').groups.value);
  assertEquals('1', new RegExp(spaRe, 'g').exec('12').groups.value);
  assertEquals('1', RegExp(spaRe).exec('12').groups.value);
  assertEquals('1', new RegExp(spaRe.source).exec('12').groups.valor);
  const compiled = /x/;
  compiled.compile(spaRe);
  assertEquals('1', compiled.exec('12').groups.value);
  const spaReG = evalWithDialect('js-spa', `/(?<valor>\\d)/g`);
  assertEquals(['1', '2'],
               [...'12'.matchAll(spaReG)].map((m) => m.groups.value));
  class Sub extends RegExp {}
  assertEquals(['1', '2'], [...'12'.matchAll(new Sub(spaReG))].map(
                               (m) => m.groups.value));
}

// Match indices have the same group keys.
{
  const indices = evalWithDialect('js-spa', `
/(?<valor>\\d)/d.ejecuta('5').índices.grupos.valor;
`);
  assertEquals([0, 1], indices);
  assertEquals([0, 1], evalWithDialect('js-spa', `/(?<valor>\\d)/d`)
                           .exec('5').indices.groups.value);
}

// $<name> reads the group like groups[name] in the dialect of the code that
// passes the replacement, in global and non-global replacements.
{
  assertEquals(['21', '21 43', '[x]'], evalWithDialect('js-spa', `
[ '12'.reemplaza(/(?<valor>\\d)(?<longitud>\\d)/, '$<longitud>$<valor>'),
  '12 34'.reemplaza(/(?<valor>\\d)(?<longitud>\\d)/g, '$<longitud>$<valor>'),
  'x'.reemplaza(/(?<value>x)/, '[$<value>]') ];
`));
  assertEquals('21', '12'.replace(spaRe, '$<longitud>$<value>'));
  assertEquals('2', '12'.replace(spaRe, '$<longitud>$<valor>'));
  const spaReG = evalWithDialect('js-spa', `/(?<valor>\\d)(?<longitud>\\d)/g`);
  assertEquals('21 43', '12 34'.replace(spaReG, '$<longitud>$<value>'));
  // Replacement functions receive the groups object.
  assertEquals('1', evalWithDialect('js-spa', `
'1'.reemplaza(/(?<valor>\\d)/, (...args) => args[args.longitud - 1].valor);
`));

  // A regexp whose exec returns groups that the engine did not create.
  const spaGroups = evalWithDialect('js-spa', `({valor: 'v'})`);
  const custom = /a/;
  custom.exec = function() {
    const result = ['a'];
    result.index = 0;
    result.groups = spaGroups;
    return result;
  };
  assertEquals('[v]',
               evalWithDialect('js-spa', `(re) => 'a'.reemplaza(re, '[$<valor>]')`)(
                   custom));
  assertEquals('[v]', 'a'.replace(custom, '[$<value>]'));
}

// Collisions. A js-spa custom key collides with the protocol name in js-eng,
// and a js-eng protocol spelling of another dialect collides in that dialect,
// on access, listing and $<name>.
{
  const spaValue = evalWithDialect('js-spa', `/(?<value>x)/`);
  const spaValueG = evalWithDialect('js-spa', `/(?<value>x)/g`);
  assertThrows(() => spaValue.exec('x').groups.value, TypeError);
  assertThrows(() => 'x'.replace(spaValue, '$<value>'), TypeError);
  assertThrows(() => 'x'.replace(spaValueG, '$<value>'), TypeError);

  // js-eng groups created after a js-spa script was compiled, which the
  // regexp builtins create without the checks of property definitions.
  const engValor = /(?<valor>\d)/;
  const engValorG = /(?<valor>\d)/g;
  const engValorD = /(?<valor>\d)/d;
  const leeValor = evalWithDialect('js-spa', `(g) => g.valor`);
  const claves = evalWithDialect('js-spa', `(g) => Objeto.claves(g)`);
  assertThrows(() => leeValor(engValor.exec('1').groups), TypeError);
  assertThrows(() => claves(engValor.exec('1').groups), TypeError);
  assertThrows(() => leeValor(engValorD.exec('1').indices.groups), TypeError);
  assertThrows(() => leeValor([...'1'.matchAll(engValorG)][0].groups),
               TypeError);
  const reemplaza = evalWithDialect('js-spa', `
(re, s) => '1'.reemplaza(re, s);
`);
  assertThrows(() => reemplaza(engValor, '$<valor>'), TypeError);
  assertThrows(() => reemplaza(engValorG, '$<valor>'), TypeError);
  assertEquals('1', engValor.exec('1').groups.valor);
  assertEquals('1', '1'.replace(engValor, '$<valor>'));

  // Accesses that ICs and optimized code cached for groups that do not
  // collide.
  %PrepareFunctionForOptimization(leeValor);
  const spaValor = evalWithDialect('js-spa', `/(?<valor>\\d)/`);
  for (let i = 0; i < 2; i++) {
    assertEquals('1', leeValor(spaValor.exec('1').groups));
    %OptimizeFunctionOnNextCall(leeValor);
  }
  assertEquals('1', leeValor(spaValor.exec('1').groups));
  assertThrows(() => leeValor(engValor.exec('1').groups), TypeError);
}
