// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>  // NOLINT(build/c++17)
#include <functional>
#include <fstream>
#include <sstream>
#include <string>

#include <entt/entt.hpp>
#include <nlohmann/json.hpp>

#include "TestResources.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityPopulation.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/StateDump.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/UnitComponents.h"

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);

entt::entity Unit(entt::registry* Registry, int Owner, float Health) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  Registry->emplace<OwnershipComponent>(Entity, Owner);
  Registry->emplace<HealthComponent>(Entity, Health, 100.f);
  return Entity;
}

entt::entity City(entt::registry* Registry, const char* Name) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  Registry->emplace<OwnershipComponent>(Entity, 1);
  Registry->emplace<CityNameComponent>(Entity, Name);
  CityPopulationComponent People;
  People.Heads[kPeasants] = 12;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  CityStockComponent Stock = StartingStock(TestGoods(), 100, 5);
  Registry->emplace<CityStockComponent>(Entity, Stock);
  Registry->emplace<CityBuildingsComponent>(Entity, StartingBuildings({}, {}));
  return Entity;
}

std::string ReadAll(const std::filesystem::path& Path) {
  std::ifstream File(Path, std::ios::binary);
  std::stringstream Text;
  Text << File.rdbuf();
  return Text.str();
}

// a file of this test's own in the system's temporary folder, gone first
std::filesystem::path FreshFile(const char* Name) {
  const std::filesystem::path Path =
      std::filesystem::temp_directory_path() / Name;
  std::filesystem::remove(Path);
  return Path;
}
}  // namespace

TEST_CASE("DumpSimulation - an empty world is an empty dump with its tick") {
  const entt::registry Registry;
  const nlohmann::json State = DumpSimulation(Registry, 40);
  CHECK_EQ(State["tick"], 40);
  CHECK_EQ(State["seconds"].get<double>(), doctest::Approx(2.0));
  CHECK(State["money"].empty());
  CHECK(State["cities"].empty());
  CHECK(State["units"].empty());
  CHECK(State["caravans"].empty());
  CHECK_EQ(State["counts"]["units"], 0);
}

TEST_CASE("DumpSimulation - cities, units and caravans are each listed with "
          "what a watcher needs") {
  entt::registry Registry;
  SetStartingMoney(&Registry, 0);
  AddMoney(&Registry, 1, 250);
  const entt::entity Home = City(&Registry, "Ashford");
  Unit(&Registry, 2, 30.f);
  const entt::entity Wagon = Registry.create();
  Registry.emplace<TransformComponent>(Wagon, Vec3::UnitY(), Vec3::UnitY());
  CaravanComponent Caravan;
  Caravan.Home = Home;
  Caravan.Leg = CaravanLeg::Out;
  Caravan.Good = static_cast<int32_t>(kStone);
  Caravan.Cargo = 8;
  Registry.emplace<CaravanComponent>(Wagon, Caravan);

  const nlohmann::json State = DumpSimulation(Registry, 0);
  CHECK_EQ(State["money"]["1"], 250);
  REQUIRE_EQ(State["cities"].size(), 1);
  const nlohmann::json& Ashford = State["cities"][0];
  CHECK_EQ(Ashford["name"], "Ashford");
  CHECK_EQ(Ashford["owner"], 1);
  CHECK_EQ(Ashford["population"], 12);
  CHECK_EQ(Ashford["heads"]["peasants"], 12);
  CHECK_EQ(Ashford["stock"]["stone"], 5);
  CHECK(Ashford["prices"].contains("armour"));

  REQUIRE_EQ(State["units"].size(), 1);
  CHECK_EQ(State["units"][0]["owner"], 2);
  CHECK_EQ(State["units"][0]["health"].get<float>(), doctest::Approx(30.f));
  CHECK_EQ(State["units"][0]["in_combat"], false);

  REQUIRE_EQ(State["caravans"].size(), 1);
  CHECK_EQ(State["caravans"][0]["leg"], "out");
  CHECK_EQ(State["caravans"][0]["good"], "stone");
  CHECK_EQ(State["caravans"][0]["cargo"], 8);
  CHECK_EQ(State["caravans"][0]["home"],
           static_cast<uint32_t>(Home));
  CHECK_EQ(State["counts"]["cities"], 1);
}

TEST_CASE("DumpSimulation - carries the state's hash, and the same state "
          "always dumps alike") {
  entt::registry A, B;
  Unit(&A, 1, 50.f);
  Unit(&B, 1, 50.f);
  const nlohmann::json First = DumpSimulation(A, 7);
  CHECK_EQ(First.dump(), DumpSimulation(B, 7).dump());
  CHECK_EQ(First["hash"].get<std::string>().size(), 16);

  A.get<HealthComponent>(A.view<HealthComponent>().front()).Health = 49.f;
  CHECK_NE(DumpSimulation(A, 7)["hash"], First["hash"]);
}

TEST_CASE("DumpSimulation - a caravan whose good or home is gone still "
          "dumps") {
  entt::registry Registry;
  const entt::entity Wagon = Registry.create();
  Registry.emplace<TransformComponent>(Wagon, Vec3::UnitY(), Vec3::UnitY());
  CaravanComponent Caravan;
  Caravan.Good = 99;  // no home, so no goods to name it from
  Registry.emplace<CaravanComponent>(Wagon, Caravan);
  const nlohmann::json State = DumpSimulation(Registry, 0);
  REQUIRE_EQ(State["caravans"].size(), 1);
  CHECK_FALSE(State["caravans"][0].contains("good"));
  CHECK_FALSE(State["caravans"][0].contains("market"));
}

namespace {
// a watcher's heartbeat beside Path, touched at a fixed time, and a clock
// that many seconds after it
const StateWatch::Clock::time_point kBeat{std::chrono::hours(1000)};

void Beat(const std::filesystem::path& Path) {
  const std::string Heartbeat = Path.string() + ".watching";
  std::ofstream(Heartbeat).put('\n');
  std::filesystem::last_write_time(Heartbeat, kBeat);
}

std::function<StateWatch::Clock::time_point()> SecondsAfterBeat(
    const int* Seconds) {
  return [Seconds]() { return kBeat + std::chrono::seconds(*Seconds); };
}

void Clean(const std::filesystem::path& Path) {
  std::filesystem::remove(Path);
  std::filesystem::remove(Path.string() + ".watching");
}
}  // namespace

TEST_CASE("StateWatch - with a watcher, writes on the first tick and every "
          "Nth after, whole") {
  const std::filesystem::path Path = FreshFile("state_watch_test.json");
  Beat(Path);
  int Seconds = 0;
  entt::registry Registry;
  Unit(&Registry, 1, 50.f);
  StateWatch Watch(Path.string(), 3, SecondsAfterBeat(&Seconds));

  Watch.OnTick(Registry);
  REQUIRE(std::filesystem::exists(Path));
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 1);

  Watch.OnTick(Registry);
  Watch.OnTick(Registry);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 1);  // not due
  Watch.OnTick(Registry);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 4);
  CHECK_EQ(Watch.Ticks(), 4);
  CHECK_FALSE(std::filesystem::exists(Path.string() + ".tmp"));
  Clean(Path);
}

TEST_CASE("StateWatch - writes nothing without a watcher, or once its "
          "heartbeat is stale, and starts again when it beats") {
  const std::filesystem::path Path = FreshFile("state_watch_gone.json");
  std::filesystem::remove(Path.string() + ".watching");
  int Seconds = 0;
  entt::registry Registry;
  StateWatch Watch(Path.string(), 1, SecondsAfterBeat(&Seconds));

  Watch.OnTick(Registry);  // no heartbeat at all
  CHECK_FALSE(Watch.Watched());
  CHECK_FALSE(std::filesystem::exists(Path));

  Beat(Path);
  Seconds = static_cast<int>(StateWatch::kWatcherGone.count());  // just fresh
  CHECK(Watch.Watched());
  Watch.OnTick(Registry);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 2);

  Seconds += 1;  // stale: the watcher has gone
  CHECK_FALSE(Watch.Watched());
  Watch.OnTick(Registry);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 2);

  Seconds = 0;  // it beats again
  Watch.OnTick(Registry);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Path))["tick"], 4);
  Clean(Path);
}

TEST_CASE("StateWatch - a file it can't write is reported, not thrown, and "
          "a period below one writes every tick") {
  const std::filesystem::path Folder =
      std::filesystem::temp_directory_path() / "state_watch_unwritable";
  std::filesystem::remove_all(Folder);
  std::filesystem::create_directories(Folder);
  // the state's path is a folder, so it can never be renamed over
  const std::filesystem::path Blocked = Folder / "state.json";
  std::filesystem::create_directories(Blocked);
  Beat(Blocked);
  int Seconds = 0;
  entt::registry Registry;
  StateWatch Watch(Blocked.string(), 0, SecondsAfterBeat(&Seconds));
  CHECK_NOTHROW(Watch.OnTick(Registry));
  CHECK_NOTHROW(Watch.OnTick(Registry));
  CHECK(std::filesystem::is_directory(Blocked));
  CHECK_EQ(Watch.Ticks(), 2);
  std::filesystem::remove_all(Folder);
}

TEST_CASE("StateWatch - a UI write that fails is tried again every frame, "
          "and reported only after kUiGiveUp of them") {
  const std::filesystem::path Folder =
      std::filesystem::temp_directory_path() / "state_watch_ui_blocked";
  std::filesystem::remove_all(Folder);
  std::filesystem::create_directories(Folder);
  const std::filesystem::path Path = Folder / "state.json";
  // the UI's path is a folder, so it can never be renamed over
  std::filesystem::create_directories(Folder / "state.ui.json");
  Beat(Path);
  int Seconds = 0;
  int Asked = 0;
  const auto Dump = [&Asked]() { return nlohmann::json{{"asked", ++Asked}}; };
  StateWatch Watch(Path.string(), 1, SecondsAfterBeat(&Seconds));
  for (int i = 0; i < 20; ++i) Watch.OnFrame(Dump);
  CHECK_EQ(Asked, 20);  // not once in 15 frames: every one, after the first
  std::filesystem::remove(Folder / "state.ui.json");
  Watch.OnFrame(Dump);  // and it recovers as soon as it can
  CHECK(std::filesystem::exists(Folder / "state.ui.json"));
  for (int i = 0; i < 9; ++i) Watch.OnFrame(Dump);
  CHECK_EQ(Asked, 21);  // back to one frame in 15: none of these is due
  std::filesystem::remove_all(Folder);
}

TEST_CASE("StateWatch - the UI is written beside the state on the first "
          "frame and every kUiEveryFrames after, only while watched") {
  const std::filesystem::path Path = FreshFile("state_watch_ui.json");
  const std::filesystem::path Ui =
      Path.parent_path() / "state_watch_ui.ui.json";
  std::filesystem::remove(Ui);
  std::filesystem::remove(Path.string() + ".watching");
  int Seconds = 0;
  int Dumped = 0;
  const auto Dump = [&Dumped]() {
    return nlohmann::json{{"dumped", ++Dumped}};
  };
  StateWatch Watch(Path.string(), 1, SecondsAfterBeat(&Seconds));

  Watch.OnFrame(Dump);  // no watcher: nothing is even asked for
  CHECK_EQ(Dumped, 0);
  CHECK_FALSE(std::filesystem::exists(Ui));

  Beat(Path);
  // the frame counter went on while nobody watched, so the next due frame is
  // the 16th, and the one after the 31st
  for (uint64_t i = 1; i < StateWatch::kUiEveryFrames; ++i) Watch.OnFrame(Dump);
  CHECK_EQ(Dumped, 0);
  Watch.OnFrame(Dump);
  CHECK_EQ(Dumped, 1);
  CHECK_EQ(nlohmann::json::parse(ReadAll(Ui))["dumped"], 1);
  CHECK_FALSE(std::filesystem::exists(Ui.string() + ".tmp"));
  CHECK_FALSE(std::filesystem::exists(Path));  // the state's file is its own

  Seconds = static_cast<int>(StateWatch::kWatcherGone.count()) + 1;  // gone
  for (uint64_t i = 0; i < StateWatch::kUiEveryFrames; ++i) Watch.OnFrame(Dump);
  CHECK_EQ(Dumped, 1);
  Clean(Path);
  std::filesystem::remove(Ui);
}
