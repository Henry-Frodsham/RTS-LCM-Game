// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "render/GlobeLens.h"

// the lens is worked out in vs_globe, from the globe's streams and u_lens.
// Shaded does the shader's sums here, so what it is handed can be checked
// against LensColourFor, the rule it has to follow

namespace {
DepositSpec Deposit(int Poor, int Rich) {
  DepositSpec Spec;
  Spec.Colour[0] = 0.9f;
  Spec.Colour[1] = 0.5f;
  Spec.Colour[2] = 0.2f;
  Spec.Poor = Poor;
  Spec.Rich = Rich;
  return Spec;
}

float Mix(float From, float To, float Share) {
  return From + (To - From) * Share;
}

LensColour Shaded(const GlobeLens& Lens, const uint8_t* Bytes,
                  const LensColour& Base) {
  if (Lens.Poorest[3] <= 0.5f) return Base;
  float Richness = 0.f;
  for (std::size_t i = 0; i < 4; ++i) {
    Richness += static_cast<float>(Bytes[i]) * Lens.Channel[i];
  }
  if (Richness > 254.5f) {
    const float Light = Lens.Richest[3];
    return {Base.r * Light, Base.g * Light, Base.b * Light};
  }
  const float Rank =
      std::clamp(Richness * Lens.Rank[0] + Lens.Rank[1], 0.f, 1.f);
  return {Mix(Lens.Poorest[0], Lens.Richest[0], Rank),
          Mix(Lens.Poorest[1], Lens.Richest[1], Rank),
          Mix(Lens.Poorest[2], Lens.Richest[2], Rank)};
}

// two vertices, each with six deposits
VisualMeshBufferData TwoVertices() {
  VisualMeshBufferData Mesh;
  Mesh.VertexCount = 2;
  Mesh.Colours = {0.f, 0.5f, 1.f, 2.f, -1.f, 0.2f};
  Mesh.DepositCount = 6;
  Mesh.Richness = {1, 2, 3, 4, 5, 6, 11, 12, 13, 14, 15, 16};
  return Mesh;
}
}  // namespace

TEST_CASE("GlobeLens - every richness is shaded as LensColourFor has it, "
          "whichever deposit is shown") {
  // one that never varies, and enough to need a second stream
  const std::vector<DepositSpec> Deposits = {
      Deposit(40, 200), Deposit(100, 100), Deposit(0, 254), Deposit(20, 250),
      Deposit(50, 180)};
  const LensColour Base{0.4f, 0.8f, 0.2f};
  for (std::size_t Which = 0; Which < Deposits.size(); ++Which) {
    CAPTURE(Which);
    const GlobeLens Lens =
        GlobeLensFor(Deposits, static_cast<int32_t>(Which));
    CHECK_EQ(Lens.Stream, Which / 4);
    for (int Richness = 0; Richness <= 255; ++Richness) {
      CAPTURE(Richness);
      uint8_t Bytes[4] = {7, 7, 7, 7};
      Bytes[Which % 4] = static_cast<uint8_t>(Richness);
      const LensColour Got = Shaded(Lens, Bytes, Base);
      const LensColour Expect = LensColourFor(
          Deposits[Which], static_cast<uint8_t>(Richness), Base);
      CHECK(Got.r == doctest::Approx(Expect.r));
      CHECK(Got.g == doctest::Approx(Expect.g));
      CHECK(Got.b == doctest::Approx(Expect.b));
    }
  }
}

TEST_CASE("GlobeLens - a lens at no deposit is off, and leaves the biomes' "
          "colours") {
  const std::vector<DepositSpec> Deposits = {Deposit(40, 200)};
  const uint8_t Bytes[4] = {100, 255, 255, 255};
  for (const int32_t Which : {-1, 1, 99}) {
    CAPTURE(Which);
    const GlobeLens Lens = GlobeLensFor(Deposits, Which);
    CHECK_EQ(Lens.Stream, 0);
    CHECK_EQ(Shaded(Lens, Bytes, {0.4f, 0.8f, 0.2f}).g, 0.8f);
  }
  CHECK_EQ(GlobeLensFor({}, 0).Poorest[3], 0.f);
}

TEST_CASE("GlobeLens - the biomes' colours are packed a byte a channel, "
          "clamped to what one holds") {
  CHECK(PackGlobeColours(TwoVertices()) ==
        std::vector<uint8_t>{0, 128, 255, 255, 255, 0, 51, 255});
  CHECK(PackGlobeColours(VisualMeshBufferData()).empty());
}

TEST_CASE("GlobeLens - richness is packed four deposits to a stream, with "
          "none past the last deposit") {
  const VisualMeshBufferData Mesh = TwoVertices();
  REQUIRE_EQ(RichnessStreamCount(Mesh), 2);
  CHECK(PackRichness(Mesh, 0) ==
        std::vector<uint8_t>{1, 2, 3, 4, 11, 12, 13, 14});
  CHECK(PackRichness(Mesh, 1) ==
        std::vector<uint8_t>{5, 6, 255, 255, 15, 16, 255, 255});

  // a globe with no deposits still has the stream the shader reads
  VisualMeshBufferData Bare = Mesh;
  Bare.DepositCount = 0;
  Bare.Richness.clear();
  REQUIRE_EQ(RichnessStreamCount(Bare), 1);
  CHECK(PackRichness(Bare, 0) == std::vector<uint8_t>(8, 255));
}
