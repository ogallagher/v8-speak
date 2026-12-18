// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

load('test/mjsunit/speak/dialect-case.js');

function allKeywordsAsPropertiesSource(dialect) {
  const kw = (token) => keywordForToken(dialect, token);
  return `
${kw('FUNCTION')} keywordBag() {
  ${kw('RETURN')} {
${renderDialectKeywordProperties(dialect)}
  };
}
keywordBag();
`;
}

function syntaxSweepSource(dialect) {
  const kw = (token) => keywordForToken(dialect, token);
  const id = (name) => identifierForName(dialect, name);
  return `
${kw('FUNCTION')} syntaxSweep() {
  ${kw('ASYNC')} ${kw('FUNCTION')} asyncValue() {
    ${kw('AWAIT')} 0;
    ${kw('RETURN')} 5;
  }
  ${kw('FUNCTION')}* yieldedValue() {
    ${kw('YIELD')} 3;
  }
  ${kw('CLASS')} Base {
    constructor() { ${kw('THIS')}.base = 4; }
    value() { ${kw('RETURN')} ${kw('THIS')}.base; }
  }
  ${kw('CLASS')} Derived ${kw('EXTENDS')} Base {
    ${kw('STATIC')} make() { ${kw('RETURN')} ${kw('NEW')} Derived(); }
    constructor() { ${kw('SUPER')}(); ${kw('THIS')}.extra = 2; }
    ${kw('GET')} total() { ${kw('RETURN')} ${kw('THIS')}.base + ${kw('THIS')}.extra; }
    ${kw('SET')} total(value) { ${kw('THIS')}.extra = value - ${kw('THIS')}.base; }
  }
  ${kw('VAR')} loopSum = 0;
  ${kw('DO')} {
    loopSum = loopSum + 1;
    ${kw('IF')} (loopSum < 2) ${kw('CONTINUE')};
  } ${kw('WHILE')} (${kw('FALSE_LITERAL')});
  ${kw('FOR')} (${kw('VAR')} i = 0; i < 3; i++) {
    ${kw('IF')} (i === 2) ${kw('BREAK')};
    loopSum = loopSum + i;
  }
  ${kw('CONST')} derived = Derived.make();
  ${kw('LET')} caught = 0;
  ${kw('TRY')} {
    ${kw('THROW')} yieldedValue().${id('next')}().${id('value')};
  } ${kw('CATCH')} (error) {
    caught = error;
  } ${kw('FINALLY')} {
    ${kw('DEBUGGER')};
  }
  ${kw('CONST')} control = (() => {
    ${kw('SWITCH')} (derived.total) {
      ${kw('CASE')} 6:
        ${kw('RETURN')} 1;
      ${kw('DEFAULT')}:
        ${kw('RETURN')} 0;
    }
  })();
  ${kw('CONST')} withResult = (() => {
    ${kw('WITH')} ({campo: 7}) {
      ${kw('RETURN')} campo;
    }
  })();
  ${kw('CONST')} booleans = ${kw('TRUE_LITERAL')} && !${kw('FALSE_LITERAL')};
  ${kw('CONST')} inResult = 'value' ${kw('IN')} {value: 1} ? 1 : 0;
  ${kw('CONST')} instanceResult = derived ${kw('INSTANCEOF')} Base ? 1 : 0;
  ${kw('CONST')} deleted = {value: 1};
  ${kw('CONST')} deleteResult = ${kw('DELETE')} deleted.value;
  ${kw('CONST')} typeResult = ${kw('TYPEOF')} ${kw('NULL_LITERAL')};
  ${kw('CONST')} voidResult = ${kw('VOID')} 0;
  ${kw('RETURN')} loopSum + caught + control + withResult + inResult +
      instanceResult + (deleteResult ? 1 : 0) + (booleans ? 1 : 0) +
      (typeResult === 'object' ? 1 : 0) + (voidResult === ${id('undefined')} ? 1 : 0);
}
syntaxSweep();
`;
}

function assertEveryKeywordIsUsed(dialect, sources) {
  const haystack = sources.join('\n');
  for (const {spelling} of kDialectKeywordEntries[dialect]) {
    assertTrue(
        haystack.includes(spelling),
        `Keyword ${spelling} is not used by ${dialect} keyword tests`);
  }
}

for (const dialect of kSpeakDialects) {
  const propertySource = allKeywordsAsPropertiesSource(dialect);
  const sweepSource = syntaxSweepSource(dialect);
  assertEveryKeywordIsUsed(dialect, [propertySource, sweepSource]);
  assertEquals(keywordCount(dialect),
               Object.keys(evalWithDialect(dialect, propertySource)).length);
  assertDialectResult(19, dialect, sweepSource);
}

assertTemplateResultsForDialects([
  {
    expected: 3,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} countToThree() {
  ${_var} total = 0;
  ${_while} (total < 3) {
    total = total + 1;
  }
  ${_return} total;
}
countToThree();
`,
  },
  {
    expected: 1,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} truthyBranch() {
  ${_if} (${_true}) {
    ${_return} 1;
  } ${_else} {
    ${_return} 0;
  }
}
truthyBranch();
`,
  },
  {
    expected: 4,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} falseLiteralBranch() {
  ${_var} value = ${_false};
  ${_if} (value) {
    ${_return} 0;
  } ${_else} {
    ${_return} 4;
  }
}
falseLiteralBranch();
`,
  },
  {
    expected: 'object',
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} nullType() {
  ${_var} value = ${_null};
  ${_return} ${_typeof} value;
}
nullType();
`,
  },
  {
    expected: 9,
    dialects: ['js-eng', 'js-spa'],
    template: `
${_function} caughtThrow() {
  ${_try} {
    ${_throw} 9;
  } ${_catch} (value) {
    ${_return} value;
  }
}
caughtThrow();
`,
  },
  {
    // Async arrows, whose names are inferred from their bindings.
    expected: 'function function function',
    dialects: ['js-eng', 'js-spa'],
    template: `
${_const} none = ${_async} () => 1;
${_const} one = ${_async} (x) => x;
${_const} bare = ${_async} x => x;
${_typeof} none + ' ' + ${_typeof} one + ' ' + ${_typeof} bare;
`,
  },
]);

assertDialectSyntaxErrors([
  {
    dialect: 'js-spa',
    source: `
función broken() {
  while (true) {
    devuelve 1;
  }
}
broken();
`,
  },
  {
    dialect: 'js-spa',
    source: `
function broken() {
  mientras (true) {
    return 1;
  }
}
broken();
`,
  },
]);

assertTemplateSyntaxErrorsForDialects([
  {
    dialects: ['js-spa'],
    template: `
function mismatchedKeywordSet() {
  ${_while} (true) {
    return 1;
  }
}
mismatchedKeywordSet();
`,
  },
  {
    dialects: ['js-eng'],
    template: `
función mismatchedKeywordSet() {
  ${_while} (true) {
    devuelve 1;
  }
}
mismatchedKeywordSet();
`,
  },
]);
