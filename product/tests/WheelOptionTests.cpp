// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "sim/ECSHelper.h"
#include "core/ErrorReporter.h"
#include "input/InputTranslator.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/InteractionWheel.h"
#include "instance/Player.h"
#include "render/RenderSystem.h"
#include "render/ViewPortController.h"
#include "ui/OverlayController.h"
#include "ui/UiStyle.h"
#include "TestCatalogue.h"
#include "TestPlayerInbox.h"
#include "sim/WheelOption.h"

// the interaction wheel's buttons come from the components on what the
// player has selected (ECSHelper::WheelOptionsFor): a city's
// ProducesUnitsComponent puts what it trains on the wheel, and a
// DestroyableComponent puts destroy there. the wheel shows those and nothing
// else, and the simulation won't place or destroy anything a selection
// couldn't have offered

namespace {
constexpr int kMe = 1;
constexpr int kRival = 2;

const Vec3 kSpot(0.f, 1.f, 0.f);

// the labels of Options, in order, which is what a player sees
std::vector<std::string> Labels(const std::vector<WheelOption>& Options) {
  std::vector<std::string> Out;
  for (const WheelOption& Option : Options) {
    Out.push_back(Option.Label);
  }
  return Out;
}

using Captions = std::vector<std::string>;

// doctest can't take entt::null apart in a comparison
bool IsNull(entt::entity Entity) { return Entity == entt::null; }

// a simulation with the test catalogue and no globe or renderer. entities
// stand apart along x, and are selected by a click straight down on them
struct OptionWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox MyInbox;
  float NextX = 0.f;

  OptionWorld() {
    Factory.SetCatalogue(TestCatalogue());
    MyInbox.RegisterWith(&Factory, kMe);
  }

  Vec3 NextSpot() {
    const Vec3 Spot(NextX, 0.f, 0.f);
    NextX += 1.f;
    return Spot;
  }

  // built from the test catalogue as the wheel would have it built
  entt::entity Place(const std::string& Blueprint, int Owner = kMe) {
    const EntityBlueprint* B = Factory.GetCatalogue().Find(Blueprint);
    REQUIRE(B != nullptr);
    if (B->Archetype == EntityArchetype::City) {
      SpawnCityCommand City(Blueprint, B->Mesh, Blueprint, NextSpot(),
                            Vec3::UnitY(), B->Biomes, B->UnitsPerMinute,
                            Owner);
      City.Trains = B->Trains;
      City.Destroyable = B->Destroyable;
      return Factory.SpawnCity(City);
    }
    SpawnUnitCommand Unit(Blueprint, B->Mesh, Blueprint, NextSpot(),
                          Vec3::UnitY(), B->Biomes, B->Health, B->Range,
                          B->Power, Owner, B->Speed);
    Unit.Destroyable = B->Destroyable;
    return Factory.SpawnUnit(Unit);
  }

  void Select(entt::entity Entity, bool Additive = true) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.CommandQueue->Enqueue(
        SelectAtCursorCommand(kMe, SimRay(Above, -Vec3::UnitY()), Additive));
    Factory.ApplyQueuedCommands();
  }

  // what the player's wheel would be sent now
  Captions Offered() { return Labels(Factory.WheelOptionsFor(kMe)); }

  entt::entity SpawnByWheel(const std::string& Blueprint, BiomeType On,
                            int Player = kMe) {
    return Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
        Blueprint, Blueprint + "_node", Blueprint + "_ent", kSpot,
        Vec3::UnitY(), On, Player));
  }
};
}  // namespace

// ------------------------------------------------------ what is offered

TEST_CASE("Wheel options - with nothing selected, only what a player can "
         "found on their own") {
  OptionWorld World;
  CHECK(World.Offered() == Captions{"CITY"});

  const std::vector<WheelOption> Options = World.Factory.WheelOptionsFor(kMe);
  REQUIRE_EQ(Options.size(), 1);
  CHECK(Options[0].Kind == WheelActionKind::Spawn);
  CHECK_EQ(Options[0].Blueprint, "city");
  CHECK(Options[0].Archetype == EntityArchetype::City);
  CHECK(Options[0].Biomes ==
        std::vector<BiomeType>{BiomeType::Plains, BiomeType::Forest});
}

TEST_CASE("Wheel options - a selected city offers what it trains, then "
         "destroy") {
  OptionWorld World;
  World.Select(World.Place("city"));
  CHECK(World.Offered() == Captions{"UNIT", "BOAT", "DES"});
}

TEST_CASE("Wheel options - a selected unit trains nothing, so it only "
         "offers destroy") {
  OptionWorld World;
  World.Select(World.Place("unit"));
  CHECK(World.Offered() == Captions{"DES"});
}

TEST_CASE("Wheel options - something that can do neither offers nothing at "
         "all, not even what a player founds alone") {
  OptionWorld World;
  World.Select(World.Place("wall"));
  CHECK(World.Offered().empty());
}

TEST_CASE("Wheel options - a mixed selection offers each option once, in "
         "selection order") {
  OptionWorld World;
  World.Select(World.Place("unit"));
  World.Select(World.Place("city"));
  World.Select(World.Place("city"));
  World.Select(World.Place("wall"));
  CHECK(World.Offered() == Captions{"UNIT", "BOAT", "DES"});
}

TEST_CASE("Wheel options - one destroyable entity in the selection is enough "
         "for destroy") {
  OptionWorld World;
  World.Select(World.Place("wall"));
  World.Select(World.Place("unit"));
  CHECK(World.Offered() == Captions{"DES"});
}

TEST_CASE("Wheel options - a trains list naming something the catalogue "
         "doesn't have offers the rest") {
  OptionWorld World;
  const entt::entity City = World.Place("city");
  World.Registry.get<ProducesUnitsComponent>(City).Trains = {"ghost", "boat"};
  World.Select(City);
  CHECK(World.Offered() == Captions{"BOAT", "DES"});
}

TEST_CASE("Wheel options - with no catalogue, nothing is offered but "
         "destroy") {
  OptionWorld World;
  const entt::entity City = World.Place("city");
  World.Factory.SetCatalogue(EntityCatalogue());
  CHECK(World.Offered().empty());

  // destroy needs nothing from the catalogue but its caption, which a
  // catalogue that failed to load (and was reported) doesn't have
  World.Select(City);
  const std::vector<WheelOption> Options = World.Factory.WheelOptionsFor(kMe);
  REQUIRE_EQ(Options.size(), 1);
  CHECK(Options[0].Kind == WheelActionKind::Destroy);
  CHECK(Options[0].Label.empty());
}

TEST_CASE("Wheel options - travel with every selection result, the greeting "
         "a new inbox gets included") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  Factory.SetCatalogue(TestCatalogue());

  TestPlayerInbox Inbox;
  const std::vector<SelectionResult> Greeting =
      Inbox.RegisterWith(&Factory, kMe);
  REQUIRE_EQ(Greeting.size(), 1);
  CHECK(Greeting[0].Selection.empty());
  CHECK(Labels(Greeting[0].Options) == Captions{"CITY"});

  SpawnUnitCommand Unit("u", "unit.gltf", "u", Vec3::Zero(), Vec3::UnitY(),
                        {BiomeType::Plains}, 100.f, 0.1f, 25.f, kMe, 0.3f);
  Factory.SpawnUnit(Unit);
  Factory.Apply(SelectAtCursorCommand(
      kMe, SimRay(Vec3::UnitY(), -Vec3::UnitY()), false));
  const std::vector<SelectionResult> Results = Inbox.TakeSelectionResults();
  REQUIRE_EQ(Results.size(), 1);
  CHECK(Labels(Results[0].Options) == Captions{"DES"});
}

TEST_CASE("Wheel options - each player gets the options for their own "
         "selection") {
  OptionWorld World;
  World.Select(World.Place("city"));
  CHECK(World.Offered() == Captions{"UNIT", "BOAT", "DES"});
  CHECK(Labels(World.Factory.WheelOptionsFor(kRival)) == Captions{"CITY"});
}

// ------------------------------------------- what the simulation accepts

TEST_CASE("Wheel spawn - a city founded with nothing selected is built from "
         "its blueprint") {
  OptionWorld World;
  const entt::entity City = World.SpawnByWheel("city", BiomeType::Plains);
  REQUIRE_FALSE(IsNull(City));

  CHECK_EQ(World.Registry.get<MeshComponent>(City).MeshName, "city.gltf");
  CHECK_EQ(World.Registry.get<SelectableComponent>(City).Radius,
           doctest::Approx(0.02f));
  CHECK_EQ(World.Registry.get<SelectableComponent>(City).Height,
           doctest::Approx(0.03f));
  CHECK_EQ(World.Registry.get<ProducesUnitsComponent>(City).NumPerMinute, 30);
  CHECK(World.Registry.get<ProducesUnitsComponent>(City).Trains ==
        std::vector<std::string>{"unit", "boat"});
  CHECK(World.Registry.all_of<DestroyableComponent>(City));
  CHECK_EQ(World.Registry.get<OwnershipComponent>(City).PlayerID, kMe);
}

TEST_CASE("Wheel spawn - a unit needs a city that trains it selected") {
  OptionWorld World;
  CHECK(IsNull(World.SpawnByWheel("unit", BiomeType::Plains)));
  CHECK(IsNull(World.SpawnByWheel("boat", BiomeType::Ocean)));

  World.Select(World.Place("city"));
  const entt::entity Unit = World.SpawnByWheel("unit", BiomeType::Plains);
  REQUIRE_FALSE(IsNull(Unit));
  CHECK_EQ(World.Registry.get<HealthComponent>(Unit).MaxHealth,
           doctest::Approx(100.f));
  CHECK_EQ(World.Registry.get<MovableComponent>(Unit).Speed,
           doctest::Approx(0.3f));

  const entt::entity Boat = World.SpawnByWheel("boat", BiomeType::Ocean);
  REQUIRE_FALSE(IsNull(Boat));
  CHECK_EQ(World.Registry.get<MeshComponent>(Boat).MeshName, "boat.gltf");
  CHECK_EQ(World.Registry.get<SelectableComponent>(Boat).Radius,
           doctest::Approx(0.015f));
}

TEST_CASE("Wheel spawn - somebody else's city doesn't train for you") {
  OptionWorld World;
  World.Place("city", kRival);
  World.Select(World.Place("unit"));
  CHECK(IsNull(World.SpawnByWheel("unit", BiomeType::Plains)));
}

TEST_CASE("Wheel spawn - a blueprint is refused on a biome it can't stand "
         "on") {
  OptionWorld World;
  CHECK(IsNull(World.SpawnByWheel("city", BiomeType::Ocean)));
  CHECK(IsNull(World.SpawnByWheel("city", BiomeType::Mountain)));

  World.Select(World.Place("city"));
  CHECK(IsNull(World.SpawnByWheel("boat", BiomeType::Plains)));
  CHECK(IsNull(World.SpawnByWheel("unit", BiomeType::Ocean)));
}

TEST_CASE("Wheel spawn - a blueprint nobody wrote is refused") {
  OptionWorld World;
  CHECK(IsNull(World.SpawnByWheel("dragon", BiomeType::Plains)));
  CHECK(World.Registry.view<OwnershipComponent>().empty());
}

TEST_CASE("Wheel spawn - the command goes through the inbox like any "
         "other") {
  OptionWorld World;
  World.Factory.CommandQueue->Enqueue(SpawnBlueprintCommand(
      "city", "n", "e", kSpot, Vec3::UnitY(), BiomeType::Forest, kMe));
  World.Factory.ApplyQueuedCommands();
  CHECK_EQ(World.Registry.view<ProducesUnitsComponent>().size(), 1);
}

TEST_CASE("Wheel destroy - only something destroyable goes, and only on its "
         "owner's order") {
  OptionWorld World;
  const entt::entity Wall = World.Place("wall");
  const entt::entity Unit = World.Place("unit");

  World.Factory.Apply(DestroyEntityCommand(Wall, kMe));
  CHECK(World.Registry.valid(Wall));

  World.Factory.Apply(DestroyEntityCommand(Unit, kRival));
  CHECK(World.Registry.valid(Unit));

  World.Factory.Apply(DestroyEntityCommand(Unit, kMe));
  CHECK_FALSE(World.Registry.valid(Unit));
}

// ----------------------------------------------------------- the wheel

namespace {
int NextThreadNumber() {
  return NextTestThread();
}

// a wheel on its own instance inbox, wired to the simulation as GameInstance
// wires it
struct WheelWorld {
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};
  int PlayerId;
  Player* Owner;
  InputTranslator* Translator;
  InteractionWheel* Wheel;

  WheelWorld() {
    RenderSystem::GetInstance().Init();
    Factory.SetCatalogue(TestCatalogue());
    PlayerId = NextThreadNumber();
    Owner = new Player(PlayerId);
    Translator = new InputTranslator(&Device, 800.f, 600.f, PlayerId,
                                     {800.f, 600.f});
    Wheel = new InteractionWheel(Translator, PlayerId, &Factory, Owner);
    Wheel->Listen(InstanceBus, &InstanceInbox);
    InstanceBus.Subscribe<SelectionResultEvent>(
        [this](const SelectionResultEvent& Event) {
          Wheel->ApplySelectionResult(Event.Result);
        });
    Factory.LinkInbox->Enqueue(
        RegisterPlayerInboxEvent(PlayerId, &InstanceInbox));
    RoundTrip();
  }

  ~WheelWorld() {
    delete Wheel;
    delete Translator;
    delete Owner;
  }

  void RoundTrip() {
    InstanceInbox.Dispatch();
    Factory.ApplyQueuedCommands();
    InstanceInbox.Dispatch();
  }

  void Toggle() {
    Wheel->OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, 0, nullptr)));
  }

  // a click on open ground, as the simulation reports one: where the wheel
  // places what it spawns
  void ClickGround(BiomeType Biome) {
    SelectionResult Result;
    Result.Selection = Factory.SelectionOf(PlayerId);
    Result.Options = Factory.WheelOptionsFor(PlayerId);
    Result.Ground.DidHit = true;
    Result.Ground.HitPoint = kSpot;
    Result.Ground.SurfaceNormal = Vec3::UnitY();
    Result.Ground.HitBiome = Biome;
    Wheel->ApplySelectionResult(Result);
  }

  void Press(int Slot) {
    InstanceInbox.Enqueue(WheelSlotPressedCommand(Slot));
    RoundTrip();
  }

  entt::entity OwnCity() {
    SpawnCityCommand City("c", "city.gltf", "c", Vec3(5.f, 0.f, 0.f),
                          Vec3::UnitY(), {BiomeType::Plains}, 30, PlayerId);
    City.Trains = {"unit", "boat"};
    const entt::entity Built = Factory.SpawnCity(City);
    Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
        PlayerId, SimRay(Vec3(5.f, 1.f, 0.f), -Vec3::UnitY()), false));
    RoundTrip();
    return Built;
  }
};
}  // namespace

TEST_CASE("Wheel - knows its options from the greeting, and shows nothing "
         "until it is opened") {
  WheelWorld World;
  CHECK(Labels(World.Wheel->Options()) == Captions{"CITY"});
  CHECK_FALSE(World.Wheel->IsOpen());
  CHECK(World.Wheel->ShownOptions().empty());

  World.Toggle();
  CHECK(World.Wheel->IsOpen());
  CHECK(Labels(World.Wheel->ShownOptions()) == Captions{"CITY"});

  World.Toggle();
  CHECK_FALSE(World.Wheel->IsOpen());
  CHECK(World.Wheel->ShownOptions().empty());
}

TEST_CASE("Wheel - an open wheel changes its buttons when the selection "
         "does") {
  WheelWorld World;
  World.Toggle();
  REQUIRE(Labels(World.Wheel->ShownOptions()) == Captions{"CITY"});

  World.OwnCity();
  CHECK(Labels(World.Wheel->ShownOptions()) ==
        Captions{"UNIT", "BOAT", "DES"});
}

TEST_CASE("Wheel - an option the player can't afford isn't shown") {
  WheelWorld World;
  World.Owner->AvailableCities = 0;
  World.Toggle();
  CHECK(World.Wheel->ShownOptions().empty());
  World.Toggle();

  World.OwnCity();
  World.Owner->AvailableUnits = 0;
  World.Toggle();
  CHECK(Labels(World.Wheel->ShownOptions()) == Captions{"DES"});
}

TEST_CASE("Wheel - an option costing more than the player's money isn't "
          "shown") {
  WheelWorld World;
  // the test catalogue, with a unit costing 25
  std::string Json = kTestCatalogueJson;
  const std::string Unit = R"("name": "unit",)";
  Json.insert(Json.find(Unit) + Unit.size(), R"( "cost": 25,)");
  std::string Why;
  const std::optional<EntityCatalogue> Costed =
      EntityCatalogue::Parse(Json, &Why);
  REQUIRE_MESSAGE(Costed.has_value(), Why);
  World.Factory.SetCatalogue(*Costed);
  World.OwnCity();

  World.Owner->Money = 24;
  World.Toggle();
  CHECK(Labels(World.Wheel->ShownOptions()) == Captions{"BOAT", "DES"});
  World.Toggle();
  World.Owner->Money = 25;
  World.Toggle();
  CHECK(Labels(World.Wheel->ShownOptions()) ==
        Captions{"UNIT", "BOAT", "DES"});
}

TEST_CASE("Wheel - pressing a spawn button places the blueprint on the "
         "clicked ground and spends the allowance") {
  WheelWorld World;
  // the last city of the allowance
  World.Owner->AvailableCities = 1;
  World.ClickGround(BiomeType::Plains);
  World.Toggle();
  REQUIRE(Labels(World.Wheel->ShownOptions()) == Captions{"CITY"});

  World.Press(0);
  // a city is named first (CityNamingTests.cpp), and the wheel makes way
  CHECK(World.Wheel->IsNamingCity());
  CHECK(World.Registry.view<ProducesUnitsComponent>().empty());
  CHECK_EQ(World.Owner->AvailableCities, 0);
  World.InstanceInbox.Enqueue(CityNameConfirmedCommand{});
  World.RoundTrip();
  CHECK_EQ(World.Registry.view<ProducesUnitsComponent>().size(), 1);
  // the last city is spent, so the button goes
  World.Toggle();
  CHECK(World.Wheel->ShownOptions().empty());
}

TEST_CASE("Wheel - a spawn on ground the blueprint can't stand on, or with "
         "no ground clicked, spends nothing") {
  WheelWorld World;
  World.Toggle();
  World.Press(0);  // nothing clicked yet
  CHECK(World.Registry.view<ProducesUnitsComponent>().empty());
  CHECK_EQ(World.Owner->AvailableCities, kStartingCities);

  World.ClickGround(BiomeType::Ocean);
  World.Press(0);
  CHECK(World.Registry.view<ProducesUnitsComponent>().empty());
  CHECK_EQ(World.Owner->AvailableCities, kStartingCities);
}

TEST_CASE("Wheel - a press on a slot the wheel isn't showing does nothing") {
  WheelWorld World;
  World.ClickGround(BiomeType::Plains);
  World.Press(0);  // closed: nothing shown
  World.Toggle();
  World.Press(1);
  World.Press(-1);
  CHECK(World.Registry.view<ProducesUnitsComponent>().empty());
  CHECK_EQ(World.Owner->AvailableCities, kStartingCities);
}

TEST_CASE("Wheel - a selected city's buttons train from it") {
  WheelWorld World;
  World.OwnCity();
  World.ClickGround(BiomeType::Ocean);
  World.Toggle();
  REQUIRE(Labels(World.Wheel->ShownOptions()) ==
          Captions{"UNIT", "BOAT", "DES"});

  World.Press(1);  // BOAT, onto the ocean
  CHECK_EQ(World.Registry.view<MovableComponent>().size(), 1);
  CHECK_EQ(World.Owner->AvailableUnits, 0);
}

TEST_CASE("Wheel - the destroy button destroys the selection") {
  WheelWorld World;
  const entt::entity City = World.OwnCity();
  World.Toggle();
  REQUIRE(Labels(World.Wheel->ShownOptions()) ==
          Captions{"UNIT", "BOAT", "DES"});

  World.Press(2);
  World.RoundTrip();
  CHECK_FALSE(World.Registry.valid(City));
  CHECK_FALSE(World.Wheel->HasSelection());
  // back to what a player with nothing selected can do
  CHECK(Labels(World.Wheel->ShownOptions()) == Captions{"CITY"});
}

TEST_CASE("Wheel - each button is fitted to its label, in one column from "
         "where the wheel was opened, whatever shape the viewport is") {
  WheelWorld World;
  RenderSystem& RS = RenderSystem::GetInstance();
  ViewPortController* Viewport = RS.CreateViewPort();
  Viewport->RegisterControllingDevice(&World.Device, World.PlayerId);
  World.OwnCity();
  World.Toggle();  // at the middle of the viewport
  REQUIRE(Labels(World.Wheel->ShownOptions()) ==
          Captions{"UNIT", "BOAT", "DES"});
  RS.RenderQueue->Dispatch();

  OverlayController& Control = *RS.GetOverlayController();
  Rml::Context* Context = RS.GetUiContext(Viewport);
  const UiStyle& Style = UiStyle::Game();
  const float Height = Style.TextHeight + 2.f * Style.ButtonPaddingY;
  const float Pitch = Height + Style.ButtonPaddingY;
  // full screen, then split side by side
  for (const Rml::Vector2i Shape : {Rml::Vector2i(1600, 900),
                                    Rml::Vector2i(800, 900)}) {
    CAPTURE(Shape.x);
    Context->SetDimensions(Shape);
    Control.RefitContext(Context);
    Context->Update();
    for (int Slot = 0; Slot < 3; ++Slot) {
      CAPTURE(Slot);
      const std::string Name = "interaction_wheel_" + std::to_string(Slot) +
                               "_" + std::to_string(World.PlayerId);
      const UiElement* Box = Control.GetModel().Find(Name);
      REQUIRE(Box != nullptr);
      Rml::Element* Text = Control.FindDrawn(Name + "_text");
      REQUIRE(Text != nullptr);
      REQUIRE_EQ(Text->GetContext(), Context);
      CHECK(Box->Visible);
      CHECK(Box->Left == doctest::Approx(0.5f));
      CHECK(Box->Top == doctest::Approx(0.5f - Pitch * Slot));
      CHECK(Box->Height == doctest::Approx(Height));
      const float Caption = static_cast<float>(
          Rml::ElementUtilities::GetStringWidth(
              Text, Control.GetModel().Find(Name + "_text")->Caption));
      CHECK_GT(Caption, 0.f);
      CHECK(Box->Width * Shape.x ==
            doctest::Approx(Caption + 2.f * Style.ButtonPaddingX * Shape.y)
                .epsilon(0.001));
    }
  }
}
