//# sourceDialect=js-spa

// Import attribute keys are read in the importing script's dialect. JSON
// modules hold their keys as they are stored.
importa datos desde './modules-skip-import-attributes.json' assert { tipo: 'json' };

assertEquals(42, datos.vida);
assertEquals(1, datos.valor);

const dinámico = espera importa('./modules-skip-import-attributes.json',
                                {afirma: {tipo: 'json'}});
// Namespace entries are export names, so `default` is read as written.
assertSame(datos, dinámico['default']);
// js-eng spelling is not the attribute key in js-spa: the module is imported
// without a type, as JavaScript, which fails to parse.
sea error;
espera importa('./modules-skip-import-attributes.json', {afirma: {type: 'json'}})
    .luego(() => {}, (e) => { error = e; });
assertInstanceof(error, ErrorSintaxis);
