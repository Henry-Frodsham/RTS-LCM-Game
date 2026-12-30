// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sim/Deposits.h"
#include "sim/Globe.h"

// how the globe is laid out on the graphics card for vs_globe, which works
// out what the lens shows for itself. the globe's buffers never change after
// it is made, so turning the lens on, off or to another deposit costs a few
// uniforms and no upload

// every vertex's richness in kLensStreamDeposits of the deposits, a byte each
inline constexpr std::size_t kLensStreamDeposits = 4;

// u_lens, as vs_globe reads it
struct GlobeLens {
  // the richness stream the deposit shown is in, and its byte there
  std::size_t Stream = 0;
  std::array<float, 4> Channel = {0.f, 0.f, 0.f, 0.f};
  // the ends of the range of colours, from LensColourFor. xyz the colour of
  // the poorest, w 1 while the lens is on
  std::array<float, 4> Poorest = {0.f, 0.f, 0.f, 0.f};
  // xyz the colour of the richest, w what ground with none is darkened by
  std::array<float, 4> Richest = {0.f, 0.f, 0.f, 0.f};
  // where a raw richness stands between them: times x plus y, 0 to 1
  std::array<float, 4> Rank = {0.f, 0.f, 0.f, 0.f};
};

// the lens showing Deposits[Lens], or off for a Lens outside them
GlobeLens GlobeLensFor(const std::vector<DepositSpec>& Deposits, int32_t Lens);

// Mesh's biome colours, 4 bytes a vertex (the last is 255)
std::vector<uint8_t> PackGlobeColours(const VisualMeshBufferData& Mesh);

// how many streams Mesh's deposits take. never none, as the shader always
// reads one
std::size_t RichnessStreamCount(const VisualMeshBufferData& Mesh);

// one of Mesh's richness streams, 4 bytes a vertex, kNoDeposit past the last
// deposit
std::vector<uint8_t> PackRichness(const VisualMeshBufferData& Mesh,
                                  std::size_t Stream);
