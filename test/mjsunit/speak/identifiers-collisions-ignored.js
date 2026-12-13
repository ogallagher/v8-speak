// Flags: --ignore-dialect-name-collisions

// With --ignore-dialect-name-collisions, keys that one source dialect defined
// and that another dialect would read as core names do not throw there (see
// "Core identifiers" in README.md). The core name reads the core property.

load('test/mjsunit/speak/dialect-case.js');

const f = evalWithDialect('js-spa', `
const f = función f() {};
f.name = 'g';
f;
`);
assertEquals('f', f.name);
assertTrue(Object.getOwnPropertyNames(f).includes('﷐name'));

function g() {}
g.nombre = 1;
assertEquals('g', evalWithDialect('js-spa', `(g) => g.nombre`)(g));
assertTrue(
    evalWithDialect('js-spa', `(g) => Objeto.claves(g)`)(g).includes('nombre'));

const datos = {valor: 1};
assertEquals(undefined, evalWithDialect('js-spa', `(o) => o.valor`)(datos));

// Named capture groups.
const grupos = /(?<valor>1)/.exec('1').groups;
assertEquals(undefined, evalWithDialect('js-spa', `(g) => g.valor`)(grupos));
assertEquals('',
             evalWithDialect('js-spa', `(re) => '1'.reemplaza(re, '$<valor>')`)(
                 /(?<valor>1)/));
