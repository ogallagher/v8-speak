// Runs the same workloads written in one source dialect, to compare the
// dialects with each other, and js-eng with and without another dialect's
// code in the isolate (d8 --preload-dialect-script).
//
//   d8-speak run.js -- eng
//   d8-speak --preload-dialect-script run.js -- eng
//   d8-speak run.js -- spa
//
// The argument names the workloads file, <argument>.js, which calls
// DefineBenchmarks. Each dialect's file defines the same benchmarks.

d8.file.execute('../base.js');

// Called by the workloads file with an object of benchmark functions: one
// suite each, since suites report the scores.
function DefineBenchmarks(functions) {
  for (const name of Object.keys(functions)) {
    new BenchmarkSuite(name, [1000], [
      new Benchmark(name, false, false, 0, functions[name]),
    ]);
  }
}

const workloads = arguments[0];
if (typeof workloads !== 'string') {
  throw new Error('usage: d8-speak run.js -- <workloads file without .js>');
}
d8.file.execute(workloads + '.js');

let success = true;

function PrintResult(name, result) {
  print('SourceDialects-' + name + '(Score): ' + result);
}

function PrintError(name, error) {
  PrintResult(name, error);
  success = false;
}

BenchmarkSuite.config.doWarmup = undefined;
BenchmarkSuite.config.doDeterministic = undefined;

BenchmarkSuite.RunSuites({NotifyResult: PrintResult,
                          NotifyError: PrintError});
