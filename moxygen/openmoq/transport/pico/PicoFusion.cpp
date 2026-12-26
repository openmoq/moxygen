/*
 * Copyright (c) OpenMOQ contributors.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "moxygen/openmoq/transport/pico/PicoFusion.h"

#ifdef MOXYGEN_PICO_FUSION
#include <folly/logging/xlog.h>
#include <immintrin.h>
#include <picotls.h>
#include <picotls/fusion.h>

#include <picoquic_crypto_provider_api.h> // needs picotls.h first
#include <tls_api.h>
#endif

namespace moxygen {

bool enablePicoFusion() {
#ifdef MOXYGEN_PICO_FUSION
  static const bool enabled = [] {
    if (!ptls_fusion_is_supported_by_cpu()) {
      XLOG(INFO) << "CPU cannot run fusion; picoquic uses OpenSSL";
      return false;
    }
    picoquic_tls_api_init();
    auto* current =
        static_cast<ptls_cipher_suite_t*>(picoquic_get_aes128gcm_sha256_v());
    if (!current) {
      return false;
    }
    // Fusion has no ECB cipher; picoquic takes the one for load balancer
    // connection IDs from this suite.
    static st_ptls_aead_algorithm_t aead = ptls_fusion_aes128gcm;
    aead.ecb_cipher = current->aead->ecb_cipher;
    static st_ptls_cipher_suite_t suite = *current;
    suite.aead = &aead;
    picoquic_register_ciphersuite(&suite);
    XLOG(INFO) << "picoquic uses fusion for AES-128-GCM";
    return true;
  }();
  return enabled;
#else
  return false;
#endif
}

} // namespace moxygen
