// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//# sourceDialect=js-spa

importa {
  valor,
  renombrado como seis,
  reexportado,
  todo,
  obtenMeta,
} desde './modules-skip-pseudokeywords-spa.mjs';
importa * como espacio desde './modules-skip-pseudokeywords-spa.mjs';
importa {base, renamed como veinte} desde './modules-skip-pseudokeywords-spa-star.mjs';

// Dialect spellings of `from` and `as` in import and export clauses.
assertEquals(4, valor);
assertEquals(6, seis);
assertEquals(10, reexportado);
assertEquals(10, todo.base);
assertEquals(20, todo.renamed);
assertEquals(4, espacio.valor);
assertEquals(6, espacio.renombrado);
assertEquals(10, base);
assertEquals(20, veinte);

// Dialect spelling of `import.meta`, eagerly and lazily compiled.
assertEquals('object', tipode importa.meta);
assertMatches(/modules-pseudokeywords-spa\.mjs$/, importa.meta.url);
función leeMeta() {
  devuelve importa.meta;
}
assertEquals(importa.meta, leeMeta());
assertMatches(/modules-skip-pseudokeywords-spa\.mjs$/, obtenMeta().url);
assertNotEquals(importa.meta, obtenMeta());

// Outside their grammar positions, the dialect spellings stay identifiers.
const desde = 1;
const como = 2;
const caja = {meta: 3, desde: 4, como: 5};
assertEquals(1, desde);
assertEquals(2, como);
assertEquals(3, caja.meta);
assertEquals(4, caja.desde);
assertEquals(5, caja.como);

// Canonical spellings are not accepted in a js-spa module, and escaped
// meta properties are still rejected. Top-level await is used so that a
// failed expectation fails the test.
por (const especificador de [
  './modules-skip-pseudokeywords-spa-from-error.mjs',
  './modules-skip-pseudokeywords-spa-import-as-error.mjs',
  './modules-skip-pseudokeywords-spa-export-as-error.mjs',
  './modules-skip-pseudokeywords-spa-meta-escape-error.mjs',
  './modules-skip-pseudokeywords-spa-assert-error.mjs',
]) {
  sea error;
  prueba {
    espera importa(especificador);
  } atrapa (e) {
    error = e;
  }
  assertInstanceof(error, ErrorSintaxis);
}
