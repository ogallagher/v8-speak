//# sourceDialect=js-spa

// The workloads of eng.js in js-spa, statement for statement; keep them in
// step. User names are in Spanish, as js-spa code would have them, so words
// that are also vocabulary words are resolved on their receivers.

sea sumidero;

const arreglo = [1, 2, 3, 4, 5, 6, 7, 8];
const cadena = 'dialectos de fuente';
función nombrada() {}
const receptores = [
  arreglo, cadena, nuevo ArregloEnt8(3), nombrada, {longitud: 4}, [1], 'ab',
  {longitud: 5, otra: 1},
];
const clavesDinámicas = ['longitud', '0', 'pega', 'otra'];
const datos = {primero: 1, segundo: 2, tercero: 3, longitud: 4};
const listaEntradas = [['primero', 1], ['longitud', 2], ['valor', 3]];
const textoJSON = '{"primero": 1, "segundo": [1, 2], "value": 3}';
const formatoNúmero = nuevo Intl.FormatoNúmero('en');

clase Iterable {
  constructor(cuenta) {
    este.cuenta = cuenta;
  }
  [Símbolo.iterador]() {
    sea índice = 0;
    const cuenta = este.cuenta;
    devuelve {
      siguiente() {
        devuelve índice < cuenta ? {hecho: falso, valor: índice++} :
                                   {hecho: cierto, valor: indefinido};
      },
    };
  }
}

clase Serializado {
  aJSON() {
    devuelve {valor: 1};
  }
}

DefineBenchmarks({
  PropertyAccess() {
    sea suma = 0;
    por (sea i = 0; i < 1000; i++) {
      suma += arreglo.longitud + cadena.longitud + nombrada.nombre.longitud;
    }
    sumidero = suma;
  },

  PolymorphicAccess() {
    sea suma = 0;
    por (sea i = 0; i < 1000; i++) {
      suma += receptores[i & 7].longitud;
    }
    sumidero = suma;
  },

  BuiltinMethods() {
    const lista = [];
    por (sea i = 0; i < 100; i++) {
      lista.pega(Mat.máx(i, 50));
    }
    sumidero = lista.índiceDe(70) + lista.rebana(10, 20).longitud +
        lista.une(',').longitud + cadena.códigoCarA(1);
  },

  BuiltinGlobals() {
    sea suma = 0;
    por (sea i = 0; i < 100; i++) {
      suma += materializaEnt('12') + materializaFlot('1.5') + Mat.piso(1.5);
      si (esNN(suma)) suma = 0;
    }
    sumidero = suma;
  },

  DynamicKeys() {
    sea suma = 0;
    por (sea i = 0; i < 100; i++) {
      const receptor = receptores[i & 7];
      por (sea j = 0; j < clavesDinámicas.longitud; j++) {
        const valor = receptor[clavesDinámicas[j]];
        si (tipode valor === 'number') suma += valor;
      }
    }
    sumidero = suma;
  },

  ClassDefinition() {
    sea suma = 0;
    por (sea i = 0; i < 20; i++) {
      clase Lista extiende Arreglo {
        pega(valor) {
          devuelve super.pega(valor * 2);
        }
        aCadena() {
          devuelve 'lista';
        }
        estático desde(valores) {
          devuelve valores.longitud;
        }
      }
      const lista = nuevo Lista();
      lista.pega(i);
      suma += lista[0] + Lista.desde([1, 2]) + lista.aCadena().longitud;
    }
    sumidero = suma;
  },

  Protocols() {
    sea suma = 0;
    por (const valor de nuevo Iterable(100)) {
      suma += valor;
    }
    por (sea i = 0; i < 10; i++) {
      suma += JSON.serializa(nuevo Serializado()).longitud;
    }
    sumidero = suma;
  },

  BoundaryBuiltins() {
    sea suma = 0;
    por (sea i = 0; i < 20; i++) {
      suma += Objeto.claves(datos).longitud + Objeto.entradas(datos).longitud;
      si (datos.tienePropiedadPropia('longitud')) suma++;
      suma += Refleja.ten(nombrada, 'nombre').longitud;
      suma += Objeto.desdeEntradas(listaEntradas).longitud;
      suma += JSON.materializa(textoJSON).valor;
      suma += Objeto.tenNombresPropiedadesPropias(arreglo).longitud;
    }
    sumidero = suma;
  },

  ResultObjects() {
    sea suma = 0;
    por (sea i = 0; i < 20; i++) {
      const partes = formatoNúmero.formateaAPartes(1234.5);
      por (sea j = 0; j < partes.longitud; j++) {
        suma += partes[j].tipo.longitud + partes[j].valor.longitud;
      }
      suma += formatoNúmero.opcionesResueltas().estilo.longitud;
    }
    sumidero = suma;
  },
});
