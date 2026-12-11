// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <entt/entt.hpp>
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "core/SimMath.h"

// the simulation's own record of where its units stand, for asking who is
// near a point without walking every unit and without asking the renderer.
//
// a hash grid over world space: each unit goes in the cube-shaped cell its
// position falls in, and a query only looks at the cells its sphere touches.
// it works in plain 3D rather than by globe tile, so it needs no globe (the
// simulation runs without one in tests and while the globe is being built)
// and a query across the edge of a tile is no different from any other.
//
// it holds copies of positions, never pointers into the registry, so it stays
// safe to read however the registry changes after it was filled - it is just
// out of date until it is filled again (see WorldManager::RefreshUnitRanges)
class SpatialIndex {
 public:
  // CellSize is the length of a cell's side. queries are quickest when it is
  // about the radius they ask for: then a query reads at most 27 cells
  explicit SpatialIndex(float CellSize = 1.f);

  // empties the index and sets the cell size for what is inserted next.
  // a CellSize that isn't a positive number is raised to kMinCellSize
  void Reset(float CellSize);

  void Insert(entt::entity Entity, const Vec3& Position);

  // every entity inserted within Radius of Centre, the boundary included.
  // Out is cleared first. the order is not fixed: a wide query reads the
  // cells in hash order, which differs between standard libraries, so a
  // caller whose result depends on the order sorts it first. not sorting here
  // was a large share of a tick, for callers that only put the answer in a set
  void QueryRadius(const Vec3& Centre, float Radius,
                   std::vector<entt::entity>* Out) const;

  size_t Size() const { return Count; }
  float GetCellSize() const { return CellSize; }

  // the smallest cell the index will use, so a unit with no range can't make
  // the grid so fine that a query has to read millions of cells
  static constexpr float kMinCellSize = 1e-3f;

 private:
  struct CellKey {
    int32_t X;
    int32_t Y;
    int32_t Z;
    bool operator==(const CellKey& O) const {
      return X == O.X && Y == O.Y && Z == O.Z;
    }
  };
  struct CellKeyHash {
    size_t operator()(const CellKey& Key) const;
  };
  struct Entry {
    entt::entity Entity;
    Vec3 Position;
  };

  CellKey CellOf(const Vec3& Position) const;

  float CellSize;
  float InverseCellSize;
  size_t Count = 0;
  std::unordered_map<CellKey, std::vector<Entry>, CellKeyHash> Cells;
};
