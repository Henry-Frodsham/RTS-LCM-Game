// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "net/CommandCodec.h"

// every command the simulation takes goes over the wire as bytes and comes
// back as the same command, tick, player and sequence, bit for bit

namespace {
QueuedCommand Stamped(SimCommand Command, uint64_t Tick = 42,
                      uint32_t Sequence = 7) {
  return QueuedCommand{Tick, PlayerOf(Command), Sequence, std::move(Command)};
}

// a city with two goods and a job making one from the other, so every
// list a city carries has something in it
SpawnCityCommand GoodsCity() {
  SpawnCityCommand City("node", "city.gltf", "city", Vec3(1, 2, 3),
                        Vec3(0, 1, 0), {BiomeType::Plains, BiomeType::Forest},
                        6, 2);
  City.Resources = {{"ore", "Ore", 7}, {"bar", "Bar", 30}};
  City.Population.Needs[static_cast<std::size_t>(SocialClass::Noble)][2] = {
      {{0, 1}, 12}, {{1}, 3}};
  City.Population.Savings[static_cast<std::size_t>(SocialClass::Noble)] = 40;
  City.Population.Invests[static_cast<std::size_t>(SocialClass::Noble)] = 15;
  City.Population.Taxes[static_cast<std::size_t>(SocialClass::Skilled)] = 75;
  City.Population.Wages[static_cast<std::size_t>(SocialClass::Wealthy)] = 15;
  City.Projects = {{"house", "HOUSE", 25, 10, 1234567890123}};
  City.Projects[0].Levels = {{"smelter", 2}, {"mine", 1}};
  City.Road = {3, 77, "ore", 4, {BiomeType::Plains, BiomeType::Ice}};
  BuildingSpec Smelter;
  Smelter.Name = "smelter";
  Smelter.Label = "Smelter";
  Smelter.Deposit = "iron";
  Smelter.Levels = 2;
  Smelter.Inputs = {50, 0};
  Smelter.PerMinute = {0, 25};
  Smelter.Upkeep = {5, 0};
  Smelter.Staff[static_cast<std::size_t>(SocialClass::Skilled)] = 2;
  Smelter.HasLevels = true;
  Smelter.Coastal = true;
  Smelter.Biomes = {BiomeType::Hills, BiomeType::Forest};
  Smelter.Cost = 9876543210;
  Smelter.Points = 12;
  Smelter.Land[static_cast<std::size_t>(BiomeType::Forest)] = 150;
  City.Buildings.LandStart = 30;
  City.Buildings.WithoutUpkeep = 40;
  City.Buildings.Buildings = {Smelter};
  return City;
}

// one of every command, each field set to something other than its default
std::vector<QueuedCommand> OneOfEach() {
  CameraSnapshot Camera;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Col = 0; Col < 4; ++Col) {
      Camera.InverseViewProjection[Row][Col] = Row * 4.f + Col + 0.25f;
    }
  }
  Camera.Position = Vec3(1.f, -2.f, 3.5f);
  SimRay Ray;
  Ray.Origin = Vec3(0.1f, 0.2f, 0.3f);
  Ray.Direction = Vec3(0.f, -1.f, 0.f);
  const auto Unit = static_cast<entt::entity>(0x00120034u);
  return {
      Stamped(GoodsCity()),
      Stamped(SpawnUnitCommand("u", "unit.gltf", "unit", Vec3(-1, 0, 2),
                               Vec3(0, 0, 1), {BiomeType::Ocean}, 100.f, 2.5f,
                               10.f, 3, 0.75f)),
      Stamped(SpawnBlueprintCommand("archer", "n", "e", Vec3(4, 5, 6),
                                    Vec3(1, 0, 0), BiomeType::Forest, 1)),
      Stamped(SelectAtCursorCommand(4, Ray, true)),
      Stamped(SelectInBoxCommand(2, Camera, 0.1f, 0.2f, 0.9f, 0.8f, false)),
      Stamped(ClearSelectionCommand(5)),
      Stamped(CancelPathPreviewCommand(6)),
      Stamped(MoveUnitCommand(Unit, Vec3(7, 8, 9), Vec3(0, 1, 0),
                              BiomeType::Plains, 1)),
      Stamped(PreviewPathCommand(Unit, Vec3(-7, 8, -9), BiomeType::Ocean, 2)),
      Stamped(DestroyEntityCommand(Unit, 3)),
      Stamped(FaceTowardsCommand(
          4, {Unit, static_cast<entt::entity>(9)}, Vec3(0.5f, -1, 2))),
      Stamped(StartCityProjectCommand(2, "housing")),
      Stamped(FundBuildingCommand(3, "farm", true)),
      Stamped(BuySharesCommand(4, "mill")),
      Stamped(BuildRoadCommand(5, Vec3(0.25f, -3.f, 8.f))),
      Stamped(PreviewRoadCommand(6, Vec3(-0.5f, 2.f, 4.f))),
      Stamped(FoundVillageCommand(7, Vec3(1.5f, -2.f, 0.25f), "lumber_camp",
                                  "node", "entity")),
      Stamped(PreviewSettlementCommand(8, "city", Vec3(-1.f, 0.5f, 3.f))),
  };
}

// the same bytes again: a decoded command, encoded, is what was sent
std::vector<uint8_t> Bytes(const QueuedCommand& Command) {
  std::vector<uint8_t> Out;
  CommandCodec::Encode(Command, &Out);
  return Out;
}
}  // namespace

TEST_CASE("CommandCodec - every command comes back as it was sent") {
  const std::vector<QueuedCommand> Sent = OneOfEach();
  REQUIRE_EQ(Sent.size(), std::variant_size_v<SimCommand>);

  std::vector<uint8_t> Wire;
  for (const QueuedCommand& Command : Sent) {
    CommandCodec::Encode(Command, &Wire);
  }
  size_t Offset = 0;
  for (const QueuedCommand& Command : Sent) {
    CAPTURE(Command.Command.index());
    const std::optional<QueuedCommand> Got =
        CommandCodec::Decode(Wire, &Offset);
    REQUIRE(Got.has_value());
    CHECK_EQ(Got->Tick, Command.Tick);
    CHECK_EQ(Got->PlayerId, Command.PlayerId);
    CHECK_EQ(Got->Sequence, Command.Sequence);
    CHECK_EQ(Got->Command.index(), Command.Command.index());
    CHECK(Bytes(*Got) == Bytes(Command));
  }
  CHECK_EQ(Offset, Wire.size());
}

TEST_CASE("CommandCodec - the fields come back exactly, floats bit for bit") {
  const QueuedCommand Sent =
      Stamped(SpawnUnitCommand("u", "unit.gltf", "unit",
                               Vec3(0.1f, -0.f, 1e-30f), Vec3(0, 1, 0),
                               {BiomeType::Ocean, BiomeType::Plains}, 99.5f,
                               2.f, 3.f, 9, 0.333333f),
              1234567890123ull, 4000000000u);
  const std::vector<uint8_t> Wire = Bytes(Sent);
  size_t Offset = 0;
  const auto Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(Got->Tick, 1234567890123ull);
  CHECK_EQ(Got->Sequence, 4000000000u);
  const auto& Unit = std::get<SpawnUnitCommand>(Got->Command);
  CHECK_EQ(Unit.EntityName, "unit");
  CHECK_EQ(Unit.InitialPosition.x, 0.1f);
  // a negative zero stays negative
  CHECK(std::signbit(Unit.InitialPosition.y));
  CHECK_EQ(Unit.InitialPosition.z, 1e-30f);
  CHECK(Unit.AllowedBiomes ==
        std::vector<BiomeType>{BiomeType::Ocean, BiomeType::Plains});
  CHECK_EQ(Unit.MoveSpeed, 0.333333f);
  CHECK_EQ(Unit.PlayerId, 9);
}

TEST_CASE("CommandCodec - a city's goods, its people's needs and its jobs' "
          "rates come back exactly") {
  const SpawnCityCommand Sent = GoodsCity();
  const std::vector<uint8_t> Wire = Bytes(Stamped(Sent));
  size_t Offset = 0;
  const auto Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& City = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(City.Resources, Sent.Resources);
  CHECK(City.Population.Needs == Sent.Population.Needs);
  CHECK(City.Population.Savings == Sent.Population.Savings);
  CHECK(City.Population.Invests == Sent.Population.Invests);
  CHECK(City.Population.Taxes == Sent.Population.Taxes);
  CHECK(City.Population.Wages == Sent.Population.Wages);
  CHECK(City.Projects == Sent.Projects);
  CHECK_EQ(City.Buildings.WithoutUpkeep, 40);
  REQUIRE_EQ(City.Buildings.Buildings.size(), 1u);
  CHECK_EQ(City.Buildings.Buildings[0], Sent.Buildings.Buildings[0]);
}

TEST_CASE("CommandCodec - bytes that end early or name no command decode to "
          "nothing and read nothing") {
  for (const QueuedCommand& Command : OneOfEach()) {
    CAPTURE(Command.Command.index());
    const std::vector<uint8_t> Whole = Bytes(Command);
    // every length short of the whole command
    for (size_t Length = 0; Length < Whole.size(); ++Length) {
      CAPTURE(Length);
      const std::vector<uint8_t> Cut(Whole.begin(), Whole.begin() + Length);
      size_t Offset = 0;
      CHECK_FALSE(CommandCodec::Decode(Cut, &Offset).has_value());
      CHECK_EQ(Offset, 0u);
    }
  }

  // the command's index is the byte after the tick, player and sequence
  std::vector<uint8_t> Unknown = Bytes(Stamped(ClearSelectionCommand(1)));
  Unknown[8 + 4 + 4] = 200;
  size_t Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Unknown, &Offset).has_value());

  // a list of units claiming more than are left
  std::vector<uint8_t> Crowd = Bytes(Stamped(FaceTowardsCommand(
      1, {static_cast<entt::entity>(3)}, Vec3())));
  const uint32_t Many = 0x10000000u;
  std::memcpy(Crowd.data() + 17 + 4, &Many, sizeof(Many));
  CHECK_FALSE(CommandCodec::Decode(Crowd, &Offset).has_value());

  // a string claiming more bytes than are left
  std::vector<uint8_t> Lying = Bytes(Stamped(SpawnBlueprintCommand(
      "a", "b", "c", Vec3(), Vec3(), BiomeType::Plains, 1)));
  const uint32_t Huge = 0xFFFFFFF0u;
  std::memcpy(Lying.data() + 17, &Huge, sizeof(Huge));
  CHECK_FALSE(CommandCodec::Decode(Lying, &Offset).has_value());
}

TEST_CASE("CommandCodec - decoding picks up where the last command ended") {
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(Stamped(ClearSelectionCommand(1), 1, 0), &Wire);
  CommandCodec::Encode(Stamped(ClearSelectionCommand(2), 1, 1), &Wire);
  size_t Offset = 0;
  CHECK_EQ(CommandCodec::Decode(Wire, &Offset)->PlayerId, 1);
  CHECK_EQ(CommandCodec::Decode(Wire, &Offset)->PlayerId, 2);
  CHECK_FALSE(CommandCodec::Decode(Wire, &Offset).has_value());
  CHECK_EQ(Offset, Wire.size());
}

TEST_CASE("CommandCodec - a tick's commands come back whole and in order, and "
          "broken ones not at all") {
  const std::vector<QueuedCommand> Sent = OneOfEach();
  const std::vector<uint8_t> Wire = CommandCodec::EncodeAll(Sent);
  const auto Got = CommandCodec::DecodeAll(Wire);
  REQUIRE(Got.has_value());
  REQUIRE_EQ(Got->size(), Sent.size());
  for (size_t Index = 0; Index < Sent.size(); ++Index) {
    CHECK(Bytes((*Got)[Index]) == Bytes(Sent[Index]));
  }

  // no commands are no bytes
  CHECK(CommandCodec::EncodeAll({}).empty());
  REQUIRE(CommandCodec::DecodeAll({}).has_value());
  CHECK(CommandCodec::DecodeAll({})->empty());

  // one good command, then part of another
  std::vector<uint8_t> Cut = Bytes(Sent[0]);
  Cut.push_back(0);
  CHECK_FALSE(CommandCodec::DecodeAll(Cut).has_value());
}
