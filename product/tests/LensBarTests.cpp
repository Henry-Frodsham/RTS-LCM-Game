// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

#include "TestThreadIds.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "render/RenderSystem.h"
#include "sim/Deposits.h"
#include "ui/LensBar.h"
#include "ui/OverlayController.h"

// the lens bar along the bottom middle: one button for each deposit, which
// lights the globe by that deposit's richness until pressed again

namespace {
std::vector<DepositSpec> Pair() {
  DepositSpec Iron;
  Iron.Key = "iron";
  Iron.Label = "Iron";
  DepositSpec Gold;
  Gold.Key = "gold";
  Gold.Label = "Gold";
  return {Iron, Gold};
}

struct BarWorld {
  int Thread = NextTestThread();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  LensBar Bar;

  explicit BarWorld(std::vector<DepositSpec> Deposits = Pair())
      : Bar(Thread, std::move(Deposits)) {
    RenderSystem::GetInstance().Init();
    Bar.Listen(Bus, &Inbox, nullptr);
  }
  void Press(int32_t Deposit) {
    Inbox.Enqueue(ToggleLensCommand{Deposit});
    Inbox.Dispatch();
  }
};
}  // namespace

TEST_CASE("Lens bar - it starts hidden with the lens off") {
  BarWorld World;
  CHECK_FALSE(World.Bar.IsVisible());
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens bar - pressing a deposit lights it, pressing it again, or "
          "showing nothing, puts the lens out") {
  BarWorld World;
  World.Press(1);
  CHECK_EQ(World.Bar.Active(), 1);
  // another deposit takes the lens over
  World.Press(0);
  CHECK_EQ(World.Bar.Active(), 0);
  World.Press(0);
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens bar - a deposit it has none of leaves the lens off") {
  BarWorld World;
  World.Press(0);
  World.Press(7);
  CHECK_EQ(World.Bar.Active(), -1);
  World.Press(-1);
  CHECK_EQ(World.Bar.Active(), -1);
  // with no deposits there is nothing to light
  BarWorld Empty({});
  Empty.Press(0);
  CHECK_EQ(Empty.Bar.Active(), -1);
}

TEST_CASE("Lens bar - leaving the game hides it and puts the lens out") {
  BarWorld World;
  World.Bar.Show(true);
  CHECK(World.Bar.IsVisible());
  World.Press(1);
  World.Bar.Show(false);
  CHECK_FALSE(World.Bar.IsVisible());
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens bar - the title says which lens is on, and how to read it") {
  CHECK_EQ(LensBar::Title(nullptr), "Lens");
  const std::vector<DepositSpec> Deposits = Pair();
  const std::string On = LensBar::Title(&Deposits[1]);
  CHECK_NE(On.find("Gold"), std::string::npos);
  CHECK_NE(On.find("poor"), std::string::npos);
  CHECK_NE(On.find("rich"), std::string::npos);
}

TEST_CASE("Lens bar - each deposit has a button, built when it listens") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  BarWorld World;
  RS.RenderQueue->Dispatch();
  OverlayController& Overlays = *RS.GetOverlayController();
  const std::string Suffix = "_" + std::to_string(World.Thread);
  CHECK(Overlays.GetModel().Find("lens_button_0" + Suffix) != nullptr);
  CHECK(Overlays.GetModel().Find("lens_button_1" + Suffix) != nullptr);
  CHECK(Overlays.GetModel().Find("lens_button_2" + Suffix) == nullptr);
}
