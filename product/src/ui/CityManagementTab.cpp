// Copyright (c) 2026 Henry Frodsham
#include "ui/CityManagementTab.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "ui/ScreenLayout.h"

namespace {
// the panel's top left and size, in the viewport's 0-1 space
constexpr float kLeft = 0.01f;
constexpr float kTop = 0.15f;
constexpr float kWidth = kCityTabRight - kLeft;
constexpr float kHeight = 0.6f;
// the header's clearance from the panel's edges, and the name's from the
// header's, across and down. the boxes below keep the header's from the
// panel and from the box above
constexpr float kHeaderInsetX = 0.01f;
constexpr float kHeaderInsetY = 0.015f;
constexpr float kTitleInsetX = 0.008f;
constexpr float kTitleInsetY = 0.012f;
// a population line's height, in text heights, and where across the box its
// value column starts
constexpr float kRowSpacing = 1.3f;
constexpr float kValueColumn = 0.55f;
// the population box's lines: a total, security, and the settlement it is
// bound to or the villages it has
constexpr std::size_t kPopulationRows = 3;
// the boxes' width, and the action buttons' two columns in it: each half the
// box's width less the room kept clear of its edges and between them. a
// button too wide for its column grows inwards, so the columns' outer edges
// stay in line
constexpr float kBoxWidth = kWidth - 2.f * kHeaderInsetX;
constexpr float kEdgeInset = kTitleInsetX * 0.5f;
constexpr float kColumnGap = kTitleInsetX;
constexpr float kColumnsRoom = kBoxWidth - 2.f * kEdgeInset - kColumnGap;
constexpr float kColumnWidth = kColumnsRoom * 0.5f;
constexpr float kBoxLeft = kLeft + kHeaderInsetX;
constexpr float kLeftEdgeX = kBoxLeft + kEdgeInset;
constexpr float kRightEdgeX = kBoxLeft + kBoxWidth - kEdgeInset;
constexpr float kMiddleX = kBoxLeft + kBoxWidth * 0.5f;
}  // namespace

CityManagementTab::CityManagementTab(int ThreadId)
    : Panel("city_tab_panel", {kLeft, kTop}, {kWidth, kHeight}, ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      HeaderName("city_tab_header_" + std::to_string(ThreadId)),
      TitleName("city_tab_title_" + std::to_string(ThreadId)),
      PopulationName("city_tab_population_" + std::to_string(ThreadId)),
      ActionsName("city_tab_actions_" + std::to_string(ThreadId)),
      ProblemsName("city_tab_problems_" + std::to_string(ThreadId)),
      Thread(ThreadId) {
  const UiStyle& Style = UiStyle::Game();
  const float HeaderWidth = kWidth - 2.f * kHeaderInsetX;
  const float HeaderHeight = Style.TextHeight + 2.f * kTitleInsetY;
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kHeaderInsetX, kTop + kHeaderInsetY},
      {HeaderWidth, HeaderHeight}, HeaderName, Style.GroupColour(0),
      OverlayName, true));
  // centred text stands either side of its Left, the header's middle
  OverlayAddTextToPanelEvent Title(
      HeaderName, TitleName, "", "WHITE", {HeaderWidth * 0.5f, kTitleInsetY},
      {HeaderWidth - 2.f * kTitleInsetX, Style.TextHeight});
  Title.Centred = true;
  Title.Ellipsis = true;
  RS.RenderQueue->Enqueue(std::move(Title));
  Parts = {HeaderName, TitleName, PopulationName, ActionsName, ProblemsName};

  // the population box: a total, then security
  const float RowHeight = Style.TextHeight * kRowSpacing;
  const float PopulationTop = kTop + 2.f * kHeaderInsetY + HeaderHeight;
  const float PopulationHeight =
      RowHeight * kPopulationRows + 2.f * kTitleInsetY;
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kHeaderInsetX, PopulationTop}, {HeaderWidth, PopulationHeight},
      PopulationName, Style.GroupColour(0), OverlayName, true));
  TotalName = AddPopulationRow(0, "Population", "total");
  SecurityName = AddPopulationRow(1, "Security", "security");
  BoundName = AddPopulationRow(2, "", "bound");
  BoundLabelName = "city_tab_population_bound_label_" + std::to_string(Thread);
  SetText(BoundName, "");

  // the actions box, as tall as a button with the name's clearance round it
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kHeaderInsetX, ActionsTop()},
      {HeaderWidth, ActionsHeight()}, ActionsName, Style.GroupColour(0),
      OverlayName, true));

  // the problems box under it, a line for each problem shown
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kHeaderInsetX, ActionsTop() + ActionsHeight() + kHeaderInsetY},
      {HeaderWidth, RowHeight * kMaxProblems + 2.f * kTitleInsetY},
      ProblemsName, Style.GroupColour(0), OverlayName, true));
  for (std::size_t i = 0; i < kMaxProblems; ++i) {
    ProblemLines[i] = "city_tab_problem_" + std::to_string(i) + "_" +
                      std::to_string(ThreadId);
    OverlayAddTextToPanelEvent Line(
        ProblemsName, ProblemLines[i], i == 0 ? "No problems" : "", "WHITE",
        {kTitleInsetX, kTitleInsetY + RowHeight * static_cast<float>(i)},
        {HeaderWidth - 2.f * kTitleInsetX, Style.TextHeight});
    Line.Ellipsis = true;
    RS.RenderQueue->Enqueue(std::move(Line));
    Parts.push_back(ProblemLines[i]);
  }
  Panel.Carry({HeaderName, PopulationName, ActionsName, ProblemsName});
  Show(false);
}

void CityManagementTab::Listen(
    EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device,
    std::function<void(const std::string&, bool)> Start,
    std::function<void(const std::string&)> Fund,
    std::function<void(const std::string&)> Buy,
    std::function<void(const std::string&)> OpenLevel) {
  // each button as wide as its column, its caption centred, X its left edge,
  // its right or its middle as Anchor says
  const auto Add = [&](const char* Name, const char* Label, float X,
                       float Anchor, int Row, float Width,
                       std::function<void(EventQueue&)> Press) {
    auto Made = std::make_unique<GenericButton>(
        Name, Label, std::vector<float>{X, ActionRowMiddle(Row)}, Device,
        [Press = std::move(Press)](EventQueue& Queue, float, float) {
          Press(Queue);
        },
        Inbox, Thread, Anchor, -1.f, 0, Width);
    Made->ChangeVisibility(Open);
    return Made;
  };
  ProjectsButton = Add("city_tab_projects", "PROJECTS", kLeftEdgeX, 0.f, 0,
                       kColumnWidth, [](EventQueue& Queue) {
                         Queue.Enqueue(OpenCityProjectsCommand{});
                       });
  MarketButton = Add("city_tab_market", "MARKET", kRightEdgeX, 1.f, 0,
                     kColumnWidth, [](EventQueue& Queue) {
                       Queue.Enqueue(OpenCityMarketCommand{});
                     });
  BuildingsButton = Add("city_tab_buildings", "BUILDINGS", kLeftEdgeX, 0.f, 1,
                        kColumnWidth, [](EventQueue& Queue) {
                          Queue.Enqueue(OpenCityBuildingsCommand{});
                        });
  PopulationButton = Add("city_tab_classes", "POPULATION", kRightEdgeX, 1.f, 1,
                         kColumnWidth, [](EventQueue& Queue) {
                           Queue.Enqueue(OpenCityPopulationCommand{});
                         });
  // the third row's one button spans both columns
  ConstructionButton = Add("city_tab_construction", "CONSTRUCTION", kMiddleX,
                           0.5f, 2, kBoxWidth - 2.f * kEdgeInset,
                           [](EventQueue& Queue) {
                             Queue.Enqueue(OpenCityConstructionCommand{});
                           });
  Panel.Carry({ProjectsButton->BoundedNames().front(),
               MarketButton->BoundedNames().front(),
               BuildingsButton->BoundedNames().front(),
               PopulationButton->BoundedNames().front(),
               ConstructionButton->BoundedNames().front()});
  Projects = std::make_unique<CityProjectsWindow>(Device, Inbox, Thread);
  People = std::make_unique<CityPopulationWindow>(Device, Inbox, Thread);
  Market = std::make_unique<CityMarketWindow>(Device, Inbox, Thread);
  Buildings = std::make_unique<CityBuildingsWindow>(Device, Inbox, Thread);
  Construction =
      std::make_unique<CityConstructionWindow>(Device, Inbox, Thread);
  // the windows share the middle of the screen, so opening one closes the
  // others
  InstanceBus.Subscribe<OpenCityProjectsCommand>(
      [this](const OpenCityProjectsCommand&) {
        if (!Open) return;
        CloseWindows();
        Projects->Open();
      });
  InstanceBus.Subscribe<CloseCityProjectsCommand>(
      [this](const CloseCityProjectsCommand&) { Projects->Close(); });
  InstanceBus.Subscribe<OpenCityMarketCommand>(
      [this](const OpenCityMarketCommand&) {
        if (!Open) return;
        CloseWindows();
        Market->Open();
      });
  InstanceBus.Subscribe<OpenCityBuildingsCommand>(
      [this](const OpenCityBuildingsCommand&) {
        if (!Open) return;
        CloseWindows();
        Buildings->Open();
      });
  InstanceBus.Subscribe<OpenCityConstructionCommand>(
      [this](const OpenCityConstructionCommand&) {
        if (!Open) return;
        CloseWindows();
        Construction->Open();
      });
  InstanceBus.Subscribe<CloseCityConstructionCommand>(
      [this](const CloseCityConstructionCommand&) { Construction->Close(); });
  InstanceBus.Subscribe<OpenCityPopulationCommand>(
      [this](const OpenCityPopulationCommand&) {
        if (!Open) return;
        CloseWindows();
        People->Open();
      });
  InstanceBus.Subscribe<CloseCityPopulationCommand>(
      [this](const CloseCityPopulationCommand&) { People->Close(); });
  InstanceBus.Subscribe<CityPopulationClassPressedCommand>(
      [this](const CityPopulationClassPressedCommand& Press) {
        if (Open && People->IsOpen()) People->SelectClass(Press.Class);
      });
  InstanceBus.Subscribe<CloseCityBuildingsCommand>(
      [this](const CloseCityBuildingsCommand&) { Buildings->Close(); });
  InstanceBus.Subscribe<CityProjectPressedCommand>(
      [this, Start = std::move(Start)](const CityProjectPressedCommand& Press) {
        const std::optional<std::string> Project =
            Projects->ProjectOn(Press.Line);
        if (Open && Projects->IsOpen() && Project && Start) {
          Start(*Project, Press.Queue);
        }
      });
  InstanceBus.Subscribe<CityBuildingFundPressedCommand>(
      [this, Fund](const CityBuildingFundPressedCommand&) {
        const std::optional<std::string> Building = Buildings->ToFund();
        if (Open && Buildings->IsOpen() && Building && Fund) Fund(*Building);
      });
  InstanceBus.Subscribe<CityBuildingLineFundPressedCommand>(
      [this, Fund = std::move(Fund)](
          const CityBuildingLineFundPressedCommand& Press) {
        const std::optional<std::string> Building =
            Buildings->ToFundAt(Press.Slot);
        if (Open && Buildings->IsOpen() && Building && Fund) Fund(*Building);
      });
  InstanceBus.Subscribe<CityBuildingOpenPressedCommand>(
      [this, OpenLevel = std::move(OpenLevel)](
          const CityBuildingOpenPressedCommand&) {
        const std::optional<std::string> Building = Buildings->ToOpen();
        if (Open && Buildings->IsOpen() && Building && OpenLevel) {
          OpenLevel(*Building);
        }
      });
  InstanceBus.Subscribe<CityBuildingBuyPressedCommand>(
      [this, Buy = std::move(Buy)](const CityBuildingBuyPressedCommand&) {
        const std::optional<std::string> Building = Buildings->ToBuy();
        if (Open && Buildings->IsOpen() && Building && Buy) Buy(*Building);
      });
  InstanceBus.Subscribe<CityBuildingManagePressedCommand>(
      [this](const CityBuildingManagePressedCommand& Press) {
        if (Open && Buildings->IsOpen()) Buildings->Manage(Press.Slot);
      });
  InstanceBus.Subscribe<CloseCityBuildingManageCommand>(
      [this](const CloseCityBuildingManageCommand&) {
        Buildings->CloseManage();
      });
  InstanceBus.Subscribe<CityMarketSearchCommand>(
      [this](const CityMarketSearchCommand& Typed) {
        if (Open && Market->IsOpen()) Market->SetSearch(Typed.Text);
      });
  InstanceBus.Subscribe<CloseCityMarketCommand>(
      [this](const CloseCityMarketCommand&) { Market->Close(); });
}

float CityManagementTab::ActionsTop() {
  const UiStyle& Style = UiStyle::Game();
  const float HeaderHeight = Style.TextHeight + 2.f * kTitleInsetY;
  const float PopulationHeight =
      Style.TextHeight * kRowSpacing * kPopulationRows + 2.f * kTitleInsetY;
  return kTop + 3.f * kHeaderInsetY + HeaderHeight + PopulationHeight;
}

// three rows of buttons, with the name's clearance round and between them
float CityManagementTab::ActionsHeight() {
  return 3.f * ButtonRowHeight() + 4.f * kTitleInsetY;
}

float CityManagementTab::ButtonRowHeight() {
  const UiStyle& Style = UiStyle::Game();
  return Style.TextHeight + 2.f * Style.ButtonPaddingY;
}

float CityManagementTab::ActionRowMiddle(int Row) {
  return ActionsTop() + kTitleInsetY * static_cast<float>(Row + 1) +
         ButtonRowHeight() * (static_cast<float>(Row) + 0.5f);
}

void CityManagementTab::CloseWindows() {
  Projects->Close();
  Market->Close();
  Buildings->Close();
  Construction->Close();
  People->Close();
}

std::string CityManagementTab::AddPopulationRow(int Row,
                                                const std::string& Label,
                                                const std::string& Key) {
  const UiStyle& Style = UiStyle::Game();
  const float BoxWidth = kWidth - 2.f * kHeaderInsetX;
  const float Top = kTitleInsetY + Style.TextHeight * kRowSpacing * Row;
  const float ValueLeft = BoxWidth * kValueColumn;
  const std::string Base = "city_tab_population_" + Key;
  const std::string LabelName = Base + "_label_" + std::to_string(Thread);
  const std::string ValueName = Base + "_" + std::to_string(Thread);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      PopulationName, LabelName, Label, "WHITE", {kTitleInsetX, Top},
      {ValueLeft - 2.f * kTitleInsetX, Style.TextHeight}));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      PopulationName, ValueName, "0", "WHITE", {ValueLeft, Top},
      {BoxWidth - ValueLeft - kTitleInsetX, Style.TextHeight}));
  Parts.push_back(LabelName);
  Parts.push_back(ValueName);
  return ValueName;
}

void CityManagementTab::ShowFor(const std::optional<std::string>& City) {
  if (!City) {
    if (Open) Show(false);
    return;
  }
  if (*City != ShownTitle) {
    SetText(TitleName, *City);
    ShownTitle = *City;
  }
  if (!Open) Show(true);
}

void CityManagementTab::ShowPopulation(const ClassCounts& Heads,
                                       int32_t Capacity) {
  int32_t Total = 0;
  for (const int32_t Count : Heads) {
    Total += Count;
  }
  SetText(TotalName, Capacity == kNoCapacity
                         ? std::to_string(Total)
                         : std::to_string(Total) + " / " +
                               std::to_string(Capacity));
}

void CityManagementTab::ShowProjects(const CityProjectsEvent& City) {
  if (Projects) {
    Projects->ShowProjects(City.Projects, City.Active, City.Percent,
                           City.Goods, City.Queued);
  }
}

namespace {
// a problem as its tab line says it, by cause alone: "Meat shortage"
std::string Describe(const ProblemReport& Problem) {
  switch (Problem.Kind) {
    case ProblemKind::Short:
    case ProblemKind::Slowed:
      return Problem.Good + " shortage";
    case ProblemKind::StoreFull:
      return Problem.Good + " surplus";
    case ProblemKind::HousingFull:
      return "Housing full";
    case ProblemKind::VillageShort:
      return Problem.Subject + " short of " + Problem.Good;
    case ProblemKind::VillageFull:
      return Problem.Subject + " full";
    case ProblemKind::Idle:
      return "High unemployment";
  }
  return "";
}
}  // namespace

void CityManagementTab::ShowBuildings(const CityBuildingsEvent& City) {
  SetText(SecurityName, std::to_string(City.Security));
  if (!City.Parent.empty()) {
    SetText(BoundLabelName, "Village of");
    SetText(BoundName, City.Parent);
  } else if (City.MaxVillages > 0) {
    SetText(BoundLabelName, "Villages");
    SetText(BoundName, std::to_string(City.Villages) + " / " +
                           std::to_string(City.MaxVillages));
  } else {
    SetText(BoundLabelName, "");
    SetText(BoundName, "");
  }
  for (std::size_t i = 0; i < kMaxProblems; ++i) {
    SetText(ProblemLines[i],
            i < City.Problems.size() ? Describe(City.Problems[i])
            : i == 0                 ? "No problems"
                                     : "");
  }
  if (Buildings) Buildings->ShowBuildings(City);
  if (Construction) Construction->ShowConstruction(City.Construction);
}

void CityManagementTab::ShowClasses(const CityPopulationEvent& Classes) {
  if (People) People->ShowPopulation(Classes);
}

void CityManagementTab::ShowResources(const MarketReport& Report) {
  if (Market) Market->ShowMarket(Report);
}

bool CityManagementTab::Scroll(float Notches) {
  if (MarketOpen()) {
    Market->Scroll(Notches);
  } else if (BuildingsOpen()) {
    Buildings->Scroll(Notches);
  } else if (ConstructionOpen()) {
    Construction->Scroll(Notches);
  } else {
    return false;
  }
  return true;
}

void CityManagementTab::SetText(const std::string& Name,
                                const std::string& Text) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityManagementTab::Show(bool Visible) {
  Panel.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Part : Parts) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
  if (ProjectsButton) {
    ProjectsButton->ChangeVisibility(Visible);
    MarketButton->ChangeVisibility(Visible);
    BuildingsButton->ChangeVisibility(Visible);
    PopulationButton->ChangeVisibility(Visible);
    ConstructionButton->ChangeVisibility(Visible);
    // a city's windows close with its tab
    if (!Visible) CloseWindows();
  }
  Open = Visible;
}
