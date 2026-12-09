// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "CommandCodec.h"

// every command the simulation takes goes over the wire as bytes and comes
// back as the same command, tick, player and sequence, bit for bit

namespace {
QueuedCommand Stamped(SimCommand Command, uint64_t Tick = 42,
                      uint32_t Sequence = 7) {
  return QueuedCommand{Tick, PlayerOf(Command), Sequence, std::move(Command)};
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
      Stamped(SpawnCityCommand("node", "city.gltf", "city", Vec3(1, 2, 3),
                               Vec3(0, 1, 0),
                               {BiomeType::Plains, BiomeType::Forest}, 6, 2)),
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
