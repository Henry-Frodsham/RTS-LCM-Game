// Copyright (c) 2026 Henry Frodsham
#include "sim/EntityBlueprints.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

bool EntityBlueprint::AllowsBiome(BiomeType Biome) const {
  return std::find(Biomes.begin(), Biomes.end(), Biome) != Biomes.end();
}

namespace {
using Json = nlohmann::json;

// as BiomeType names them, Count aside
constexpr std::array<std::pair<const char*, BiomeType>, 7> kBiomeNames = {{
    {"Ocean", BiomeType::Ocean},
    {"Plains", BiomeType::Plains},
    {"Forest", BiomeType::Forest},
    {"Desert", BiomeType::Desert},
    {"Tundra", BiomeType::Tundra},
    {"Mountain", BiomeType::Mountain},
    {"Ice", BiomeType::Ice},
}};

// a day of game time
constexpr float kMaxSecondsPerPerson = 86400.f;
// bounds on a city's "gathering", so the work towards a unit fits in 64 bits
// (CityStockComponent) however many people the city has
constexpr int32_t kMaxRings = 8;
constexpr int32_t kMaxYield = 10000;

bool Fail(std::string* Error, std::string Why) {
  if (Error != nullptr) {
    *Error = std::move(Why);
  }
  return false;
}

// Key out of Entry as a T, or a reason why not
template <typename T>
bool Read(const Json& Entry, const char* Key, const std::string& Where,
          T* Out, std::string* Error) {
  const auto Found = Entry.find(Key);
  if (Found == Entry.end()) {
    return Fail(Error, Where + " has no \"" + Key + "\"");
  }
  try {
    *Out = Found->get<T>();
  } catch (const Json::exception&) {
    return Fail(Error, Where + "'s \"" + Key + "\" is the wrong type");
  }
  return true;
}

bool ReadPositive(const Json& Entry, const char* Key, const std::string& Where,
                  float* Out, std::string* Error) {
  if (!Read(Entry, Key, Where, Out, Error)) {
    return false;
  }
  if (!(*Out > 0.f)) {
    return Fail(Error, Where + "'s \"" + Key + "\" must be above zero");
  }
  return true;
}

bool ReadBiomes(const Json& Entry, const std::string& Where,
                std::vector<BiomeType>* Out, std::string* Error) {
  std::vector<std::string> Names;
  if (!Read(Entry, "biomes", Where, &Names, Error)) {
    return false;
  }
  if (Names.empty()) {
    return Fail(Error, Where + " can stand on no biome at all");
  }
  for (const std::string& Name : Names) {
    const auto Known =
        std::find_if(kBiomeNames.begin(), kBiomeNames.end(),
                     [&Name](const auto& Pair) { return Name == Pair.first; });
    if (Known == kBiomeNames.end()) {
      return Fail(Error, Where + " names a biome there is none of: " + Name);
    }
    Out->push_back(Known->second);
  }
  return true;
}

// a city's "population": its "start" heads, "seconds_per_person" between
// new ones, and a "mix" of percentages by class (kSocialClassNames) adding up
// to 100. a class the mix leaves out has a share of 0. an optional
// "capacity" is the most heads it holds; without one it has no limit
bool ReadPopulation(const Json& Entry, const std::string& Where,
                    PopulationSpec* Out, std::string* Error) {
  const auto Found = Entry.find("population");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"population\" is not an object");
  }
  const std::string Inner = Where + "'s population";
  if (!Read(*Found, "start", Inner, &Out->Start, Error) ||
      !ReadPositive(*Found, "seconds_per_person", Inner,
                    &Out->SecondsPerPerson, Error)) {
    return false;
  }
  if (Out->Start < 0) {
    return Fail(Error, Inner + " starts below zero");
  }
  if (Found->contains("capacity")) {
    if (!Read(*Found, "capacity", Inner, &Out->Capacity, Error)) {
      return false;
    }
    if (Out->Capacity < Out->Start) {
      return Fail(Error, Inner + " starts above its \"capacity\"");
    }
  }
  // so the ticks between heads (StartingPopulation) fit in 32 bits
  if (Out->SecondsPerPerson > kMaxSecondsPerPerson) {
    return Fail(Error, Inner + " grows too slowly to count in ticks");
  }
  const auto Mix = Found->find("mix");
  if (Mix == Found->end() || !Mix->is_object()) {
    return Fail(Error, Inner + " has no \"mix\" object");
  }
  int32_t Sum = 0;
  for (const auto& [Key, Share] : Mix->items()) {
    const auto Known = std::find_if(
        kSocialClassNames.begin(), kSocialClassNames.end(),
        [&Key](const SocialClassName& Name) { return Key == Name.Key; });
    if (Known == kSocialClassNames.end()) {
      return Fail(Error, Inner + " names a class there is none of: " + Key);
    }
    int32_t Percent = 0;
    if (!Read(*Mix, Key.c_str(), Inner + "'s mix", &Percent, Error)) {
      return false;
    }
    if (Percent < 0 || Percent > 100) {
      return Fail(Error, Inner + "'s \"" + Key + "\" is not 0 to 100");
    }
    Out->Mix[Known - kSocialClassNames.begin()] = Percent;
    Sum += Percent;
  }
  if (Sum != 100) {
    return Fail(Error, Inner + "'s mix adds up to " + std::to_string(Sum) +
                           ", not 100");
  }
  return true;
}

// a city's "gathering": the "rings" of tiles around it that are its land,
// and "per_minute", each biome's yield of each resource (kResources). a
// biome or resource it leaves out yields nothing
bool ReadGathering(const Json& Entry, const std::string& Where,
                   GatheringSpec* Out, std::string* Error) {
  const auto Found = Entry.find("gathering");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"gathering\" is not an object");
  }
  const std::string Inner = Where + "'s gathering";
  if (!Read(*Found, "rings", Inner, &Out->Rings, Error)) {
    return false;
  }
  if (Out->Rings < 0 || Out->Rings > kMaxRings) {
    return Fail(Error, Inner + "'s \"rings\" is not 0 to " +
                           std::to_string(kMaxRings));
  }
  const auto Yields = Found->find("per_minute");
  if (Yields == Found->end() || !Yields->is_object()) {
    return Fail(Error, Inner + " has no \"per_minute\" object");
  }
  for (const auto& [Biome, Resources] : Yields->items()) {
    const auto KnownBiome = std::find_if(
        kBiomeNames.begin(), kBiomeNames.end(),
        [&Biome](const auto& Pair) { return Biome == Pair.first; });
    if (KnownBiome == kBiomeNames.end()) {
      return Fail(Error, Inner + " names a biome there is none of: " + Biome);
    }
    if (!Resources.is_object()) {
      return Fail(Error, Inner + "'s \"" + Biome + "\" is not an object");
    }
    ResourceCounts& Into =
        Out->Yields[static_cast<std::size_t>(KnownBiome->second)];
    for (const auto& [Key, Yield] : Resources.items()) {
      const auto Known = std::find_if(
          kResources.begin(), kResources.end(),
          [&Key](const ResourceInfo& Info) { return Key == Info.Key; });
      if (Known == kResources.end()) {
        return Fail(Error,
                    Inner + " names a resource there is none of: " + Key);
      }
      int32_t PerMinute = 0;
      if (!Read(Resources, Key.c_str(), Inner + "'s " + Biome, &PerMinute,
                Error)) {
        return false;
      }
      if (PerMinute < 0 || PerMinute > kMaxYield) {
        return Fail(Error, Inner + "'s " + Biome + " \"" + Key +
                               "\" is not 0 to " + std::to_string(kMaxYield));
      }
      Into[Known - kResources.begin()] = PerMinute;
    }
  }
  return true;
}

// a city's "zone": its "radius" at its starting capacity, the
// "people_per_house" each house drawn stands for, and the "house_mesh" in
// resources/globe/mesh they are drawn with
bool ReadZone(const Json& Entry, const std::string& Where, ZoneSpec* Out,
              std::string* Error) {
  const auto Found = Entry.find("zone");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"zone\" is not an object");
  }
  const std::string Inner = Where + "'s zone";
  if (!ReadPositive(*Found, "radius", Inner, &Out->Radius, Error) ||
      !Read(*Found, "people_per_house", Inner, &Out->PeoplePerHouse, Error) ||
      !Read(*Found, "house_mesh", Inner, &Out->HouseMesh, Error)) {
    return false;
  }
  if (Out->PeoplePerHouse <= 0) {
    return Fail(Error, Inner + "'s \"people_per_house\" must be above zero");
  }
  if (Out->HouseMesh.empty()) {
    return Fail(Error, Inner + " has an empty \"house_mesh\"");
  }
  return true;
}

// a city's "projects": each a "name", a "label" for its button, the
// "seconds" it takes and the "capacity" it adds when done. no two alike
bool ReadProjects(const Json& Entry, const std::string& Where,
                  std::vector<CityProjectSpec>* Out, std::string* Error) {
  const auto Found = Entry.find("projects");
  if (!Found->is_array()) {
    return Fail(Error, Where + "'s \"projects\" is not a list");
  }
  for (const Json& Project : *Found) {
    const std::string Inner = Where + "'s project " +
                              std::to_string(Out->size());
    if (!Project.is_object()) {
      return Fail(Error, Inner + " is not an object");
    }
    CityProjectSpec Spec;
    if (!Read(Project, "name", Inner, &Spec.Name, Error) ||
        !Read(Project, "label", Inner, &Spec.Label, Error) ||
        !ReadPositive(Project, "seconds", Inner, &Spec.Seconds, Error) ||
        !Read(Project, "capacity", Inner, &Spec.Capacity, Error)) {
      return false;
    }
    if (Spec.Name.empty() || Spec.Label.empty()) {
      return Fail(Error, Inner + " has an empty name or label");
    }
    // so its ticks (CityProjectsComponent::Start) fit in 32 bits
    if (Spec.Seconds > kMaxSecondsPerPerson) {
      return Fail(Error, Inner + " takes too long to count in ticks");
    }
    if (Spec.Capacity < 0) {
      return Fail(Error, Inner + "'s \"capacity\" is below zero");
    }
    for (const CityProjectSpec& Earlier : *Out) {
      if (Earlier.Name == Spec.Name) {
        return Fail(Error, Where + " has two projects called \"" +
                               Spec.Name + "\"");
      }
    }
    Out->push_back(std::move(Spec));
  }
  return true;
}

using BannerTiers = std::map<std::string, BannerTier>;

// the catalogue's "banner_tiers": each a name for when its banners shrink and
// go (BannerTier). optional, as is either distance in a tier, but a tier that
// shrinks has to go somewhere further out
bool ReadBannerTiers(const Json& Root, BannerTiers* Out, std::string* Error) {
  const auto Found = Root.find("banner_tiers");
  if (Found == Root.end()) {
    return true;
  }
  if (!Found->is_object()) {
    return Fail(Error, "\"banner_tiers\" is not an object");
  }
  for (const auto& [Name, Entry] : Found->items()) {
    const std::string Where = "banner tier \"" + Name + "\"";
    if (!Entry.is_object()) {
      return Fail(Error, Where + " is not an object");
    }
    BannerTier Tier;
    if ((Entry.contains("shrink_from") &&
         !ReadPositive(Entry, "shrink_from", Where, &Tier.ShrinkFrom,
                       Error)) ||
        (Entry.contains("hide_from") &&
         !ReadPositive(Entry, "hide_from", Where, &Tier.HideFrom, Error))) {
      return false;
    }
    if (Entry.contains("shrink_from") && !Entry.contains("hide_from")) {
      return Fail(Error, Where + " shrinks but never hides");
    }
    if (Tier.ShrinkFrom > Tier.HideFrom) {
      return Fail(Error, Where + " hides before it shrinks");
    }
    (*Out)[Name] = Tier;
  }
  return true;
}

bool ReadBlueprint(const Json& Entry, std::size_t Index,
                   const BannerTiers& Tiers, EntityBlueprint* Out,
                   std::string* Error) {
  std::string Where = "blueprint " + std::to_string(Index);
  if (!Entry.is_object()) {
    return Fail(Error, Where + " is not an object");
  }
  if (!Read(Entry, "name", Where, &Out->Name, Error)) {
    return false;
  }
  if (Out->Name.empty()) {
    return Fail(Error, Where + " has an empty name");
  }
  Where = "blueprint \"" + Out->Name + "\"";

  std::string Archetype;
  if (!Read(Entry, "label", Where, &Out->Label, Error) ||
      (Entry.contains("mesh") &&
       !Read(Entry, "mesh", Where, &Out->Mesh, Error)) ||
      !Read(Entry, "archetype", Where, &Archetype, Error) ||
      !ReadBiomes(Entry, Where, &Out->Biomes, Error) ||
      !ReadPositive(Entry, "pick_radius", Where, &Out->PickRadius, Error) ||
      !ReadPositive(Entry, "pick_height", Where, &Out->PickHeight, Error)) {
    return false;
  }
  if (Out->Label.empty() || (Entry.contains("mesh") && Out->Mesh.empty())) {
    return Fail(Error, Where + " has an empty label or mesh");
  }
  if (Entry.contains("destroyable") &&
      !Read(Entry, "destroyable", Where, &Out->Destroyable, Error)) {
    return false;
  }
  if (Entry.contains("banner")) {
    std::string TierName;
    if (!Read(Entry, "banner", Where, &TierName, Error)) {
      return false;
    }
    const auto Tier = Tiers.find(TierName);
    if (Tier == Tiers.end()) {
      return Fail(Error, Where + " names a banner tier there is none of: " +
                             TierName);
    }
    Out->Banner = BannerSpec{Tier->second, Out->Label};
  }

  if (Archetype == "city") {
    Out->Archetype = EntityArchetype::City;
    if (!Read(Entry, "units_per_minute", Where, &Out->UnitsPerMinute,
              Error)) {
      return false;
    }
    if (Out->UnitsPerMinute < 0) {
      return Fail(Error, Where + "'s \"units_per_minute\" is below zero");
    }
    if (Entry.contains("trains") &&
        !Read(Entry, "trains", Where, &Out->Trains, Error)) {
      return false;
    }
    if (Entry.contains("population") &&
        !ReadPopulation(Entry, Where, &Out->Population, Error)) {
      return false;
    }
    if (Entry.contains("gathering") &&
        !ReadGathering(Entry, Where, &Out->Gathering, Error)) {
      return false;
    }
    if (Entry.contains("zone") &&
        !ReadZone(Entry, Where, &Out->Zone, Error)) {
      return false;
    }
    if (Entry.contains("projects") &&
        !ReadProjects(Entry, Where, &Out->Projects, Error)) {
      return false;
    }
    return true;
  }
  if (Archetype == "unit") {
    Out->Archetype = EntityArchetype::Unit;
    if (!ReadPositive(Entry, "health", Where, &Out->Health, Error) ||
        !ReadPositive(Entry, "speed", Where, &Out->Speed, Error) ||
        !Read(Entry, "range", Where, &Out->Range, Error) ||
        !Read(Entry, "power", Where, &Out->Power, Error)) {
      return false;
    }
    if (Out->Range < 0.f || Out->Power < 0.f) {
      return Fail(Error, Where + "'s range and power can't be below zero");
    }
    if (Entry.contains("trains")) {
      return Fail(Error, Where + " is a unit, and only a city trains");
    }
    if (Entry.contains("population")) {
      return Fail(Error, Where + " is a unit, and only a city has people");
    }
    if (Entry.contains("gathering")) {
      return Fail(Error, Where + " is a unit, and only a city gathers");
    }
    if (Entry.contains("zone") || Entry.contains("projects")) {
      return Fail(Error, Where + " is a unit, and only a city has a zone and "
                                 "projects");
    }
    if (Out->Mesh.empty()) {
      return Fail(Error, Where + " is a unit, and has no \"mesh\"");
    }
    return true;
  }
  return Fail(Error, Where + " has an archetype that is neither \"city\" " +
                         "nor \"unit\": " + Archetype);
}
}  // namespace

std::optional<EntityCatalogue> EntityCatalogue::Parse(const std::string& Text,
                                                      std::string* Error) {
  const Json Root = Json::parse(Text, nullptr, false);
  if (Root.is_discarded() || !Root.is_object()) {
    Fail(Error, "the blueprints are not a JSON object");
    return std::nullopt;
  }

  EntityCatalogue Catalogue;
  const auto Entries = Root.find("blueprints");
  if (Entries == Root.end() || !Entries->is_array()) {
    Fail(Error, "the blueprints have no \"blueprints\" list");
    return std::nullopt;
  }
  BannerTiers Tiers;
  if (!ReadBannerTiers(Root, &Tiers, Error)) {
    return std::nullopt;
  }
  std::set<std::string> Names;
  for (std::size_t i = 0; i < Entries->size(); ++i) {
    EntityBlueprint Blueprint;
    if (!ReadBlueprint((*Entries)[i], i, Tiers, &Blueprint, Error)) {
      return std::nullopt;
    }
    if (!Names.insert(Blueprint.Name).second) {
      Fail(Error, "two blueprints are called \"" + Blueprint.Name + "\"");
      return std::nullopt;
    }
    Catalogue.Blueprints.push_back(std::move(Blueprint));
  }

  if (!Read(Root, "destroy_label", "the blueprints",
            &Catalogue.DestroyCaption, Error)) {
    return std::nullopt;
  }
  if (Root.contains("found_without_selection") &&
      !Read(Root, "found_without_selection", "the blueprints",
            &Catalogue.Founding, Error)) {
    return std::nullopt;
  }

  // every name the catalogue refers to has to be one of its own, or a
  // button would be offered for something nobody can build
  for (const std::string& Name : Catalogue.Founding) {
    if (!Names.count(Name)) {
      Fail(Error, "\"found_without_selection\" names a blueprint there is "
                  "none of: " + Name);
      return std::nullopt;
    }
  }
  for (const EntityBlueprint& Blueprint : Catalogue.Blueprints) {
    for (const std::string& Name : Blueprint.Trains) {
      if (!Names.count(Name)) {
        Fail(Error, "blueprint \"" + Blueprint.Name +
                        "\" trains a blueprint there is none of: " + Name);
        return std::nullopt;
      }
    }
  }
  return Catalogue;
}

std::optional<EntityCatalogue> EntityCatalogue::Load(
    const std::filesystem::path& File, std::string* Error) {
  std::ifstream In(File, std::ios::binary);
  if (!In) {
    Fail(Error, File.string() + " could not be opened");
    return std::nullopt;
  }
  const std::string Text((std::istreambuf_iterator<char>(In)),
                         std::istreambuf_iterator<char>());
  std::string Why;
  std::optional<EntityCatalogue> Catalogue = Parse(Text, &Why);
  if (!Catalogue) {
    Fail(Error, File.string() + ": " + Why);
  }
  return Catalogue;
}

std::filesystem::path EntityCatalogue::DefaultPath() {
  return std::filesystem::current_path() / "resources" / "entities" /
         "blueprints.json";
}

const EntityBlueprint* EntityCatalogue::Find(const std::string& Name) const {
  const auto Found = std::find_if(
      Blueprints.begin(), Blueprints.end(),
      [&Name](const EntityBlueprint& B) { return B.Name == Name; });
  return Found == Blueprints.end() ? nullptr : &*Found;
}
