// Copyright (c) 2026 Henry Frodsham
#include "render/GlobeLens.h"

#include <algorithm>
#include <cmath>
#include <vector>

GlobeLens GlobeLensFor(const std::vector<DepositSpec>& Deposits,
                       int32_t Lens) {
  GlobeLens Out;
  if (Lens < 0 || static_cast<std::size_t>(Lens) >= Deposits.size()) {
    return Out;
  }
  const std::size_t Which = static_cast<std::size_t>(Lens);
  const DepositSpec& Deposit = Deposits[Which];
  Out.Stream = Which / kLensStreamDeposits;
  Out.Channel[Which % kLensStreamDeposits] = 1.f;

  const LensColour White{1.f, 1.f, 1.f};
  const LensColour Poorest =
      LensColourFor(Deposit, static_cast<uint8_t>(Deposit.Poor), White);
  const LensColour Richest =
      LensColourFor(Deposit, static_cast<uint8_t>(Deposit.Rich), White);
  Out.Poorest = {Poorest.r, Poorest.g, Poorest.b, 1.f};
  Out.Richest = {Richest.r, Richest.g, Richest.b,
                 LensColourFor(Deposit, kNoDeposit, White).r};
  // a deposit that never varies is all at its best
  const float Span = static_cast<float>(Deposit.Rich - Deposit.Poor);
  if (Span > 0.f) {
    Out.Rank = {1.f / Span, -static_cast<float>(Deposit.Poor) / Span, 0.f,
                0.f};
  } else {
    Out.Rank = {0.f, 1.f, 0.f, 0.f};
  }
  return Out;
}

std::vector<uint8_t> PackGlobeColours(const VisualMeshBufferData& Mesh) {
  std::vector<uint8_t> Packed(Mesh.VertexCount * 4, 255);
  for (std::size_t i = 0; i < Mesh.VertexCount; ++i) {
    for (std::size_t c = 0; c < 3; ++c) {
      Packed[i * 4 + c] = static_cast<uint8_t>(std::lround(
          std::clamp(Mesh.Colours[i * 3 + c], 0.f, 1.f) * 255.f));
    }
  }
  return Packed;
}

std::size_t RichnessStreamCount(const VisualMeshBufferData& Mesh) {
  return std::max<std::size_t>(
      (Mesh.DepositCount + kLensStreamDeposits - 1) / kLensStreamDeposits, 1);
}

std::vector<uint8_t> PackRichness(const VisualMeshBufferData& Mesh,
                                  std::size_t Stream) {
  std::vector<uint8_t> Packed(Mesh.VertexCount * kLensStreamDeposits,
                              kNoDeposit);
  const std::size_t First = Stream * kLensStreamDeposits;
  const std::size_t End =
      std::min(First + kLensStreamDeposits, Mesh.DepositCount);
  for (std::size_t i = 0; i < Mesh.VertexCount; ++i) {
    for (std::size_t d = First; d < End; ++d) {
      Packed[i * kLensStreamDeposits + d - First] =
          Mesh.Richness[i * Mesh.DepositCount + d];
    }
  }
  return Packed;
}
