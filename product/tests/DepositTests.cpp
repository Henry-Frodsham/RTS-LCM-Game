// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "sim/CityBuildings.h"
#include "sim/CityResources.h"
#include "sim/Deposits.h"
#include "sim/EntityBlueprints.h"
#include "sim/Globe.h"

// patches of the map richer or poorer in a resource (Deposits.h), and what
// they do to the buildings that work them

namespace {
DepositSpec Iron() {
  DepositSpec Spec;
  Spec.Key = "iron";
  Spec.Label = "Iron";
  Spec.Biomes = BiomeBit(BiomeType::Mountain) | BiomeBit(BiomeType::Plains);
  Spec.Poor = 40;
  Spec.Rich = 200;
  return Spec;
}

DepositSpec Fish() {
  DepositSpec Spec;
  Spec.Key = "fish";
  Spec.Label = "Fish";
  Spec.Biomes = BiomeBit(BiomeType::Ocean);
  Spec.Frequency = 4.f;
  Spec.Poor = 20;
  Spec.Rich = 250;
  return Spec;
}

Globe MakeGlobe(unsigned int Seed = 77) {
  Globe World;
  World.Generate(16, Seed, {}, {Iron(), Fish()});
  return World;
}

std::string RefusalOf(const std::string& Json) {
  std::string Why;
  CHECK_FALSE(ParseDeposits(Json, &Why).has_value());
  CHECK_FALSE(Why.empty());
  return Why;
}
}  // namespace

TEST_CASE("Deposits - a list reads back field for field, in order") {
  std::string Why;
  const auto Deposits = ParseDeposits(
      R"([ { "key": "a", "label": "A", "colour": [1, 0.5, 0],
             "biomes": ["Mountain", "Desert"], "frequency": 2.5,
             "poor": 10, "rich": 220 },
           { "key": "b", "label": "B", "colour": [0, 0, 1],
             "biomes": ["Ocean"] } ])",
      &Why);
  REQUIRE_MESSAGE(Deposits.has_value(), Why);
  REQUIRE_EQ(Deposits->size(), 2u);
  CHECK_EQ((*Deposits)[0].Key, "a");
  CHECK_EQ((*Deposits)[0].Label, "A");
  CHECK_EQ((*Deposits)[0].Colour[1], doctest::Approx(0.5f));
  CHECK_EQ((*Deposits)[0].Biomes,
           BiomeBit(BiomeType::Mountain) | BiomeBit(BiomeType::Desert));
  CHECK_EQ((*Deposits)[0].Frequency, doctest::Approx(2.5f));
  CHECK_EQ((*Deposits)[0].Poor, 10);
  CHECK_EQ((*Deposits)[0].Rich, 220);
  // what is left out takes its default
  CHECK_EQ((*Deposits)[1].Poor, DepositSpec{}.Poor);
  CHECK_EQ((*Deposits)[1].Rich, DepositSpec{}.Rich);
  CHECK_EQ(FindDeposit(*Deposits, "b"), 1);
  CHECK_EQ(FindDeposit(*Deposits, "nope"), -1);
}

TEST_CASE("Deposits - an empty list is fine, and anything malformed is "
          "refused with a reason") {
  CHECK(ParseDeposits("[]", nullptr).value().empty());
  const std::string Good =
      R"({ "key": "a", "label": "A", "colour": [1, 1, 1], "biomes": ["Ice"])";
  CHECK(ParseDeposits("[" + Good + "}]", nullptr).has_value());

  RefusalOf("not json");
  RefusalOf("{}");
  RefusalOf("[3]");
  // a field missing, or wrong
  RefusalOf(R"([ { "label": "A", "colour": [1, 1, 1], "biomes": ["Ice"] } ])");
  RefusalOf(R"([ { "key": "", "label": "A", "colour": [1, 1, 1],
                   "biomes": ["Ice"] } ])");
  RefusalOf(R"([ { "key": "a", "label": "A", "colour": [1, 1],
                   "biomes": ["Ice"] } ])");
  RefusalOf(R"([ { "key": "a", "label": "A", "colour": [1, 1, 2],
                   "biomes": ["Ice"] } ])");
  RefusalOf(R"([ { "key": "a", "label": "A", "colour": [1, 1, 1],
                   "biomes": [] } ])");
  RefusalOf(R"([ { "key": "a", "label": "A", "colour": [1, 1, 1],
                   "biomes": ["Moon"] } ])");
  // out of range
  for (const std::string Bad :
       {R"(, "frequency": 0)", R"(, "frequency": -1)", R"(, "poor": 101)",
        R"(, "poor": -1)", R"(, "rich": 99)", R"(, "rich": 251)",
        R"(, "rich": "lots")"}) {
    CAPTURE(Bad);
    RefusalOf("[" + Good + Bad + "}]");
  }
  // two of a key
  RefusalOf("[" + Good + "}," + Good + "}]");
}

TEST_CASE("Deposits - a file that is missing is refused, and the game's own "
          "loads") {
  std::string Why;
  CHECK_FALSE(LoadDeposits("no/such/deposits.json", &Why).has_value());
  CHECK_FALSE(Why.empty());

  const auto Deposits = LoadDeposits(DefaultDepositsPath(), &Why);
  REQUIRE_MESSAGE(Deposits.has_value(), Why);
  CHECK_FALSE(Deposits->empty());
}

TEST_CASE("Deposits - every deposit a building works is one the game has") {
  std::string Why;
  const auto Deposits = LoadDeposits(DefaultDepositsPath(), &Why);
  const auto Catalogue =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE(Deposits.has_value());
  REQUIRE(Catalogue.has_value());
  std::vector<std::string> Worked;
  for (const EntityBlueprint& Blueprint : Catalogue->All()) {
    for (const BuildingSpec& Building : Blueprint.Buildings.Buildings) {
      if (Building.Deposit.empty()) continue;
      CAPTURE(Building.Name);
      CHECK_GE(FindDeposit(*Deposits, Building.Deposit), 0);
      Worked.push_back(Building.Deposit);
    }
  }
  // and every deposit has a building that works it
  for (const DepositSpec& Deposit : *Deposits) {
    CAPTURE(Deposit.Key);
    CHECK(std::find(Worked.begin(), Worked.end(), Deposit.Key) !=
          Worked.end());
  }
}

TEST_CASE("Deposits - the lens runs from dark at the poorest to the "
          "deposit's colour at the richest, and dims what has none") {
  DepositSpec Spec = Iron();
  Spec.Colour[0] = 1.f;
  Spec.Colour[1] = 0.5f;
  Spec.Colour[2] = 0.f;
  const LensColour Base{0.4f, 0.8f, 0.2f};

  const LensColour Rich = LensColourFor(Spec, 200, Base);
  CHECK_EQ(Rich.r, doctest::Approx(1.f));
  CHECK_EQ(Rich.g, doctest::Approx(0.5f));
  const LensColour Poor = LensColourFor(Spec, 40, Base);
  const LensColour Middle = LensColourFor(Spec, 120, Base);
  CHECK_LT(Poor.r, Middle.r);
  CHECK_LT(Middle.r, Rich.r);
  CHECK_GT(Poor.r, 0.f);
  // past either end is no further
  CHECK_EQ(LensColourFor(Spec, 250, Base).r, Rich.r);
  CHECK_EQ(LensColourFor(Spec, 0, Base).r, Poor.r);

  const LensColour None = LensColourFor(Spec, kNoDeposit, Base);
  CHECK_LT(None.r, Base.r);
  CHECK_LT(None.g, Base.g);
  CHECK_EQ(None.r / Base.r, doctest::Approx(None.g / Base.g));

  // one that never varies is all at its best
  Spec.Poor = Spec.Rich = kNeutralRichness;
  CHECK_EQ(LensColourFor(Spec, 100, Base).r, doctest::Approx(1.f));
}

TEST_CASE("Globe deposits - the same seed gives the same patches, and "
          "another gives others") {
  const Globe A = MakeGlobe(77);
  const Globe B = MakeGlobe(77);
  const Globe C = MakeGlobe(78);
  REQUIRE_EQ(A.GetDeposits().size(), 2u);
  bool Differs = false;
  for (uint32_t t = 0; t < A.GetTileCount(); ++t) {
    for (std::size_t d = 0; d < 2; ++d) {
      CHECK_EQ(A.GetRawRichness(d, t), B.GetRawRichness(d, t));
      Differs = Differs || A.GetRawRichness(d, t) != C.GetRawRichness(d, t);
    }
  }
  CHECK(Differs);
}

TEST_CASE("Globe deposits - richness stays in a deposit's range, exists "
          "only in its biomes, and varies") {
  const Globe World = MakeGlobe();
  for (std::size_t d = 0; d < World.GetDeposits().size(); ++d) {
    const DepositSpec& Deposit = World.GetDeposits()[d];
    CAPTURE(Deposit.Key);
    int32_t Least = 1000;
    int32_t Most = 0;
    for (uint32_t t = 0; t < World.GetTileCount(); ++t) {
      const uint8_t Raw = World.GetRawRichness(d, t);
      if (!MaskAllows(Deposit.Biomes, World.GetTile(t).GetBiome())) {
        CHECK_EQ(Raw, kNoDeposit);
        CHECK_EQ(World.GetRichness(d, t), kNeutralRichness);
        continue;
      }
      CHECK_GE(Raw, Deposit.Poor);
      CHECK_LE(Raw, Deposit.Rich);
      CHECK_EQ(World.GetRichness(d, t), Raw);
      Least = std::min<int32_t>(Least, Raw);
      Most = std::max<int32_t>(Most, Raw);
    }
    // patches richer and poorer than normal both exist
    CHECK_LT(Least, kNeutralRichness);
    CHECK_GT(Most, kNeutralRichness);
  }
}

TEST_CASE("Globe deposits - a deposit or tile there is none of is neutral") {
  const Globe World = MakeGlobe();
  CHECK_EQ(World.GetRichness(99, 0), kNeutralRichness);
  CHECK_EQ(World.GetRichness(0, World.GetTileCount()), kNeutralRichness);
  CHECK_EQ(World.GetRawRichness(99, 0), kNoDeposit);
  CHECK_EQ(World.GetRawRichness(0, InvalidTileID), kNoDeposit);

  Globe Bare;
  Bare.Generate(4, 1);
  CHECK(Bare.GetDeposits().empty());
  CHECK_EQ(Bare.GetRichness(0, 0), kNeutralRichness);
}

TEST_CASE("Globe deposits - the drawn mesh carries each vertex's "
          "richness, a tile's own at a tile") {
  const Globe World = MakeGlobe();
  const VisualMeshBufferData Plain = World.BuildVisualMeshData(1);
  REQUIRE_EQ(Plain.DepositCount, 2u);
  REQUIRE_EQ(Plain.Richness.size(), Plain.VertexCount * 2);
  for (uint32_t t = 0; t < World.GetTileCount(); ++t) {
    for (std::size_t d = 0; d < 2; ++d) {
      CHECK_EQ(Plain.Richness[t * 2 + d], World.GetRawRichness(d, t));
    }
  }
  // refined, the vertices between tiles are in the deposit's range or none
  const VisualMeshBufferData Fine = World.BuildVisualMeshData(3);
  REQUIRE_GT(Fine.VertexCount, Plain.VertexCount);
  for (std::size_t i = 0; i < Fine.VertexCount; ++i) {
    const uint8_t Raw = Fine.Richness[i * 2];
    CHECK((Raw == kNoDeposit || (Raw >= 40 && Raw <= 200)));
  }
}

TEST_CASE("Globe deposits - a lens paints only the colours, as the deposit "
          "has them") {
  const Globe World = MakeGlobe();
  const VisualMeshBufferData Mesh = World.BuildVisualMeshData(1);

  // off, or at nothing, it is as it was
  std::vector<float> Lit = {1.f, 2.f, 3.f};  // what was there is replaced
  LensedColours(Mesh, World.GetDeposits(), -1, &Lit);
  CHECK(Lit == Mesh.Colours);
  LensedColours(Mesh, World.GetDeposits(), 2, &Lit);
  CHECK(Lit == Mesh.Colours);

  LensedColours(Mesh, World.GetDeposits(), 0, &Lit);
  REQUIRE_EQ(Lit.size(), Mesh.Colours.size());
  bool Changed = false;
  for (std::size_t i = 0; i < Mesh.VertexCount; ++i) {
    const LensColour Expect = LensColourFor(
        World.GetDeposits()[0], Mesh.Richness[i * 2],
        {Mesh.Colours[i * 3], Mesh.Colours[i * 3 + 1],
         Mesh.Colours[i * 3 + 2]});
    CHECK_EQ(Lit[i * 3], Expect.r);
    CHECK_EQ(Lit[i * 3 + 1], Expect.g);
    CHECK_EQ(Lit[i * 3 + 2], Expect.b);
    Changed = Changed || Lit[i * 3] != Mesh.Colours[i * 3];
  }
  CHECK(Changed);
}

namespace {
BuildingSpec Mine(const std::string& Deposit) {
  BuildingSpec Spec;
  Spec.Name = "mine";
  Spec.Deposit = Deposit;
  Spec.PerMinute = {10, 0, 1};
  Spec.Land.fill(100);
  return Spec;
}

std::vector<uint32_t> AllTiles(const Globe& World) {
  std::vector<uint32_t> Tiles;
  for (uint32_t t = 0; t < World.GetTileCount(); ++t) Tiles.push_back(t);
  return Tiles;
}
}  // namespace

TEST_CASE("Richness around - a building's tiles are averaged by the land "
          "weight of their biome") {
  const Globe World = MakeGlobe();
  const std::vector<uint32_t> Tiles = AllTiles(World);

  // one biome's weight alone is that biome's tiles' mean
  BiomeCounts OnlyMountain{};
  OnlyMountain[static_cast<std::size_t>(BiomeType::Mountain)] = 100;
  int64_t Sum = 0;
  int64_t Count = 0;
  for (const uint32_t Id : Tiles) {
    if (World.GetTile(Id).GetBiome() == BiomeType::Mountain) {
      Sum += World.GetRichness(0, Id);
      ++Count;
    }
  }
  REQUIRE_GT(Count, 0);
  CHECK_EQ(RichnessAround(World, Tiles, 0, OnlyMountain),
           static_cast<int32_t>((Sum + Count / 2) / Count));

  // weight on a biome the deposit isn't in is neutral
  BiomeCounts OnlyIce{};
  OnlyIce[static_cast<std::size_t>(BiomeType::Ice)] = 100;
  CHECK_EQ(RichnessAround(World, Tiles, 0, OnlyIce), kNeutralRichness);

  // no weight, no tiles, or no deposit: neutral
  CHECK_EQ(RichnessAround(World, Tiles, 0, BiomeCounts{}), kNeutralRichness);
  CHECK_EQ(RichnessAround(World, {}, 0, OnlyMountain), kNeutralRichness);
  CHECK_EQ(RichnessAround(World, Tiles, 9, OnlyMountain), kNeutralRichness);
  // a tile there is none of is left out
  CHECK_EQ(RichnessAround(World, {InvalidTileID}, 0, OnlyMountain),
           kNeutralRichness);
}

TEST_CASE("With richness - a deposit's ground scales what its building "
          "brings in, and nothing else") {
  const Globe World = MakeGlobe();
  const std::vector<uint32_t> Tiles = AllTiles(World);
  BuildingsSpec Spec;
  Spec.Buildings = {Mine("iron"), Mine("")};
  Spec.Buildings[1].Name = "farm";

  const BuildingsSpec Scaled = WithRichness(Spec, World, Tiles);
  const int32_t Percent =
      RichnessAround(World, Tiles, 0, Spec.Buildings[0].Land);
  REQUIRE_NE(Percent, kNeutralRichness);
  CHECK_EQ(Scaled.Buildings[0].PerMinute[0], (10 * Percent + 50) / 100);
  CHECK_EQ(Scaled.Buildings[0].PerMinute[1], 0);
  // what it made at all it still makes
  CHECK_GE(Scaled.Buildings[0].PerMinute[2], 1);
  CHECK_EQ(Scaled.Buildings[0].Inputs, Spec.Buildings[0].Inputs);
  // no deposit named, none like it, or the same ground twice: as it was, and
  // the spec given is untouched
  CHECK(Scaled.Buildings[1] == Spec.Buildings[1]);
  CHECK_EQ(Spec.Buildings[0].PerMinute[0], 10);
  BuildingsSpec Unknown;
  Unknown.Buildings = {Mine("mithril")};
  CHECK(WithRichness(Unknown, World, Tiles).Buildings[0] ==
        Unknown.Buildings[0]);
  CHECK(WithRichness(Spec, World, Tiles).Buildings[0] == Scaled.Buildings[0]);
}

TEST_CASE("With richness - richer ground brings in more than poorer, and a "
          "city of one tile gets that tile's richness") {
  const Globe World = MakeGlobe();
  uint32_t Poorest = InvalidTileID;
  uint32_t Richest = InvalidTileID;
  for (uint32_t t = 0; t < World.GetTileCount(); ++t) {
    if (World.GetRawRichness(0, t) == kNoDeposit) continue;
    if (Poorest == InvalidTileID ||
        World.GetRichness(0, t) < World.GetRichness(0, Poorest)) {
      Poorest = t;
    }
    if (Richest == InvalidTileID ||
        World.GetRichness(0, t) > World.GetRichness(0, Richest)) {
      Richest = t;
    }
  }
  BuildingsSpec Spec;
  Spec.Buildings = {Mine("iron")};
  const auto Rate = [&](uint32_t Tile) {
    return WithRichness(Spec, World, {Tile}).Buildings[0].PerMinute[0];
  };
  CHECK_LT(Rate(Poorest), 10);
  CHECK_GT(Rate(Richest), 10);
  CHECK_LT(Rate(Poorest), Rate(Richest));
  // as the tiles around a city are found: a ring of none is its own tile
  CHECK(TilesAround(World, Richest, 0) == std::vector<uint32_t>{Richest});
  CHECK_GT(TilesAround(World, Richest, 2).size(), 6u);
  CHECK_EQ(TilesAround(World, Richest, 2).front(), Richest);
  CHECK(TilesAround(World, World.GetTileCount(), 2).empty());
}
