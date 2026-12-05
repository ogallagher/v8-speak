// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//# sourceDialect=js-spa

exporta const valor = 4;
const interno = 6;
exporta {interno como renombrado};
exporta {base como reexportado} desde './modules-skip-pseudokeywords-eng.mjs';
exporta * como todo desde './modules-skip-pseudokeywords-eng.mjs';
exporta funcion obtenMeta() {
  devuelve importa.meta;
}
