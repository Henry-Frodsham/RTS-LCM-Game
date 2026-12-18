// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "sim/Biome.h"
#include "sim/CityResources.h"
#include "sim/Deposits.h"
#include "sim/EntityBlueprints.h"
#include "sim/Globe.h"
#include "ui/PlayerUI.h"

// the biomes, and that the game's goods and buildings give each of them, and
// each good, a part to play

namespace {
constexpr std::size_t kBiomes = static_cast<std::size_t>(BiomeType::Count);

EntityCatalogue Game() {
  std::string Why;
  const std::optional<EntityCatalogue> Loaded =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Loaded.has_value(), Why);
  return *Loaded;
}

std::vector<DepositSpec> GameDeposits() {
  std::string Why;
  const auto Loaded = LoadDeposits(DefaultDepositsPath(), &Why);
  REQUIRE_MESSAGE(Loaded.has_value(), Why);
  return *Loaded;
}

const std::vector<BuildingSpec>& GameBuildings(const EntityCatalogue& Game) {
  return Game.Find("city")->Buildings.Buildings;
}

std::optional<std::size_t> Good(const EntityCatalogue& Game, const char* Key) {
  return FindResource(Game.Resources(), Key);
}
}  // namespace

TEST_CASE("Biome - each has its own name, found again by it") {
  std::set<std::string_view> Seen;
  for (std::size_t i = 0; i < kBiomes; ++i) {
    CAPTURE(i);
    CHECK_FALSE(kBiomeNames[i].empty());
    CHECK(Seen.insert(kBiomeNames[i]).second);
    CHECK(BiomeFromName(kBiomeNames[i]) == static_cast<BiomeType>(i));
  }
  CHECK_EQ(AllBiomes().size(), kBiomes);
}

TEST_CASE("Biome - a name that is none of them, or in the wrong case, is "
          "not found") {
  CHECK_FALSE(BiomeFromName("").has_value());
  CHECK_FALSE(BiomeFromName("Count").has_value());
  CHECK_FALSE(BiomeFromName("jungle").has_value());
  CHECK(BiomeFromName("Jungle") == BiomeType::Jungle);
}

TEST_CASE("Biome - slow ground costs more to cross, and none costs less "
          "than open ground") {
  for (const BiomeType Biome : AllBiomes()) {
    CHECK_GE(BiomeTravelCost(Biome), 1.f);
  }
  CHECK_EQ(BiomeTravelCost(BiomeType::Plains), 1.f);
  CHECK_GT(BiomeTravelCost(BiomeType::Hills), 1.f);
  CHECK_GT(BiomeTravelCost(BiomeType::Jungle),
           BiomeTravelCost(BiomeType::Hills));
  CHECK_GT(BiomeTravelCost(BiomeType::Swamp),
           BiomeTravelCost(BiomeType::Jungle));
}

TEST_CASE("Biome - a mask allows only the biomes put in it, new ones too") {
  const BiomeMask Mask =
      BiomeBit(BiomeType::Steppe) | BiomeBit(BiomeType::Hills);
  CHECK(MaskAllows(Mask, BiomeType::Steppe));
  CHECK(MaskAllows(Mask, BiomeType::Hills));
  CHECK_FALSE(MaskAllows(Mask, BiomeType::Jungle));
  CHECK_FALSE(MaskAllows(Mask, BiomeType::Count));
}

TEST_CASE("Globe - a large one has jungle, swamp, steppe and hills, each "
          "on the ground it belongs to") {
  Globe G;
  G.Generate(40, 4321);
  int Found[kBiomes] = {};
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    const Tile& T = G.GetTile(i);
    ++Found[static_cast<std::size_t>(T.GetBiome())];
    switch (T.GetBiome()) {
      case BiomeType::Jungle:
        CHECK_GT(T.GetTemperature(), 0.7f);
        break;
      case BiomeType::Swamp:
        CHECK_GE(T.GetElevation(), 0.f);
        CHECK_LT(T.GetElevation(), 0.12f);
        break;
      case BiomeType::Hills:
        CHECK_GT(T.GetElevation(), 0.4f);
        CHECK_LE(T.GetElevation(), 0.65f);
        break;
      default:
        break;
    }
  }
  for (const BiomeType Biome : AllBiomes()) {
    CAPTURE(kBiomeNames[static_cast<std::size_t>(Biome)]);
    CHECK_GT(Found[static_cast<std::size_t>(Biome)], 0);
  }
}

TEST_CASE("Globe - the new biomes are not rare enough to be missed, nor "
          "common enough to push out the old") {
  Globe G;
  G.Generate(40, 4321);
  int Land = 0;
  int Counts[kBiomes] = {};
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    if (!G.GetTile(i).IsLand()) continue;
    ++Land;
    ++Counts[static_cast<std::size_t>(G.GetTile(i).GetBiome())];
  }
  REQUIRE_GT(Land, 0);
  for (const BiomeType Biome :
       {BiomeType::Jungle, BiomeType::Swamp, BiomeType::Steppe,
        BiomeType::Hills, BiomeType::Plains, BiomeType::Forest}) {
    CAPTURE(kBiomeNames[static_cast<std::size_t>(Biome)]);
    const float Share =
        static_cast<float>(Counts[static_cast<std::size_t>(Biome)]) /
        static_cast<float>(Land);
    CHECK_GT(Share, 0.02f);
    CHECK_LT(Share, 0.4f);
  }
}

TEST_CASE("Economy - every biome is worked by some building") {
  const EntityCatalogue Catalogue = Game();
  for (std::size_t b = 0; b < kBiomes; ++b) {
    CAPTURE(kBiomeNames[b]);
    bool Worked = false;
    for (const BuildingSpec& Building : GameBuildings(Catalogue)) {
      Worked = Worked || Building.Land[b] > 0;
    }
    CHECK(Worked);
  }
}

TEST_CASE("Economy - every good is made by a building and wanted by "
          "something") {
  const EntityCatalogue Catalogue = Game();
  const EntityBlueprint* City = Catalogue.Find("city");
  const std::size_t Goods = Catalogue.Resources().size();
  std::vector<bool> Made(Goods, false);
  std::vector<bool> Wanted(Goods, false);
  for (const BuildingSpec& Building : City->Buildings.Buildings) {
    for (std::size_t g = 0; g < Goods; ++g) {
      Made[g] = Made[g] || Building.PerMinute[g] > 0;
      Wanted[g] = Wanted[g] || Building.Inputs[g] > 0 || Building.Upkeep[g] > 0;
    }
  }
  for (const auto& Class : City->Population.Needs) {
    for (const auto& Stratum : Class) {
      for (const NeedSpec& Need : Stratum) {
        for (const int32_t Good : Need.Goods) Wanted[Good] = true;
      }
    }
  }
  for (std::size_t g = 0; g < Goods; ++g) {
    CAPTURE(Catalogue.Resources()[g].Key);
    CHECK(Made[g]);
    CHECK(Wanted[g]);
  }
}

TEST_CASE("Economy - ice and sand are traded goods, with a maker and a "
          "use each") {
  const EntityCatalogue Catalogue = Game();
  for (const char* Key : {"ice", "sand", "glass", "salt", "coal"}) {
    CAPTURE(Key);
    CHECK(Good(Catalogue, Key).has_value());
  }
  const auto Sand = *Good(Catalogue, "sand");
  const auto Ice = *Good(Catalogue, "ice");
  const BuildingSpec* Glassworks = nullptr;
  for (const BuildingSpec& Building : GameBuildings(Catalogue)) {
    if (Building.Name == "glassworks") Glassworks = &Building;
  }
  REQUIRE(Glassworks != nullptr);
  CHECK_GT(Glassworks->Inputs[Sand], 0);
  CHECK_GT(Glassworks->Inputs[*Good(Catalogue, "coal")], 0);
  // sand comes from the desert, ice from the poles
  for (const BuildingSpec& Building : GameBuildings(Catalogue)) {
    if (Building.PerMinute[Sand] > 0) {
      CHECK_GT(Building.Land[static_cast<std::size_t>(BiomeType::Desert)], 0);
    }
    if (Building.PerMinute[Ice] > 0) {
      CHECK_GT(Building.Land[static_cast<std::size_t>(BiomeType::Ice)], 0);
    }
  }
}

TEST_CASE("Economy - the goods that set biomes apart are each made in only "
          "some of them") {
  const EntityCatalogue Catalogue = Game();
  const auto Grows = [&](const char* Key, BiomeType Biome) {
    const std::size_t G = *Good(Catalogue, Key);
    for (const BuildingSpec& Building : GameBuildings(Catalogue)) {
      if (Building.PerMinute[G] > 0 &&
          Building.Land[static_cast<std::size_t>(Biome)] > 0) {
        return true;
      }
    }
    return false;
  };
  CHECK(Grows("spices", BiomeType::Jungle));
  CHECK(Grows("sugar", BiomeType::Jungle));
  CHECK(Grows("horses", BiomeType::Steppe));
  CHECK(Grows("wine", BiomeType::Hills));
  CHECK(Grows("clay", BiomeType::Swamp));
  CHECK(Grows("ivory", BiomeType::Ice));
  CHECK(Grows("amber", BiomeType::Tundra));
  CHECK_FALSE(Grows("spices", BiomeType::Plains));
  CHECK_FALSE(Grows("sugar", BiomeType::Plains));
  CHECK_FALSE(Grows("horses", BiomeType::Desert));
  CHECK_FALSE(Grows("clay", BiomeType::Desert));
  CHECK_FALSE(Grows("wine", BiomeType::Tundra));
}

TEST_CASE("Economy - each deposit is worked by a building on its ground, "
          "and each building's deposit exists") {
  const EntityCatalogue Catalogue = Game();
  const std::vector<DepositSpec> Deposits = GameDeposits();
  std::vector<bool> Worked(Deposits.size(), false);
  for (const BuildingSpec& Building : GameBuildings(Catalogue)) {
    if (Building.Deposit.empty()) continue;
    CAPTURE(Building.Name);
    const int32_t Index = FindDeposit(Deposits, Building.Deposit);
    REQUIRE_GE(Index, 0);
    bool OnItsGround = false;
    for (std::size_t b = 0; b < kBiomes; ++b) {
      OnItsGround =
          OnItsGround ||
          (Building.Land[b] > 0 &&
           MaskAllows(Deposits[static_cast<std::size_t>(Index)].Biomes,
                      static_cast<BiomeType>(b)));
    }
    CHECK(OnItsGround);
    Worked[static_cast<std::size_t>(Index)] = true;
  }
  for (std::size_t d = 0; d < Deposits.size(); ++d) {
    CAPTURE(Deposits[d].Key);
    CHECK(Worked[d]);
  }
}

TEST_CASE("Hover label - it names the biome, and copes with a stray value") {
  CHECK_EQ(PlayerUI::BiomeText(BiomeType::Forest), "Biome: Forest");
  CHECK_EQ(PlayerUI::BiomeText(BiomeType::Ocean), "Biome: Ocean");
  CHECK_EQ(PlayerUI::BiomeText(BiomeType::Hills), "Biome: Hills");
  CHECK_EQ(PlayerUI::BiomeText(BiomeType::Count), "Biome: Unknown");
}
