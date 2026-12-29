// Copyright (c) 2026 Henry Frodsham
#include "sim/EntityBlueprints.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

bool EntityBlueprint::AllowsBiome(BiomeType Biome) const {
  return std::find(Biomes.begin(), Biomes.end(), Biome) != Biomes.end();
}

namespace {
using Json = nlohmann::json;

// a day of game time
constexpr float kMaxSecondsPerPerson = 86400.f;
// bounds on a city's "buildings", so the work towards a unit fits in 64 bits
// (CityStockComponent) however many people the city has
constexpr int32_t kMaxRings = 8;
// the furthest a settlement's placing rules reach, in tiles
constexpr int32_t kMaxPlacingTiles = 1000;
constexpr int32_t kMaxYield = 10000;
// the most markets a caravan may trade in on a trip
constexpr int32_t kMaxStops = 16;
constexpr int32_t kMaxFleet = 16;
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
    const std::optional<BiomeType> Known = BiomeFromName(Name);
    if (!Known) {
      return Fail(Error, Where + " names a biome there is none of: " + Name);
    }
    Out->push_back(*Known);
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

// one stratum of a class's needs: an object of amounts a head a minute, to
// the hundredth, each keyed by a good or by goods that substitute for each
// other, joined by "|" ("meat|fish")
bool ReadNeeds(const Json& Table, const std::string& Where,
               const std::vector<std::string>& Resources,
               std::vector<NeedSpec>* Out, std::string* Error) {
  if (!Table.is_object()) return Fail(Error, Where + " are not an object");
  for (const auto& [Key, Value] : Table.items()) {
    NeedSpec Need;
    for (std::size_t From = 0; From <= Key.size();) {
      const std::size_t To = std::min(Key.find('|', From), Key.size());
      const std::string Good = Key.substr(From, To - From);
      const auto Known = std::find(Resources.begin(), Resources.end(), Good);
      if (Known == Resources.end()) {
        return Fail(Error, Where + " name what there is none of: " + Good);
      }
      Need.Goods.push_back(static_cast<int32_t>(Known - Resources.begin()));
      From = To + 1;
    }
    if (!Value.is_number()) {
      return Fail(Error, Where + "' \"" + Key + "\" is the wrong type");
    }
    const double Amount = Value.get<double>() * 100.0;
    if (Amount < 0.0 || Amount > kMaxYield) {
      return Fail(Error, Where + "' \"" + Key + "\" is out of range");
    }
    Need.Amount = static_cast<int32_t>(std::lround(Amount));
    Out->push_back(std::move(Need));
  }
  return true;
}

// a city's "population": its "start" heads, "seconds_per_person" between
// new ones, and a "mix" of percentages by class (kSocialClassNames) adding up
// to 100. a class the mix leaves out has a share of 0. an optional
// "capacity" is the most heads it holds; without one it has no limit. its
// optional "needs" are by class, each by stratum (kStratumKeys, ReadNeeds);
// a class or stratum they leave out needs nothing. its optional
// "wages" are by class too: what an employed head is paid a minute to begin
// with, to the hundredth. and its optional "taxes", by class: the whole
// percent of its pay its city's owner takes, 0 to 100. and its optional
// "savings", by class: the whole coins each head starts with. and its
// optional "invests", by class: the percent of its savings it invests a
// minute, up to 100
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
  if (Found->contains("wages") &&
      !ReadTable((*Found)["wages"], Inner + "'s wages", Classes, 100.f,
                 &Out->Wages, Error)) {
    return false;
  }
  if (Found->contains("savings") &&
      !ReadTable((*Found)["savings"], Inner + "'s savings", Classes, 1.f,
                 &Out->Savings, Error)) {
    return false;
  }
  if (Found->contains("taxes") &&
      !ReadTable((*Found)["taxes"], Inner + "'s taxes", Classes, 1.f,
                 &Out->Taxes, Error)) {
    return false;
  }
  for (const int32_t Tax : Out->Taxes) {
    if (Tax > 100) return Fail(Error, Inner + "'s taxes are over 100%");
  }
  if (Found->contains("invests") &&
      !ReadTable((*Found)["invests"], Inner + "'s invests", Classes, 1.f,
                 &Out->Invests, Error)) {
    return false;
  }
  for (const int32_t Share : Out->Invests) {
    if (Share > 100) return Fail(Error, Inner + "'s invests are over 100%");
  }
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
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
    if (!Table.is_object()) {
      return Fail(Error, Inner + "'s " + Key + " needs are not an object");
    }
    Strata& Class = Out->Needs[Known - kSocialClassNames.begin()];
    for (const auto& [Name, Needs] : Table.items()) {
      const auto Level =
          std::find(kStratumKeys.begin(), kStratumKeys.end(), Name);
      if (Level == kStratumKeys.end()) {
        return Fail(Error, Inner + "'s " + Key +
                               " needs name a stratum there is none of: " +
                               Name);
      }
      if (!ReadNeeds(Needs, Inner + "'s " + Key + " " + Name + " needs",
                     Resources, &Class[Level - kStratumKeys.begin()],
                     Error)) {
        return false;
      }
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

using BannerTiers = std::map<std::string, BannerTier>;

// a trading building's "caravan": the "capacity" in units of goods each
// carries, the "purse" of coins its owners put in, its "speed", the "mesh"
// it is drawn with, the "pick_radius" and "pick_height" a click picks it by
// and the "biomes" it walks. an optional "min_load" is the fewest units it
// takes as cargo (1 without it), and an optional "banner" names the tier of
// its banner, a banner that never shrinks without it, and an optional "food"
// it eats for each unit of way it walks, in goods by key to the hundredth,
// and an optional "stops": the most markets it trades in on a trip (1
// without it). optional "fleet" is how many caravans it keeps (3), and
// "growth", "saving" and "running" are percents (0, 0 and 100): what each
// level past the first adds to what a caravan carries, and takes off its
// running costs, and what they are at the first (CaravanSpec)
bool ReadCaravan(const Json& Item, const std::string& Building,
                 const BannerTiers& Tiers,
                 const std::vector<std::string>& Resources, CaravanSpec* Out,
                 std::string* Error) {
  const std::string Where = Building + "'s caravan";
  const Json& Found = Item["caravan"];
  if (!Found.is_object()) return Fail(Error, Where + " is not an object");
  if (!Read(Found, "capacity", Where, &Out->Capacity, Error) ||
      !Read(Found, "purse", Where, &Out->Purse, Error) ||
      !ReadMoney(Found, "purse", Where, &Out->Purse, Error) ||
      !ReadPositive(Found, "speed", Where, &Out->Speed, Error) ||
      !Read(Found, "mesh", Where, &Out->Mesh, Error) ||
      !ReadPositive(Found, "pick_radius", Where, &Out->PickRadius, Error) ||
      !ReadPositive(Found, "pick_height", Where, &Out->PickHeight, Error) ||
      !ReadBiomes(Found, Where, &Out->Biomes, Error)) {
    return false;
  }
  if (Out->Capacity <= 0 || Out->Capacity > kMaxYield) {
    return Fail(Error, Where + "'s \"capacity\" is out of range");
  }
  if (Out->Purse <= 0) {
    return Fail(Error, Where + "'s \"purse\" must be above zero");
  }
  if (Out->Mesh.empty()) return Fail(Error, Where + " has an empty \"mesh\"");
  if (Found.contains("min_load") &&
      !Read(Found, "min_load", Where, &Out->MinLoad, Error)) {
    return false;
  }
  if (Out->MinLoad < 1 || Out->MinLoad > Out->Capacity) {
    return Fail(Error, Where + "'s \"min_load\" is out of range");
  }
  if (Found.contains("stops") && !Read(Found, "stops", Where, &Out->Stops,
                                         Error)) {
    return false;
  }
  if (Out->Stops < 1 || Out->Stops > kMaxStops) {
    return Fail(Error, Where + "'s \"stops\" is out of range");
  }
  for (const auto& [Key, Field, Least, Most] :
       {std::tuple<const char*, int32_t*, int32_t, int32_t>{
            "fleet", &Out->Fleet, 1, kMaxFleet},
        {"growth", &Out->Growth, 0, kMaxYield},
        {"saving", &Out->Saving, 0, 100},
        {"running", &Out->Running, 0, kMaxYield}}) {
    if (Found.contains(Key) && !Read(Found, Key, Where, Field, Error)) {
      return false;
    }
    if (*Field < Least || *Field > Most) {
      return Fail(Error, Where + "'s \"" + Key + "\" is out of range");
    }
  }
  Out->Food.assign(Resources.size(), 0);
  if (Found.contains("food") &&
      !ReadTable(Found["food"], Where + "'s food", Resources, 100.f,
                 &Out->Food, Error)) {
    return false;
  }
  if (Found.contains("banner")) {
    std::string TierName;
    if (!Read(Found, "banner", Where, &TierName, Error)) return false;
    const auto Tier = Tiers.find(TierName);
    if (Tier == Tiers.end()) {
      return Fail(Error, Where + " names a banner tier there is none of: " +
                             TierName);
    }
    Out->Banner = Tier->second;
  }
  return true;
}

// a city's "buildings": the "rings" of tiles round it that are its land,
// an optional "without_upkeep" percent of its pace a worker keeps with no
// upkeep (100 without it), an optional "land_start" percent of its cap a
// land building starts at (50 without it), and a "list" of kinds of
// building, earlier ones first among equals. each has a "name", a "label",
// the "staff" one level employs by class, and "levels" to start with, or
// "land": the levels each tile of a biome allows, to the hundredth, or
// both. "coastal" true lets it stand only where there is sea in the land,
// at any number of levels. "per_minute" is what one worker brings in of each
// resource, to the hundredth, "inputs" what one uses up doing so and
// "upkeep" what one wears out, each naming Goods by key; "security" what
// one adds, and "construction" the points of construction one makes a
// minute, to the hundredth. an optional "deposit" names the deposit it works
// (Deposits.h). a new level costs its optional "cost" and takes its optional
// "points" of construction. a trading building has a "caravan" (ReadCaravan)
bool ReadBuildings(const Json& Entry, const std::string& Where,
                   const std::vector<ResourceSpec>& Goods,
                   const BannerTiers& Tiers, BuildingsSpec* Out,
                   std::string* Error) {
  const auto Found = Entry.find("buildings");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"buildings\" is not an object");
  }
  const std::string Inner = Where + "'s buildings";
  if (!Read(*Found, "rings", Inner, &Out->Rings, Error)) {
    return false;
  }
  if (Out->Rings < 0 || Out->Rings > kMaxRings) {
    return Fail(Error, Inner + "' \"rings\" is not 0 to " +
                           std::to_string(kMaxRings));
  }
  const std::array<std::pair<const char*, int32_t*>, 2> Percents = {{
      {"without_upkeep", &Out->WithoutUpkeep},
      {"land_start", &Out->LandStart},
  }};
  for (const auto& [Key, Percent] : Percents) {
    if (Found->contains(Key) && !Read(*Found, Key, Inner, Percent, Error)) {
      return false;
    }
    if (*Percent < 0 || *Percent > 100) {
      return Fail(Error, Inner + "' \"" + Key + "\" is not 0 to 100");
    }
  }
  const auto List = Found->find("list");
  if (List == Found->end() || !List->is_array()) {
    return Fail(Error, Inner + " have no \"list\"");
  }
  const auto& Biomes = kBiomeNames;
  std::array<const char*, kSocialClassCount> Classes{};
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Classes[c] = kSocialClassNames[c].Key;
  }
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
  for (const Json& Item : *List) {
    const std::string Building =
        Inner + "' building " + std::to_string(Out->Buildings.size());
    if (!Item.is_object()) {
      return Fail(Error, Building + " is not an object");
    }
    BuildingSpec Spec;
    if (!Read(Item, "name", Building, &Spec.Name, Error) ||
        !Read(Item, "label", Building, &Spec.Label, Error)) {
      return false;
    }
    if (Spec.Name.empty() || Spec.Label.empty()) {
      return Fail(Error, Building + " has an empty name or label");
    }
    if (Item.contains("deposit") &&
        !Read(Item, "deposit", Building, &Spec.Deposit, Error)) {
      return false;
    }
    if (!Item.contains("staff")) {
      return Fail(Error, Building + " needs \"staff\" by class");
    }
    if (!ReadTable(Item["staff"], Building + "'s staff", Classes, 1.f,
                   &Spec.Staff, Error)) {
      return false;
    }
    if (Spec.StaffPerLevel() <= 0) {
      return Fail(Error, Building + "'s \"staff\" employ no one");
    }
    if (!Item.contains("levels") && !Item.contains("land")) {
      return Fail(Error, Building + " needs \"levels\", \"land\" or both");
    }
    Spec.HasLevels = Item.contains("levels");
    if (Spec.HasLevels &&
        !Read(Item, "levels", Building, &Spec.Levels, Error)) {
      return false;
    }
    if (Spec.Levels < 0 || Spec.Levels > kMaxYield) {
      return Fail(Error, Building + "'s \"levels\" is out of range");
    }
    if (Item.contains("land") &&
        !ReadTable(Item["land"], Building + "'s land", Biomes, 100.f,
                   &Spec.Land, Error)) {
      return false;
    }
    if (Item.contains("coastal") &&
        !Read(Item, "coastal", Building, &Spec.Coastal, Error)) {
      return false;
    }
    if (Item.contains("biomes") &&
        !ReadBiomes(Item, Building, &Spec.Biomes, Error)) {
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
          !ReadTable(Item[Key], Building + "'s " + Key, Resources, 100.f, Rate,
                     Error)) {
        return false;
      }
    }
    if (Item.contains("security") &&
        !Read(Item, "security", Building, &Spec.Security, Error)) {
      return false;
    }
    if (Spec.Security < 0 || Spec.Security > kMaxYield) {
      return Fail(Error, Building + "'s \"security\" is out of range");
    }
    if (!ReadMoney(Item, "cost", Building, &Spec.Cost, Error)) return false;
    if (Item.contains("points") &&
        !Read(Item, "points", Building, &Spec.Points, Error)) {
      return false;
    }
    if (Spec.Points < 0 || Spec.Points > kMaxYield) {
      return Fail(Error, Building + "'s \"points\" are out of range");
    }
    if (Item.contains("construction")) {
      float Points = 0.f;
      if (!Read(Item, "construction", Building, &Points, Error)) return false;
      if (Points < 0.f || Points * 100.f > kMaxYield) {
        return Fail(Error, Building + "'s \"construction\" is out of range");
      }
      Spec.Construction = static_cast<int32_t>(std::lround(Points * 100.f));
    }
    if (Item.contains("caravan") &&
        !ReadCaravan(Item, Building, Tiers, Resources, &Spec.Caravan, Error)) {
      return false;
    }
    for (const BuildingSpec& Earlier : Out->Buildings) {
      if (Earlier.Name == Spec.Name) {
        return Fail(Error, Inner + " have two called \"" + Spec.Name + "\"");
      }
    }
    Out->Buildings.push_back(std::move(Spec));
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

// a city's "road": the "points" of construction each tile takes, the "cost"
// in coins of a tile if its city has no builders to price it, the "units" of
// the good keyed "good" it uses up from the city's stock, and the "biomes" a
// road may cross
bool ReadRoad(const Json& Entry, const std::string& Where,
              const std::vector<ResourceSpec>& Goods, RoadSpec* Out,
              std::string* Error) {
  const auto Found = Entry.find("road");
  if (!Found->is_object()) {
    return Fail(Error, Where + "'s \"road\" is not an object");
  }
  const std::string Inner = Where + "'s road";
  if (!Read(*Found, "points", Inner, &Out->Points, Error) ||
      !ReadMoney(*Found, "cost", Inner, &Out->Cost, Error) ||
      !Read(*Found, "good", Inner, &Out->Good, Error) ||
      !Read(*Found, "units", Inner, &Out->Units, Error) ||
      !ReadBiomes(*Found, Inner, &Out->Biomes, Error)) {
    return false;
  }
  if (Out->Points <= 0 || Out->Points > kMaxYield) {
    return Fail(Error, Inner + "'s \"points\" are out of range");
  }
  if (Out->Units < 0 || Out->Units > kMaxYield) {
    return Fail(Error, Inner + "'s \"units\" are out of range");
  }
  if (Out->Units > 0 && !FindResource(Goods, Out->Good)) {
    return Fail(Error, Inner + " uses a good there is none of: " + Out->Good);
  }
  return true;
}

// a city's "projects": each a "name", a "label" for its button, the
// "seconds" it takes and the "capacity" it adds when done, and optionally
// the "materials" it takes from the stock to start, whole units of Goods by
// key, the "levels" it adds to Buildings by name when done (up to their
// caps), and the "storage" (of each good) it adds when done. no two alike
bool ReadProjects(const Json& Entry, const std::string& Where,
                  const std::vector<ResourceSpec>& Goods,
                  const BuildingsSpec& Buildings,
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
        !Read(Project, "points", Inner, &Spec.Points, Error) ||
        !Read(Project, "capacity", Inner, &Spec.Capacity, Error) ||
        !ReadMoney(Project, "cost", Inner, &Spec.Cost, Error)) {
      return false;
    }
    if (Spec.Name.empty() || Spec.Label.empty()) {
      return Fail(Error, Inner + " has an empty name or label");
    }
    if (Spec.Points <= 0 || Spec.Points > kMaxYield) {
      return Fail(Error, Inner + "'s \"points\" are out of range");
    }
    if (Spec.Capacity < 0) {
      return Fail(Error, Inner + "'s \"capacity\" is below zero");
    }
    if (Project.contains("levels")) {
      const Json& Levels = Project["levels"];
      if (!Levels.is_object()) {
        return Fail(Error, Inner + "'s \"levels\" is not an object");
      }
      for (const auto& [Name, Count] : Levels.items()) {
        const bool Known = std::any_of(
            Buildings.Buildings.begin(), Buildings.Buildings.end(),
            [&Name](const BuildingSpec& B) { return B.Name == Name; });
        if (!Known) {
          return Fail(Error, Inner + " adds levels to a building there is "
                                     "none of: " + Name);
        }
        if (!Count.is_number_integer() || Count.get<int64_t>() <= 0 ||
            Count.get<int64_t>() > kMaxYield) {
          return Fail(Error, Inner + "'s levels of " + Name +
                                 " are out of range");
        }
        Spec.Levels.emplace_back(Name, Count.get<int32_t>());
      }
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

// the catalogue's "banner_tiers": each a name for how its banners shrink
// (BannerTier). all optional. a tier that shrinks either hides, further out
// ("hide_from"), or stops shrinking at "min_scale" ("shrink_to"). "size" is
// its banners' full size, at most a whole banner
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
         !ReadPositive(Entry, "hide_from", Where, &Tier.HideFrom, Error)) ||
        (Entry.contains("shrink_to") &&
         !ReadPositive(Entry, "shrink_to", Where, &Tier.ShrinkTo, Error)) ||
        (Entry.contains("min_scale") &&
         !ReadPositive(Entry, "min_scale", Where, &Tier.MinScale, Error)) ||
        (Entry.contains("size") &&
         !ReadPositive(Entry, "size", Where, &Tier.Size, Error))) {
      return false;
    }
    if (Tier.Size > 1.f) {
      return Fail(Error, Where + "'s \"size\" is above one");
    }
    if (Tier.MinScale > 1.f) {
      return Fail(Error, Where + "'s \"min_scale\" is above one");
    }
    if (Entry.contains("shrink_from") && !Entry.contains("hide_from") &&
        !Entry.contains("shrink_to")) {
      return Fail(Error, Where + " shrinks but never stops");
    }
    if (Entry.contains("hide_from") && Entry.contains("shrink_to")) {
      return Fail(Error, Where + " both hides and stops shrinking");
    }
    if (Tier.ShrinkFrom > Tier.HideFrom) {
      return Fail(Error, Where + " hides before it shrinks");
    }
    if (Tier.ShrinkFrom > Tier.ShrinkTo) {
      return Fail(Error, Where + " stops shrinking before it starts");
    }
    (*Out)[Name] = Tier;
  }
  return true;
}

// a village's "village": the "max_per_city" villages one city may have (at
// least 1), and the people it holds: "cap_share" percent of its parent's
// heads (0 to 100), and never fewer than its "floor". it is founded within
// "radius" tiles of its parent (at least 1), for "cost", with "settlers"
// heads (at least 1) moved from its parent
bool ReadVillage(const Json& Entry, const std::string& Where,
                 const std::vector<ResourceSpec>& Goods, VillageSpec* Out,
                 std::string* Error) {
  const Json& Found = Entry["village"];
  const std::string Inner = Where + "'s village";
  if (!Found.is_object()) return Fail(Error, Inner + " is not an object");
  if (!Read(Found, "max_per_city", Inner, &Out->MaxPerCity, Error) ||
      !Read(Found, "cap_share", Inner, &Out->CapShare, Error) ||
      !Read(Found, "floor", Inner, &Out->Floor, Error) ||
      !Read(Found, "radius", Inner, &Out->Radius, Error) ||
      !Read(Found, "settlers", Inner, &Out->Settlers, Error) ||
      !ReadMoney(Found, "cost", Inner, &Out->Cost, Error)) {
    return false;
  }
  if (Out->Radius < 1 || Out->Radius > kMaxPlacingTiles) {
    return Fail(Error, Inner + "'s \"radius\" is not 1 to " +
                           std::to_string(kMaxPlacingTiles));
  }
  if (Out->Settlers < 1 || Out->Settlers > kMaxYield) {
    return Fail(Error, Inner + "'s \"settlers\" is out of range");
  }
  if (Out->MaxPerCity < 1 || Out->MaxPerCity > kMaxYield) {
    return Fail(Error, Inner + "'s \"max_per_city\" is out of range");
  }
  if (Out->CapShare < 0 || Out->CapShare > 100) {
    return Fail(Error, Inner + "'s \"cap_share\" is not 0 to 100");
  }
  if (Out->Floor < 0 || Out->Floor > kMaxYield) {
    return Fail(Error, Inner + "'s \"floor\" is out of range");
  }
  std::vector<std::string> Resources;
  for (const ResourceSpec& Good : Goods) Resources.push_back(Good.Key);
  Out->Food.assign(Resources.size(), 0);
  if (Found.contains("food_slots") &&
      !Read(Found, "food_slots", Inner, &Out->FoodSlots, Error)) {
    return false;
  }
  if (Out->FoodSlots < 0 || Out->FoodSlots > kMaxYield) {
    return Fail(Error, Inner + "'s \"food_slots\" is out of range");
  }
  if (Found.contains("trade_discount") &&
      !Read(Found, "trade_discount", Inner, &Out->TradeDiscount, Error)) {
    return false;
  }
  if (Out->TradeDiscount < 0 || Out->TradeDiscount > 100) {
    return Fail(Error, Inner + "'s \"trade_discount\" is not 0 to 100");
  }
  if (Found.contains("construction")) {
    float Points = 0.f;
    if (!Read(Found, "construction", Inner, &Points, Error)) return false;
    if (Points < 0.f || Points * 100.f > kMaxYield) {
      return Fail(Error, Inner + "'s \"construction\" is out of range");
    }
    Out->Construction = static_cast<int32_t>(std::lround(Points * 100.f));
  }
  return !Found.contains("food") ||
         ReadTable(Found["food"], Inner + "'s food", Resources, 100.f,
                   &Out->Food, Error);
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
    if (Entry.contains("buildings") &&
        !ReadBuildings(Entry, Where, Goods, Tiers, &Out->Buildings, Error)) {
      return false;
    }
    if (Entry.contains("zone") &&
        !ReadZone(Entry, Where, &Out->Zone, Error)) {
      return false;
    }
    if (Entry.contains("city_spacing") &&
        !Read(Entry, "city_spacing", Where, &Out->CitySpacing, Error)) {
      return false;
    }
    if (Out->CitySpacing < 0 || Out->CitySpacing > kMaxPlacingTiles) {
      return Fail(Error, Where + "'s \"city_spacing\" is not 0 to " +
                             std::to_string(kMaxPlacingTiles));
    }
    if (Entry.contains("projects") &&
        !ReadProjects(Entry, Where, Goods, Out->Buildings, &Out->Projects,
                      Error)) {
      return false;
    }
    if (Entry.contains("road") &&
        !ReadRoad(Entry, Where, Goods, &Out->Road, Error)) {
      return false;
    }
    if (Entry.contains("village") &&
        !ReadVillage(Entry, Where, Goods, &Out->Village.emplace(), Error)) {
      return false;
    }
    if (Entry.contains("villages") &&
        !Read(Entry, "villages", Where, &Out->Villages, Error)) {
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
    if (Entry.contains("buildings")) {
      return Fail(Error, Where + " is a unit, and only a city has buildings");
    }
    if (Entry.contains("zone") || Entry.contains("projects") ||
        Entry.contains("road") || Entry.contains("village")) {
      return Fail(Error, Where + " is a unit, and only a city has a zone, "
                                 "projects, roads or a village");
    }
    if (Entry.contains("villages") || Entry.contains("city_spacing")) {
      return Fail(Error, Where + " is a unit, and only a city founds "
                                 "villages or keeps a \"city_spacing\"");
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
    // a city founds villages from a village blueprint with something to
    // specialise in
    if (!Blueprint.Villages.empty()) {
      const EntityBlueprint* Village = Catalogue.Find(Blueprint.Villages);
      if (Village == nullptr || !Village->Village ||
          Village->Buildings.Buildings.empty()) {
        Fail(Error, "blueprint \"" + Blueprint.Name +
                        "\" founds villages from \"" + Blueprint.Villages +
                        "\", which is no village with buildings");
        return std::nullopt;
      }
    }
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
      for (const BuildingSpec& Building : Blueprint.Buildings.Buildings) {
        Made = Made || Has(Building.PerMinute, r);
        Used = Used || Has(Building.Inputs, r) || Has(Building.Upkeep, r);
      }
      for (const Strata& Class : Blueprint.Population.Needs) {
        for (const std::vector<NeedSpec>& Needs : Class) {
          for (const NeedSpec& Need : Needs) {
            Used = Used || (Need.Amount > 0 &&
                            std::find(Need.Goods.begin(), Need.Goods.end(),
                                      static_cast<int32_t>(r)) !=
                                Need.Goods.end());
          }
        }
      }
    }
    const std::string& Key = Catalogue.Resources()[r].Key;
    if (!Made) return Fail(Error, Key + " is made by no building");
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
