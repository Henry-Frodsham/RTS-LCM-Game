// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "net/CommandCodec.h"
#include "engine/render/RenderSystem.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"
#include "engine/ui/OverlayController.h"
#include "ui/ScreenLayout.h"

// a city's people: how a blueprint starts them, how they grow a head at a
// time towards the city's mix, and how the city's management tab shows them.
// and the tab's PROJECTS button, which opens the city's projects window

namespace {
const ClassCounts kGameMix = {40, 20, 5, 10, 25};
const Vec3 kSpot(0.f, 1.f, 0.f);

PopulationSpec GameSpec(int32_t Start = 100) {
  PopulationSpec Spec;
  Spec.Start = Start;
  Spec.Mix = kGameMix;
  Spec.SecondsPerPerson = 10.f;
  return Spec;
}

// a catalogue with one city, its population as Population (JSON) has it,
// or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Population,
                                             std::string* Why,
                                             const char* Archetype = "city") {
  const std::string Stats =
      std::string(Archetype) == "city"
          ? R"("units_per_minute": 0)"
          : R"("health": 1, "range": 0, "power": 0, "speed": 1)";
  const std::string Json = R"({ "destroy_label": "DES",
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": ")" +
                           std::string(Archetype) + R"(",
      "mesh": "city.gltf", "biomes": [ "Plains" ],
      "pick_radius": 0.02, "pick_height": 0.03, )" + Stats +
                           Population + "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

// the game's city's population, as resources/entities/blueprints.json has it
std::string GamePopulation() {
  return R"(, "population": { "start": 100, "seconds_per_person": 10, )"
         R"("mix": { "peasants": 40, "skilled": 20, "noble": 5, )"
         R"("wealthy": 10, "garrison": 25 } })";
}

std::string Refusal(const std::string& Population,
                    const char* Archetype = "city") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      CatalogueWith(Population, &Why, Archetype);
  CHECK_FALSE(Catalogue.has_value());
  return Why;
}

int32_t Heads(const CityPopulationComponent& City, SocialClass Class) {
  return City.Heads[static_cast<std::size_t>(Class)];
}

// a simulation founding towns from the catalogue above, with player 1's
// inbox, no globe and no renderer
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;

  TownWorld() {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue =
        CatalogueWith(GamePopulation(), &Why);
    REQUIRE_MESSAGE(Catalogue.has_value(), Why);
    Factory.SetCatalogue(*Catalogue);
    Inbox.RegisterWith(&Factory, 1);
  }

  entt::entity Found(const Vec3& At = kSpot) {
    SpawnBlueprintCommand Town("town", "n", "e", At, Vec3::UnitY(),
                               BiomeType::Plains, 1);
    Town.Name = "Sargot";
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    // compared outside the macro, which can't pick an entt::null overload
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    return Entity;
  }

  CityPopulationComponent& People(entt::entity Town) {
    return Registry.get<CityPopulationComponent>(Town);
  }

  void Select(entt::entity Entity, bool Additive = false) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.Apply(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), Additive));
    Inbox.TakeSelectionResults();
  }
};

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

const UiElement* Drawn(const std::string& Name, int Thread) {
  return Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
}

int NextThreadNumber() {
  return NextTestThread();
}

// a tab wired to an instance's inbox as GameInstance wires it, its buttons
// pressed as the main thread presses them
struct ProjectsWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};

  ProjectsWorld() { Tab.Listen(Bus, &Inbox, nullptr); }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found = Drawn(Name, Thread);
    REQUIRE(Found != nullptr);
    return *Found;
  }

  // a press and release in the middle of Name, then the inbox dispatched
  void Press(const std::string& Name) {
    const UiElement& Box = Find(Name);
    const float X = Box.Left + Box.Width * 0.5f;
    const float Y = Box.Top + Box.Height * 0.5f;
    OverlayController& Control = Overlays();
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, Thread, nullptr), true));
    Inbox.Dispatch();
  }

  bool WindowShown() const { return Find("city_projects_window").Visible; }
};
}  // namespace

// ------------------------------------------------------ starting people

TEST_CASE("Population - a city of 100 starts split exactly by its mix") {
  const CityPopulationComponent City = StartingPopulation(GameSpec());
  CHECK_EQ(City.Total(), 100);
  CHECK_EQ(City.Heads, kGameMix);
  CHECK_EQ(City.Mix, kGameMix);
  // ten seconds of 0.05 second ticks
  CHECK_EQ(City.TicksPerPerson, 200);
  CHECK_EQ(City.TicksToNextPerson, 200);
}

TEST_CASE("Population - heads lost rounding a small city down go to the "
          "classes furthest below their share, and none is lost") {
  const CityPopulationComponent City = StartingPopulation(GameSpec(7));
  CHECK_EQ(City.Total(), 7);
  CHECK_EQ(City.Heads, ClassCounts{3, 1, 0, 1, 2});
}

TEST_CASE("Population - a city with no one in it, or fewer than no one, "
          "has no one and never grows") {
  for (const int32_t Start : {0, -5}) {
    const CityPopulationComponent City = StartingPopulation(GameSpec(Start));
    CHECK_EQ(City.Total(), 0);
    CHECK_EQ(City.TicksPerPerson, 0);
  }
  // nor does one with no time between heads
  PopulationSpec Still = GameSpec();
  Still.SecondsPerPerson = 0.f;
  CHECK_EQ(StartingPopulation(Still).TicksPerPerson, 0);
}

TEST_CASE("Population - a new head goes to the class furthest below its "
          "share, and a tie to the first class") {
  CityPopulationComponent City;
  City.Mix = {50, 50, 0, 0, 0};
  City.AddPerson();
  CHECK_EQ(City.Heads, ClassCounts{1, 0, 0, 0, 0});
  City.AddPerson();
  CHECK_EQ(City.Heads, ClassCounts{1, 1, 0, 0, 0});

  // 100 at the game's mix: peasants is furthest below at 101
  CityPopulationComponent Game = StartingPopulation(GameSpec());
  Game.AddPerson();
  CHECK_EQ(Heads(Game, SocialClass::Peasants), 41);
  CHECK_EQ(Game.Total(), 101);
}

TEST_CASE("Population - growing a head at a time keeps the mix exact at "
          "every hundred") {
  CityPopulationComponent City = StartingPopulation(GameSpec());
  for (int i = 0; i < 900; ++i) {
    City.AddPerson();
  }
  CHECK_EQ(City.Heads, ClassCounts{400, 200, 50, 100, 250});
}

// ----------------------------------------------------------------- growth

TEST_CASE("Population - a city grows by one head every TicksPerPerson "
          "ticks, and an empty city not at all") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(Town,
                                            StartingPopulation(GameSpec()));
  const entt::entity Empty = Registry.create();
  Registry.emplace<CityPopulationComponent>(Empty,
                                            StartingPopulation(GameSpec(0)));

  for (int i = 0; i < 199; ++i) {
    GrowCities(&Registry);
  }
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Total(), 100);
  GrowCities(&Registry);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Total(), 101);
  for (int i = 0; i < 200; ++i) {
    GrowCities(&Registry);
  }
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Total(), 102);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Empty).Total(), 0);
}

TEST_CASE("Population - heads without work don't slow growth") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(Town,
                                            StartingPopulation(GameSpec()));
  CityBuildingsComponent Buildings;
  BuildingSpec Farm;
  Farm.Staff[static_cast<std::size_t>(SocialClass::Peasants)] = 1;
  Buildings.Buildings.push_back(Farm);
  Buildings.Levels.push_back(1);
  Buildings.MaxLevels.push_back(1);
  Registry.emplace<CityBuildingsComponent>(Town, Buildings);

  // 40 peasants for one place
  for (int i = 0; i < 200; ++i) {
    GrowCities(&Registry);
  }
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Total(), 101);
}

TEST_CASE("Population - two simulations grow alike, and the state hash "
          "sees every head and every tick towards the next") {
  TownWorld A;
  TownWorld B;
  A.Found();
  B.Found();
  const uint64_t Before = HashSimulation(A.Registry);
  CHECK_EQ(Before, HashSimulation(B.Registry));

  GrowCities(&A.Registry);
  const uint64_t Ticked = HashSimulation(A.Registry);
  CHECK_NE(Ticked, Before);
  for (int i = 0; i < 199; ++i) {
    GrowCities(&A.Registry);
  }
  for (int i = 0; i < 200; ++i) {
    GrowCities(&B.Registry);
  }
  CHECK_EQ(HashSimulation(A.Registry), HashSimulation(B.Registry));
}

// ------------------------------------------------------------ blueprints

TEST_CASE("Population - a city founded by blueprint starts with its "
          "blueprint's people") {
  TownWorld World;
  const CityPopulationComponent& People = World.People(World.Found());
  CHECK_EQ(People.Heads, kGameMix);
  CHECK_EQ(People.TicksPerPerson, 200);
}

TEST_CASE("Population - the game's city blueprint starts 100 people at the "
          "mix it was designed with") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const EntityBlueprint* City = Catalogue->Find("city");
  REQUIRE(City != nullptr);
  CHECK_EQ(City->Population.Start, 100);
  CHECK_EQ(City->Population.Mix, kGameMix);
}

TEST_CASE("Population - a city blueprint without people has none, and a "
          "mix may leave a class out") {
  std::string Why;
  std::optional<EntityCatalogue> Catalogue = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_EQ(Catalogue->Find("town")->Population.Start, 0);

  Catalogue = CatalogueWith(R"(, "population": { "start": 10,
      "seconds_per_person": 5, "mix": { "garrison": 100 } })",
                            &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_EQ(Catalogue->Find("town")->Population.Mix,
           ClassCounts{0, 0, 0, 0, 100});
}

TEST_CASE("Population - a blueprint's population is refused when it can't "
          "be used") {
  const auto With = [](const std::string& Start, const std::string& Seconds,
                       const std::string& Mix) {
    return R"(, "population": { "start": )" + Start +
           R"(, "seconds_per_person": )" + Seconds + R"(, "mix": )" + Mix +
           " }";
  };
  const std::string Mix = R"({ "peasants": 60, "garrison": 40 })";

  CHECK_NE(Refusal(With("100", "10", R"({ "peasants": 60 })"))
               .find("adds up to 60"),
           std::string::npos);
  CHECK_NE(Refusal(With("100", "10", R"({ "peasants": 110, "noble": -10 })"))
               .find("not 0 to 100"),
           std::string::npos);
  CHECK_NE(Refusal(With("100", "10", R"({ "serfs": 100 })")).find("serfs"),
           std::string::npos);
  CHECK_NE(Refusal(With("-1", "10", Mix)).find("below zero"),
           std::string::npos);
  CHECK_NE(Refusal(With("100", "0", Mix)).find("seconds_per_person"),
           std::string::npos);
  CHECK_NE(Refusal(With("100", "1e9", Mix)).find("too slowly"),
           std::string::npos);
  CHECK_NE(Refusal(With("100", "10", "[]")).find("mix"), std::string::npos);
  CHECK_NE(Refusal(R"(, "population": 100)").find("not an object"),
           std::string::npos);
  CHECK_NE(Refusal(With("\"many\"", "10", Mix)).find("start"),
           std::string::npos);
  CHECK_NE(Refusal(GamePopulation(), "unit").find("only a city has people"),
           std::string::npos);
}

TEST_CASE("Population - a city's people go over the wire with its command") {
  SpawnCityCommand City("n", "city.gltf", "e", kSpot, Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  City.Population = GameSpec(250);
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const PopulationSpec& Spec =
      std::get<SpawnCityCommand>(Got->Command).Population;
  CHECK_EQ(Spec.Start, 250);
  CHECK_EQ(Spec.Mix, kGameMix);
  CHECK_EQ(Spec.SecondsPerPerson, 10.f);

  // a population cut off on the wire is no command at all
  Wire.pop_back();
  Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Wire, &Offset).has_value());
}

// ------------------------------------------------- reporting to the player

TEST_CASE("Population - the player is sent their selected city's people, "
          "again only once they change, and nothing with no city "
          "selected") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Factory.SendCityPopulations();
  CHECK(World.Inbox.TakePopulations().empty());

  World.Select(Town);
  World.Factory.SendCityPopulations();
  std::vector<ClassCounts> Sent = World.Inbox.TakePopulations();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0], kGameMix);

  World.Factory.SendCityPopulations();
  CHECK(World.Inbox.TakePopulations().empty());

  World.People(Town).AddPerson();
  World.Factory.SendCityPopulations();
  Sent = World.Inbox.TakePopulations();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0][0], 41);

  World.Factory.Apply(ClearSelectionCommand(1));
  World.Inbox.TakeSelectionResults();
  World.People(Town).AddPerson();
  World.Factory.SendCityPopulations();
  CHECK(World.Inbox.TakePopulations().empty());
}

TEST_CASE("Population - with two cities selected, the player is sent the "
          "people of the one selected first") {
  TownWorld World;
  const entt::entity First = World.Found(kSpot);
  const entt::entity Second = World.Found(Vec3(5.f, 1.f, 0.f));
  for (int i = 0; i < 3; ++i) {
    World.People(Second).AddPerson();
  }
  World.Select(Second);
  World.Select(First, true);
  World.Factory.SendCityPopulations();
  const std::vector<ClassCounts> Sent = World.Inbox.TakePopulations();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0], World.People(Second).Heads);
}

// ----------------------------------------------------------------- the tab

TEST_CASE("City management tab - the population and security sit in a "
          "bordered box of their own, under the header and inside the "
          "panel") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  Tab.ShowFor(std::string("Sargot"));
  const UiElement Panel = *Drawn("city_tab_panel", Thread);
  const UiElement Header = *Drawn("city_tab_header", Thread);
  const UiElement* Box = Drawn("city_tab_population", Thread);
  REQUIRE(Box != nullptr);

  CHECK(Box->Bordered);
  CHECK(Box->Visible);
  CHECK_GT(Box->Top, Header.Top + Header.Height);
  CHECK(Box->Left == doctest::Approx(Header.Left));
  CHECK(Box->Width == doctest::Approx(Header.Width));
  CHECK_LT(Box->Top + Box->Height, Panel.Top + Panel.Height);

  // a line for the total and the security, each inside the box
  float Above = 0.f;
  for (const char* Key : {"total", "security"}) {
    const UiElement* Label =
        Drawn(std::string("city_tab_population_") + Key + "_label", Thread);
    const UiElement* Value =
        Drawn(std::string("city_tab_population_") + Key, Thread);
    REQUIRE(Label != nullptr);
    REQUIRE(Value != nullptr);
    CHECK_EQ(Label->Parent, Box->Name);
    CHECK_EQ(Value->Parent, Box->Name);
    CHECK_GE(Label->Top, Above);
    CHECK(Value->Top == doctest::Approx(Label->Top));
    CHECK_LE(Label->Left + Label->Width, Value->Left);
    CHECK_LE(Value->Left + Value->Width, Box->Width);
    CHECK_LE(Value->Top + Value->Height, Box->Height);
    Above = Label->Top + Label->Height;
  }
  CHECK_EQ(Drawn("city_tab_population_security_label", Thread)->Caption,
           "Security");
  // the classes have their own window
  CHECK(Drawn("city_tab_population_noble", Thread) == nullptr);
}

TEST_CASE("City management tab - shows the total of the classes' heads") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  Tab.ShowFor(std::string("Sargot"));
  Tab.ShowPopulation(kGameMix);
  CHECK_EQ(Drawn("city_tab_population_total", Thread)->Caption, "100");

  Tab.ShowPopulation({2, 1, 0, 0, 0});
  CHECK_EQ(Drawn("city_tab_population_total", Thread)->Caption, "3");

  Tab.ShowPopulation({0, 0, 0, 0, 0});
  CHECK_EQ(Drawn("city_tab_population_total", Thread)->Caption, "0");
}

TEST_CASE("City management tab - the population box hides and shows with "
          "the tab") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  CHECK_FALSE(Drawn("city_tab_population", Thread)->Visible);
  CHECK_FALSE(Drawn("city_tab_population_security", Thread)->Visible);

  Tab.ShowFor(std::string("Sargot"));
  CHECK(Drawn("city_tab_population", Thread)->Visible);
  CHECK(Drawn("city_tab_population_security_label", Thread)->Visible);

  Tab.ShowFor(std::nullopt);
  CHECK_FALSE(Drawn("city_tab_population", Thread)->Visible);
  CHECK_FALSE(Drawn("city_tab_population_security", Thread)->Visible);
  CHECK_FALSE(Drawn("city_tab_population_total_label", Thread)->Visible);
}

// --------------------------------------------------------------- projects

TEST_CASE("City management tab - a PROJECTS button sits in a bordered box "
          "of its own under the population, and shows with the tab") {
  ProjectsWorld World;
  CHECK_FALSE(World.Find("city_tab_actions").Visible);
  CHECK_FALSE(World.Find("city_tab_projects").Visible);

  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Panel = World.Find("city_tab_panel");
  const UiElement Population = World.Find("city_tab_population");
  const UiElement Actions = World.Find("city_tab_actions");
  const UiElement Button = World.Find("city_tab_projects");
  CHECK(Actions.Visible);
  CHECK(Actions.Bordered);
  CHECK(Button.Visible);
  CHECK_GT(Actions.Top, Population.Top + Population.Height);
  CHECK(Actions.Left == doctest::Approx(Population.Left));
  CHECK(Actions.Width == doctest::Approx(Population.Width));
  CHECK_LT(Actions.Top + Actions.Height, Panel.Top + Panel.Height);
  // the button inside it, at its left, clear of its edge
  CHECK_GT(Button.Top, Actions.Top);
  CHECK_LT(Button.Top + Button.Height, Actions.Top + Actions.Height);
  CHECK_GT(Button.Left, Actions.Left);
  CHECK_LT(Button.Left - Actions.Left, 0.02f);
  CHECK_LT(Button.Left + Button.Width, Actions.Left + Actions.Width * 0.5f);
  REQUIRE_FALSE(Button.Children.empty());
  CHECK_EQ(Overlays().GetModel().Find(Button.Children[0])->Caption,
           "PROJECTS");
}

TEST_CASE("City management tab - PROJECTS opens an empty window titled "
          "Projects, centred, in the middle of the screen, and its X closes "
          "it") {
  ProjectsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CHECK_FALSE(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.WindowShown());

  World.Press("city_tab_projects");
  CHECK(World.Tab.ProjectsOpen());
  CHECK(World.WindowShown());
  const UiElement Window = World.Find("city_projects_window");
  CHECK(Window.Left + Window.Width * 0.5f ==
        doctest::Approx(kWindowsCentreX));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  // the X in its top right corner
  const UiElement Close = World.Find("city_projects_close");
  CHECK(Close.Visible);
  CHECK_GT(Close.Left, Window.Left + Window.Width * 0.5f);
  CHECK_LE(Close.Left + Close.Width, Window.Left + Window.Width);
  CHECK_GE(Close.Top, Window.Top);
  CHECK_LT(Close.Top + Close.Height, Window.Top + Window.Height * 0.5f);
  // its title across the middle of its top, level with the X
  const UiElement Title = World.Find("city_projects_window_title");
  CHECK(Title.Visible);
  CHECK_EQ(Title.Caption, "Projects");
  CHECK_EQ(Title.Parent, Window.Name);
  CHECK(Title.Centred);
  CHECK(Title.Left == doctest::Approx(Window.Width * 0.5f));
  CHECK_LT(Title.Top, Close.Top + Close.Height - Window.Top);

  // pressed again while open, it stays open
  World.Press("city_tab_projects");
  CHECK(World.Tab.ProjectsOpen());

  World.Press("city_projects_close");
  CHECK_FALSE(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.WindowShown());
  CHECK_FALSE(World.Find("city_projects_close").Visible);
  CHECK_FALSE(World.Find("city_projects_window_title").Visible);
  // the tab stays open
  CHECK(World.Tab.IsOpen());
}

TEST_CASE("City management tab - the projects window closes with the tab, "
          "and can't be opened without it") {
  ProjectsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_projects");
  REQUIRE(World.Tab.ProjectsOpen());

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.WindowShown());
  CHECK_FALSE(World.Find("city_tab_projects").Visible);

  // a press that was already on its way when the tab closed opens nothing
  World.Inbox.Enqueue(OpenCityProjectsCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.ProjectsOpen());
}
