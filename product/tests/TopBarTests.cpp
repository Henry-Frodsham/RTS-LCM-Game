// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>

#include "engine/input/InputDevice.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "sim/WorldEvent.h"
#include "ui/PlayerUI.h"
#include "ui/ScreenLayout.h"

// the bar along the top of the game's screen, with the player's money, and
// the frame rate counter that is all that is left of the device overlay

namespace {
OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

const UiElement* Find(const std::string& Name) {
  return Overlays().GetModel().Find(Name);
}
}  // namespace

TEST_CASE("Top bar - a short bar spans the top of the screen, showing the "
          "player's money, none to begin with") {
  constexpr int kThread = 990;
  Player Owner(1);
  PlayerUI UI(&Owner, kThread);
  const UiElement* Bar = Find("top_bar_" + std::to_string(kThread));
  REQUIRE(Bar != nullptr);
  // hidden until the player is in the game
  CHECK_FALSE(Bar->Visible);
  UI.ShowInGame(true);
  Bar = Find("top_bar_" + std::to_string(kThread));
  REQUIRE(Bar != nullptr);
  CHECK(Bar->Visible);
  CHECK(Bar->Left == doctest::Approx(0.f));
  CHECK(Bar->Top == doctest::Approx(0.f));
  CHECK(Bar->Width == doctest::Approx(1.f));
  CHECK(Bar->Height == doctest::Approx(kTopBarHeight));
  CHECK_LT(Bar->Height, 0.06f);

  const std::string MoneyName = "top_bar_money_" + std::to_string(kThread);
  const UiElement* Money = Find(MoneyName);
  REQUIRE(Money != nullptr);
  CHECK_EQ(Money->Parent, Bar->Name);
  CHECK_EQ(Money->Caption, "Money: 0");
  CHECK_GE(Money->Top, 0.f);
  CHECK_LE(Money->Top + Money->Height, Bar->Height);

  UI.ShowMoney(1250);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: 1250");
  UI.ShowMoney(-40);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: -40");
  // and whether the cities are making or losing it
  UI.ShowMoney(1250, 7);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: 1250 (+0.07/min)");
  UI.ShowMoney(-40, -180);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: -40 (-1.8/min)");
  UI.ShowMoney(9, 300);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: 9 (+3/min)");
  UI.ShowMoney(5, 0);
  CHECK_EQ(Find(MoneyName)->Caption, "Money: 5");
  // and, beside it, what its classes have pooled to invest
  const std::string PoolName = "top_bar_pool_" + std::to_string(kThread);
  REQUIRE(Find(PoolName) != nullptr);
  CHECK_EQ(Find(PoolName)->Parent, Bar->Name);
  CHECK_EQ(Find(PoolName)->Caption, "Pool: 0");
  UI.ShowPool(40);
  CHECK_EQ(Find(PoolName)->Caption, "Pool: 40");
  UI.ShowPool(0);
  CHECK_EQ(Find(PoolName)->Caption, "Pool: 0");
  UI.ShowInGame(false);
  CHECK_FALSE(Find("top_bar_" + std::to_string(kThread))->Visible);
  CHECK_FALSE(Find(MoneyName)->Visible);
  CHECK_FALSE(Find(PoolName)->Visible);
}

TEST_CASE("Top bar - a device's overlay holds only its frame rate, just "
          "below the bar") {
  InputDevice Device(nullptr, InputDeviceType::KBM);
  InputTranslator Translator(&Device, 0.f, 0.f, 0, {0.f, 0.f});
  Overlays();
  int Counters = 0;
  for (int n = 1; n <= 64; ++n) {
    const std::string Number = std::to_string(n);
    CHECK(Find("M_DEV_" + Number) == nullptr);
    CHECK(Find("M_MET_" + Number) == nullptr);
    CHECK(Find("M_MET_C" + Number) == nullptr);
    if (const UiElement* Fps = Find("M_FPS" + Number)) {
      ++Counters;
      CHECK_GT(Fps->Top, kTopBarHeight);
      CHECK_LT(Fps->Top, kTopBarHeight + 0.02f);
    }
  }
  CHECK_GE(Counters, 1);
}

TEST_CASE("Top bar - leaving the game closes the city tab and the caravan "
          "panel, so a menu has nothing open under it") {
  constexpr int kThread = 991;
  Player Owner(1);
  PlayerUI UI(&Owner, kThread);
  const std::string Tab = "city_tab_actions_" + std::to_string(kThread);
  const std::string Caravan = "caravan_panel_box_" + std::to_string(kThread);
  UI.ShowInGame(true);
  // nothing open, nothing to close
  UI.ShowInGame(false);
  CHECK_FALSE(Find(Tab)->Visible);
  CHECK_FALSE(Find(Caravan)->Visible);

  UI.ShowInGame(true);
  SelectionResult Result;
  Result.City = std::string("Sargot");
  UI.ApplySelectionResult(Result);
  CaravanReport Report;
  Report.Home = "Ashford";
  UI.ApplyCaravan(Report);
  CHECK(Find(Tab)->Visible);
  CHECK(Find(Caravan)->Visible);

  UI.ShowInGame(false);
  CHECK_FALSE(Find(Tab)->Visible);
  CHECK_FALSE(Find(Caravan)->Visible);
}
