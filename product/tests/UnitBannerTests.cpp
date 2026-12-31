// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <algorithm>  // NOLINT(build/include_order)
#include <cstring>   // NOLINT(build/include_order)
#include <optional>  // NOLINT(build/include_order)
#include <string>    // NOLINT(build/include_order)
#include <utility>   // NOLINT(build/include_order)
#include <vector>    // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "net/CommandCodec.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/Globe.h"
#include "sim/SimulationLinks.h"
#include "sim/UnitBanners.h"
#include "sim/WorldEvent.h"
#include "TestCamera.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"

// a unit's banner is laid out from plain data (UnitBanners.h), once by the
// render side to draw it and once by the simulation to tell whether a click
// landed on it. these cover the layout, the click, and where a banner comes
// from: a blueprint naming one of the catalogue's tiers

namespace {
constexpr int kMe = 1;
constexpr int kRival = 2;

// doctest can't take entt::null apart in a comparison
bool IsNull(entt::entity Entity) { return Entity == entt::null; }

// a camera one unit above the origin looking straight down, with the world's
// x running rightwards on screen and z downwards. a point on the y axis is
// at the middle of the viewport
CameraSnapshot Overhead(float Aspect = 1.f) {
  return CameraLookingAt(Vec3(0.f, 1.f, 0.f), Vec3::Zero(),
                         Vec3(0.f, 0.f, -1.f), 0.8f, Aspect);
}

UnitBanner MakeBanner(const Vec3& Position, int Owner = kMe) {
  UnitBanner Banner;
  Banner.Position = Position;
  Banner.Up = Vec3::UnitY();
  Banner.Lift = 0.1f;
  Banner.Caption = "UNIT";
  Banner.Owner = Owner;
  return Banner;
}

// entities for banners that never touch a registry, numbered in order
entt::entity Nth(uint32_t N) { return static_cast<entt::entity>(N); }
}  // namespace

// ------------------------------------------------------------ the zoom

TEST_CASE("Banners - a tier's banner is full size up close, shrinks and "
         "fades, and then goes") {
  const BannerTier Minor{2.f, 4.f};
  CHECK_EQ(BannerScale(Minor, 1.1f), 1.f);
  CHECK_EQ(BannerScale(Minor, 2.f), 1.f);
  CHECK_EQ(BannerOpacity(Minor, 2.f), 1.f);
  // halfway between, half size and half solid
  CHECK(BannerScale(Minor, 3.f) == doctest::Approx(0.5f));
  CHECK(BannerOpacity(Minor, 3.f) == doctest::Approx(0.5f));
  CHECK(BannerScale(Minor, 3.999f) < 0.01f);
  CHECK(BannerOpacity(Minor, 3.999f) < 0.01f);
  CHECK_EQ(BannerScale(Minor, 4.f), 0.f);
  CHECK_EQ(BannerScale(Minor, 100.f), 0.f);
  CHECK_EQ(BannerOpacity(Minor, 100.f), 0.f);
}

TEST_CASE("Banners - a tier that never goes shrinks to its floor, solid") {
  BannerTier City;
  City.ShrinkFrom = 2.f;
  City.ShrinkTo = 4.f;
  City.MinScale = 0.5f;
  CHECK_EQ(BannerScale(City, 2.f), 1.f);
  CHECK(BannerScale(City, 3.f) == doctest::Approx(0.75f));
  CHECK_EQ(BannerScale(City, 4.f), 0.5f);
  CHECK_EQ(BannerScale(City, 1e6f), 0.5f);
  CHECK_EQ(BannerOpacity(City, 3.f), 1.f);
  CHECK_EQ(BannerOpacity(City, 1e6f), 1.f);
}

TEST_CASE("Banners - a tier's size scales its banners all the way, but not "
          "how solid they are") {
  BannerTier Small{2.f, 4.f};
  Small.Size = 0.5f;
  CHECK_EQ(BannerScale(Small, 1.f), 0.5f);
  CHECK(BannerScale(Small, 3.f) == doctest::Approx(0.25f));
  CHECK(BannerOpacity(Small, 3.f) == doctest::Approx(0.5f));
  CHECK_EQ(BannerOpacity(Small, 1.f), 1.f);
  CHECK_EQ(BannerScale(Small, 4.f), 0.f);
}

TEST_CASE("Banners - the default tier never shrinks or goes") {
  const BannerTier Major;
  CHECK_EQ(BannerScale(Major, 1.f), 1.f);
  CHECK_EQ(BannerScale(Major, 1e6f), 1.f);
}

// ----------------------------------------------------------- projection

TEST_CASE("Banners - a camera projects a point back to where its ray "
         "through the screen came from") {
  const CameraSnapshot Camera = CameraLookingAt(
      Vec3(3.f, 2.f, 1.f), Vec3::Zero(), Vec3::UnitY(), 0.8f, 1.6f);
  for (const auto [X, Y] : {std::pair{0.5f, 0.5f}, std::pair{0.1f, 0.8f},
                            std::pair{0.9f, 0.05f}}) {
    const SimRay Ray = Camera.RayThrough(X, Y);
    float GotX = -1.f;
    float GotY = -1.f;
    REQUIRE(Camera.Project(Ray.Origin + Ray.Direction * 2.f, &GotX, &GotY));
    CHECK(GotX == doctest::Approx(X).epsilon(1e-4));
    CHECK(GotY == doctest::Approx(Y).epsilon(1e-4));
  }
}

TEST_CASE("Banners - a point behind the camera doesn't project") {
  float X = 0.f;
  float Y = 0.f;
  CHECK_FALSE(Overhead().Project(Vec3(0.f, 2.f, 0.f), &X, &Y));
}

// --------------------------------------------------------------- layout

TEST_CASE("Banners - a banner sits centred over its unit, clear of the "
         "health bar") {
  const std::vector<UnitBanner> Banners = {MakeBanner(Vec3::Zero())};
  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Overhead(), Vec3::Zero(), 0.f);

  REQUIRE_EQ(Placed.size(), 1);
  CHECK_EQ(Placed[0].Index, 0);
  CHECK(Placed[0].Height == doctest::Approx(kBannerHeight));
  CHECK(Placed[0].Width ==
        doctest::Approx(kBannerHeight * kBannerWidthInHeights));
  CHECK(Placed[0].Left + Placed[0].Width * 0.5f == doctest::Approx(0.5f));
  // its bottom edge is the gap above the top of the unit
  CHECK(Placed[0].Top + Placed[0].Height ==
        doctest::Approx(0.5f - kBannerGap));
}

TEST_CASE("Banners - a banner keeps its shape on a wide viewport") {
  const std::vector<UnitBanner> Banners = {MakeBanner(Vec3::Zero())};
  const PlacedBanner Square =
      LayOutBanners(Banners, Overhead(1.f), Vec3::Zero(), 0.f).at(0);
  const PlacedBanner Wide =
      LayOutBanners(Banners, Overhead(2.f), Vec3::Zero(), 0.f).at(0);
  // half as much of a viewport twice as wide
  CHECK(Wide.Width == doctest::Approx(Square.Width * 0.5f));
  CHECK(Wide.Height == doctest::Approx(Square.Height));
}

TEST_CASE("Banners - one shown to a single player is on no one else's "
          "viewport, and may be wider than the rest") {
  UnitBanner Theirs = MakeBanner(Vec3::Zero());
  Theirs.ShownTo = 2;
  Theirs.WidthInHeights = 2.f * kBannerWidthInHeights;
  const std::vector<UnitBanner> Banners = {MakeBanner(Vec3::Zero()), Theirs};
  const auto On = [&Banners](int Viewer) {
    return LayOutBanners(Banners, Overhead(1.f), Vec3::Zero(), 0.f, Viewer);
  };
  CHECK_EQ(On(0).size(), 1);
  CHECK_EQ(On(1).size(), 1);
  const std::vector<PlacedBanner> Both = On(2);
  REQUIRE_EQ(Both.size(), 2);
  const PlacedBanner& Wide = Both[Both[0].Index == 1 ? 0 : 1];
  const PlacedBanner& Usual = Both[Both[0].Index == 1 ? 1 : 0];
  CHECK(Wide.Width == doctest::Approx(Usual.Width * 2.f));
  CHECK(Wide.Left + Wide.Width * 0.5f ==
        doctest::Approx(Usual.Left + Usual.Width * 0.5f));
}

TEST_CASE("Banners - one with points to clear stands above the highest of "
          "them, but never off the top of the viewport") {
  const auto Lay = [](const UnitBanner& Banner) {
    const std::vector<PlacedBanner> Placed =
        LayOutBanners({Banner}, Overhead(1.f), Vec3::Zero(), 0.f);
    REQUIRE_EQ(Placed.size(), 1);
    return Placed[0];
  };
  UnitBanner Banner = MakeBanner(Vec3::Zero());
  const PlacedBanner Usual = Lay(Banner);

  // a small ring round the middle: over its highest point, still centred
  for (const Vec3& Side : {Vec3(1.f, 0.f, 0.f), Vec3(-1.f, 0.f, 0.f),
                           Vec3(0.f, 0.f, 1.f), Vec3(0.f, 0.f, -1.f)}) {
    Banner.Clears.push_back(Side * 0.1f);
  }
  float Highest = 1.f;
  for (const Vec3& Point : Banner.Clears) {
    float X = 0.f;
    float Y = 0.f;
    REQUIRE(Overhead(1.f).Project(Point, &X, &Y));
    Highest = std::min(Highest, Y);
  }
  const PlacedBanner Raised = Lay(Banner);
  CHECK_LT(Raised.Top, Usual.Top);
  CHECK(Raised.Top + Raised.Height ==
        doctest::Approx(Highest - kBannerGap));
  CHECK(Raised.Left == doctest::Approx(Usual.Left));

  // one that reaches almost to the top, and points that can't be seen
  for (float Reach = 0.1f; Reach < 100.f; Reach *= 1.1f) {
    Banner.Clears = {Vec3(0.f, 0.f, Reach), Vec3(0.f, 0.f, -Reach)};
    CHECK_GE(Lay(Banner).Top, kBannerHighest);
  }

  // with its middle past the top of the viewport, it goes with it
  Banner.Position = Vec3(0.f, 0.f, 0.f);
  for (const float Side : {-1000.f, 1000.f}) {
    float X = 0.f;
    float Y = 0.f;
    if (!Overhead(1.f).Project(Vec3(0.f, 0.f, Side), &X, &Y) || Y >= 0.f) {
      continue;
    }
    Banner.Position = Vec3(0.f, 0.f, Side);
    CHECK(LayOutBanners({Banner}, Overhead(1.f), Vec3::Zero(), 0.f).empty());
  }
  CHECK_NE(Banner.Position, Vec3::Zero());
}

TEST_CASE("Banners - zoomed out past a tier, its banners shrink and then "
         "go") {
  // a globe 10 across below the camera, whose top the unit stands on: the
  // camera is 1.1 radii from its centre
  const Vec3 Centre(0.f, -10.f, 0.f);
  UnitBanner Shrinking = MakeBanner(Vec3::Zero());
  Shrinking.Tier = BannerTier{1.f, 1.2f};
  UnitBanner Gone = MakeBanner(Vec3::Zero());
  Gone.Tier = BannerTier{1.f, 1.05f};

  const std::vector<PlacedBanner> Placed =
      LayOutBanners({Shrinking, Gone}, Overhead(), Centre, 10.f);

  REQUIRE_EQ(Placed.size(), 1);
  CHECK_EQ(Placed[0].Index, 0);
  CHECK(Placed[0].Scale == doctest::Approx(0.5f));
  CHECK(Placed[0].Opacity == doctest::Approx(0.5f));
  CHECK(Placed[0].Height == doctest::Approx(kBannerHeight * Placed[0].Scale));
}

TEST_CASE("Banners - a unit round the back of the globe shows no banner") {
  // straight below the camera, through the planet
  UnitBanner FarSide = MakeBanner(Vec3(0.f, -20.f, 0.f));
  FarSide.Up = Vec3(0.f, -1.f, 0.f);

  CHECK(LayOutBanners({FarSide}, Overhead(), Vec3(0.f, -10.f, 0.f), 10.f)
            .empty());
  // with no globe in the way it would be in plain view
  CHECK_EQ(LayOutBanners({FarSide}, Overhead(), Vec3::Zero(), 0.f).size(),
           1);
}

TEST_CASE("Banners - a unit off the side of the viewport shows no banner") {
  CHECK(LayOutBanners({MakeBanner(Vec3(5.f, 0.f, 0.f))}, Overhead(),
                      Vec3::Zero(), 0.f)
            .empty());
}

TEST_CASE("Banners - nearer banners are drawn later, and a click lands on "
         "the nearer of two that overlap") {
  // one above the other on the camera's line of sight: the same rectangle
  std::vector<UnitBanner> Banners = {MakeBanner(Vec3(0.f, 0.5f, 0.f)),
                                     MakeBanner(Vec3::Zero())};
  Banners[0].Entity = Nth(1);
  Banners[1].Entity = Nth(2);

  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Overhead(), Vec3::Zero(), 0.f);

  REQUIRE_EQ(Placed.size(), 2);
  CHECK_EQ(Placed[0].Index, 1);  // the further, on the ground
  CHECK_EQ(Placed[1].Index, 0);
  const float X = Placed[1].Left + Placed[1].Width * 0.5f;
  const float Y = Placed[1].Top + Placed[1].Height * 0.5f;
  CHECK_EQ(BannerAt(Banners, Placed, X, Y), Nth(1));
}

TEST_CASE("Banners - a click beside every banner lands on none") {
  std::vector<UnitBanner> Banners = {MakeBanner(Vec3::Zero())};
  Banners[0].Entity = Nth(1);
  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Overhead(), Vec3::Zero(), 0.f);

  CHECK(IsNull(BannerAt(Banners, Placed, 0.5f, 0.9f)));
  CHECK(IsNull(BannerAt(Banners, {}, 0.5f, 0.5f)));
}

TEST_CASE("Banners - past the most a viewport shows, the nearest are "
         "kept") {
  // in a row across the middle of the screen, each a little nearer the
  // camera than the one before
  const size_t Count = kMaxBanners + 6;
  std::vector<UnitBanner> Banners;
  for (size_t I = 0; I < Count; ++I) {
    Banners.push_back(MakeBanner(
        Vec3(static_cast<float>(I) * 0.001f - 0.035f,
             static_cast<float>(I) * 0.01f, 0.f)));
    Banners.back().Entity = Nth(static_cast<uint32_t>(I));
  }

  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Overhead(), Vec3::Zero(), 0.f);

  REQUIRE_EQ(Placed.size(), kMaxBanners);
  // furthest first, so the six dropped are the six furthest
  for (size_t I = 0; I < Placed.size(); ++I) {
    CHECK_EQ(Placed[I].Index, I + 6);
  }
}

TEST_CASE("Banners - two banners at one distance are ordered by entity, "
         "whatever order they come in") {
  std::vector<UnitBanner> Banners = {MakeBanner(Vec3(0.05f, 0.f, 0.f)),
                                     MakeBanner(Vec3(-0.05f, 0.f, 0.f))};
  Banners[0].Entity = Nth(9);
  Banners[1].Entity = Nth(3);

  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Overhead(), Vec3::Zero(), 0.f);

  REQUIRE_EQ(Placed.size(), 2);
  // the lower entity counts as nearer, and is drawn last
  CHECK_EQ(Placed[0].Index, 0);
  CHECK_EQ(Placed[1].Index, 1);
}

// ------------------------------------------------------------ the world

TEST_CASE("Banners - the world's banners come in entity order, with who "
         "owns and who has selected each") {
  entt::registry Registry;
  const entt::entity First = Registry.create();
  const entt::entity Plain = Registry.create();
  const entt::entity Second = Registry.create();
  for (const entt::entity Entity : {Second, First}) {
    Registry.emplace<TransformComponent>(Entity, Vec3::Zero(), Vec3::UnitY());
    Registry.emplace<BannerComponent>(Entity, BannerSpec{{}, "UNIT"}, 0.2f);
  }
  Registry.emplace<OwnershipComponent>(First, kMe);
  Registry.emplace<OwnershipComponent>(Second, kRival);
  Registry.emplace<SelectedComponent>(Second, kRival);
  // no banner, so not among them
  Registry.emplace<TransformComponent>(Plain, Vec3::Zero(), Vec3::UnitY());
  Registry.emplace<OwnershipComponent>(Plain, kMe);

  const std::vector<UnitBanner> Banners = BannersIn(Registry);

  REQUIRE_EQ(Banners.size(), 2);
  CHECK_EQ(Banners[0].Entity, First);
  CHECK_EQ(Banners[0].Owner, kMe);
  CHECK_EQ(Banners[0].SelectedBy, 0);
  CHECK_EQ(Banners[0].Lift, 0.2f);
  CHECK_EQ(Banners[0].Caption, "UNIT");
  CHECK_EQ(Banners[1].Entity, Second);
  CHECK_EQ(Banners[1].SelectedBy, kRival);
}

// ------------------------------------------------------------ the click

namespace {
const std::vector<BiomeType> kEveryBiome = AllBiomes();

// a simulation on the test globe, with a camera hanging over tile 0
struct BannerWorld {
  EventBus RenderBus;
  EventQueue RenderQueue{&RenderBus};
  entt::registry Registry;
  ErrorReporter Reporter;
  const Globe& G = TestGlobe();
  ECSHelper Factory{&Registry, &Reporter,
                    SimulationLinks{&RenderQueue, &TestGlobe()}};
  TestPlayerInbox MyInbox;
  TestPlayerInbox RivalInbox;
  const Vec3 Ground = G.GetTileSurfacePosition(0);
  const Vec3 Normal = G.GetTileSurfaceNormal(0);
  const CameraSnapshot Camera =
      CameraLookingAt(Ground + Normal, Ground, Normal.Perpendicular());

  BannerWorld() {
    MyInbox.RegisterWith(&Factory, kMe);
    RivalInbox.RegisterWith(&Factory, kRival);
  }

  entt::entity UnitOnTile0(int Owner, BannerTier Tier = {}) {
    SpawnUnitCommand Unit("unit", "unit.gltf", "unit_ent", Ground, Normal,
                          kEveryBiome, 100.f, 0.1f, 25.f, Owner, 0.3f);
    Unit.Banner = BannerSpec{Tier, "UNIT"};
    return Factory.SpawnUnit(Unit);
  }

  // the middle of Entity's banner, as the camera shows it with no tier
  // hiding it
  std::pair<float, float> MiddleOfBanner(entt::entity Entity) const {
    std::vector<UnitBanner> Banners = BannersIn(Registry);
    for (UnitBanner& Banner : Banners) {
      Banner.Tier = BannerTier{};
    }
    for (const PlacedBanner& Placed :
         LayOutBanners(Banners, Camera, G.GetCenter(), G.GetRadius())) {
      if (Banners[Placed.Index].Entity == Entity) {
        return {Placed.Left + Placed.Width * 0.5f,
                Placed.Top + Placed.Height * 0.5f};
      }
    }
    FAIL("the banner is not on screen");
    return {0.f, 0.f};
  }

  void Click(float X, float Y, bool Additive = false, int Player = kMe) {
    Factory.CommandQueue->Enqueue(
        SelectAtCursorCommand(Player, Camera, X, Y, Additive));
    Factory.ApplyQueuedCommands();
  }

  // the same click as a bare ray, with no screen to have drawn banners on
  void ClickRay(float X, float Y) {
    Factory.CommandQueue->Enqueue(
        SelectAtCursorCommand(kMe, Camera.RayThrough(X, Y), false));
    Factory.ApplyQueuedCommands();
  }

  std::vector<entt::entity> Selection() const {
    return Factory.SelectionOf(kMe);
  }
};

using Entities = std::vector<entt::entity>;
}  // namespace

TEST_CASE("Banners - a click on your unit's banner selects it, where the "
         "ray alone would have missed it") {
  BannerWorld World;
  const entt::entity Unit = World.UnitOnTile0(kMe);
  const auto [X, Y] = World.MiddleOfBanner(Unit);

  World.ClickRay(X, Y);
  REQUIRE(World.Selection().empty());

  World.Click(X, Y);
  CHECK(World.Selection() == Entities{Unit});
}

TEST_CASE("Banners - a click on a banner replaces the selection, and an "
         "additive one takes a selected unit back out") {
  BannerWorld World;
  const entt::entity Unit = World.UnitOnTile0(kMe);
  const auto [X, Y] = World.MiddleOfBanner(Unit);

  World.Click(X, Y);
  World.Click(X, Y);
  CHECK(World.Selection() == Entities{Unit});

  World.Click(X, Y, /*Additive=*/true);
  CHECK(World.Selection().empty());
}

TEST_CASE("Banners - a click on somebody else's banner doesn't select "
         "their unit") {
  BannerWorld World;
  const entt::entity Theirs = World.UnitOnTile0(kRival);
  const auto [X, Y] = World.MiddleOfBanner(Theirs);

  World.Click(X, Y);

  CHECK(World.Selection().empty());
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Theirs));
}

TEST_CASE("Banners - a banner zoomed out of sight can't be clicked") {
  BannerWorld World;
  // the camera is more than a radius from the centre, so this is gone
  const entt::entity Unit =
      World.UnitOnTile0(kMe, BannerTier{0.5f, 1.f});
  const auto [X, Y] = World.MiddleOfBanner(Unit);

  World.Click(X, Y);

  CHECK(World.Selection().empty());
}

TEST_CASE("Banners - a click on the unit itself, off its banner, still "
         "selects it by the ray") {
  BannerWorld World;
  const entt::entity Unit = World.UnitOnTile0(kMe);

  // the middle of the screen, straight down onto the unit
  World.Click(0.5f, 0.5f);

  CHECK(World.Selection() == Entities{Unit});
}

// ------------------------------------------------------------ blueprints

namespace {
std::string CatalogueWith(const std::string& Tiers,
                          const std::string& Banner) {
  return R"({ "destroy_label": "DES", "found_without_selection": [ "c" ],)" +
         Tiers + R"( "blueprints": [ {
      "name": "c", "label": "TOWN", "archetype": "city", "mesh": "c.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0 )" +
         Banner + " } ] }";
}

std::string RefusalOf(const std::string& Json) {
  std::string Why;
  CHECK_FALSE(EntityCatalogue::Parse(Json, &Why).has_value());
  return Why;
}

// a major tier that never goes, and a minor one that does
std::string Tiers() {
  return R"( "banner_tiers": { "major": {},)"
         R"( "minor": { "shrink_from": 1.5, "hide_from": 2.5 } },)";
}
}  // namespace

TEST_CASE("Banners - a blueprint's banner is its tier, captioned with its "
         "label") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = EntityCatalogue::Parse(
      CatalogueWith(Tiers(), R"(, "banner": "minor")"), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);

  const std::optional<BannerSpec>& Banner = Catalogue->Find("c")->Banner;
  REQUIRE(Banner.has_value());
  CHECK_EQ(Banner->Caption, "TOWN");
  CHECK_EQ(Banner->Tier.ShrinkFrom, 1.5f);
  CHECK_EQ(Banner->Tier.HideFrom, 2.5f);
}

TEST_CASE("Banners - a blueprint without one has no banner, and a tier "
         "with no distances never goes") {
  const std::optional<EntityCatalogue> Without =
      EntityCatalogue::Parse(CatalogueWith(Tiers(), ""), nullptr);
  REQUIRE(Without.has_value());
  CHECK_FALSE(Without->Find("c")->Banner.has_value());

  const std::optional<EntityCatalogue> Major = EntityCatalogue::Parse(
      CatalogueWith(Tiers(), R"(, "banner": "major")"), nullptr);
  REQUIRE(Major.has_value());
  CHECK_EQ(BannerScale(Major->Find("c")->Banner->Tier, 1e6f), 1.f);
}

TEST_CASE("Banners - a tier can shrink to a floor instead of going") {
  const std::optional<EntityCatalogue> Catalogue = EntityCatalogue::Parse(
      CatalogueWith(R"( "banner_tiers": { "t": { "shrink_from": 1.5,
                          "shrink_to": 3, "min_scale": 0.6 } },)",
                    R"(, "banner": "t")"),
      nullptr);
  REQUIRE(Catalogue.has_value());
  const BannerTier& Tier = Catalogue->Find("c")->Banner->Tier;
  CHECK_EQ(BannerScale(Tier, 3.f), 0.6f);
  CHECK_EQ(BannerScale(Tier, 1e6f), 0.6f);
  CHECK_EQ(BannerOpacity(Tier, 1e6f), 1.f);
  CHECK_EQ(Tier.Size, 1.f);
  const std::optional<EntityCatalogue> Sized = EntityCatalogue::Parse(
      CatalogueWith(R"( "banner_tiers": { "t": { "size": 0.5 } },)",
                    R"(, "banner": "t")"),
      nullptr);
  REQUIRE(Sized.has_value());
  CHECK_EQ(Sized->Find("c")->Banner->Tier.Size, 0.5f);
}

TEST_CASE("Banners - a tier the catalogue hasn't got, or one that can't "
         "make sense, is refused") {
  CHECK(RefusalOf(CatalogueWith(Tiers(), R"(, "banner": "huge")"))
            .find("huge") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith("", R"(, "banner": "major")"))
            .find("major") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "shrink_from": 2 } },)",
                      ""))
            .find("never stops") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "shrink_from": 3,
                          "hide_from": 2 } },)",
                      ""))
            .find("before it shrinks") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "hide_from": -1 } },)",
                      ""))
            .find("above zero") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "hide_from": 3,
                          "shrink_to": 4 } },)",
                      ""))
            .find("both") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "shrink_from": 3,
                          "shrink_to": 2 } },)",
                      ""))
            .find("before it starts") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "shrink_from": 1,
                          "shrink_to": 2, "min_scale": 2 } },)",
                      ""))
            .find("above one") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "size": 1.5 } },)", ""))
            .find("size") != std::string::npos);
  CHECK(RefusalOf(CatalogueWith(
                      R"( "banner_tiers": { "t": { "size": 0 } },)", ""))
            .find("above zero") != std::string::npos);
  RefusalOf(CatalogueWith(R"( "banner_tiers": [ 1 ],)", ""));
  RefusalOf(CatalogueWith(Tiers(), R"(, "banner": 3)"));
}

TEST_CASE("Banners - an entity placed by blueprint carries its banner, "
         "standing on top of its pick shape") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  std::optional<EntityCatalogue> Catalogue = EntityCatalogue::Parse(
      CatalogueWith(Tiers(), R"(, "banner": "major")"), nullptr);
  REQUIRE(Catalogue.has_value());
  Factory.SetCatalogue(*Catalogue);

  const entt::entity City = Factory.SpawnFromBlueprint(
      SpawnBlueprintCommand("c", "n", "e", Vec3::UnitY(), Vec3::UnitY(),
                            BiomeType::Plains, kMe));

  REQUIRE_FALSE(IsNull(City));
  REQUIRE(Registry.all_of<BannerComponent>(City));
  CHECK_EQ(Registry.get<BannerComponent>(City).Lift, 0.03f);
  CHECK_EQ(Registry.get<BannerComponent>(City).Spec.Caption, "TOWN");
}

TEST_CASE("Banners - the game's own catalogue gives cities a banner that "
         "outlasts a unit's") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint* City = Game->Find("city");
  const EntityBlueprint* Unit = Game->Find("unit");
  REQUIRE(City != nullptr);
  REQUIRE(Unit != nullptr);
  REQUIRE(City->Banner.has_value());
  REQUIRE(Unit->Banner.has_value());
  CHECK(City->Banner->Tier.HideFrom > Unit->Banner->Tier.HideFrom);
}

// ------------------------------------------------------------ the wire

TEST_CASE("Banners - a click's camera and point go over the wire whole") {
  const CameraSnapshot Camera = Overhead(1.75f);
  const QueuedCommand Sent{
      3, kMe, 4, SelectAtCursorCommand(kMe, Camera, 0.25f, 0.75f, true)};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(Sent, &Wire);

  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(Offset, Wire.size());
  const auto& Click = std::get<SelectAtCursorCommand>(Got->Command);
  REQUIRE(Click.Screen.has_value());
  CHECK_EQ(Click.Screen->X, 0.25f);
  CHECK_EQ(Click.Screen->Y, 0.75f);
  CHECK_EQ(Click.Screen->Camera.Aspect, 1.75f);
  // bit for bit
  CHECK_EQ(std::memcmp(Click.Screen->Camera.ViewProjection,
                       Camera.ViewProjection, sizeof(Camera.ViewProjection)),
           0);
  CHECK_EQ(std::memcmp(Click.Screen->Camera.InverseViewProjection,
                       Camera.InverseViewProjection,
                       sizeof(Camera.InverseViewProjection)),
           0);
  CHECK(Click.Additive);

  // and a bare ray comes back bare
  std::vector<uint8_t> BareWire;
  CommandCodec::Encode(
      QueuedCommand{3, kMe, 5,
                    SelectAtCursorCommand(kMe, Camera.RayThrough(0.f, 0.f),
                                          false)},
      &BareWire);
  Offset = 0;
  const std::optional<QueuedCommand> Bare =
      CommandCodec::Decode(BareWire, &Offset);
  REQUIRE(Bare.has_value());
  CHECK_FALSE(std::get<SelectAtCursorCommand>(Bare->Command)
                  .Screen.has_value());
}
