// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <string>
#include <vector>

#include "sim/Biome.h"
#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/UnitBanners.h"
#include "sim/Villages.h"

// every kind of entity a player can put on the globe, read from
// resources/entities/blueprints.json (EntityCatalogue::DefaultPath). a new
// unit, boat or building is a new entry in that file and a mesh beside the
// others in resources/globe/mesh: nothing in the code names one.
//
// the archetype is the one thing the code does know about, because it is
// which set of components the entity is built with (EntityTemplates::
// BuildCity / BuildUnit) and which of the player's allowances placing one
// spends (Player::AvailableUnits; cities are unlimited)
enum class EntityArchetype : uint8_t { City, Unit };

struct EntityBlueprint {
  // how the entity is named everywhere else: the wheel's spawn commands, a
  // city's "trains" list, the catalogue's "found_without_selection"
  std::string Name;
  // the caption on its interaction wheel button
  std::string Label;
  // a file in resources/globe/mesh. a city may have none, and is drawn as its
  // zone
  std::string Mesh;
  EntityArchetype Archetype = EntityArchetype::Unit;
  // where it may stand, and for a unit where it may walk
  std::vector<BiomeType> Biomes;
  // the cylinder a click picks it by (SelectableComponent), as wide and as
  // tall as the mesh
  float PickRadius = 0.f;
  float PickHeight = 0.f;
  // whether its owner can destroy it from the wheel (DestroyableComponent)
  bool Destroyable = false;
  // what placing one costs its player (Treasury.h), from its optional
  // "cost". nothing without it
  int64_t Cost = 0;
  // its banner, from the "banner" key naming one of the catalogue's
  // "banner_tiers", with Label for its caption. none without the key
  std::optional<BannerSpec> Banner;

  // a city's: unit production, and what it can train from the wheel
  // (ProducesUnitsComponent)
  int UnitsPerMinute = 0;
  std::vector<std::string> Trains;
  // a city's people, from its optional "population": none without one
  PopulationSpec Population;
  // a city's workplaces, from its optional "buildings": none without them
  BuildingsSpec Buildings;
  // its ground and houses, from its optional "zone": none without one
  ZoneSpec Zone;
  // a city's: the fewest tiles between its middle and any other city's, whoever
  // owns it, from its optional "city_spacing". villages don't count. 0 for no
  // limit
  int32_t CitySpacing = 0;
  // what it can build, from its optional "projects"
  std::vector<CityProjectSpec> Projects;
  // the roads it can build, from its optional "road": none without one
  RoadSpec Road;
  // the most of each good it stores, from its optional "storage": no limit
  // without one
  int32_t Storage = kNoStorageLimit;
  // how much of each good it starts with and keeps back, from its optional
  // "starting_stock": none without one
  int32_t StartingStock = 0;
  // a village's, from its optional "village": a city with one is a village,
  // bound to a city (Villages.h)
  std::optional<VillageSpec> Village;
  // a city's: the village blueprint it founds villages from, from its
  // optional "villages". none without it. a village's buildings are the
  // specialisations it may be founded with, each where its "biomes" allow
  std::string Villages;

  // a unit's
  float Health = 0.f;
  float Range = 0.f;
  float Power = 0.f;
  float Speed = 0.f;

  bool AllowsBiome(BiomeType Biome) const;
};

class EntityCatalogue {
 public:
  // nothing in it: no wheel options, and every spawn by name refused
  EntityCatalogue() = default;

  // the whole catalogue or nothing. a file that is not JSON, an entry that
  // is missing a field or has one out of range, two entries by one name, a
  // name in "trains" or "found_without_selection" that no entry has, or a
  // good a job names that "resources" doesn't, is refused with the reason in
  // Error
  static std::optional<EntityCatalogue> Parse(const std::string& Json,
                                              std::string* Error);
  // Parse, from File, refused as well unless EveryGoodMadeAndUsed
  static std::optional<EntityCatalogue> Load(const std::filesystem::path& File,
                                             std::string* Error);

  // resources/entities/blueprints.json, under the working directory as the
  // meshes and shaders are
  static std::filesystem::path DefaultPath();

  // null for a name no entry has
  const EntityBlueprint* Find(const std::string& Name) const;

  // in the order the file lists them
  const std::vector<EntityBlueprint>& All() const { return Blueprints; }

  // what a player can place with nothing selected: the first city has to
  // come from somewhere
  const std::vector<std::string>& FoundWithoutSelection() const {
    return Founding;
  }

  // the caption on the wheel's destroy button
  const std::string& DestroyLabel() const { return DestroyCaption; }

  // every good, from its optional "resources", in the order the file lists
  // them: the order every city's counts of goods are kept in
  const std::vector<ResourceSpec>& Resources() const { return Goods; }

  // what every player starts with, from its optional "starting_money"
  int64_t StartingMoney() const { return Starting; }

 private:
  std::vector<EntityBlueprint> Blueprints;
  std::vector<ResourceSpec> Goods;
  int64_t Starting = 0;
  std::vector<std::string> Founding;
  std::string DestroyCaption;
};

// whether every one of Catalogue's goods is made by some job, and used up by
// a job's inputs or upkeep, a class's needs or a project's materials. the
// first that isn't is named in Error. a game's own file is held to this
// (EntityCatalogue::Load), so no good is made for nothing or wanted from
// nowhere
bool EveryGoodMadeAndUsed(const EntityCatalogue& Catalogue,
                          std::string* Error);
