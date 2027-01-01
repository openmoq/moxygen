/*
 * Copyright (c) OpenMOQ contributors.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

namespace moxygen {

// Makes picoquic use picotls's fusion engine for AES-128-GCM if this build
// includes it (MOXYGEN_PICO_FUSION) and the CPU supports it. Returns whether it
// does. Call before picoquic_create(), which copies the cipher suite list.
// Applies to the whole process; picoquic's own QMUX cannot run on fusion.
bool enablePicoFusion();

} // namespace moxygen
