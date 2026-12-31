// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

#include "EnumCodes.h"
#include "engine/core/ErrorManifest.h"

TEST_CASE("ErrorManifest - CreateError returns the manifest entry for an "
         "ERR level code") {
  Error E = ErrorDetail::CreateError(ErrorCode::MATERIAL_NOT_FOUND);
  CHECK(E.Code == ErrorCode::MATERIAL_NOT_FOUND);
  CHECK(E.Level == ErrorLevel::ERR);
  CHECK_EQ(E.Origin, "Generic");
}

TEST_CASE("ErrorManifest - CreateError with a custom message overrides the "
         "message but keeps level and origin") {
  Error Default = ErrorDetail::CreateError(ErrorCode::OVERLAY_NOT_FOUND);
  Error Custom =
      ErrorDetail::CreateError(ErrorCode::OVERLAY_NOT_FOUND, "custom text");

  CHECK_EQ(Custom.Message, "custom text");
  CHECK(Custom.Code == Default.Code);
  CHECK(Custom.Level == Default.Level);
  CHECK(Custom.Origin == Default.Origin);
}

TEST_CASE("ErrorManifest - an INFO level code resolves correctly") {
  Error E = ErrorDetail::CreateError(ErrorCode::RENDER_WINDOW_CLOSED);
  CHECK(E.Level == ErrorLevel::INFO);
  CHECK_EQ(E.Origin, "RenderSystem");
}

TEST_CASE("ErrorManifest - a WARNING level code resolves correctly") {
  Error E = ErrorDetail::CreateError(ErrorCode::BAD_SDL_ID_ON_REQUEST);
  CHECK(E.Level == ErrorLevel::WARNING);
}

TEST_CASE("ErrorManifest - a FATAL level code resolves correctly") {
  Error E = ErrorDetail::CreateError(ErrorCode::RENDERER_FAILED_INIT);
  CHECK(E.Level == ErrorLevel::FATAL);
  CHECK_EQ(E.Origin, "RenderSystem");
}

TEST_CASE("ErrorManifest - DeadDeviceIdError defaults to the manifest's "
         "SDL_DEAD_DEVICE_ID entry") {
  DeadDeviceIdError E(nullptr, 42);
  CHECK(E.Code == ErrorCode::SDL_DEAD_DEVICE_ID);
  CHECK(E.Level == ErrorLevel::WARNING);
  CHECK_EQ(E.SupposedId, 42);
}

TEST_CASE("ErrorManifest - AllCodes finds the codes there are and no others") {
  const std::vector<ErrorCode> Codes = AllCodes<ErrorCode>();
  const auto Has = [&Codes](uint32_t Code) {
    return std::count(Codes.begin(), Codes.end(), Code) == 1;
  };
  CHECK(Has(ErrorCode::RENDER_WINDOW_CLOSED));
  CHECK(Has(ErrorCode::UNRECOGNISED));
  CHECK_FALSE(Has(4999));
}

TEST_CASE("ErrorManifest - every code has an entry of its own") {
  const std::vector<ErrorCode> Codes = AllCodes<ErrorCode>();
  CHECK_EQ(Codes.size(), ErrorDetail::ErrorManifest.size());
  for (const ErrorCode Code : Codes) {
    CAPTURE(Code);
    REQUIRE(ErrorDetail::ErrorManifest.contains(Code));
    CHECK_EQ(ErrorDetail::CreateError(Code).Code, Code);
  }
}
