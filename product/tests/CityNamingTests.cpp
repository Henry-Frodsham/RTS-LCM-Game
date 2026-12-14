// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestCatalogue.h"
#include "TestPlayerInbox.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/InputEvent.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "net/CommandCodec.h"
#include "render/RenderSystem.h"
#include "render/ViewPortController.h"
#include "sim/CityComponents.h"
#include "sim/ECSHelper.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/UnitBanners.h"
#include "ui/CityManagementTab.h"
#include "ui/InteractionWheel.h"
#include "ui/OverlayController.h"

// a city founded from the wheel is named first: the wheel opens a prompt,
// and only once the name is confirmed is the city sent to the simulation,
// carrying its name, which its banner and its management tab show

namespace {
const Vec3 kSpot(0.f, 1.f, 0.f);

int NextThreadNumber() {
  return NextTestThread();
}

bool IsNull(entt::entity Entity) { return Entity == entt::null; }

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// the element Name of player Thread's UI, as the render side has it now
const UiElement* Drawn(const std::string& Name, int Thread) {
  return Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
}

// a simulation with the test catalogue, no globe and no renderer
struct NamingWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;

  NamingWorld() {
    Factory.SetCatalogue(TestCatalogue());
    Inbox.RegisterWith(&Factory, 1);
  }

  entt::entity Found(const std::string& Name, const Vec3& At = kSpot) {
    SpawnBlueprintCommand City("city", "n", "e", At, Vec3::UnitY(),
                               BiomeType::Plains, 1);
    City.Name = Name;
    return Factory.SpawnFromBlueprint(City);
  }

  // a click straight down on Entity, and what the player was told of it
  SelectionResult Select(entt::entity Entity, bool Additive = false) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.CommandQueue->Enqueue(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), Additive));
    Factory.ApplyQueuedCommands();
    std::vector<SelectionResult> Results = Inbox.TakeSelectionResults();
    REQUIRE_FALSE(Results.empty());
    return Results.back();
  }
};

// a wheel wired to the simulation and its instance inbox as GameInstance
// wires it, with its naming prompt
struct WheelWorld {
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};
  int Thread = NextThreadNumber();
  Player Owner{Thread};
  InputTranslator Translator{&Device, 800.f, 600.f, Thread, {800.f, 600.f}};
  InteractionWheel Wheel{&Translator, Thread, &Factory, &Owner};

  WheelWorld() {
    Factory.SetCatalogue(TestCatalogue());
    Translator.Listen(InstanceBus);
    Wheel.Listen(InstanceBus, &InstanceInbox);
    InstanceBus.Subscribe<SelectionResultEvent>(
        [this](const SelectionResultEvent& Event) {
          Wheel.ApplySelectionResult(Event.Result);
        });
    Factory.LinkInbox->Enqueue(
        RegisterPlayerInboxEvent(Thread, &InstanceInbox));
    RoundTrip();

    // the ground a city is founded on, and the wheel opened over it
    SelectionResult Ground;
    Ground.Options = Factory.WheelOptionsFor(Thread);
    Ground.Ground.DidHit = true;
    Ground.Ground.HitPoint = kSpot;
    Ground.Ground.SurfaceNormal = Vec3::UnitY();
    Ground.Ground.HitBiome = BiomeType::Plains;
    Wheel.ApplySelectionResult(Ground);
    Wheel.OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, Thread, nullptr)));
  }

  // the controller outlives the test, so its prompt mustn't stay focused
  ~WheelWorld() {
    Wheel.OnCityNameCancelled();
    RenderSystem::GetInstance().RenderQueue->Dispatch();
  }

  void RoundTrip() {
    InstanceInbox.Dispatch();
    Factory.ApplyQueuedCommands();
    InstanceInbox.Dispatch();
  }

  // the main thread pressing the CITY button
  void PressCity() {
    REQUIRE_EQ(Wheel.ShownOptions().size(), 1);
    InstanceInbox.Enqueue(WheelSlotPressedCommand(0));
    RoundTrip();
  }

  // the main thread typing into the focused entry: what reaches the inbox
  // is dispatched after
  void Type(const std::string& Text, TextEdit Edit = TextEdit::Insert) {
    Overlays().TypeText(TypedTextCommand(Thread, Edit, Text));
    RoundTrip();
  }

  void Key(SDL_Keycode Code, bool Down) {
    SDL_KeyboardEvent Event{};
    Event.type = Down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    Event.key = Code;
    Event.down = Down;
    InstanceInbox.Enqueue(RawKBEvent(Event, !Down));
    InstanceInbox.Dispatch();
  }

  std::vector<std::string> Cities() {
    std::vector<std::string> Names;
    for (auto [Entity, City] : Registry.view<CityNameComponent>().each()) {
      Names.push_back(City.Name);
    }
    return Names;
  }
};
}  // namespace

// ------------------------------------------------------------- the name

TEST_CASE("CleanCityName - keeps a name as typed, up to its longest, in "
          "whole characters") {
  CHECK_EQ(CleanCityName("Avalon"), "Avalon");
  CHECK_EQ(CleanCityName(""), "");
  const std::string Long(kMaxCityNameLength + 10, 'a');
  CHECK_EQ(CleanCityName(Long), std::string(kMaxCityNameLength, 'a'));
  // two bytes a character: never cut through one
  std::string Accents;
  for (size_t Count = 0; Count < kMaxCityNameLength + 3; ++Count) {
    Accents += "\xC3\xA9";
  }
  CHECK_EQ(CleanCityName(Accents).size(), kMaxCityNameLength * 2);
}

TEST_CASE("CleanCityName - drops control characters") {
  CHECK_EQ(CleanCityName("Ava\nlon\t\x7F"), "Avalon");
  CHECK_EQ(CleanCityName("\r\n"), "");
}

// -------------------------------------------------------- the simulation

TEST_CASE("City naming - a city founded by blueprint keeps its name, "
          "cleaned") {
  NamingWorld World;
  const entt::entity City = World.Found("New\tAvalon");
  REQUIRE_FALSE(IsNull(City));
  CHECK_EQ(World.Registry.get<CityNameComponent>(City).Name, "NewAvalon");

  NamingWorld Other;
  const entt::entity Long = Other.Found(std::string(100, 'x'));
  CHECK_EQ(Other.Registry.get<CityNameComponent>(Long).Name,
           std::string(kMaxCityNameLength, 'x'));
}

TEST_CASE("City naming - its banner shows its name, and an unnamed city's "
          "keeps the blueprint's caption") {
  NamingWorld World;
  BannerSpec Spec;
  Spec.Caption = "CITY";
  const auto Build = [&World, &Spec](const std::string& Name, float X) {
    SpawnCityCommand City("n", "city.gltf", "e", Vec3(X, 0.f, 0.f),
                          Vec3::UnitY(), {BiomeType::Plains}, 30, 1);
    City.Banner = Spec;
    City.Name = Name;
    return World.Factory.SpawnCity(City);
  };
  const entt::entity Named = Build("Avalon", 0.f);
  const entt::entity Unnamed = Build("", 5.f);
  CHECK_EQ(World.Registry.get<BannerComponent>(Named).Spec.Caption, "Avalon");
  CHECK_EQ(World.Registry.get<BannerComponent>(Unnamed).Spec.Caption, "CITY");

  const std::vector<UnitBanner> Banners = BannersIn(World.Registry);
  REQUIRE_EQ(Banners.size(), 2);
  CHECK_EQ(Banners[0].Caption, "Avalon");
}

TEST_CASE("City naming - a selection result names the selected city, and "
          "nothing once none is selected") {
  NamingWorld World;
  const entt::entity City = World.Found("Avalon");
  const std::optional<std::string> Named = World.Select(City).City;
  REQUIRE(Named.has_value());
  CHECK_EQ(*Named, "Avalon");

  World.Factory.Apply(ClearSelectionCommand(1));
  const std::vector<SelectionResult> Cleared =
      World.Inbox.TakeSelectionResults();
  REQUIRE_FALSE(Cleared.empty());
  CHECK_FALSE(Cleared.back().City.has_value());
}

TEST_CASE("City naming - with two cities selected, the tab is for the one "
          "selected first; a unit alone names none") {
  NamingWorld World;
  const entt::entity First = World.Found("First", kSpot);
  const entt::entity Second = World.Found("Second", Vec3(5.f, 1.f, 0.f));
  World.Select(First);
  const std::optional<std::string> Both = World.Select(Second, true).City;
  REQUIRE(Both.has_value());
  CHECK_EQ(*Both, "First");

  SpawnUnitCommand Unit("u", "unit.gltf", "u", Vec3(10.f, 1.f, 0.f),
                        Vec3::UnitY(), {BiomeType::Plains}, 100.f, 0.1f, 1.f,
                        1, 0.3f);
  const entt::entity Soldier = World.Factory.SpawnUnit(Unit);
  CHECK_FALSE(World.Select(Soldier).City.has_value());
}

TEST_CASE("City naming - the name goes over the wire with the command") {
  SpawnBlueprintCommand Spawn("city", "n", "e", kSpot, Vec3::UnitY(),
                              BiomeType::Plains, 2);
  Spawn.Name = "Avalon";
  SpawnCityCommand City("n", "city.gltf", "e", kSpot, Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  City.Name = "Byzantium";

  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Spawn}, &Wire);
  CommandCodec::Encode(QueuedCommand{1, 2, 1, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> GotSpawn =
      CommandCodec::Decode(Wire, &Offset);
  const std::optional<QueuedCommand> GotCity =
      CommandCodec::Decode(Wire, &Offset);
  REQUIRE(GotSpawn.has_value());
  REQUIRE(GotCity.has_value());
  CHECK_EQ(std::get<SpawnBlueprintCommand>(GotSpawn->Command).Name, "Avalon");
  CHECK_EQ(std::get<SpawnCityCommand>(GotCity->Command).Name, "Byzantium");

  // a name cut off on the wire is no command at all
  std::vector<uint8_t> Cut;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Spawn}, &Cut);
  Cut.pop_back();
  Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Cut, &Offset).has_value());
}

// ------------------------------------------------------------ the prompt

TEST_CASE("City naming - founding a city asks for its name before anything "
          "is placed, and spends the allowance") {
  WheelWorld World;
  World.PressCity();
  CHECK(World.Wheel.IsNamingCity());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK(World.Cities().empty());
  CHECK_EQ(World.Owner.AvailableCities, kStartingCities - 1);

  const UiElement* Title = Drawn("city_name_title_text", World.Thread);
  REQUIRE(Title != nullptr);
  CHECK_EQ(Title->Caption, "Name this city");
  CHECK(Title->Visible);
  // focused as it opens, so typing goes straight in
  CHECK(Overlays().IsTyping());
}

TEST_CASE("City naming - the name typed, then enter, founds the city with "
          "that name") {
  WheelWorld World;
  World.PressCity();
  World.Type("Avalon");
  CHECK(World.Cities().empty());
  World.Type("", TextEdit::Submit);

  CHECK_FALSE(World.Wheel.IsNamingCity());
  CHECK(World.Cities() == std::vector<std::string>{"Avalon"});
  const UiElement* Title = Drawn("city_name_title_text", World.Thread);
  REQUIRE(Title != nullptr);
  CHECK_FALSE(Title->Visible);
}

TEST_CASE("City naming - OK with nothing typed takes the default name") {
  WheelWorld World;
  World.PressCity();
  World.InstanceInbox.Enqueue(CityNameConfirmedCommand{});
  World.RoundTrip();
  CHECK(World.Cities() == std::vector<std::string>{"City 1"});
}

TEST_CASE("City naming - cancelling founds nothing and gives the allowance "
          "back") {
  WheelWorld World;
  World.PressCity();
  World.InstanceInbox.Enqueue(CityNameCancelledCommand{});
  World.RoundTrip();
  CHECK_FALSE(World.Wheel.IsNamingCity());
  CHECK(World.Cities().empty());
  CHECK_EQ(World.Owner.AvailableCities, kStartingCities);

  // a confirm or cancel with no city waiting does nothing
  World.InstanceInbox.Enqueue(CityNameConfirmedCommand{});
  World.InstanceInbox.Enqueue(CityNameCancelledCommand{});
  World.RoundTrip();
  CHECK(World.Cities().empty());
  CHECK_EQ(World.Owner.AvailableCities, kStartingCities);
}

TEST_CASE("City naming - BACK cancels the naming") {
  WheelWorld World;
  World.PressCity();
  World.Wheel.OnBackActionCommand(
      BackActionCommand(ActionContext(0.f, 0.f, true, World.Thread, nullptr)));
  World.RoundTrip();
  CHECK_FALSE(World.Wheel.IsNamingCity());
  CHECK(World.Cities().empty());
  CHECK_EQ(World.Owner.AvailableCities, kStartingCities);
}

TEST_CASE("City naming - while naming, keys type rather than press their "
          "bindings") {
  WheelWorld World;
  World.Translator.TakeActions();
  World.PressCity();
  World.Key(SDLK_Q, true);
  World.Key(SDLK_Q, false);
  CHECK(World.Translator.TakeActions().empty());

  World.InstanceInbox.Enqueue(CityNameConfirmedCommand{});
  World.RoundTrip();
  World.Key(SDLK_Q, true);
  const std::vector<InstanceAction> After = World.Translator.TakeActions();
  REQUIRE_EQ(After.size(), 1);
  CHECK(std::holds_alternative<BackActionCommand>(After[0]));
}

TEST_CASE("Text capture - a key held as typing starts is still let go of") {
  WheelWorld World;
  World.Key(SDLK_Q, true);
  World.Translator.TakeActions();
  World.Translator.SetTextCapture(true);
  World.Key(SDLK_Q, false);
  World.Translator.SetTextCapture(false);
  // a fresh press, not a repeat of one still held
  World.Key(SDLK_Q, true);
  CHECK_EQ(World.Translator.TakeActions().size(), 1);
}

// --------------------------------------------------- focus and submit

TEST_CASE("Text entry - focusing one by event, and submitting it, as the "
          "prompt does") {
  OverlayController& Control = Overlays();
  const int Thread = NextThreadNumber();
  const std::string Overlay = "UI_Overlay_" + std::to_string(Thread);
  const std::string Box = "F_entry_" + std::to_string(Thread);
  EventQueue Queue;
  std::vector<std::string> Submitted;
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  OverlayAddTextEntryEvent Add(Box, Box + "_text", Box + "_caret", Overlay,
                               {0.2f, 0.3f}, 0.1f, "", 16, nullptr, &Queue);
  Add.OnSubmit = [&Submitted](EventQueue&, const std::string& Text) {
    Submitted.push_back(Text);
  };
  Control.AddTextEntry(std::move(Add));

  Control.FocusTextEntry(FocusTextEntryEvent(Box));
  CHECK(Control.IsTyping());
  Control.TypeText(TypedTextCommand(Thread, TextEdit::Insert, "Avalon"));
  Control.TypeText(TypedTextCommand(Thread, TextEdit::Submit));
  CHECK(Submitted == std::vector<std::string>{"Avalon"});
  CHECK_FALSE(Control.IsTyping());

  // hidden, or not an entry at all, it can't be focused
  Control.ChangeOverlayVisibility(ChangeOverlayVisibilityEvent(Overlay, Box,
                                                               false));
  Control.FocusTextEntry(FocusTextEntryEvent(Box));
  Control.FocusTextEntry(FocusTextEntryEvent("no_such_entry"));
  CHECK_FALSE(Control.IsTyping());
}

// --------------------------------------------------- the management tab

TEST_CASE("City management tab - opens with the selected city's name "
          "centred in its header, and closes with none selected") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  CHECK_FALSE(Tab.IsOpen());
  const UiElement* Panel = Drawn("city_tab_panel", Thread);
  REQUIRE(Panel != nullptr);
  CHECK_FALSE(Panel->Visible);

  Tab.ShowFor(std::string("Sargot"));
  CHECK(Tab.IsOpen());
  CHECK_EQ(Tab.Title(), "Sargot");
  const UiElement* Title = Drawn("city_tab_title", Thread);
  REQUIRE(Title != nullptr);
  CHECK_EQ(Title->Caption, "Sargot");
  CHECK(Title->Visible);
  CHECK(Title->Centred);
  CHECK(Title->Ellipsis);
  Panel = Drawn("city_tab_panel", Thread);
  CHECK(Panel->Visible);
  // down the left of the viewport
  CHECK_LT(Panel->Left, 0.05f);

  Tab.ShowFor(std::string("Byzantium"));
  CHECK_EQ(Drawn("city_tab_title", Thread)->Caption, "Byzantium");

  Tab.ShowFor(std::nullopt);
  CHECK_FALSE(Tab.IsOpen());
  CHECK_FALSE(Drawn("city_tab_panel", Thread)->Visible);
  CHECK_FALSE(Drawn("city_tab_header", Thread)->Visible);
  CHECK_FALSE(Drawn("city_tab_title", Thread)->Visible);
}

TEST_CASE("City management tab - the header spans the top of the panel, "
          "clear of its edges, round the name, and nothing resizes with "
          "the name") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  Tab.ShowFor(std::string("Sargot"));
  const UiElement Panel = *Drawn("city_tab_panel", Thread);
  const UiElement Header = *Drawn("city_tab_header", Thread);
  const UiElement Title = *Drawn("city_tab_title", Thread);

  CHECK(Header.Bordered);
  CHECK_GT(Header.Left, Panel.Left);
  CHECK_GT(Header.Top, Panel.Top);
  CHECK_LT(Header.Left + Header.Width, Panel.Left + Panel.Width);
  CHECK_LT(Header.Top + Header.Height, Panel.Top + Panel.Height);
  // most of the panel's width, not just the name's
  CHECK_GT(Header.Width, Panel.Width * 0.8f);
  // the name's box sits inside the header, centred across it
  CHECK_EQ(Title.Parent, Header.Name);
  CHECK(Title.Left == doctest::Approx(Header.Width * 0.5f));
  CHECK_LT(Title.Width, Header.Width);
  CHECK_GT(Title.Top, 0.f);
  CHECK_LT(Title.Top + Title.Height, Header.Height);

  Tab.ShowFor(std::string(kMaxCityNameLength, 'W'));
  CHECK(Drawn("city_tab_panel", Thread)->Width == Panel.Width);
  CHECK(Drawn("city_tab_header", Thread)->Width == Header.Width);
  CHECK(Drawn("city_tab_title", Thread)->Width == Title.Width);
}

// ------------------------------------------------------------ ellipsis

namespace {
// an Ellipsis caption in a viewport's context, 1600 x 900
struct EllipsisText {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Overlays();
  std::string Name;
  Rml::Context* Context = nullptr;

  EllipsisText(const std::string& Caption, float Width) {
    const int Thread = NextThreadNumber();
    const std::string Overlay = "E_overlay_" + std::to_string(Thread);
    const std::string Panel = "E_panel_" + std::to_string(Thread);
    Name = "E_text_" + std::to_string(Thread);
    ViewPortController* Viewport = RS.CreateViewPort();
    Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
    Control.AddBox(OverlayAddBoxEvent({0.1f, 0.1f}, {0.5f, 0.05f}, Panel,
                                      "#404040", Overlay));
    OverlayAddTextToPanelEvent Text(Panel, Name, Caption, "WHITE",
                                    {0.25f, 0.f}, {Width, 0.025f});
    Text.Centred = true;
    Text.Ellipsis = true;
    Control.AddTextToPanel(std::move(Text));
    Context = Control.FindDrawn(Name)->GetContext();
    Context->SetDimensions(Rml::Vector2i(1600, 900));
    Control.RefitContext(Context);
    Context->Update();
  }

  std::string Shown() const {
    return Control.FindDrawn(Name)->GetInnerRML();
  }
  const UiElement& Element() const {
    return *Control.GetModel().Find(Name);
  }
};

bool EndsInEllipsis(const std::string& Text) {
  return Text.size() > 3 && Text.compare(Text.size() - 3, 3, "...") == 0;
}
}  // namespace

TEST_CASE("Ellipsis - a caption that fits is drawn whole") {
  EllipsisText Text("Sargot", 0.3f);
  CHECK_EQ(Text.Shown(), "Sargot");
}

TEST_CASE("Ellipsis - one too long for its box is cut short, ending in "
          "dots, and the model keeps it whole") {
  const std::string Long = "Constantinople by the Sea";
  EllipsisText Text(Long, 0.05f);
  const std::string Shown = Text.Shown();
  CHECK(EndsInEllipsis(Shown));
  CHECK_LT(Shown.size(), Long.size());
  // what is kept is the start of the name
  CHECK_EQ(Long.compare(0, Shown.size() - 3, Shown, 0, Shown.size() - 3), 0);
  CHECK_EQ(Text.Element().Caption, Long);
}

TEST_CASE("Ellipsis - a box that grows or shrinks fits the caption again") {
  const std::string Long = "Constantinople by the Sea";
  EllipsisText Text(Long, 0.05f);
  const UiElement& Element = Text.Element();
  Text.Control.PlaceElement(Text.Name, Element.Left, Element.Top, 0.9f,
                            Element.Height);
  CHECK_EQ(Text.Shown(), Long);
  Text.Control.PlaceElement(Text.Name, Element.Left, Element.Top, 0.05f,
                            Element.Height);
  CHECK(EndsInEllipsis(Text.Shown()));

  // as does a viewport that becomes narrower
  Text.Control.PlaceElement(Text.Name, Element.Left, Element.Top, 0.3f,
                            Element.Height);
  CHECK_EQ(Text.Shown(), Long);
  Text.Context->SetDimensions(Rml::Vector2i(300, 900));
  Text.Control.RefitContext(Text.Context);
  CHECK(EndsInEllipsis(Text.Shown()));
}

TEST_CASE("Ellipsis - a box too narrow for anything shows only the dots") {
  EllipsisText Text("Sargot", 0.0001f);
  CHECK_EQ(Text.Shown(), "...");
}
