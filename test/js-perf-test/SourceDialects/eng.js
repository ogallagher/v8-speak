// Workloads in js-eng. spa.js has the same workloads in js-spa, statement for
// statement; keep them in step. Results go to |sink| so that optimizing
// compilers keep the work.

let sink;

const array = [1, 2, 3, 4, 5, 6, 7, 8];
const string = 'source dialects';
function named() {}
// Receivers of several kinds at one site: builtin instances, where the word
// is an engine-defined property, and data objects, where it is a plain key.
const receivers = [
  array, string, new Int8Array(3), named, {length: 4}, [1], 'ab',
  {length: 5, other: 1},
];
// Keys computed at runtime, resolved on each receiver.
const dynamicKeys = ['length', '0', 'push', 'other'];
const data = {first: 1, second: 2, third: 3, length: 4};
const entryList = [['first', 1], ['length', 2], ['value', 3]];
const jsonText = '{"first": 1, "second": [1, 2], "value": 3}';
const numberFormat = new Intl.NumberFormat('en');

class Iterable {
  constructor(count) {
    this.count = count;
  }
  [Symbol.iterator]() {
    let index = 0;
    const count = this.count;
    return {
      next() {
        return index < count ? {done: false, value: index++} :
                               {done: true, value: undefined};
      },
    };
  }
}

class Serialized {
  toJSON() {
    return {value: 1};
  }
}

DefineBenchmarks({
  // Engine-defined properties of builtin instances, at monomorphic sites.
  PropertyAccess() {
    let sum = 0;
    for (let i = 0; i < 1000; i++) {
      sum += array.length + string.length + named.name.length;
    }
    sink = sum;
  },

  PolymorphicAccess() {
    let sum = 0;
    for (let i = 0; i < 1000; i++) {
      sum += receivers[i & 7].length;
    }
    sink = sum;
  },

  BuiltinMethods() {
    const list = [];
    for (let i = 0; i < 100; i++) {
      list.push(Math.max(i, 50));
    }
    sink = list.indexOf(70) + list.slice(10, 20).length +
        list.join(',').length + string.charCodeAt(1);
  },

  BuiltinGlobals() {
    let sum = 0;
    for (let i = 0; i < 100; i++) {
      sum += parseInt('12') + parseFloat('1.5') + Math.floor(1.5);
      if (isNaN(sum)) sum = 0;
    }
    sink = sum;
  },

  DynamicKeys() {
    let sum = 0;
    for (let i = 0; i < 100; i++) {
      const receiver = receivers[i & 7];
      for (let j = 0; j < dynamicKeys.length; j++) {
        const value = receiver[dynamicKeys[j]];
        if (typeof value === 'number') sum += value;
      }
    }
    sink = sum;
  },

  // Class member names are resolved on the parent when a class is defined.
  ClassDefinition() {
    let sum = 0;
    for (let i = 0; i < 20; i++) {
      class List extends Array {
        push(value) {
          return super.push(value * 2);
        }
        toString() {
          return 'list';
        }
        static from(values) {
          return values.length;
        }
      }
      const list = new List();
      list.push(i);
      sum += list[0] + List.from([1, 2]) + list.toString().length;
    }
    sink = sum;
  },

  // Language protocols: iteration and toJSON.
  Protocols() {
    let sum = 0;
    for (const value of new Iterable(100)) {
      sum += value;
    }
    for (let i = 0; i < 10; i++) {
      sum += JSON.stringify(new Serialized()).length;
    }
    sink = sum;
  },

  // Builtins that convert keys for the code that calls them.
  BoundaryBuiltins() {
    let sum = 0;
    for (let i = 0; i < 20; i++) {
      sum += Object.keys(data).length + Object.entries(data).length;
      if (data.hasOwnProperty('length')) sum++;
      sum += Reflect.get(named, 'name').length;
      sum += Object.fromEntries(entryList).length;
      sum += JSON.parse(jsonText).value;
      sum += Object.getOwnPropertyNames(array).length;
    }
    sink = sum;
  },

  // Objects that builtins create as their results.
  ResultObjects() {
    let sum = 0;
    for (let i = 0; i < 20; i++) {
      const parts = numberFormat.formatToParts(1234.5);
      for (let j = 0; j < parts.length; j++) {
        sum += parts[j].type.length + parts[j].value.length;
      }
      sum += numberFormat.resolvedOptions().style.length;
    }
    sink = sum;
  },
});
