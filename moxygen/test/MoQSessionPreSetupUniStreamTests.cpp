/*
 * Copyright (c) OpenMOQ contributors.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <folly/io/IOBuf.h>
#include <folly/io/IOBufQueue.h>
#include <folly/io/async/EventBase.h>
#include <folly/portability/GTest.h>
#include <moxygen/MoQFramer.h>
#include <moxygen/MoQSession.h>
#include <moxygen/MoQVersions.h>
#include <moxygen/events/MoQFollyExecutorImpl.h>
#include <proxygen/lib/http/webtransport/test/FakeSharedWebTransport.h>

using namespace moxygen;

namespace {

class AcceptAll : public MoQSession::ServerSetupCallback {
 public:
  folly::Try<Setup> onClientSetup(Setup, const std::shared_ptr<MoQSession>&)
      override {
    return folly::Try<Setup>(moxygen::Setup{});
  }
  folly::Expected<folly::Unit, SessionCloseErrorCode> validateAuthority(
      const Setup&,
      uint64_t,
      std::shared_ptr<MoQSession>) override {
    return folly::unit;
  }
};

// The client side: the test writes its streams by hand and ignores the
// server's.
class IgnoreAll : public proxygen::WebTransportHandler {
 public:
  void onNewUniStream(
      proxygen::WebTransport::StreamReadHandle*) noexcept override {}
  void onNewBidiStream(
      proxygen::WebTransport::BidiStreamHandle) noexcept override {}
  void onDatagrams(
      std::vector<std::unique_ptr<folly::IOBuf>>) noexcept override {}
  void onSessionEnd(folly::Optional<uint32_t>) noexcept override {}
  void onSessionDrain() noexcept override {}
};

std::unique_ptr<folly::IOBuf> clientSetupBytes() {
  folly::IOBufQueue queue{folly::IOBufQueue::cacheChainLength()};
  EXPECT_TRUE(
      writeClientSetup(queue, moxygen::Setup{}, kVersionDraft18).hasValue());
  return queue.move();
}

// An unknown stream type, 0x4a, then bytes that do not matter.
std::unique_ptr<folly::IOBuf> unknownStreamBytes() {
  static constexpr uint8_t kBytes[] = {0x4a, 0x01, 0x02, 0x03, 0x04, 0x05};
  return folly::IOBuf::copyBuffer(kBytes, sizeof(kBytes));
}

// A draft-18 server session whose client streams the test writes directly.
// A uni stream with an unknown type makes the server close the session while
// handlePreSetupUniStream may still be on the stack.
class MoQSessionPreSetupUniStreamTest : public ::testing::Test {
 protected:
  void SetUp() override {
    exec_ = std::make_shared<MoQFollyExecutorImpl>(&evb_);
    std::tie(clientWt_, serverWt_) =
        proxygen::test::FakeSharedWebTransport::makeSharedWebTransport();
    clientWt_->setDeliveryExecutor(&evb_);
    serverWt_->setDeliveryExecutor(&evb_);
    serverWt_->setPeerHandler(&client_);
    server_ = std::make_shared<MoQSession>(
        folly::MaybeManagedPtr<proxygen::WebTransport>(serverWt_.get()),
        kVersionDraft18,
        callback_,
        exec_);
    clientWt_->setPeerHandler(server_.get());
    server_->start();
    ASSERT_TRUE(server_->sendSetup(moxygen::Setup{}).hasValue());
  }

  void TearDown() override {
    server_->close(SessionCloseErrorCode::NO_ERROR);
    drive();
    server_.reset();
    drive();
  }

  void drive(int turns = 20) {
    for (int i = 0; i < turns; ++i) {
      evb_.loopOnce(EVLOOP_NONBLOCK);
    }
  }

  proxygen::WebTransport::StreamWriteHandle* openStream() {
    auto stream = clientWt_->createUniStream();
    EXPECT_TRUE(stream.hasValue());
    return stream.hasValue() ? *stream : nullptr;
  }

  void write(
      proxygen::WebTransport::StreamWriteHandle* stream,
      std::unique_ptr<folly::IOBuf> buf) {
    ASSERT_NE(stream, nullptr);
    EXPECT_TRUE(stream->writeStreamData(std::move(buf), /*fin=*/false, nullptr)
                    .hasValue());
  }

  folly::EventBase evb_;
  std::shared_ptr<MoQExecutor> exec_;
  AcceptAll callback_;
  IgnoreAll client_;
  std::unique_ptr<proxygen::test::FakeSharedWebTransport> clientWt_;
  std::unique_ptr<proxygen::test::FakeSharedWebTransport> serverWt_;
  std::shared_ptr<MoQSession> server_;
};

// The stream is waiting for bytes when SETUP completes, so
// handlePreSetupUniStream runs dataStreamReadLoop inline.
TEST_F(MoQSessionPreSetupUniStreamTest, UnknownTypeAfterSetup) {
  auto* stream = openStream();
  drive();
  write(openStream(), clientSetupBytes());
  drive();
  write(stream, unknownStreamBytes());
  drive();
}

// The bytes arrive before SETUP, so the stream is buffered and replayed.
TEST_F(MoQSessionPreSetupUniStreamTest, UnknownTypeBeforeSetup) {
  write(openStream(), unknownStreamBytes());
  drive();
  write(openStream(), clientSetupBytes());
  drive();
}

// SETUP on the first stream and the unknown type on the second, before the
// loop runs.
TEST_F(MoQSessionPreSetupUniStreamTest, UnknownTypeInSameFlightAsSetup) {
  write(openStream(), clientSetupBytes());
  write(openStream(), unknownStreamBytes());
  drive();
}

TEST_F(MoQSessionPreSetupUniStreamTest, TwoUnknownTypesInSameFlightAsSetup) {
  write(openStream(), clientSetupBytes());
  write(openStream(), unknownStreamBytes());
  write(openStream(), unknownStreamBytes());
  drive();
}

} // namespace
