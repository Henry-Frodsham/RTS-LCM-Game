// Copyright (c) 2025 Henry Frodsham
#include "ui/PlayerUI.h"

#include <optional>
#include <string>
#include <vector>

#include "sim/Deposits.h"
#include "ui/UiStyle.h"
#include "ui/UiTable.h"

namespace {
// the deposits a lens can show. a file that can't be read has been reported
// by the globe, which then has none either
std::vector<DepositSpec> KnownDeposits() {
  std::string Why;
  return LoadDeposits(DefaultDepositsPath(), &Why).value_or(
      std::vector<DepositSpec>{});
}
}  // namespace

PlayerUI::PlayerUI(Player* player, int ThreadId, CommandInbox* Commands)
    : GamePlayer(player),
      Id(ThreadId),
      Commands(Commands),
      SimPlayerId(ThreadId),
      CityTab(ThreadId),
      Caravans(ThreadId),
      Lens(ThreadId, KnownDeposits()),
      TopBar("top_bar", {0.f, 0.f}, {1.f, kTopBarHeight}, ThreadId),
      MoneyName("top_bar_money_" + std::to_string(ThreadId)),
      PoolName("top_bar_pool_" + std::to_string(ThreadId)) {
  SetUp();
}

void PlayerUI::Listen(EventBus& InstanceBus, EventQueue* Inbox,
                      InputDevice* Device) {
  CityTab.Listen(InstanceBus, Inbox, Device,
                 [this](const std::string& Project, bool Queue) {
                   if (Commands) {
                     Commands->Enqueue(
                         StartCityProjectCommand(SimPlayerId, Project, Queue));
                   }
                 },
                 [this](const std::string& Building) {
                   if (Commands) {
                     Commands->Enqueue(
                         FundBuildingCommand(SimPlayerId, Building));
                   }
                 },
                 [this](const std::string& Building) {
                   if (Commands) {
                     Commands->Enqueue(BuySharesCommand(SimPlayerId, Building));
                   }
                 },
                 [this](const std::string& Building) {
                   if (Commands) {
                     Commands->Enqueue(
                         FundBuildingCommand(SimPlayerId, Building, true));
                   }
                 });
  Caravans.Listen(InstanceBus, Inbox, Device);
  Lens.Listen(InstanceBus, Inbox, Device);
}

void PlayerUI::ApplyCaravan(const std::optional<CaravanReport>& Caravan) {
  Caravans.ShowCaravan(Caravan);
}

void PlayerUI::ApplySelectionResult(const SelectionResult& Result) {
  CityTab.ShowFor(Result.City);
}

void PlayerUI::ApplyCityPopulation(const ClassCounts& Heads,
                                   int32_t Capacity) {
  CityTab.ShowPopulation(Heads, Capacity);
}

void PlayerUI::ApplyCityClasses(const CityPopulationEvent& Classes) {
  CityTab.ShowClasses(Classes);
}

void PlayerUI::ApplyCityBuildings(const CityBuildingsEvent& Buildings) {
  CityTab.ShowBuildings(Buildings);
}

void PlayerUI::ApplyCityProjects(const CityProjectsEvent& Projects) {
  CityTab.ShowProjects(Projects);
}

void PlayerUI::ApplyCityResources(const MarketReport& Market) {
  CityTab.ShowResources(Market);
}

bool PlayerUI::HasPanelOpen() const {
  return CityTab.IsOpen() || Caravans.IsOpen();
}

bool PlayerUI::Scroll(float Notches) { return CityTab.Scroll(Notches); }

void PlayerUI::ShowMoney(int64_t Money, int64_t Trend) {
  // Trend is in hundredths a minute
  const std::string Change =
      Trend == 0 ? ""
                 : " (" + std::string(Trend > 0 ? "+" : "") +
                       HundredthsText(Trend) + "/min)";
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      MoneyName, "UI_Overlay_" + std::to_string(Id), {-1.f, -1.f},
      {-1.f, -1.f}, "USE_OLD", "Money: " + std::to_string(Money) + Change));
}

void PlayerUI::ShowPool(int64_t Pool) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      PoolName, "UI_Overlay_" + std::to_string(Id), {-1.f, -1.f}, {-1.f, -1.f},
      "USE_OLD", "Pool: " + std::to_string(Pool)));
}

void PlayerUI::ShowInGame(bool InGame) {
  // whatever was open is closed, not left to show over a menu
  if (!InGame) {
    CityTab.ShowFor(std::nullopt);
    Caravans.ShowCaravan(std::nullopt);
  }
  TopBar.ChangeVisibility(InGame);
  Lens.Show(InGame);
  RenderSystem::GetInstance().RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      "UI_Overlay_" + std::to_string(Id), PoolName, InGame));
  RenderSystem::GetInstance().RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      "UI_Overlay_" + std::to_string(Id), MoneyName, InGame));
}

void PlayerUI::Reset() {
  ShowMoney(0);
  ShowPool(0);
}

void PlayerUI::SetUp() {
  RenderSystem& RS = RenderSystem::GetInstance();
  // the money's text inside the top bar, clear of its left edge and
  // centred down it
  const float TextHeight = UiStyle::Game().TextHeight;
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      "top_bar_" + std::to_string(Id), MoneyName, "Money: 0", "WHITE",
      {0.01f, (kTopBarHeight - TextHeight) * 0.5f}, {0.3f, TextHeight}));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      "top_bar_" + std::to_string(Id), PoolName, "Pool: 0", "WHITE",
      {0.32f, (kTopBarHeight - TextHeight) * 0.5f}, {0.2f, TextHeight}));
  ShowInGame(false);
  /*
  RS.RenderQueue->Enqueue(OverlayAddTextEvent(
      {0.02f, 0.14f}, {1.f, 1.f}, "UnitsA_ui_" + std::to_string(Id), "RED",
      "UI_Overlay_" + std::to_string(Id), "Units Available - 0"));
  RS.RenderQueue->Enqueue(OverlayAddTextEvent(
      {0.02f, 0.16f}, {1.f, 1.f}, "CitiesA_ui_" + std::to_string(Id), "RED",
      "UI_Overlay_" + std::to_string(Id), "Cities Available - 0"));
  RS.RenderQueue->Enqueue(OverlayAddTextEvent(
      {0.02f, 0.18f}, {1.f, 1.f}, "prod_ui_" + std::to_string(Id), "RED",
      "UI_Overlay_" + std::to_string(Id), "Unit Production / m - 0"));
  RS.RenderQueue->Enqueue(OverlayAddTextEvent(
      {0.02f, 0.2f}, {1.f, 1.f}, "prog_ui_" + std::to_string(Id), "RED",
      "UI_Overlay_" + std::to_string(Id), "Unit Production Progress % - 0"));
  */
}

void PlayerUI::Update() {
  /*
  RenderSystem& RS = RenderSystem::GetInstance();
  if (GamePlayer->AvailableUnits != KnownAUnits) {
    RS.RenderQueue->Enqueue(OverlayEditTextEvent(
        "UnitsA_ui_" + std::to_string(Id), "UI_Overlay_" + std::to_string(Id),
        {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
        "Units Available -  " + std::to_string(GamePlayer->AvailableUnits)));
    KnownAUnits = GamePlayer->AvailableUnits;
  }
  if (GamePlayer->AvailableCities != KnownACities) {
    RS.RenderQueue->Enqueue(OverlayEditTextEvent(
        "CitiesA_ui_" + std::to_string(Id), "UI_Overlay_" + std::to_string(Id),
        {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
        "Cities Available -  " + std::to_string(GamePlayer->AvailableCities)));
    KnownACities = GamePlayer->AvailableCities;
  }
  if (GamePlayer->UnitProduction != KnownProd) {
    RS.RenderQueue->Enqueue(OverlayEditTextEvent(
        "prod_ui_" + std::to_string(Id), "UI_Overlay_" + std::to_string(Id),
        {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
        "Unit Production / m - " + std::to_string(GamePlayer->UnitProduction)));
    KnownProd = GamePlayer->UnitProduction;
  }
  if (GamePlayer->UnitProdProg != KnownProg) {
    RS.RenderQueue->Enqueue(OverlayEditTextEvent(
        "prog_ui_" + std::to_string(Id), "UI_Overlay_" + std::to_string(Id),
        {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
        "Unit Production Progress % - " +
            std::to_string(GamePlayer->UnitProdProg)));
    KnownProg = GamePlayer->UnitProdProg;
  }
  */
}
