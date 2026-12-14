// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "sim/EntityBlueprints.h"
#include "TestCatalogue.h"

// the blueprints every placeable entity is built from (EntityBlueprints.h).
// a catalogue is all or nothing: anything wrong in the file refuses the
// whole of it, with the reason, rather than leaving a wheel offering half a
// city

namespace {
// Json, refused, with the reason it gave
std::string RefusalOf(const std::string& Json) {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Parse(Json, &Why);
  CHECK_FALSE(Catalogue.has_value());
  CHECK_FALSE(Why.empty());
  return Why;
}

// a catalogue of one land unit with every field but "speed", and Fields
// written in after the others
std::string WithUnit(const std::string& Fields) {
  return R"({ "destroy_label": "DES", "blueprints": [ { "name": "unit",
      "label": "UNIT", "archetype": "unit", "mesh": "unit.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
      "health": 100, "range": 0.1, "power": 25)" +
         Fields + " } ] }";
}
}  // namespace

TEST_CASE("Blueprints - the test catalogue reads back field for field") {
  const EntityCatalogue Catalogue = TestCatalogue();

  REQUIRE_EQ(Catalogue.All().size(), 4);
  CHECK_EQ(Catalogue.DestroyLabel(), "DES");
  CHECK(Catalogue.FoundWithoutSelection() == std::vector<std::string>{"city"});

  const EntityBlueprint* City = Catalogue.Find("city");
  REQUIRE(City != nullptr);
  CHECK_EQ(City->Label, "CITY");
  CHECK_EQ(City->Mesh, "city.gltf");
  CHECK(City->Archetype == EntityArchetype::City);
  CHECK(City->Biomes ==
        std::vector<BiomeType>{BiomeType::Plains, BiomeType::Forest});
  CHECK_EQ(City->PickRadius, doctest::Approx(0.02f));
  CHECK_EQ(City->PickHeight, doctest::Approx(0.03f));
  CHECK(City->Destroyable);
  CHECK_EQ(City->UnitsPerMinute, 30);
  CHECK(City->Trains == std::vector<std::string>{"unit", "boat"});

  const EntityBlueprint* Boat = Catalogue.Find("boat");
  REQUIRE(Boat != nullptr);
  CHECK(Boat->Archetype == EntityArchetype::Unit);
  CHECK_EQ(Boat->Mesh, "boat.gltf");
  CHECK_EQ(Boat->Health, doctest::Approx(80.f));
  CHECK_EQ(Boat->Range, doctest::Approx(0.2f));
  CHECK_EQ(Boat->Power, doctest::Approx(10.f));
  CHECK_EQ(Boat->Speed, doctest::Approx(0.5f));
  CHECK(Boat->AllowsBiome(BiomeType::Ocean));
  CHECK_FALSE(Boat->AllowsBiome(BiomeType::Plains));
  CHECK(Boat->Trains.empty());
}

TEST_CASE("Blueprints - destroyable and trains are optional, and default to "
         "neither") {
  const EntityCatalogue Catalogue = TestCatalogue();
  const EntityBlueprint* Wall = Catalogue.Find("wall");
  REQUIRE(Wall != nullptr);
  CHECK_FALSE(Wall->Destroyable);
  CHECK(Wall->Trains.empty());
  CHECK_EQ(Wall->UnitsPerMinute, 0);
}

TEST_CASE("Blueprints - a name no entry has finds nothing, and an empty "
         "catalogue has nothing at all") {
  CHECK(TestCatalogue().Find("dragon") == nullptr);
  CHECK(TestCatalogue().Find("") == nullptr);

  const EntityCatalogue Empty;
  CHECK(Empty.All().empty());
  CHECK(Empty.FoundWithoutSelection().empty());
  CHECK(Empty.Find("city") == nullptr);

  std::string Why;
  const std::optional<EntityCatalogue> NoEntries = EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "blueprints": [] })", &Why);
  REQUIRE_MESSAGE(NoEntries.has_value(), Why);
  CHECK(NoEntries->All().empty());
}

TEST_CASE("Blueprints - the game's own catalogue loads, and everything in it "
         "has a mesh the game ships") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_FALSE(Catalogue->All().empty());
  CHECK_FALSE(Catalogue->FoundWithoutSelection().empty());
  for (const EntityBlueprint& Blueprint : Catalogue->All()) {
    CAPTURE(Blueprint.Name);
    CHECK(std::filesystem::exists(std::filesystem::current_path() /
                                  "resources" / "globe" / "mesh" /
                                  Blueprint.Mesh));
  }
}

TEST_CASE("Blueprints - a file that is missing, or isn't JSON, is refused") {
  std::string Why;
  CHECK_FALSE(EntityCatalogue::Load("no_such_blueprints.json", &Why));
  CHECK(Why.find("no_such_blueprints.json") != std::string::npos);

  const std::filesystem::path Broken =
      std::filesystem::temp_directory_path() / "broken_blueprints.json";
  {
    std::ofstream Out(Broken);
    Out << "{ \"blueprints\": [ ";
  }
  CHECK_FALSE(EntityCatalogue::Load(Broken, &Why));
  CHECK(Why.find("broken_blueprints.json") != std::string::npos);
  std::filesystem::remove(Broken);

  RefusalOf("");
  RefusalOf("[ 1, 2, 3 ]");
  RefusalOf(R"({ "destroy_label": "DES" })");
  RefusalOf(R"({ "destroy_label": "DES", "blueprints": {} })");
  RefusalOf(R"({ "blueprints": [] })");
  // a refusal with nowhere to put the reason is still a refusal
  CHECK_FALSE(EntityCatalogue::Parse("", nullptr));
}

TEST_CASE("Blueprints - an entry missing a field, or with one of the wrong "
         "type, is refused by name") {
  CHECK(RefusalOf(WithUnit("")).find("speed") != std::string::npos);
  CHECK(RefusalOf(WithUnit(R"(, "speed": "fast")"))
            .find("wrong type") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ 7 ] })")
            .find("not an object") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES",
                       "blueprints": [ { "label": "X" } ] })")
            .find("name") != std::string::npos);
  CHECK(RefusalOf(WithUnit(R"(, "speed": 0.3, "destroyable": "yes")"))
            .find("destroyable") != std::string::npos);
}

TEST_CASE("Blueprints - values out of range are refused") {
  // the control: as written, the unit is fine
  std::string Why;
  REQUIRE_MESSAGE(EntityCatalogue::Parse(WithUnit(R"(, "speed": 0.3)"), &Why),
                  Why);

  CHECK(RefusalOf(WithUnit(R"(, "speed": 0)")).find("speed") !=
        std::string::npos);
  CHECK(RefusalOf(WithUnit(R"(, "speed": -1)")).find("speed") !=
        std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "c", "label": "C", "archetype": "city", "mesh": "c.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
      "units_per_minute": -5 } ] })")
            .find("units_per_minute") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "U", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
      "health": 100, "range": -0.1, "power": 25, "speed": 0.3 } ] })")
            .find("range") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "U", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0, "pick_height": 0.1,
      "health": 100, "range": 0.1, "power": 25, "speed": 0.3 } ] })")
            .find("pick_radius") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
      "health": 100, "range": 0.1, "power": 25, "speed": 0.3 } ] })")
            .find("empty") != std::string::npos);
}

TEST_CASE("Blueprints - biomes have to be ones the globe has, and at least "
         "one") {
  const std::string Lava = R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "U", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [ "Plains", "Lava" ], "pick_radius": 0.01,
      "pick_height": 0.1, "health": 100, "range": 0.1, "power": 25,
      "speed": 0.3 } ] })";
  CHECK(RefusalOf(Lava).find("Lava") != std::string::npos);

  const std::string Nowhere = R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "U", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [], "pick_radius": 0.01, "pick_height": 0.1,
      "health": 100, "range": 0.1, "power": 25, "speed": 0.3 } ] })";
  CHECK(RefusalOf(Nowhere).find("no biome") != std::string::npos);
}

TEST_CASE("Blueprints - Ice is a biome a blueprint can name") {
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Parse(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "u", "label": "U", "archetype": "unit", "mesh": "u.gltf",
      "biomes": [ "Ice" ], "pick_radius": 0.01, "pick_height": 0.1,
      "health": 100, "range": 0.1, "power": 25, "speed": 0.3 } ] })",
                             nullptr);
  REQUIRE(Catalogue.has_value());
  CHECK(Catalogue->Find("u")->AllowsBiome(BiomeType::Ice));
}

TEST_CASE("Blueprints - an archetype the code has no builder for is "
         "refused") {
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [ {
      "name": "d", "label": "D", "archetype": "dragon", "mesh": "d.gltf",
      "biomes": [ "Plains" ], "pick_radius": 0.01,
      "pick_height": 0.1 } ] })")
            .find("dragon") != std::string::npos);
}

TEST_CASE("Blueprints - only a city trains") {
  CHECK(RefusalOf(WithUnit(R"(, "speed": 0.3, "trains": [ "unit" ])"))
            .find("only a city trains") != std::string::npos);
}

TEST_CASE("Blueprints - two entries by one name are refused") {
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [
      { "name": "c", "label": "C", "archetype": "city", "mesh": "c.gltf",
        "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
        "units_per_minute": 1 },
      { "name": "c", "label": "C2", "archetype": "city", "mesh": "c.gltf",
        "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
        "units_per_minute": 1 } ] })")
            .find("two blueprints") != std::string::npos);
}

TEST_CASE("Blueprints - every name the catalogue refers to has to be one of "
         "its own") {
  CHECK(RefusalOf(R"({ "destroy_label": "DES", "blueprints": [
      { "name": "c", "label": "C", "archetype": "city", "mesh": "c.gltf",
        "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.1,
        "units_per_minute": 1, "trains": [ "ghost" ] } ] })")
            .find("ghost") != std::string::npos);
  CHECK(RefusalOf(R"({ "destroy_label": "DES",
      "found_without_selection": [ "ghost" ], "blueprints": [] })")
            .find("ghost") != std::string::npos);
}
