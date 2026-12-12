//# sourceDialect=js-spa

// A js-spa module importing from a js-eng module. Module bindings are never
// core names: they are imported as written.
importa porDefecto, {
  length,
  ArrayBuffer,
  o,
  toString como cadena,
} desde './modules-skip-identifiers-eng.mjs';
importa * como espacio desde './modules-skip-identifiers-eng.mjs';

assertEquals(3, length);
assertEquals('ab', ArrayBuffer);
assertEquals(3, espacio.length);
assertEquals(indefinido, espacio.longitud);
assertEquals('eng', cadena());
assertEquals('defecto-eng', porDefecto);
// The language defines the name of the default export: a namespace has it
// under the dialect's spelling, in member access, destructuring and listings.
assertEquals('defecto-eng', espacio.defecto);
assertEquals('defecto-eng', espacio['defecto']);
const {defecto: desestructurado} = espacio;
assertEquals('defecto-eng', desestructurado);
assertTrue('defecto' en espacio);
assertEquals(['ArrayBuffer', 'defecto', 'length', 'o', 'toString'],
             Objeto.claves(espacio));

// js-eng "o.ArrayBuffer" is a plain property, not the builtin class.
assertEquals('ab', o.ArrayBuffer);
assertEquals(indefinido, o.ColchónArreglo);

// The module binding shadows only the written name; the dialect spelling
// still reaches the builtin.
assertEquals('function', tipode ColchónArreglo);
