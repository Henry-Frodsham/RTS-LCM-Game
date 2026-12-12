// Copyright (c) 2026 Henry Frodsham
#include "sim/EntityBlueprints.h"

#include <algorithm>
#include <array>
#include <cmath>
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
// bounds on a city's "jobs", so the work towards a unit fits in 64 bits
// (CityStockComponent) however many people the city has
constexpr int32_t kMaxRings = 8;
constexpr int32_t kMaxYield = 10000;
// the most anything can cost, or a player start with, so sums of money stay
// far inside 64 bits
constexpr int64_t kMaxMoney = 1000000000000;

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

// an optional Key of money, 0 to kMaxMoney. Out keeps its value without it
bool ReadMoney(const Json& Entry, const char* Key, const std::string& Where,
               int64_t* Out, std::string* Error) {
  if (!Entry.contains(Key)) {
    return true;
  }
  if (!Read(Entry, Key, Where, Out, Error)) {
    return false;
  }
  if (*Out < 0 || *Out > kMaxMoney) {
    return Fail(Error, Where + "'s \"" + Key + "\" is not 0 to " +
                           std::to_string(kMaxMoney));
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

// Table (an object of numbers, each named by a key in Names) into Out, as
// long as Names, at each name's index, scaled by Scale and rounded. a name it
// leaves out is 0
template <typename NameList, typename Counts>
bool ReadTable(const Json& Table, const std::string& Where,
               const NameList& Names, float Scale, Counts* Out,
               std::string* Error) {
  if (!Table.is_object()) {
    return Fail(Error, Where + " is not an object");
  }
  for (const auto& [Key, Value] : Table.items()) {
    const auto Known = std::find(Names.begin(), Names.end(), Key);
    if (Known == Names.end()) {
      return Fail(Error, Where + " names what there is none of: " + Key);
    }
    if (!Value.is_number()) {
      return Fail(Error, Where + "'s \"" + Key + "\" is the wrong type");
    }
    const double Scaled = Value.get<double>() * Scale;
    if (Scaled < 0.0 || Scaled > kMaxYield) {
      return Fail(Error, Where + "'s \"" + Key + "\" is out of range");
    }
    (*Out)[Known - Names.begin()] = static_cast<int32_t>(std::lround(Scaled));
  }
  return true;
}

// a city's "population": its "start" heads, "seconds_per_person" between
// new ones, and a "mix" of percentages by class (kSocialClassNames) adding up
// to 100. a class the mix leaves out has a share of 0. an optional
// "capacity" is the most heads it holds; without one it has no limit. its
// optional "needs" are by class, each the hundredths of Goods one head uses
// up a minute; a class or good they leave out needs none. its optional
// "taxes" are by class too: what one employed head pays a minute, to the
// hundredth. and its optional "trade", by class: the percent, to the
// hundredth, each head of a trading class adds to its player's sale prices
bool ReadPopulation(const Json& Entry, const std::string& Where,
                    const std::vector<ResourceSpec>& Goods,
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
  std::array<const char*, kSocialClassCount> Classes{};
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Classes[c] = kSocialClassNames[c].Key;
  }
  if (Found->contains("taxes") &&
      !ReadTable((*Found)["taxes"], Inner + "'s taxes", Classes, 100.f,
                 &Out->Taxes, Error)) {
    return false;
  }
  if (Found->contains("trade") &&
      !ReadTable((*Found)["trade"], Inner + "'s trade", Classes, 100.f,
                 &Out->Trade, Error)) {
    return false;
  }
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
  for (ResourceCounts& Each : Out->Needs) Each.assign(Goods.size(), 0);
  const auto Needs = Found->find("needs");
  if (Needs == Found->end()) {
    return true;
  }
  if (!Needs->is_object()) {
    return Fail(Error, Inner + "'s \"needs\" is not an object");
  }
  for (const auto& [Key, Table] : Needs->items()) {
    const auto Known = std::find_if(
        kSocialClassNames.begin(), kSocialClassNames.end(),
        [&Key](const SocialClassName& Name) { return Key == Name.Key; });
    if (Known == kSocialClassNames.end()) {
      return Fail(Error, Inner + "'s needs name a class there is none of: " +
                             Key);
    }
    if (!ReadTable(Table, Inner + "'s " + Key + " needs", Resources, 100.f,
                   &Out->Needs[Known - kSocialClassNames.begin()], Error)) {
      return false;
    }
  }
  return true;
}

// the catalogue's "resources": each a "key" jobs name it by, a "label" and
// a "base_price" from 1 to kMaxBasePrice. no two by one key. optional, and
// none without it
bool ReadResources(const Json& Root, std::vector<ResourceSpec>* Out,
                   std::string* Error) {
  const auto Found = Root.find("resources");
  if (Found == Root.end()) {
    return true;
  }
  if (!Found->is_array()) {
    return Fail(Error, "\"resources\" is not a list");
  }
  for (const Json& Entry : *Found) {
    const std::string Where = "resource " + std::to_string(Out->size());
    if (!Entry.is_object()) {
      return Fail(Error, Where + " is not an object");
    }
    ResourceSpec Spec;
    if (!Read(Entry, "key", Where, &Spec.Key, Error) ||
        !Read(Entry, "label", Where, &Spec.Label, Error) ||
        !Read(Entry, "base_price", Where, &Spec.BasePrice, Error)) {
      return false;
    }
    if (Spec.Key.empty() || Spec.Label.empty()) {
      return Fail(Error, Where + " has an empty key or label");
    }
    if (Spec.BasePrice < 1 || Spec.BasePrice > kMaxBasePrice) {
      return Fail(Error, Where + "'s \"base_price\" is not 1 to " +
                             std::to_string(kMaxBasePrice));
    }
    if (FindResource(*Out, Spec.Key)) {
      return Fail(Error, "two resources are called \"" + Spec.Key + "\"");
    }
    Out->push_back(std::move(Spec));
  }
  return true;
}

// a city's "jobs": its "slots" in all to begin with, an optional
// "per_hundred" more for every 100 people (0 to 100, none without it), the
// "rings" of tiles round it that
// are its land, an optional "without_upkeep" percent of its pace a worker
// keeps with no upkeep (100 without it), and a "list" of kinds of job in
// priority order. each has a
// "name", a "label", the "class" that works it, and either "fixed" slots or
// "weights" by biome to share the rest by. "per_minute" is what one worker
// brings in of each resource, to the hundredth, "inputs" what one uses up
// doing so and "upkeep" what one wears out, each naming Goods by key;
// "security" what one adds, and "mode" how it is worked to begin with
// (kJobModeNames, "auto" without it)
bool ReadJobs(const Json& Entry, const std::string& Where,
              const std::vector<ResourceSpec>& Goods, JobsSpec* Out,
              std::string* Error) {
  const auto Found = Entry.find("jobs");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"jobs\" is not an object");
  }
  const std::string Inner = Where + "'s jobs";
  if (!Read(*Found, "slots", Inner, &Out->Slots, Error) ||
      !Read(*Found, "rings", Inner, &Out->Rings, Error)) {
    return false;
  }
  if (Out->Slots < 0) {
    return Fail(Error, Inner + " have fewer than no \"slots\"");
  }
  if (Found->contains("per_hundred") &&
      !Read(*Found, "per_hundred", Inner, &Out->PerHundred, Error)) {
    return false;
  }
  if (Out->PerHundred < 0 || Out->PerHundred > 100) {
    return Fail(Error, Inner + "' \"per_hundred\" is not 0 to 100");
  }
  if (Out->Rings < 0 || Out->Rings > kMaxRings) {
    return Fail(Error, Inner + "' \"rings\" is not 0 to " +
                           std::to_string(kMaxRings));
  }
  if (Found->contains("without_upkeep") &&
      !Read(*Found, "without_upkeep", Inner, &Out->WithoutUpkeep, Error)) {
    return false;
  }
  if (Out->WithoutUpkeep < 0 || Out->WithoutUpkeep > 100) {
    return Fail(Error, Inner + "' \"without_upkeep\" is not 0 to 100");
  }
  const auto List = Found->find("list");
  if (List == Found->end() || !List->is_array()) {
    return Fail(Error, Inner + " have no \"list\"");
  }
  std::array<const char*, kBiomeCount> Biomes{};
  for (const auto& [Name, Biome] : kBiomeNames) {
    Biomes[static_cast<std::size_t>(Biome)] = Name;
  }
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
  int64_t FixedSlots = 0;
  for (const Json& Item : *List) {
    const std::string Job = Inner + "' job " + std::to_string(Out->Jobs.size());
    if (!Item.is_object()) {
      return Fail(Error, Job + " is not an object");
    }
    JobSpec Spec;
    std::string Class;
    if (!Read(Item, "name", Job, &Spec.Name, Error) ||
        !Read(Item, "label", Job, &Spec.Label, Error) ||
        !Read(Item, "class", Job, &Class, Error)) {
      return false;
    }
    if (Spec.Name.empty() || Spec.Label.empty()) {
      return Fail(Error, Job + " has an empty name or label");
    }
    const auto Known = std::find_if(
        kSocialClassNames.begin(), kSocialClassNames.end(),
        [&Class](const SocialClassName& Name) { return Class == Name.Key; });
    if (Known == kSocialClassNames.end()) {
      return Fail(Error, Job + " names a class there is none of: " + Class);
    }
    Spec.Class = static_cast<SocialClass>(Known - kSocialClassNames.begin());
    const bool Fixed = Item.contains("fixed");
    if (Fixed == Item.contains("weights")) {
      return Fail(Error, Job + " needs either \"fixed\" slots or "
                               "\"weights\", and not both");
    }
    if (Fixed && !Read(Item, "fixed", Job, &Spec.Fixed, Error)) {
      return false;
    }
    if (Fixed && Spec.Fixed <= 0) {
      return Fail(Error, Job + "'s \"fixed\" must be above zero");
    }
    FixedSlots += Spec.Fixed;
    if (!Fixed && !ReadTable(Item["weights"], Job + "'s weights", Biomes, 1.f,
                             &Spec.Weights, Error)) {
      return false;
    }
    const std::array<std::pair<const char*, ResourceCounts*>, 3> Rates = {{
        {"per_minute", &Spec.PerMinute},
        {"inputs", &Spec.Inputs},
        {"upkeep", &Spec.Upkeep},
    }};
    for (const auto& [Key, Rate] : Rates) {
      Rate->assign(Resources.size(), 0);
      if (Item.contains(Key) &&
          !ReadTable(Item[Key], Job + "'s " + Key, Resources, 100.f, Rate,
                     Error)) {
        return false;
      }
    }
    if (Item.contains("security") &&
        !Read(Item, "security", Job, &Spec.Security, Error)) {
      return false;
    }
    if (Spec.Security < 0 || Spec.Security > kMaxYield) {
      return Fail(Error, Job + "'s \"security\" is out of range");
    }
    if (Item.contains("mode")) {
      std::string Mode;
      if (!Read(Item, "mode", Job, &Mode, Error)) {
        return false;
      }
      const auto Named = std::find_if(
          kJobModeNames.begin(), kJobModeNames.end(),
          [&Mode](const JobModeName& Name) { return Mode == Name.Key; });
      if (Named == kJobModeNames.end()) {
        return Fail(Error, Job + " names a mode there is none of: " + Mode);
      }
      Spec.Mode = static_cast<JobMode>(Named - kJobModeNames.begin());
    }
    for (const JobSpec& Earlier : Out->Jobs) {
      if (Earlier.Name == Spec.Name) {
        return Fail(Error, Inner + " have two called \"" + Spec.Name + "\"");
      }
    }
    Out->Jobs.push_back(std::move(Spec));
  }
  if (FixedSlots > Out->Slots) {
    return Fail(Error, Inner + "' fixed slots are more than its \"slots\"");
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
// "seconds" it takes and the "capacity" it adds when done, and optionally
// the "materials" it takes from the stock to start, whole units of Goods by
// key, and the job "slots" and "storage" (of each good) it adds when done.
// no two alike
bool ReadProjects(const Json& Entry, const std::string& Where,
                  const std::vector<ResourceSpec>& Goods,
                  std::vector<CityProjectSpec>* Out, std::string* Error) {
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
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
        !Read(Project, "capacity", Inner, &Spec.Capacity, Error) ||
        !ReadMoney(Project, "cost", Inner, &Spec.Cost, Error)) {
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
    // none at all without them
    if (Project.contains("materials")) {
      Spec.Materials.assign(Goods.size(), 0);
      if (!ReadTable(Project["materials"], Inner + "'s materials", Resources,
                     1.f, &Spec.Materials, Error)) {
        return false;
      }
    }
    if (Project.contains("slots") &&
        !Read(Project, "slots", Inner, &Spec.Slots, Error)) {
      return false;
    }
    if (Spec.Slots < 0 || Spec.Slots > kMaxYield) {
      return Fail(Error, Inner + "'s \"slots\" is out of range");
    }
    if (Project.contains("storage") &&
        !Read(Project, "storage", Inner, &Spec.Storage, Error)) {
      return false;
    }
    if (Spec.Storage < 0) {
      return Fail(Error, Inner + "'s \"storage\" is below zero");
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
                   const BannerTiers& Tiers,
                   const std::vector<ResourceSpec>& Goods,
                   EntityBlueprint* Out, std::string* Error) {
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
  if ((Entry.contains("destroyable") &&
       !Read(Entry, "destroyable", Where, &Out->Destroyable, Error)) ||
      !ReadMoney(Entry, "cost", Where, &Out->Cost, Error)) {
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
    if (Entry.contains("storage") &&
        !Read(Entry, "storage", Where, &Out->Storage, Error)) {
      return false;
    }
    if (Out->Storage < 0) {
      return Fail(Error, Where + "'s \"storage\" is below zero");
    }
    if (Entry.contains("starting_stock") &&
        !Read(Entry, "starting_stock", Where, &Out->StartingStock, Error)) {
      return false;
    }
    if (Out->StartingStock < 0 || Out->StartingStock > Out->Storage) {
      return Fail(Error, Where + "'s \"starting_stock\" is not 0 to its "
                                 "storage");
    }
    if (Entry.contains("population") &&
        !ReadPopulation(Entry, Where, Goods, &Out->Population, Error)) {
      return false;
    }
    if (Entry.contains("jobs") &&
        !ReadJobs(Entry, Where, Goods, &Out->Jobs, Error)) {
      return false;
    }
    if (Entry.contains("zone") &&
        !ReadZone(Entry, Where, &Out->Zone, Error)) {
      return false;
    }
    if (Entry.contains("projects") &&
        !ReadProjects(Entry, Where, Goods, &Out->Projects, Error)) {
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
    if (Entry.contains("jobs")) {
      return Fail(Error, Where + " is a unit, and only a city has jobs");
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
  if (!ReadBannerTiers(Root, &Tiers, Error) ||
      !ReadResources(Root, &Catalogue.Goods, Error)) {
    return std::nullopt;
  }
  std::set<std::string> Names;
  for (std::size_t i = 0; i < Entries->size(); ++i) {
    EntityBlueprint Blueprint;
    if (!ReadBlueprint((*Entries)[i], i, Tiers, Catalogue.Goods, &Blueprint,
                       Error)) {
      return std::nullopt;
    }
    if (!Names.insert(Blueprint.Name).second) {
      Fail(Error, "two blueprints are called \"" + Blueprint.Name + "\"");
      return std::nullopt;
    }
    Catalogue.Blueprints.push_back(std::move(Blueprint));
  }

  if (!Read(Root, "destroy_label", "the blueprints",
            &Catalogue.DestroyCaption, Error) ||
      !ReadMoney(Root, "starting_money", "the blueprints",
                 &Catalogue.Starting, Error)) {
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
  if (Catalogue && !EveryGoodMadeAndUsed(*Catalogue, &Why)) {
    Catalogue.reset();
  }
  if (!Catalogue) {
    Fail(Error, File.string() + ": " + Why);
  }
  return Catalogue;
}

bool EveryGoodMadeAndUsed(const EntityCatalogue& Catalogue,
                          std::string* Error) {
  const auto Has = [](const std::vector<int32_t>& Rates, std::size_t r) {
    return r < Rates.size() && Rates[r] > 0;
  };
  for (std::size_t r = 0; r < Catalogue.Resources().size(); ++r) {
    bool Made = false;
    bool Used = false;
    for (const EntityBlueprint& Blueprint : Catalogue.All()) {
      for (const JobSpec& Job : Blueprint.Jobs.Jobs) {
        Made = Made || Has(Job.PerMinute, r);
        Used = Used || Has(Job.Inputs, r) || Has(Job.Upkeep, r);
      }
      for (const ResourceCounts& Needs : Blueprint.Population.Needs) {
        Used = Used || Has(Needs, r);
      }
      for (const CityProjectSpec& Project : Blueprint.Projects) {
        Used = Used || Has(Project.Materials, r);
      }
    }
    const std::string& Key = Catalogue.Resources()[r].Key;
    if (!Made) return Fail(Error, Key + " is made by no job");
    if (!Used) return Fail(Error, Key + " is used by nothing");
  }
  return true;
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
