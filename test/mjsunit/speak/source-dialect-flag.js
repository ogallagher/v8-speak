// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Flags: --source-dialect=js-spa --allow-natives-syntax --expose-gc

// This script has no sourceDialect magic comment, so it is js-spa.
función branchValue(valor) {
  si (valor) {
    devuelve 11;
  } sino {
    devuelve 0;
  }
}
assertEquals(11, branchValue(cierto));
assertEquals(0, branchValue(falso));

// Inner functions compile lazily from the script's stored dialect.
función outer() {
  función inner() {
    devuelve 3;
  }
  devuelve inner();
}
assertEquals(3, outer());

// Extensions stay English.
gc();

// Eval without a magic comment uses the dialect of its caller, this script.
assertEquals(7, eval('función evalValue() { devuelve 7; } evalValue();'));
assertEquals(
    2, (0, eval)('función indirectValue() { devuelve 2; } indirectValue();'));
assertThrows(() => eval('function evalValue() { return 7; } evalValue();'),
             SyntaxError);

// A magic comment still overrides the caller's dialect.
assertEquals(
    7, eval('\n//# sourceDialect=js-eng\nfunction g() { return 7; } g();'));
assertThrows(
    () => eval('\n//# sourceDialect=js-eng\nfuncion g() { devuelve 7; } g();'),
    SyntaxError);

// English callers keep English eval and Function code under a js-spa
// default.
assertEquals(9, eval(`
//# sourceDialect=js-eng
eval('function h() { return 9; } h();');
`));
assertEquals(8, eval(`
//# sourceDialect=js-eng
Function('return 8;')();
`));
assertEquals(8, eval(`
//# sourceDialect=js-eng
(0, eval)('function i() { return 8; } i();');
`));

// Dynamic functions are built and parsed in the caller's dialect.
assertEquals(5, nuevo Function('a', 'b', 'devuelve a + b;')(2, 3));
assertEquals(5, Function('a', 'b', 'devuelve a + b;')(2, 3));
assertThrows(() => nuevo Function('return 1;'), SyntaxError);
assertTrue(
    nuevo Function('devuelve 1;').toString().startsWith('función anonymous('));

const GeneratorFunction = (función*() {}).constructor;
assertEquals([1, 2], [...nuevo GeneratorFunction('cede 1; cede 2;')()]);

const AsyncFunction = (asinc función() {}).constructor;
sea asyncResult;
nuevo AsyncFunction('devuelve espera 4;')().then(valor => {
  asyncResult = valor;
});

const AsyncGeneratorFunction = (asinc función*() {}).constructor;
sea asyncGeneratorResult;
nuevo AsyncGeneratorFunction('cede espera 6;')().next().then(paso => {
  asyncGeneratorResult = paso.value;
});

%PerformMicrotaskCheckpoint();
assertEquals(4, asyncResult);
assertEquals(6, asyncGeneratorResult);
