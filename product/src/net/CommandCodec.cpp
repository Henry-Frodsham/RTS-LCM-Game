// Copyright (c) 2026 Henry Frodsham
#include "net/CommandCodec.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
class Writer {
 public:
  explicit Writer(std::vector<uint8_t>* Bytes) : Out(Bytes) {}

  template <typename T>
  void Bits(T Value) {
    static_assert(std::is_trivially_copyable_v<T>);
    uint8_t Raw[sizeof(T)];
    std::memcpy(Raw, &Value, sizeof(T));
    // little endian whatever the machine
    if constexpr (std::endian::native == std::endian::big) {
      std::reverse(std::begin(Raw), std::end(Raw));
    }
    Out->insert(Out->end(), std::begin(Raw), std::end(Raw));
  }
  void Vec(const Vec3& V) {
    Bits(V.x);
    Bits(V.y);
    Bits(V.z);
  }
  void Text(const std::string& S) {
    Bits(static_cast<uint32_t>(S.size()));
    Out->insert(Out->end(), S.begin(), S.end());
  }
  void Biomes(const std::vector<BiomeType>& List) {
    Bits(static_cast<uint32_t>(List.size()));
    for (BiomeType Biome : List) Bits(Biome);
  }
  void Entity(entt::entity E) { Bits(static_cast<uint32_t>(E)); }
  void Counts(const std::vector<int32_t>& List) {
    Bits(static_cast<uint32_t>(List.size()));
    for (const int32_t Value : List) Bits(Value);
  }

 private:
  std::vector<uint8_t>* Out;
};

// reads in step with Writer. once a read runs past the end every later read
// gives zero and Ok() is false
class Reader {
 public:
  Reader(const std::vector<uint8_t>& Bytes, size_t Offset)
      : In(Bytes), At(Offset) {}

  template <typename T>
  T Bits() {
    T Value{};
    if (!Ok() || In.size() - At < sizeof(T)) {
      Failed = true;
      return Value;
    }
    uint8_t Raw[sizeof(T)];
    std::memcpy(Raw, In.data() + At, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) {
      std::reverse(std::begin(Raw), std::end(Raw));
    }
    std::memcpy(&Value, Raw, sizeof(T));
    At += sizeof(T);
    return Value;
  }
  Vec3 Vec() {
    const float X = Bits<float>(), Y = Bits<float>(), Z = Bits<float>();
    return Vec3(X, Y, Z);
  }
  std::string Text() {
    const uint32_t Size = Bits<uint32_t>();
    if (!Ok() || In.size() - At < Size) {
      Failed = true;
      return {};
    }
    std::string S(In.begin() + At, In.begin() + At + Size);
    At += Size;
    return S;
  }
  std::vector<BiomeType> Biomes() {
    const uint32_t Count = Bits<uint32_t>();
    std::vector<BiomeType> List;
    // a count larger than what is left can't be real
    if (!Ok() || In.size() - At < Count) {
      Failed = true;
      return List;
    }
    for (uint32_t Index = 0; Index < Count; ++Index) {
      List.push_back(Bits<BiomeType>());
    }
    return List;
  }
  entt::entity Entity() { return static_cast<entt::entity>(Bits<uint32_t>()); }
  std::vector<entt::entity> Entities() {
    const uint32_t Count = Bits<uint32_t>();
    std::vector<entt::entity> List;
    // a count larger than what is left can't be real
    if (!Ok() || (In.size() - At) / sizeof(uint32_t) < Count) {
      Failed = true;
      return List;
    }
    for (uint32_t Index = 0; Index < Count; ++Index) {
      List.push_back(Entity());
    }
    return List;
  }

  std::vector<int32_t> Counts() {
    const uint32_t Count = Bits<uint32_t>();
    std::vector<int32_t> List;
    // a count larger than what is left can't be real
    if (!Ok() || (In.size() - At) / sizeof(int32_t) < Count) {
      Failed = true;
      return List;
    }
    for (uint32_t Index = 0; Index < Count; ++Index) {
      List.push_back(Bits<int32_t>());
    }
    return List;
  }

  bool Ok() const { return !Failed; }
  size_t Offset() const { return At; }

 private:
  const std::vector<uint8_t>& In;
  size_t At;
  bool Failed = false;
};

void Write(Writer& W, const CameraSnapshot& Camera) {
  for (const auto& Row : Camera.InverseViewProjection) {
    for (float Value : Row) W.Bits(Value);
  }
  for (const auto& Row : Camera.ViewProjection) {
    for (float Value : Row) W.Bits(Value);
  }
  W.Bits(Camera.Aspect);
  W.Vec(Camera.Position);
}
CameraSnapshot ReadCamera(Reader& R) {
  CameraSnapshot Camera;
  for (auto& Row : Camera.InverseViewProjection) {
    for (float& Value : Row) Value = R.Bits<float>();
  }
  for (auto& Row : Camera.ViewProjection) {
    for (float& Value : Row) Value = R.Bits<float>();
  }
  Camera.Aspect = R.Bits<float>();
  Camera.Position = R.Vec();
  return Camera;
}

void Write(Writer& W, const SpawnCityCommand& C) {
  W.Text(C.NodeName);
  W.Text(C.MeshName);
  W.Text(C.EntityName);
  W.Vec(C.InitialPosition);
  W.Vec(C.SurfaceNormal);
  W.Biomes(C.AllowedBiomes);
  W.Bits<int32_t>(C.UnitProdPerM);
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Name);
  W.Bits<int32_t>(C.Population.Start);
  for (const int32_t Share : C.Population.Mix) {
    W.Bits<int32_t>(Share);
  }
  W.Bits(C.Population.SecondsPerPerson);
  W.Bits<int32_t>(C.Population.Capacity);
  for (const Strata& Class : C.Population.Needs) {
    for (const std::vector<NeedSpec>& Needs : Class) {
      W.Bits(static_cast<uint32_t>(Needs.size()));
      for (const NeedSpec& Need : Needs) {
        W.Counts(Need.Goods);
        W.Bits(Need.Amount);
      }
    }
  }
  for (const int32_t Tax : C.Population.Taxes) W.Bits<int32_t>(Tax);
  for (const int32_t Wage : C.Population.Wages) W.Bits<int32_t>(Wage);
  for (const int32_t Coins : C.Population.Savings) W.Bits<int32_t>(Coins);
  for (const int32_t Share : C.Population.Invests) W.Bits<int32_t>(Share);
  W.Bits(static_cast<uint32_t>(C.Resources.size()));
  for (const ResourceSpec& Good : C.Resources) {
    W.Text(Good.Key);
    W.Text(Good.Label);
    W.Bits<int32_t>(Good.BasePrice);
  }
  W.Bits<int32_t>(C.Buildings.Rings);
  W.Bits<int32_t>(C.Buildings.WithoutUpkeep);
  W.Bits<int32_t>(C.Buildings.LandStart);
  W.Bits<int32_t>(C.Storage);
  W.Bits<int32_t>(C.StartingStock);
  W.Bits(static_cast<uint32_t>(C.Buildings.Buildings.size()));
  for (const BuildingSpec& Building : C.Buildings.Buildings) {
    W.Text(Building.Name);
    W.Text(Building.Label);
    W.Text(Building.Deposit);
    for (const int32_t Staff : Building.Staff) W.Bits<int32_t>(Staff);
    W.Bits<int32_t>(Building.Levels);
    W.Bits(Building.HasLevels);
    for (const int32_t Weight : Building.Land) W.Bits<int32_t>(Weight);
    W.Bits(Building.Coastal);
    W.Biomes(Building.Biomes);
    W.Counts(Building.PerMinute);
    W.Counts(Building.Inputs);
    W.Counts(Building.Upkeep);
    W.Bits<int32_t>(Building.Security);
    W.Bits<int32_t>(Building.Construction);
    W.Bits<int64_t>(Building.Cost);
    W.Bits<int32_t>(Building.Points);
    W.Bits<int32_t>(Building.Caravan.Capacity);
    W.Bits<int64_t>(Building.Caravan.Purse);
    W.Bits(Building.Caravan.Speed);
    W.Text(Building.Caravan.Mesh);
    W.Biomes(Building.Caravan.Biomes);
    W.Bits(Building.Caravan.PickRadius);
    W.Bits(Building.Caravan.PickHeight);
    W.Bits<int32_t>(Building.Caravan.MinLoad);
    W.Counts(Building.Caravan.Food);
    W.Bits<int32_t>(Building.Caravan.Stops);
    W.Bits<int32_t>(Building.Caravan.Fleet);
    W.Bits<int32_t>(Building.Caravan.Growth);
    W.Bits<int32_t>(Building.Caravan.Saving);
    W.Bits<int32_t>(Building.Caravan.Running);
  }
  W.Bits(C.Zone.Radius);
  W.Bits<int32_t>(C.Zone.PeoplePerHouse);
  W.Text(C.Zone.HouseMesh);
  W.Bits(static_cast<uint32_t>(C.Projects.size()));
  for (const CityProjectSpec& Project : C.Projects) {
    W.Text(Project.Name);
    W.Text(Project.Label);
    W.Bits(Project.Points);
    W.Bits<int64_t>(Project.Cost);
    W.Bits<int32_t>(Project.Capacity);
    W.Bits(static_cast<uint32_t>(Project.Levels.size()));
    for (const auto& [Name, Levels] : Project.Levels) {
      W.Text(Name);
      W.Bits<int32_t>(Levels);
    }
    W.Bits<int32_t>(Project.Storage);
  }
  W.Bits<int32_t>(C.Road.Points);
  W.Bits<int64_t>(C.Road.Cost);
  W.Text(C.Road.Good);
  W.Bits<int32_t>(C.Road.Units);
  W.Biomes(C.Road.Biomes);
}
void Write(Writer& W, const SpawnUnitCommand& C) {
  W.Text(C.NodeName);
  W.Text(C.MeshName);
  W.Text(C.EntityName);
  W.Vec(C.InitialPosition);
  W.Vec(C.SurfaceNormal);
  W.Biomes(C.AllowedBiomes);
  W.Bits(C.Health);
  W.Bits(C.Radius);
  W.Bits(C.Power);
  W.Bits<int32_t>(C.PlayerId);
  W.Bits(C.MoveSpeed);
}
void Write(Writer& W, const SpawnBlueprintCommand& C) {
  W.Text(C.Blueprint);
  W.Text(C.NodeName);
  W.Text(C.EntityName);
  W.Vec(C.Position);
  W.Vec(C.SurfaceNormal);
  W.Bits(C.Biome);
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Name);
}
void Write(Writer& W, const SelectAtCursorCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Vec(C.Ray.Origin);
  W.Vec(C.Ray.Direction);
  W.Bits<uint8_t>(C.Additive);
  W.Bits<uint8_t>(C.Screen.has_value());
  if (C.Screen) {
    Write(W, C.Screen->Camera);
    W.Bits(C.Screen->X);
    W.Bits(C.Screen->Y);
  }
}
void Write(Writer& W, const SelectInBoxCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  Write(W, C.Camera);
  W.Bits(C.X0);
  W.Bits(C.Y0);
  W.Bits(C.X1);
  W.Bits(C.Y1);
  W.Bits<uint8_t>(C.Additive);
}
void Write(Writer& W, const ClearSelectionCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
}
void Write(Writer& W, const CancelPathPreviewCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
}
void Write(Writer& W, const MoveUnitCommand& C) {
  W.Entity(C.Entity);
  W.Vec(C.Position);
  W.Vec(C.SurfaceNormal);
  W.Bits(C.SelectedBiome);
  W.Bits<int32_t>(C.PlayerId);
}
void Write(Writer& W, const PreviewPathCommand& C) {
  W.Entity(C.Entity);
  W.Vec(C.Position);
  W.Bits(C.SelectedBiome);
  W.Bits<int32_t>(C.PlayerId);
}
void Write(Writer& W, const DestroyEntityCommand& C) {
  W.Entity(C.Entity);
  W.Bits<int32_t>(C.PlayerId);
}
void Write(Writer& W, const StartCityProjectCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Project);
  W.Bits<uint8_t>(C.Queue ? 1 : 0);
}
void Write(Writer& W, const FundBuildingCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Building);
  W.Bits<uint8_t>(C.Open ? 1 : 0);
}
void Write(Writer& W, const BuySharesCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Building);
}
void Write(Writer& W, const BuildRoadCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Vec(C.Position);
}
void Write(Writer& W, const PreviewRoadCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Vec(C.Position);
}
void Write(Writer& W, const FoundVillageCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Vec(C.Position);
  W.Text(C.Specialisation);
  W.Text(C.NodeName);
  W.Text(C.EntityName);
}
void Write(Writer& W, const PreviewSettlementCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Text(C.Blueprint);
  W.Vec(C.Position);
}
void Write(Writer& W, const FaceTowardsCommand& C) {
  W.Bits<int32_t>(C.PlayerId);
  W.Bits(static_cast<uint32_t>(C.Units.size()));
  for (const entt::entity Unit : C.Units) W.Entity(Unit);
  W.Vec(C.Point);
}

// the variant's alternatives, by index, read in the order Write wrote them.
// a function's arguments are evaluated in no fixed order, so each value is
// read into a local first
std::optional<SimCommand> Read(Reader& R, uint8_t Index) {
  switch (Index) {
    case 0: {
      std::string Node = R.Text(), Mesh = R.Text(), Name = R.Text();
      const Vec3 At = R.Vec(), Up = R.Vec();
      std::vector<BiomeType> Biomes = R.Biomes();
      const int Rate = R.Bits<int32_t>(), Id = R.Bits<int32_t>();
      SpawnCityCommand City(std::move(Node), std::move(Mesh), std::move(Name),
                            At, Up, std::move(Biomes), Rate, Id);
      City.Name = R.Text();
      City.Population.Start = R.Bits<int32_t>();
      for (int32_t& Share : City.Population.Mix) {
        Share = R.Bits<int32_t>();
      }
      City.Population.SecondsPerPerson = R.Bits<float>();
      City.Population.Capacity = R.Bits<int32_t>();
      for (Strata& Class : City.Population.Needs) {
        for (std::vector<NeedSpec>& Needs : Class) {
          const uint32_t Count = R.Bits<uint32_t>();
          for (uint32_t i = 0; i < Count && R.Ok(); ++i) {
            NeedSpec Need;
            Need.Goods = R.Counts();
            Need.Amount = R.Bits<int32_t>();
            Needs.push_back(std::move(Need));
          }
        }
      }
      for (int32_t& Tax : City.Population.Taxes) Tax = R.Bits<int32_t>();
      for (int32_t& Wage : City.Population.Wages) Wage = R.Bits<int32_t>();
      for (int32_t& Coins : City.Population.Savings) {
        Coins = R.Bits<int32_t>();
      }
      for (int32_t& Share : City.Population.Invests) Share = R.Bits<int32_t>();
      const uint32_t Goods = R.Bits<uint32_t>();
      for (uint32_t i = 0; i < Goods && R.Ok(); ++i) {
        ResourceSpec Good;
        Good.Key = R.Text();
        Good.Label = R.Text();
        Good.BasePrice = R.Bits<int32_t>();
        City.Resources.push_back(std::move(Good));
      }
      City.Buildings.Rings = R.Bits<int32_t>();
      City.Buildings.WithoutUpkeep = R.Bits<int32_t>();
      City.Buildings.LandStart = R.Bits<int32_t>();
      City.Storage = R.Bits<int32_t>();
      City.StartingStock = R.Bits<int32_t>();
      const uint32_t Buildings = R.Bits<uint32_t>();
      for (uint32_t i = 0; i < Buildings && R.Ok(); ++i) {
        BuildingSpec Building;
        Building.Name = R.Text();
        Building.Label = R.Text();
        Building.Deposit = R.Text();
        for (int32_t& Staff : Building.Staff) Staff = R.Bits<int32_t>();
        Building.Levels = R.Bits<int32_t>();
        Building.HasLevels = R.Bits<bool>();
        for (int32_t& Weight : Building.Land) Weight = R.Bits<int32_t>();
        Building.Coastal = R.Bits<bool>();
        Building.Biomes = R.Biomes();
        Building.PerMinute = R.Counts();
        Building.Inputs = R.Counts();
        Building.Upkeep = R.Counts();
        Building.Security = R.Bits<int32_t>();
        Building.Construction = R.Bits<int32_t>();
        Building.Cost = R.Bits<int64_t>();
        Building.Points = R.Bits<int32_t>();
        Building.Caravan.Capacity = R.Bits<int32_t>();
        Building.Caravan.Purse = R.Bits<int64_t>();
        Building.Caravan.Speed = R.Bits<float>();
        Building.Caravan.Mesh = R.Text();
        Building.Caravan.Biomes = R.Biomes();
        Building.Caravan.PickRadius = R.Bits<float>();
        Building.Caravan.PickHeight = R.Bits<float>();
        Building.Caravan.MinLoad = R.Bits<int32_t>();
        Building.Caravan.Food = R.Counts();
        Building.Caravan.Stops = R.Bits<int32_t>();
        Building.Caravan.Fleet = R.Bits<int32_t>();
        Building.Caravan.Growth = R.Bits<int32_t>();
        Building.Caravan.Saving = R.Bits<int32_t>();
        Building.Caravan.Running = R.Bits<int32_t>();
        City.Buildings.Buildings.push_back(std::move(Building));
      }
      City.Zone.Radius = R.Bits<float>();
      City.Zone.PeoplePerHouse = R.Bits<int32_t>();
      City.Zone.HouseMesh = R.Text();
      const uint32_t Projects = R.Bits<uint32_t>();
      for (uint32_t i = 0; i < Projects && R.Ok(); ++i) {
        CityProjectSpec Project;
        Project.Name = R.Text();
        Project.Label = R.Text();
        Project.Points = R.Bits<int32_t>();
        Project.Cost = R.Bits<int64_t>();
        Project.Capacity = R.Bits<int32_t>();
        const uint32_t Levels = R.Bits<uint32_t>();
        for (uint32_t l = 0; l < Levels && R.Ok(); ++l) {
          std::string Name = R.Text();
          Project.Levels.emplace_back(std::move(Name), R.Bits<int32_t>());
        }
        Project.Storage = R.Bits<int32_t>();
        City.Projects.push_back(std::move(Project));
      }
      City.Road.Points = R.Bits<int32_t>();
      City.Road.Cost = R.Bits<int64_t>();
      City.Road.Good = R.Text();
      City.Road.Units = R.Bits<int32_t>();
      City.Road.Biomes = R.Biomes();
      return City;
    }
    case 1: {
      std::string Node = R.Text(), Mesh = R.Text(), Name = R.Text();
      const Vec3 At = R.Vec(), Up = R.Vec();
      std::vector<BiomeType> Biomes = R.Biomes();
      const float Health = R.Bits<float>(), Radius = R.Bits<float>(),
                  Power = R.Bits<float>();
      const int Id = R.Bits<int32_t>();
      const float Speed = R.Bits<float>();
      return SpawnUnitCommand(std::move(Node), std::move(Mesh),
                              std::move(Name), At, Up, std::move(Biomes),
                              Health, Radius, Power, Id, Speed);
    }
    case 2: {
      std::string Blueprint = R.Text(), Node = R.Text(), Name = R.Text();
      const Vec3 At = R.Vec(), Up = R.Vec();
      const BiomeType Biome = R.Bits<BiomeType>();
      const int Id = R.Bits<int32_t>();
      SpawnBlueprintCommand Spawn(std::move(Blueprint), std::move(Node),
                                  std::move(Name), At, Up, Biome, Id);
      Spawn.Name = R.Text();
      return Spawn;
    }
    case 3: {
      const int Id = R.Bits<int32_t>();
      SimRay Ray;
      Ray.Origin = R.Vec();
      Ray.Direction = R.Vec();
      const bool Additive = R.Bits<uint8_t>() != 0;
      SelectAtCursorCommand Command(Id, Ray, Additive);
      if (R.Bits<uint8_t>() != 0) {
        const CameraSnapshot Camera = ReadCamera(R);
        const float X = R.Bits<float>(), Y = R.Bits<float>();
        Command.Screen = SelectAtCursorCommand::ScreenPoint{Camera, X, Y};
      }
      return Command;
    }
    case 4: {
      const int Id = R.Bits<int32_t>();
      const CameraSnapshot Camera = ReadCamera(R);
      const float X0 = R.Bits<float>(), Y0 = R.Bits<float>(),
                  X1 = R.Bits<float>(), Y1 = R.Bits<float>();
      const bool Additive = R.Bits<uint8_t>() != 0;
      return SelectInBoxCommand(Id, Camera, X0, Y0, X1, Y1, Additive);
    }
    case 5:
      return ClearSelectionCommand(R.Bits<int32_t>());
    case 6:
      return CancelPathPreviewCommand(R.Bits<int32_t>());
    case 7: {
      const entt::entity Unit = R.Entity();
      const Vec3 At = R.Vec(), Up = R.Vec();
      const BiomeType Biome = R.Bits<BiomeType>();
      const int Id = R.Bits<int32_t>();
      return MoveUnitCommand(Unit, At, Up, Biome, Id);
    }
    case 8: {
      const entt::entity Unit = R.Entity();
      const Vec3 At = R.Vec();
      const BiomeType Biome = R.Bits<BiomeType>();
      const int Id = R.Bits<int32_t>();
      return PreviewPathCommand(Unit, At, Biome, Id);
    }
    case 9: {
      const entt::entity Unit = R.Entity();
      return DestroyEntityCommand(Unit, R.Bits<int32_t>());
    }
    case 10: {
      const int Id = R.Bits<int32_t>();
      std::vector<entt::entity> Units = R.Entities();
      const Vec3 Point = R.Vec();
      return FaceTowardsCommand(Id, std::move(Units), Point);
    }
    case 11: {
      const int Id = R.Bits<int32_t>();
      std::string Project = R.Text();
      const bool Queue = R.Bits<uint8_t>() != 0;
      return StartCityProjectCommand(Id, std::move(Project), Queue);
    }
    case 12: {
      const int Id = R.Bits<int32_t>();
      std::string Building = R.Text();
      const bool Open = R.Bits<uint8_t>() != 0;
      return FundBuildingCommand(Id, std::move(Building), Open);
    }
    case 13: {
      const int Id = R.Bits<int32_t>();
      return BuySharesCommand(Id, R.Text());
    }
    case 14: {
      const int Id = R.Bits<int32_t>();
      return BuildRoadCommand(Id, R.Vec());
    }
    case 15: {
      const int Id = R.Bits<int32_t>();
      return PreviewRoadCommand(Id, R.Vec());
    }
    case 16: {
      const int Id = R.Bits<int32_t>();
      const Vec3 At = R.Vec();
      std::string Building = R.Text(), Node = R.Text(), Name = R.Text();
      return FoundVillageCommand(Id, At, std::move(Building), std::move(Node),
                                 std::move(Name));
    }
    case 17: {
      const int Id = R.Bits<int32_t>();
      std::string Blueprint = R.Text();
      return PreviewSettlementCommand(Id, std::move(Blueprint), R.Vec());
    }
    default:
      return std::nullopt;
  }
}
}  // namespace

namespace CommandCodec {

void Encode(const QueuedCommand& Command, std::vector<uint8_t>* Out) {
  static_assert(std::variant_size_v<SimCommand> == 18,
                "a new command needs writing and reading here");
  Writer W(Out);
  W.Bits(Command.Tick);
  W.Bits<int32_t>(Command.PlayerId);
  W.Bits(Command.Sequence);
  W.Bits(static_cast<uint8_t>(Command.Command.index()));
  std::visit([&W](const auto& C) { Write(W, C); }, Command.Command);
}

std::optional<QueuedCommand> Decode(const std::vector<uint8_t>& Bytes,
                                    size_t* Offset) {
  Reader R(Bytes, *Offset);
  const uint64_t Tick = R.Bits<uint64_t>();
  const int PlayerId = R.Bits<int32_t>();
  const uint32_t Sequence = R.Bits<uint32_t>();
  const uint8_t Index = R.Bits<uint8_t>();
  if (!R.Ok()) return std::nullopt;
  std::optional<SimCommand> Command = Read(R, Index);
  if (!Command || !R.Ok()) return std::nullopt;
  *Offset = R.Offset();
  return QueuedCommand{Tick, PlayerId, Sequence, std::move(*Command)};
}

void EncodeBundle(const TickBundle& Bundle, std::vector<uint8_t>* Out) {
  Writer W(Out);
  W.Bits(Bundle.Tick);
  W.Bits<int32_t>(Bundle.Peer);
  W.Bits<uint8_t>(Bundle.HasHash);
  W.Bits(Bundle.HashedTick);
  W.Bits(Bundle.Hash);
  W.Bits(static_cast<uint32_t>(Bundle.Commands.size()));
  for (const QueuedCommand& Command : Bundle.Commands) {
    Encode(Command, Out);
  }
}

std::optional<TickBundle> DecodeBundle(const std::vector<uint8_t>& Bytes,
                                       size_t* Offset) {
  Reader R(Bytes, *Offset);
  TickBundle Bundle;
  Bundle.Tick = R.Bits<uint64_t>();
  Bundle.Peer = R.Bits<int32_t>();
  Bundle.HasHash = R.Bits<uint8_t>() != 0;
  Bundle.HashedTick = R.Bits<uint64_t>();
  Bundle.Hash = R.Bits<uint64_t>();
  const uint32_t Count = R.Bits<uint32_t>();
  // every command takes more than a byte, so a count larger than what is
  // left can't be real
  if (!R.Ok() || Count > Bytes.size() - R.Offset()) return std::nullopt;
  size_t At = R.Offset();
  for (uint32_t Index = 0; Index < Count; ++Index) {
    std::optional<QueuedCommand> Command = Decode(Bytes, &At);
    if (!Command) return std::nullopt;
    Bundle.Commands.push_back(std::move(*Command));
  }
  *Offset = At;
  return Bundle;
}

void EncodeMatch(const MatchSettings& Match, std::vector<uint8_t>* Out) {
  Writer W(Out);
  W.Bits<int32_t>(Match.LocalPeer);
  W.Bits<int32_t>(Match.Peers);
  W.Bits<int32_t>(Match.FirstPlayerId);
  W.Bits(Match.Seed);
  W.Bits(Match.Subdivisions);
  W.Bits(Match.Radius);
  W.Bits(Match.InputDelay);
}

std::optional<MatchSettings> DecodeMatch(const std::vector<uint8_t>& Bytes,
                                         size_t* Offset) {
  Reader R(Bytes, *Offset);
  MatchSettings Match;
  Match.LocalPeer = R.Bits<int32_t>();
  Match.Peers = R.Bits<int32_t>();
  Match.FirstPlayerId = R.Bits<int32_t>();
  Match.Seed = R.Bits<uint32_t>();
  Match.Subdivisions = R.Bits<uint32_t>();
  Match.Radius = R.Bits<float>();
  Match.InputDelay = R.Bits<uint64_t>();
  // a peer outside the match can't be this machine, and player ids start at 1
  if (!R.Ok() || Match.LocalPeer < 0 || Match.LocalPeer >= Match.Peers ||
      Match.FirstPlayerId < kOfflineFirstPlayerId) {
    return std::nullopt;
  }
  *Offset = R.Offset();
  return Match;
}

}  // namespace CommandCodec
