// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// A js-eng module importing from a js-spa module: each module is parsed with
// its own dialect.
import {
  value as valor,
  renombrado as seis,
  todo,
  obtenMeta,
} from './modules-skip-pseudokeywords-spa.mjs';
import * as espacio from './modules-skip-pseudokeywords-spa.mjs';

assertEquals(4, valor);
assertEquals(6, seis);
assertEquals(10, todo.base);
assertEquals(10, espacio.reexportado);
// js-spa "valor" is the protocol name "value", also as an export name.
assertEquals(4, espacio.value);
assertTrue(obtenMeta().url.endsWith('modules-skip-pseudokeywords-spa.mjs'));
assertTrue(import.meta.url.endsWith('modules-pseudokeywords-eng.mjs'));

// js-spa spellings are ordinary identifiers in a js-eng module.
const desde = 1;
const como = 2;
assertEquals(1, desde);
assertEquals(2, como);

// Top-level await is used so that a failed expectation fails the test.
for (const specifier of [
  './modules-skip-pseudokeywords-eng-from-error.mjs',
  './modules-skip-pseudokeywords-eng-as-error.mjs',
]) {
  let error;
  try {
    await import(specifier);
  } catch (e) {
    error = e;
  }
  assertInstanceof(error, SyntaxError);
}
