// Copyright (c) 2026 Henry Frodsham
#include "net/GlobeTerms.h"

#include <optional>
#include <vector>

#include "engine/net/ByteStream.h"

std::vector<uint8_t> EncodeGlobeTerms(const GlobeTerms& Terms) {
  std::vector<uint8_t> Bytes;
  ByteWriter W(&Bytes);
  W.Bits(Terms.Seed);
  W.Bits(Terms.Subdivisions);
  W.Bits(Terms.Radius);
  return Bytes;
}

std::optional<GlobeTerms> DecodeGlobeTerms(const std::vector<uint8_t>& Bytes) {
  ByteReader R(Bytes);
  GlobeTerms Terms;
  Terms.Seed = R.Bits<uint32_t>();
  Terms.Subdivisions = R.Bits<uint32_t>();
  Terms.Radius = R.Bits<float>();
  if (!R.Ok() || R.Offset() != Bytes.size()) return std::nullopt;
  return Terms;
}
