// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <unordered_map>
#include <vector>

#include <entt/entt.hpp>

#include "engine/core/SimMath.h"
#include "engine/render/RenderSystem.h"
#include "render/WorldScene.h"

// every visible facing arrow is drawn in one call per owner: the arrows are
// moved into world space on the CPU (CollectFacingArrows) and their vertices
// put end to end, where each used to be a draw call of its own

namespace {
const std::vector<Vec3> kShape = {
    Vec3(0.f, 0.f, 0.f), Vec3(1.f, 0.f, 0.f),
    Vec3(0.f, 0.f, 1.f)};  // NOLINT(whitespace/indent_namespace)

UnitRenderObjects WithArrow(const Vec3& At, float Owner, bool Visible) {
  UnitRenderObjects Objects;
  Objects.Position = At;
  Objects.HasArrow = true;
  Objects.Arrow.Triangles = kShape;
  Objects.Arrow.Offset = Vec3(0.f, 2.f, 0.f);
  Objects.Arrow.OwnerId = Owner;
  Objects.Arrow.Visible = Visible;
  return Objects;
}

entt::entity E(uint32_t Id) { return static_cast<entt::entity>(Id); }
}  // namespace

TEST_CASE("CollectFacingArrows - each owner's visible arrows are gathered "
          "into one list, in world space") {
  std::unordered_map<entt::entity, UnitRenderObjects> Units;
  Units[E(1)] = WithArrow(Vec3(10.f, 0.f, 0.f), 1.f, true);
  Units[E(2)] = WithArrow(Vec3(20.f, 0.f, 0.f), 1.f, true);
  Units[E(3)] = WithArrow(Vec3(30.f, 0.f, 0.f), 2.f, true);

  FacingArrowBatches Batches;
  CollectFacingArrows(Units, &Batches);

  REQUIRE_EQ(Batches.size(), 2);
  CHECK_EQ(Batches[1.f].size(), 2 * kShape.size());
  REQUIRE_EQ(Batches[2.f].size(), kShape.size());
  // the third unit's arrow: its shape at the unit's position, lifted by the
  // offset, as ArrowTransform puts it
  const Mat4 Transform = Units[E(3)].ArrowTransform();
  for (size_t i = 0; i < kShape.size(); ++i) {
    const Vec3 Expected = Transform.TransformPoint(kShape[i]);
    CHECK_EQ(Batches[2.f][i].x, doctest::Approx(Expected.x));
    CHECK_EQ(Batches[2.f][i].y, doctest::Approx(Expected.y));
    CHECK_EQ(Batches[2.f][i].z, doctest::Approx(Expected.z));
  }
  CHECK_EQ(Batches[2.f][0].x, doctest::Approx(30.f));
  CHECK_EQ(Batches[2.f][0].y, doctest::Approx(2.f));
}

TEST_CASE("CollectFacingArrows - hidden arrows and units without one are "
          "left out") {
  std::unordered_map<entt::entity, UnitRenderObjects> Units;
  Units[E(1)] = WithArrow(Vec3::Zero(), 1.f, false);
  Units[E(2)] = UnitRenderObjects();

  FacingArrowBatches Batches;
  CollectFacingArrows(Units, &Batches);
  for (const auto& [Owner, Arrows] : Batches) {
    CHECK(Arrows.empty());
  }
}

TEST_CASE("CollectFacingArrows - a second frame starts afresh, so an arrow "
          "hidden since is gone") {
  std::unordered_map<entt::entity, UnitRenderObjects> Units;
  Units[E(1)] = WithArrow(Vec3::Zero(), 1.f, true);
  FacingArrowBatches Batches;
  CollectFacingArrows(Units, &Batches);
  REQUIRE_EQ(Batches[1.f].size(), kShape.size());

  Units[E(1)].Arrow.Visible = false;
  CollectFacingArrows(Units, &Batches);
  CHECK(Batches[1.f].empty());
}
