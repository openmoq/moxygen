/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 * This source code is licensed under the Apache 2.0 license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "moxygen/test/MoQSessionTestCommon.h"

using namespace moxygen;
using namespace moxygen::test;
using testing::_;

namespace {

const TrackNamespace kSessionNamespace{{".session", "test"}};
const FullTrackName kSessionTrack{kSessionNamespace, "track"};
const TrackNamespace kReservedNamespace{{".", "test"}};
const FullTrackName kReservedTrack{kReservedNamespace, "track"};

} // namespace

// === Session-level tracks and namespaces ===

CO_TEST_P_X(Draft18Test, SubscribeToAnUnservedSessionLevelTrackDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribe(_, _)).Times(0);
  auto result = co_await clientSession_->subscribe(
      getSubscribe(kSessionTrack), subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, SubscribeErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, ASessionTrackPublisherServesItsNamespace) {
  co_await setupMoQSession();
  auto sessionPublisher = std::make_shared<MockPublisher>();
  serverSession_->setSessionTrackPublisher(kSessionNamespace, sessionPublisher);
  EXPECT_CALL(*serverPublisher, subscribe(_, _)).Times(0);
  EXPECT_CALL(*sessionPublisher, subscribe(_, _))
      .WillOnce([](auto sub, auto) -> TaskSubscribeResult {
        co_return makeSubscribeOkResult(sub);
      });
  auto result = co_await clientSession_->subscribe(
      getSubscribe(kSessionTrack), subscribeCallback_);
  EXPECT_TRUE(result.hasValue());
  EXPECT_CALL(*subscribeCallback_, publishDone(_))
      .WillOnce(testing::Return(folly::unit));
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
  co_await rescheduleN(4);
}

CO_TEST_P_X(Draft18Test, TheEmptySessionLevelTrackNameDoesNotExist) {
  co_await setupMoQSession();
  auto sessionPublisher = std::make_shared<MockPublisher>();
  serverSession_->setSessionTrackPublisher(kSessionNamespace, sessionPublisher);
  EXPECT_CALL(*sessionPublisher, subscribe(_, _)).Times(0);
  auto result = co_await clientSession_->subscribe(
      getSubscribe(FullTrackName{kSessionNamespace, ""}), subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, SubscribeErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

// A publisher serves only the namespace that it was set for.
CO_TEST_P_X(Draft18Test, TrackStatusOfAnUnservedSessionLevelTrackDoesNotExist) {
  co_await setupMoQSession();
  auto sessionPublisher = std::make_shared<MockPublisher>();
  serverSession_->setSessionTrackPublisher(
      TrackNamespace{{".session", "other"}}, sessionPublisher);
  EXPECT_CALL(*sessionPublisher, trackStatus(_)).Times(0);
  EXPECT_CALL(*serverPublisher, trackStatus(_)).Times(0);
  auto request = getTrackStatus();
  request.fullTrackName = kSessionTrack;
  auto result = co_await clientSession_->trackStatus(request);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, TrackStatusErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, FetchOfAnUnservedSessionLevelTrackDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, fetch(_, _)).Times(0);
  auto fetch = getFetch({0, 0}, {1, 0});
  fetch.fullTrackName = kSessionTrack;
  auto result = co_await clientSession_->fetch(fetch, fetchCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, FetchErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, PublishOfASessionLevelTrackDoesNotExist) {
  co_await setupMoQSessionForPublish(initialMaxRequestID_);
  EXPECT_CALL(*serverSubscriber, publish(_, _)).Times(0);
  PublishRequest publish;
  publish.fullTrackName = kSessionTrack;
  auto result =
      clientSession_->publish(std::move(publish), makePublishHandle());
  CO_ASSERT_TRUE(result.hasValue());
  auto reply = co_await std::move(result->reply);
  CO_ASSERT_TRUE(reply.hasError());
  EXPECT_EQ(reply.error().errorCode, PublishErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, PublishNamespaceOfASessionLevelNamespaceDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverSubscriber, publishNamespace(_, _)).Times(0);
  auto request = getPublishNamespace();
  request.trackNamespace = kSessionNamespace;
  auto result = co_await clientSession_->publishNamespace(request);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(
      result.error().errorCode, PublishNamespaceErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, SubscribeNamespaceToASessionLevelPrefixDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribeNamespace(_, _)).Times(0);
  auto request = getSubscribeNamespace();
  request.trackNamespacePrefix = TrackNamespace{{".session"}};
  auto result = co_await clientSession_->subscribeNamespace(request, nullptr);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(
      result.error().errorCode, SubscribeNamespaceErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, SubscribeTracksToASessionLevelPrefixDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribeTracks(_, _)).Times(0);
  auto request = getSubscribeTracks();
  request.trackNamespacePrefix = kSessionNamespace;
  auto result = co_await clientSession_->subscribeTracks(request);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, SubscribeTracksErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

// === The reserved namespace "." ===

CO_TEST_P_X(Draft18Test, SubscribeUnderTheReservedFieldDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribe(_, _)).Times(0);
  auto result = co_await clientSession_->subscribe(
      getSubscribe(kReservedTrack), subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, SubscribeErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, FetchUnderTheReservedFieldDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, fetch(_, _)).Times(0);
  auto fetch = getFetch({0, 0}, {1, 0});
  fetch.fullTrackName = kReservedTrack;
  auto result = co_await clientSession_->fetch(fetch, fetchCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, FetchErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, PublishUnderTheReservedFieldDoesNotExist) {
  co_await setupMoQSessionForPublish(initialMaxRequestID_);
  EXPECT_CALL(*serverSubscriber, publish(_, _)).Times(0);
  PublishRequest publish;
  publish.fullTrackName = kReservedTrack;
  auto result =
      clientSession_->publish(std::move(publish), makePublishHandle());
  CO_ASSERT_TRUE(result.hasValue());
  auto reply = co_await std::move(result->reply);
  CO_ASSERT_TRUE(reply.hasError());
  EXPECT_EQ(reply.error().errorCode, PublishErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, PublishNamespaceUnderTheReservedFieldDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverSubscriber, publishNamespace(_, _)).Times(0);
  auto request = getPublishNamespace();
  request.trackNamespace = kReservedNamespace;
  auto result = co_await clientSession_->publishNamespace(request);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(
      result.error().errorCode, PublishNamespaceErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

CO_TEST_P_X(Draft18Test, SubscribeNamespaceToTheReservedFieldDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribeNamespace(_, _)).Times(0);
  auto request = getSubscribeNamespace();
  request.trackNamespacePrefix = TrackNamespace{{"."}};
  auto result = co_await clientSession_->subscribeNamespace(request, nullptr);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(
      result.error().errorCode, SubscribeNamespaceErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

// A longer first field that starts with "." is an ordinary name.
CO_TEST_P_X(Draft18Test, AFirstFieldThatOnlyStartsWithADotIsOrdinary) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribe(_, _))
      .WillOnce([](auto sub, auto) -> TaskSubscribeResult {
        co_return folly::makeUnexpected(
            SubscribeError{
                sub.requestID, SubscribeErrorCode::INTERNAL_ERROR, "seen"});
      });
  auto result = co_await clientSession_->subscribe(
      getSubscribe(FullTrackName{TrackNamespace{{".app", "test"}}, "track"}),
      subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().reasonPhrase, "seen");
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

// Draft 16 does not have the rule; the session applies it anyway.
CO_TEST_P_X(PreDraft18Test, SubscribeUnderTheReservedFieldDoesNotExist) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribe(_, _)).Times(0);
  auto result = co_await clientSession_->subscribe(
      getSubscribe(kReservedTrack), subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().errorCode, SubscribeErrorCode::DOES_NOT_EXIST);
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}

// Draft 16 does not reserve ".session".
CO_TEST_P_X(PreDraft18Test, ASessionLevelNameIsOrdinaryOnDraft16) {
  co_await setupMoQSession();
  EXPECT_CALL(*serverPublisher, subscribe(_, _))
      .WillOnce([](auto sub, auto) -> TaskSubscribeResult {
        co_return folly::makeUnexpected(
            SubscribeError{
                sub.requestID, SubscribeErrorCode::INTERNAL_ERROR, "seen"});
      });
  auto result = co_await clientSession_->subscribe(
      getSubscribe(kSessionTrack), subscribeCallback_);
  CO_ASSERT_TRUE(result.hasError());
  EXPECT_EQ(result.error().reasonPhrase, "seen");
  clientSession_->close(SessionCloseErrorCode::NO_ERROR);
}
