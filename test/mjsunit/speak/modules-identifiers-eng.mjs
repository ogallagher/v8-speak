// A js-eng module importing from a js-spa module. Module export names are
// as written, except "default" and language protocol names.
import porDefecto, {
  nombre,
  longitud,
  aCadena,
} from './modules-skip-identifiers-spa.mjs';
import * as espacio from './modules-skip-identifiers-spa.mjs';

assertEquals('spa', nombre);
assertEquals(2, longitud);
assertEquals('cadena', aCadena());
assertEquals('defecto-spa', porDefecto);
// The js-spa module also exports a custom name written "default", which
// collides with the default export where js-eng reads or lists "default".
assertThrows(() => espacio.default, TypeError);
assertThrows(() => Object.keys(espacio), TypeError);
assertEquals('personalizado', espacio['﷐default']);
assertEquals(undefined, espacio.name);
assertEquals(undefined, espacio.length);
