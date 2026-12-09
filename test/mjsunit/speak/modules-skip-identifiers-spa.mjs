//# sourceDialect=js-spa

// Names exported by a js-spa module, for modules-identifiers-eng.mjs.
exporta const nombre = 'spa';
exporta const longitud = 2;
exporta función aCadena() {
  devuelve 'cadena';
}
exporta defecto 'defecto-spa';
// js-spa spells "default" as "defecto", so "default" is a custom name.
const personalizado = 'personalizado';
exporta {personalizado como default};
