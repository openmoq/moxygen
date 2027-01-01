/*
 * Copyright (c) OpenMOQ contributors.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "moxygen/openmoq/transport/pico/PicoQuicExecutor.h"

#include <folly/portability/GTest.h>
#include <functional>
#include <limits>
#include <memory>

namespace moxygen { namespace {

class TestTimer : public quic::QuicTimerCallback {
 public:
  explicit TestTimer(std::function<void()> onExpired)
      : onExpired_(std::move(onExpired)) {}

  void timeoutExpired() noexcept override {
    onExpired_();
  }

 private:
  std::function<void()> onExpired_;
};

// A callback that destroys another callback expiring in the same batch keeps
// the destroyed one from running.
TEST(PicoQuicExecutorTest, CallbackDestroysLaterCallbackInSameBatch) {
  PicoQuicExecutor executor;
  int secondFired = 0;
  auto second = std::make_unique<TestTimer>([&] { ++secondFired; });
  TestTimer first([&] { second.reset(); });

  executor.scheduleTimeout(&first, std::chrono::milliseconds(0));
  executor.scheduleTimeout(second.get(), std::chrono::milliseconds(1));
  executor.processExpiredTimers(std::numeric_limits<uint64_t>::max());

  EXPECT_EQ(second, nullptr);
  EXPECT_EQ(secondFired, 0);
}

// A callback that cancels another callback expiring in the same batch keeps
// the cancelled one from running.
TEST(PicoQuicExecutorTest, CallbackCancelsLaterCallbackInSameBatch) {
  PicoQuicExecutor executor;
  int secondFired = 0;
  TestTimer second([&] { ++secondFired; });
  TestTimer first([&] { second.cancelTimerCallback(); });

  executor.scheduleTimeout(&first, std::chrono::milliseconds(0));
  executor.scheduleTimeout(&second, std::chrono::milliseconds(1));
  executor.processExpiredTimers(std::numeric_limits<uint64_t>::max());

  EXPECT_EQ(secondFired, 0);
}

}} // namespace moxygen
