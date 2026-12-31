// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "EnumCodes.h"
#include "core/GameErrorManifest.h"

TEST_CASE("GameErrorManifest - every code has an entry of its own") {
  const std::vector<GameErrorCode> Codes = AllCodes<GameErrorCode>();
  REQUIRE_FALSE(Codes.empty());
  CHECK_EQ(Codes.size(), ErrorDetail::GameErrorManifest.size());
  for (const GameErrorCode Code : Codes) {
    CAPTURE(Code);
    REQUIRE(ErrorDetail::GameErrorManifest.contains(Code));
    CHECK_EQ(ErrorDetail::CreateError(Code).Code, Code);
  }
}

TEST_CASE("GameErrorManifest - no number is the engine's as well") {
  for (const GameErrorCode Code : AllCodes<GameErrorCode>()) {
    CAPTURE(Code);
    CHECK_FALSE(ErrorDetail::ErrorManifest.contains(
        static_cast<ErrorCode>(Code)));
  }
}

TEST_CASE("GameErrorManifest - a game error is made as an engine one is") {
  const Error Default =
      ErrorDetail::CreateError(GameErrorCode::WORLD_TICK_FAILED);
  CHECK_EQ(Default.Code, 4029);
  CHECK(Default.Level == ErrorLevel::ERR);
  CHECK_EQ(Default.Origin, "WorldManager");

  const Error Custom = ErrorDetail::CreateError(
      GameErrorCode::WORLD_TICK_FAILED, "custom text");
  CHECK_EQ(Custom.Message, "custom text");
  CHECK_EQ(Custom.Code, Default.Code);
  CHECK(Custom.Level == Default.Level);
  CHECK_EQ(Custom.Origin, Default.Origin);
}
