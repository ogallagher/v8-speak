// Copyright 2026 the V8 project authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

export const base = 10;
const hidden = 20;
export {hidden as renamed};
export function getImportMeta() {
  return import.meta;
}
