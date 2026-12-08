// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Flags: --source-dialect=js-spa --allow-natives-syntax --expose-gc

// This script has no sourceDialect magic comment, so it is js-spa.
funcion branchValue(valor) {
  si (valor) {
    devuelve 11;
  } sino {
    devuelve 0;
  }
}
assertEquals(11, branchValue(cierto));
assertEquals(0, branchValue(falso));

// Inner functions compile lazily from the script's stored dialect.
funcion outer() {
  funcion inner() {
    devuelve 3;
  }
  devuelve inner();
}
assertEquals(3, outer());

// Extensions stay English.
gc();

// Eval without a magic comment uses the default dialect.
assertEquals(7, eval('funcion evalValue() { devuelve 7; } evalValue();'));
assertThrows('function evalValue() { return 7; } evalValue();', SyntaxError);

// A magic comment still overrides the default dialect.
assertEquals(
    7, eval('\n//# sourceDialect=js-eng\nfunction g() { return 7; } g();'));
assertThrows(
    '\n//# sourceDialect=js-eng\nfuncion g() { devuelve 7; } g();',
    SyntaxError);

// Dynamic functions are built and parsed in the default dialect.
assertEquals(5, nuevo Function('a', 'b', 'devuelve a + b;')(2, 3));
assertEquals(5, Function('a', 'b', 'devuelve a + b;')(2, 3));
assertThrows(() => nuevo Function('return 1;'), SyntaxError);
assertTrue(
    nuevo Function('devuelve 1;').toString().startsWith('funcion anonymous('));

const GeneratorFunction = (funcion*() {}).constructor;
assertEquals([1, 2], [...nuevo GeneratorFunction('cede 1; cede 2;')()]);

const AsyncFunction = (asinc funcion() {}).constructor;
sea asyncResult;
nuevo AsyncFunction('devuelve espera 4;')().then(valor => {
  asyncResult = valor;
});

const AsyncGeneratorFunction = (asinc funcion*() {}).constructor;
sea asyncGeneratorResult;
nuevo AsyncGeneratorFunction('cede espera 6;')().next().then(paso => {
  asyncGeneratorResult = paso.value;
});

%PerformMicrotaskCheckpoint();
assertEquals(4, asyncResult);
assertEquals(6, asyncGeneratorResult);
