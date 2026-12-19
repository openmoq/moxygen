/*
 * Copyright (c) OpenMOQ contributors.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "moxygen/openmoq/transport/pico/PicoFusion.h"

#include <folly/portability/GTest.h>
#include <picoquic.h>
#include <picoquic_internal.h>
#include <picotls.h>
#include <picotls/openssl.h>
#ifdef MOXYGEN_PICO_FUSION
#include <immintrin.h>
#include <picotls/fusion.h>
#endif

#include <arpa/inet.h>

#include <array>
#include <string>

namespace moxygen::test {

namespace {

constexpr const char* kAlpn = "moqt-16";
constexpr size_t kEpoch1Rtt = 3;

ptls_aead_algorithm_t& expectedAead() {
#ifdef MOXYGEN_PICO_FUSION
  if (ptls_fusion_is_supported_by_cpu()) {
    return ptls_fusion_aes128gcm;
  }
#endif
  return ptls_openssl_aes128gcm;
}

int collectStream(
    picoquic_cnx_t*,
    uint64_t,
    uint8_t* bytes,
    size_t length,
    picoquic_call_back_event_t event,
    void* ctx,
    void*) {
  if (event == picoquic_callback_stream_data ||
      event == picoquic_callback_stream_fin) {
    static_cast<std::string*>(ctx)->append(
        reinterpret_cast<const char*>(bytes), length);
  }
  return 0;
}

// Two picoquic contexts that exchange packets in memory on a simulated clock.
class PicoFusionTest : public testing::Test {
 protected:
  void SetUp() override {
    fusion_ = enablePicoFusion();
    server_ = create(
        PICOQUIC_TEST_CERTS "/cert.pem",
        PICOQUIC_TEST_CERTS "/key.pem",
        &received_);
    client_ = create(nullptr, nullptr, &unused_);
    ASSERT_NE(server_, nullptr);
    ASSERT_NE(client_, nullptr);
    picoquic_set_null_verifier(client_);
    clientAddr_ = address(1111);
    serverAddr_ = address(2222);
  }

  void TearDown() override {
    for (auto* quic : {client_, server_}) {
      if (quic) {
        picoquic_free(quic);
      }
    }
  }

  picoquic_quic_t* create(const char* cert, const char* key, void* ctx) {
    return picoquic_create(
        /*max_nb_connections=*/4,
        cert,
        key,
        /*cert_root_file_name=*/nullptr,
        kAlpn,
        collectStream,
        ctx,
        /*cnx_id_callback=*/nullptr,
        /*cnx_id_callback_data=*/nullptr,
        /*reset_seed=*/nullptr,
        now_,
        &now_,
        /*ticket_file_name=*/nullptr,
        /*ticket_encryption_key=*/nullptr,
        /*ticket_encryption_key_length=*/0);
  }

  static sockaddr_in address(uint16_t port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    return addr;
  }

  bool deliverOne(
      picoquic_quic_t* from,
      sockaddr_in& fromAddr,
      picoquic_quic_t* to,
      sockaddr_in& toAddr) {
    std::array<uint8_t, PICOQUIC_MAX_PACKET_SIZE> packet;
    size_t length = 0;
    sockaddr_storage peer{};
    sockaddr_storage local{};
    int ifIndex = 0;
    EXPECT_EQ(
        picoquic_prepare_next_packet(
            from,
            now_,
            packet.data(),
            packet.size(),
            &length,
            &peer,
            &local,
            &ifIndex,
            nullptr,
            nullptr),
        0);
    if (length == 0) {
      return false;
    }
    picoquic_incoming_packet(
        to,
        packet.data(),
        length,
        reinterpret_cast<sockaddr*>(&fromAddr),
        reinterpret_cast<sockaddr*>(&toAddr),
        0,
        0,
        now_);
    return true;
  }

  // Each round moves the clock 1 ms; picoquic stalls on a zero round trip time.
  template <typename Done>
  bool runUntil(Done done) {
    for (int round = 0; round < 10000 && !done(); ++round) {
      while (deliverOne(client_, clientAddr_, server_, serverAddr_)) {
      }
      now_ += 1000;
      while (deliverOne(server_, serverAddr_, client_, clientAddr_)) {
      }
      now_ += 1000;
    }
    return done();
  }

  uint64_t now_{1000000};
  bool fusion_{false};
  picoquic_quic_t* server_{nullptr};
  picoquic_quic_t* client_{nullptr};
  sockaddr_in clientAddr_{};
  sockaddr_in serverAddr_{};
  std::string received_;
  std::string unused_;
};

} // namespace

TEST_F(PicoFusionTest, ConnectionUsesTheEnabledEngine) {
  auto* cnx = picoquic_create_cnx(
      client_,
      picoquic_null_connection_id,
      picoquic_null_connection_id,
      reinterpret_cast<sockaddr*>(&serverAddr_),
      now_,
      /*preferred_version=*/0,
      /*sni=*/"test.example.com",
      kAlpn,
      /*client_mode=*/1);
  ASSERT_NE(cnx, nullptr);
  ASSERT_EQ(picoquic_start_client_cnx(cnx), 0);

  std::string sent(200000, '\0');
  for (size_t i = 0; i < sent.size(); ++i) {
    sent[i] = char(i * 31 + i / 256);
  }
  ASSERT_EQ(
      picoquic_add_to_stream(
          cnx,
          0,
          reinterpret_cast<const uint8_t*>(sent.data()),
          sent.size(),
          /*set_fin=*/1),
      0);
  ASSERT_TRUE(runUntil([&] { return received_.size() >= sent.size(); }));
  EXPECT_TRUE(received_ == sent);

  auto& expected = expectedAead();
  EXPECT_EQ(fusion_, &expected != &ptls_openssl_aes128gcm);
  for (auto* side : {cnx, picoquic_get_first_cnx(server_)}) {
    ASSERT_NE(side, nullptr);
    auto& crypto = side->crypto_context[kEpoch1Rtt];
    for (auto* aead : {crypto.aead_encrypt, crypto.aead_decrypt}) {
      EXPECT_EQ(
          static_cast<ptls_aead_context_t*>(aead)->algo->setup_crypto,
          expected.setup_crypto);
    }
    for (auto* pn : {crypto.pn_enc, crypto.pn_dec}) {
      EXPECT_EQ(
          static_cast<ptls_cipher_context_t*>(pn)->algo, expected.ctr_cipher);
    }
  }
}

#ifdef MOXYGEN_PICO_FUSION
// Each engine opens what the other seals, and both make the same header mask.
TEST(PicoFusionEngineTest, MatchesOpenSsl) {
  if (!ptls_fusion_is_supported_by_cpu()) {
    GTEST_SKIP() << "CPU cannot run fusion";
  }
  const std::array<uint8_t, 16> key{1, 2, 3};
  const std::array<uint8_t, 12> iv{4, 5, 6};
  const std::array<uint8_t, 20> aad{7, 8, 9};
  std::array<ptls_aead_algorithm_t*, 2> engines{
      &ptls_fusion_aes128gcm, &ptls_openssl_aes128gcm};

  for (size_t sealer : {0, 1}) {
    auto* seal = ptls_aead_new_direct(
        engines[sealer], /*is_enc=*/1, key.data(), iv.data());
    auto* open = ptls_aead_new_direct(
        engines[1 - sealer], /*is_enc=*/0, key.data(), iv.data());
    uint64_t seq = uint64_t(1) << 33;
    // 4000 is past the size fusion first allocates for.
    for (size_t size : {0, 1, 15, 16, 17, 40, 1200, 1472, 4000}) {
      std::string plain(size, 'x');
      std::string sealed(size + 16, '\0');
      std::string opened(size + 16, '\0');
      ++seq;
      ptls_aead_encrypt(
          seal, sealed.data(), plain.data(), size, seq, aad.data(), aad.size());
      EXPECT_EQ(
          ptls_aead_decrypt(
              open,
              opened.data(),
              sealed.data(),
              sealed.size(),
              seq,
              aad.data(),
              aad.size()),
          size);
      opened.resize(size);
      EXPECT_EQ(opened, plain);

      sealed.back() ^= 1;
      EXPECT_EQ(
          ptls_aead_decrypt(
              open,
              opened.data(),
              sealed.data(),
              sealed.size(),
              seq,
              aad.data(),
              aad.size()),
          SIZE_MAX);
    }
    ptls_aead_free(seal);
    ptls_aead_free(open);
  }

  std::array<std::array<uint8_t, 5>, 2> masks{};
  for (size_t i : {0, 1}) {
    auto* hp = ptls_cipher_new(engines[i]->ctr_cipher, 1, key.data());
    ptls_cipher_init(hp, key.data());
    ptls_cipher_encrypt(hp, masks[i].data(), masks[i].data(), masks[i].size());
    ptls_cipher_free(hp);
  }
  EXPECT_EQ(masks[0], masks[1]);
}
#endif

} // namespace moxygen::test
