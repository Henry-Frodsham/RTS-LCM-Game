// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <entt/entt.hpp>

#include "engine/core/SimMath.h"
#include "engine/sim/SpatialIndex.h"

namespace {
entt::entity E(uint32_t Id) { return static_cast<entt::entity>(Id); }

// sorted, so a test can say what is found without saying in what order
std::vector<entt::entity> Query(const SpatialIndex& Index, const Vec3& Centre,
                                float Radius) {
  std::vector<entt::entity> Found;
  Index.QueryRadius(Centre, Radius, &Found);
  std::sort(Found.begin(), Found.end());
  return Found;
}
}  // namespace

TEST_CASE("SpatialIndex - an empty index finds nothing") {
  SpatialIndex Index(1.f);
  CHECK_EQ(Index.Size(), 0);
  CHECK(Query(Index, Vec3::Zero(), 100.f).empty());
}

TEST_CASE("SpatialIndex - finds what is within the radius, the boundary "
         "included, and nothing beyond it") {
  SpatialIndex Index(1.f);
  Index.Insert(E(1), Vec3(0.5f, 0.f, 0.f));
  Index.Insert(E(2), Vec3(1.f, 0.f, 0.f));    // exactly on the boundary
  Index.Insert(E(3), Vec3(1.25f, 0.f, 0.f));  // just past it
  Index.Insert(E(4), Vec3(0.f, 0.f, 0.f));    // at the centre

  CHECK(Query(Index, Vec3::Zero(), 1.f) ==
        std::vector<entt::entity>{E(1), E(2), E(4)});
}

TEST_CASE("SpatialIndex - measures distance, not cells: a point in a cell "
         "the query reads, but outside the radius, is not found") {
  SpatialIndex Index(1.f);
  // in the same cell as the centre, but sqrt(3) * 0.9 away
  Index.Insert(E(1), Vec3(0.9f, 0.9f, 0.9f));

  CHECK(Query(Index, Vec3::Zero(), 1.f).empty());
  CHECK(Query(Index, Vec3::Zero(), 1.6f) == std::vector<entt::entity>{E(1)});
}

TEST_CASE("SpatialIndex - finds points across cell boundaries, either side "
         "of zero") {
  SpatialIndex Index(1.f);
  Index.Insert(E(1), Vec3(-0.1f, 0.f, 0.f));
  Index.Insert(E(2), Vec3(0.1f, 0.f, 0.f));
  Index.Insert(E(3), Vec3(-0.1f, -0.1f, -0.1f));
  Index.Insert(E(4), Vec3(-2.f, 0.f, 0.f));

  CHECK(Query(Index, Vec3::Zero(), 0.5f) ==
        std::vector<entt::entity>{E(1), E(2), E(3)});
  CHECK(Query(Index, Vec3(-1.95f, 0.f, 0.f), 0.1f) ==
        std::vector<entt::entity>{E(4)});
}

TEST_CASE("SpatialIndex - a radius much wider than a cell finds the same as "
         "a narrow one would") {
  // a line of 200 points a cell apart. a radius of 2 reads the 125 cells
  // around the centre; a radius of 5 would read 1331 and so reads all 200
  // cells instead. both must give the same kind of answer
  SpatialIndex Index(1.f);
  for (uint32_t I = 0; I < 200; ++I) {
    Index.Insert(E(I), Vec3(static_cast<float>(I) + 0.5f, 0.5f, 0.5f));
  }
  const Vec3 Centre(100.5f, 0.5f, 0.5f);

  CHECK(Query(Index, Centre, 2.f) ==
        std::vector<entt::entity>{E(98), E(99), E(100), E(101), E(102)});

  std::vector<entt::entity> Wide;
  for (uint32_t I = 95; I <= 105; ++I) Wide.push_back(E(I));
  CHECK(Query(Index, Centre, 5.f) == Wide);
}

TEST_CASE("SpatialIndex - finds every match once, whatever order they "
         "went in") {
  SpatialIndex Index(0.25f);
  Index.Insert(E(9), Vec3(0.3f, 0.f, 0.f));
  Index.Insert(E(2), Vec3(-0.3f, 0.f, 0.f));
  Index.Insert(E(5), Vec3(0.f, 0.3f, 0.f));
  Index.Insert(E(7), Vec3(0.f, 0.f, -0.3f));

  CHECK(Query(Index, Vec3::Zero(), 0.5f) ==
        std::vector<entt::entity>{E(2), E(5), E(7), E(9)});
}

// the order is part of a match's state: combat visits the units in range in
// it, so it may depend on nothing but what went in, and in what order
TEST_CASE("SpatialIndex - a narrow query answers cell by cell, each cell in "
          "the order it was filled") {
  SpatialIndex Index(1.f);
  Index.Insert(E(9), Vec3(0.5f, 0.5f, 0.5f));
  Index.Insert(E(3), Vec3(-0.5f, 0.5f, 0.5f));
  Index.Insert(E(1), Vec3(0.6f, 0.5f, 0.5f));
  Index.Insert(E(20), Vec3(0.5f, -0.5f, 0.5f));
  // far off, in cells of their own, so the index has more cells than the
  // query's box and it reads the box rather than every cell
  for (uint32_t Id = 100; Id < 120; ++Id) {
    Index.Insert(E(Id), Vec3(2.f * Id, 0.f, 0.f));
  }
  std::vector<entt::entity> Found;
  Index.QueryRadius(Vec3(0.f, 0.f, 0.5f), 0.9f, &Found);
  // x, then y, then z, lowest first
  CHECK(Found == std::vector<entt::entity>{E(3), E(20), E(9), E(1)});
}

TEST_CASE("SpatialIndex - a wide query answers in the order the cells were "
          "first filled, not the hash map's") {
  SpatialIndex Index(1.f);
  Index.Insert(E(4), Vec3(50.f, 0.f, 0.f));
  Index.Insert(E(8), Vec3(-50.f, 0.f, 0.f));
  Index.Insert(E(2), Vec3(0.f, 30.f, 0.f));
  Index.Insert(E(6), Vec3(50.5f, 0.f, 0.f));
  std::vector<entt::entity> Found;
  Index.QueryRadius(Vec3::Zero(), 100.f, &Found);
  CHECK(Found == std::vector<entt::entity>{E(4), E(6), E(8), E(2)});

  // and Reset forgets the old order
  Index.Reset(1.f);
  Index.Insert(E(2), Vec3(0.f, 30.f, 0.f));
  Index.Insert(E(4), Vec3(50.f, 0.f, 0.f));
  Index.QueryRadius(Vec3::Zero(), 100.f, &Found);
  CHECK(Found == std::vector<entt::entity>{E(2), E(4)});
}

TEST_CASE("SpatialIndex - a query clears what Out held before") {
  SpatialIndex Index(1.f);
  Index.Insert(E(1), Vec3::Zero());
  std::vector<entt::entity> Found{E(40), E(41)};
  Index.QueryRadius(Vec3::Zero(), 0.5f, &Found);
  CHECK(Found == std::vector<entt::entity>{E(1)});
  Index.QueryRadius(Vec3(10.f, 0.f, 0.f), 0.5f, &Found);
  CHECK(Found.empty());
}

TEST_CASE("SpatialIndex - Reset empties the index and changes the cell "
         "size") {
  SpatialIndex Index(1.f);
  Index.Insert(E(1), Vec3::Zero());
  REQUIRE(Index.Size() == 1);

  Index.Reset(4.f);
  CHECK_EQ(Index.Size(), 0);
  CHECK(Index.GetCellSize() == 4.f);
  CHECK(Query(Index, Vec3::Zero(), 10.f).empty());
}

TEST_CASE("SpatialIndex - a cell size that isn't a positive number is raised "
         "to the smallest allowed") {
  for (const float Bad : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN()}) {
    SpatialIndex Index(Bad);
    CHECK(Index.GetCellSize() == SpatialIndex::kMinCellSize);

    // and still works
    Index.Insert(E(1), Vec3(0.0005f, 0.f, 0.f));
    CHECK(Query(Index, Vec3::Zero(), 0.001f) ==
          std::vector<entt::entity>{E(1)});
  }
}

TEST_CASE("SpatialIndex - a negative or NaN radius finds nothing, and the "
         "answer list is always emptied first") {
  SpatialIndex Index(1.f);
  Index.Insert(E(1), Vec3::Zero());

  std::vector<entt::entity> Found{E(42)};
  Index.QueryRadius(Vec3::Zero(), -1.f, &Found);
  CHECK(Found.empty());

  Found = {E(42)};
  Index.QueryRadius(Vec3::Zero(), std::numeric_limits<float>::quiet_NaN(),
                    &Found);
  CHECK(Found.empty());

  Found = {E(42)};
  Index.QueryRadius(Vec3::Zero(), 0.f, &Found);
  CHECK(Found == std::vector<entt::entity>{E(1)});
}
