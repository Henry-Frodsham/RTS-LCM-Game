// Copyright (c) 2026 Henry Frodsham
#include "sim/SpatialIndex.h"

#include <algorithm>
#include <cmath>
#include <vector>

SpatialIndex::SpatialIndex(float Size) { Reset(Size); }

void SpatialIndex::Reset(float Size) {
  // written so a NaN cell size fails the test too
  CellSize = (Size > kMinCellSize) ? Size : kMinCellSize;
  InverseCellSize = 1.f / CellSize;
  Cells.clear();
  Count = 0;
}

size_t SpatialIndex::CellKeyHash::operator()(const CellKey& Key) const {
  // the usual large-prime spatial hash. collisions only cost a longer bucket
  // in the map, never a wrong answer, since a cell is found by its whole key
  const uint64_t H = (static_cast<uint64_t>(static_cast<uint32_t>(Key.X)) *
                      73856093ull) ^
                     (static_cast<uint64_t>(static_cast<uint32_t>(Key.Y)) *
                      19349663ull) ^
                     (static_cast<uint64_t>(static_cast<uint32_t>(Key.Z)) *
                      83492791ull);
  return static_cast<size_t>(H);
}

SpatialIndex::CellKey SpatialIndex::CellOf(const Vec3& Position) const {
  // floor rather than truncate, so cells either side of zero don't merge
  return {static_cast<int32_t>(std::floor(Position.x * InverseCellSize)),
          static_cast<int32_t>(std::floor(Position.y * InverseCellSize)),
          static_cast<int32_t>(std::floor(Position.z * InverseCellSize))};
}

void SpatialIndex::Insert(entt::entity Entity, const Vec3& Position) {
  Cells[CellOf(Position)].push_back({Entity, Position});
  ++Count;
}

void SpatialIndex::QueryRadius(const Vec3& Centre, float Radius,
                               std::vector<entt::entity>* Out) const {
  Out->clear();
  if (!(Radius >= 0.f) || Cells.empty()) {
    return;
  }

  // the cells covering the sphere's bounding box. every point within Radius
  // of Centre lies in one of them, and the distance test below drops the
  // corners the box has and the sphere doesn't
  const CellKey Low = CellOf(Centre - Vec3(Radius, Radius, Radius));
  const CellKey High = CellOf(Centre + Vec3(Radius, Radius, Radius));
  const float RadiusSq = Radius * Radius;

  const auto Gather = [&](const std::vector<Entry>& Cell) {
    for (const Entry& Candidate : Cell) {
      if ((Candidate.Position - Centre).SquaredLength() <= RadiusSq) {
        Out->push_back(Candidate.Entity);
      }
    }
  };

  // a radius many cells wide would visit far more empty cells than the index
  // holds, so past that point just read every cell there is
  const double BoxCells = (static_cast<double>(High.X) - Low.X + 1) *
                          (static_cast<double>(High.Y) - Low.Y + 1) *
                          (static_cast<double>(High.Z) - Low.Z + 1);
  if (BoxCells > static_cast<double>(Cells.size())) {
    for (const auto& [Key, Cell] : Cells) {
      Gather(Cell);
    }
    std::sort(Out->begin(), Out->end());
    return;
  }

  for (int32_t X = Low.X; X <= High.X; ++X) {
    for (int32_t Y = Low.Y; Y <= High.Y; ++Y) {
      for (int32_t Z = Low.Z; Z <= High.Z; ++Z) {
        const auto Cell = Cells.find({X, Y, Z});
        if (Cell != Cells.end()) {
          Gather(Cell->second);
        }
      }
    }
  }

  // cells come out of the map in hash order. sorting makes the answer the
  // same on every run and every machine, which lockstep will need
  std::sort(Out->begin(), Out->end());
}
