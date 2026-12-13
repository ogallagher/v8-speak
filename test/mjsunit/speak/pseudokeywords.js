// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

load('test/mjsunit/speak/dialect-case.js');

assertTemplateResultsForDialects([
  {
    expected: 6,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} sum() {
  ${_var} total = 0;
  ${_for} (${_const} valor ${_of} [1, 2, 3]) {
    total = total + valor;
  }
  ${_return} total;
}
sum();
`,
  },
  {
    expected: 5,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} funName() {
  ${_const} ${_of} = 5;
  ${_return} ${_of};
}
funName();
`,
  },
  {
    expected: 1,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} Target() {
  ${_this}.value = ${_new}.${_target} === ${_core('undefined')} ? 0 : 1;
}
(${_new} Target()).value;
`,
  },
  {
    expected: 3,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} funProp() {
  ${_const} caja = {${_target}: 3};
  ${_return} caja.${_target};
}
funProp();
`,
  },
  {
    expected: 2,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} metaProp() {
  ${_const} caja = {${_meta}: 2};
  ${_return} caja.${_meta};
}
metaProp();
`,
  },
  {
    expected: 7,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} protoDialect() {
  ${_const} proto = {valor: 7};
  ${_const} objeto = {${_proto}: proto};
  ${_return} ${_core('Object')}.${_core('getPrototypeOf')}(objeto).valor;
}
protoDialect();
`,
  },
  {
    expected: 4,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} protoProp() {
  ${_const} objeto = {valor: 4};
  objeto.${_proto} = 9;
  ${_return} ${_core('Object')}.${_core('getPrototypeOf')}(objeto) ===
      ${_core('Object')}.${_core('getPrototypeOf')}({}) ? 4 : 0;
}
protoProp();
`,
  },
  {
    expected: 9,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} evalDirect() {
  ${_var} x = 1;
  ${_eval}('x = 9;');
  ${_return} x;
}
evalDirect();
`,
  },
  {
    expected: ['number', 'undefined'],
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} evalDirectIndirect() {
  ${_var} soloLocal = 1;
  // Eval code has no dialect comment, so it is parsed in the caller's dialect.
  ${_return} [${_eval}('${_typeof} soloLocal'),
          (0, ${_eval})('${_typeof} soloLocal')];
}
evalDirectIndirect();
`,
  },
  {
    expected: 5,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_class} Counter {
  ${_constructor_name}(value) {
    ${_this}.value = value;
  }
  readValue() {
    ${_return} ${_this}.value;
  }
}
${_new} Counter(5).readValue();
`,
  },
  {
    expected: 8,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_const} bag = {
  ${_constructor_name}: 8,
};
bag.${_constructor_name};
`,
  },
  {
    expected: 3,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsIndex() {
  ${_return} ${_arguments}[2];
}
argsIndex(1, 2, 3);
`,
  },
  {
    expected: 5,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsArrow() {
  ${_return} (() => ${_arguments}[1])();
}
argsArrow(4, 5);
`,
  },
  {
    expected: 6,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsMapped(a) {
  ${_arguments}[0] = 6;
  ${_return} a;
}
argsMapped(1);
`,
  },
  {
    expected: 7,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsParam(${_arguments}) {
  ${_return} ${_arguments};
}
argsParam(7);
`,
  },
  {
    expected: 2,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_const} caja = {${_arguments}: 2};
caja.${_arguments};
`,
  },
  // The dialect spelling of arguments is stored as the canonical name, so the
  // arguments object binding is shared with code in other dialects. The
  // canonical spelling, when js-spa spells it differently, is a custom name.
  {
    expected: true,
    dialects: ['js-spa'],
    template: `
${_function} canonicalArgs() {
  ${_return} ${_typeof} arguments === 'undefined' && ${_arguments}[0] === 1;
}
canonicalArgs(1);
`,
  },
  {
    expected: 2,
    dialects: ['js-spa'],
    template: `
${_function} canonicalEvalArgs() {
  ${_return} eval('\\n//# sourceDialect=js-eng\\narguments.length');
}
canonicalEvalArgs(1, 2);
`,
  },
  {
    expected: 3,
    dialects: ['js-spa'],
    template: `
${_function} canonicalArgsParam(arguments) {
  "${_use_strict}";
  ${_return} arguments;
}
canonicalArgsParam(3);
`,
  },
  {
    expected: 4,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsShadowedByFunction() {
  ${_function} ${_arguments}() {
    ${_return} 4;
  }
  ${_return} ${_arguments}();
}
argsShadowedByFunction(1);
`,
  },
  {
    // The shorthand property key is the name as written; the value is the
    // arguments object.
    expected: true,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argsShorthand() {
  ${_const} caja = {${_arguments}};
  ${_return} caja.${_arguments}[1] === 2;
}
argsShorthand(1, 2);
`,
  },
  // Inner functions are preparsed first and fully parsed on their first call.
  {
    expected: 11,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} lazyOuter() {
  ${_function} lazyInner() {
    ${_var} total = ${_arguments}[2];
    ${_for} (${_const} valor ${_of} [1, 2]) total = total + valor;
    ${_var} x = 1;
    ${_eval}('x = 5;');
    ${_return} total + x;
  }
  ${_function} Lazy() {
    ${_this}.ok = ${_new}.${_target} === Lazy;
  }
  ${_return} (${_new} Lazy()).ok ? lazyInner(0, 0, 3) : 0;
}
lazyOuter();
`,
  },
]);

assertTemplateSyntaxErrorsForDialects([
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} argStrict(${_arguments}) {
  "${_use_strict}";
  ${_return} ${_arguments};
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} evalStrict(${_eval}) {
  "${_use_strict}";
  ${_return} ${_eval};
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_import}.${_meta};
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_class} ArgsField {
  x = ${_arguments};
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} lazyStrictOuter() {
  ${_function} lazyStrictInner() {
    "${_use_strict}";
    ${_arguments} = 1;
  }
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} lazyDuplicateProto() {
  ${_return} {${_proto}: {}, ${_proto}: {}};
}
`,
  },
  // Canonical spellings are not accepted in place of js-spa spellings.
  {
    dialects: ['js-spa'],
    template: `
${_for} (${_const} x of [1]) {}
`,
  },
  {
    dialects: ['js-spa'],
    template: `
${_function} lazyCanonicalOf() {
  ${_for} (${_const} x of [1]) {}
}
`,
  },
  {
    dialects: ['js-spa'],
    template: `
${_function} CanonicalTarget() {
  ${_return} ${_new}.target;
}
`,
  },
  {
    dialects: ['js-spa'],
    template: `
${_function} lazyCanonicalTargetOuter() {
  ${_function} CanonicalTarget() {
    ${_return} ${_new}.target;
  }
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_class} InvalidConstructorField {
  ${_constructor_name} = 1;
}
`,
  },
  {
    dialects: ['js-eng', 'js-spa'],
    template: `
${_class} DuplicateConstructors {
  ${_constructor_name}() {}
  ${_constructor_name}() {}
}
`,
  },
]);

// Directives are their dialect spellings.
assertTemplateResultsForDialects([
  {
    expected: true,
    template: `
${_function} strictDirective() {
  "${_use_strict}";
  ${_return} ${_this} === ${_core('undefined')};
}
strictDirective();
`,
  },
  {
    expected: true,
    template: `
'${_use_strict}';
(${_function} () {
  ${_return} ${_this} === ${_core('undefined')};
})();
`,
  },
  {
    expected: true,
    template: `
${_function} lazyStrictDirectiveOuter() {
  ${_function} lazyStrictDirectiveInner() {
    "${_use_strict}";
    ${_return} ${_this};
  }
  ${_return} lazyStrictDirectiveInner() === ${_core('undefined')};
}
lazyStrictDirectiveOuter();
`,
  },
  // A directive has no escape sequences or line continuations.
  {
    expected: false,
    template: `
${_function} continuedDirective() {
  "${_use_strict}\\
";
  ${_return} ${_this} === ${_core('undefined')};
}
continuedDirective();
`,
  },
  // The js-eng spelling is an ordinary string in other dialects.
  {
    expected: false,
    dialects: ['js-spa'],
    template: `
${_function} canonicalDirective() {
  "use strict";
  ${_return} ${_this} === ${_core('undefined')};
}
canonicalDirective();
`,
  },
  // The asm.js validator reads js-eng only; asm.js modules in other dialects
  // run as plain JavaScript.
  {
    expected: 5,
    template: `
${_function} AsmModule() {
  "${_use_asm}";
  ${_function} f() {
    ${_return} 5;
  }
  ${_return} {f: f};
}
AsmModule().f();
`,
  },
]);

assertTemplateSyntaxErrorsForDialects([
  {
    template: `
'${_use_strict}';
${_with} ({}) {}
`,
  },
  {
    template: `
${_function} lazyStrictWithOuter() {
  ${_function} lazyStrictWithInner() {
    "${_use_strict}";
    ${_with} ({}) {}
  }
}
`,
  },
  {
    template: `
${_function} octalBeforeDirective() {
  "\\01";
  "${_use_strict}";
}
`,
  },
  {
    template: `
${_function} lazyOctalBeforeDirectiveOuter() {
  ${_function} lazyOctalBeforeDirectiveInner() {
    "\\01";
    "${_use_strict}";
  }
}
`,
  },
]);

// The error for a strict directive in a function with non-simple parameters
// names the directive as the dialect spells it.
for (const dialect of kSpeakDialects) {
  const spelling =
      pseudoKeywordForName(dialect, 'PseudoKeywordName::kUseStrict');
  const source = renderDialectSource(dialect, `
${_function} nonSimpleParams(a = 1) {
  "${_use_strict}";
}
`);
  try {
    evalWithDialect(dialect, source);
    assertUnreachable();
  } catch (e) {
    assertInstanceof(e, SyntaxError);
    assertTrue(e.message.includes(`'${spelling}'`), e.message);
  }
}
