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

// js-eng "o.ArrayBuffer" is a plain property, not the builtin class.
assertEquals('ab', o.ArrayBuffer);
assertEquals(indefinido, o.ColchónArreglo);

// The module binding shadows only the written name; the dialect spelling
// still reaches the builtin.
assertEquals('function', tipode ColchónArreglo);
