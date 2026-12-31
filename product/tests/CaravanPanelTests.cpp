// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>

#include "TestThreadIds.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "sim/Caravans.h"
#include "ui/CaravanPanel.h"

// seeing a caravan: the selected caravan's panel in the bottom left, titled
// with its home city and showing its cargo only on the Inventory window

namespace {
OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

CaravanReport Laden() {
  CaravanReport Report;
  Report.Home = "Ashford";
  Report.Building = "Trading post";
  Report.Leg = CaravanLeg::Out;
  Report.Market = "Brindle";
  Report.Good = "Iron";
  Report.Cargo = 10;
  Report.Purse = 50;
  Report.Expected = 12;
  return Report;
}

int NextThreadNumber() {
  return NextTestThread();
}

struct PanelWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CaravanPanel Panel{Thread};

  PanelWorld() { Panel.Listen(Bus, &Inbox, nullptr); }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found =
        Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }
  void Press() {
    Inbox.Enqueue(ToggleCaravanInventoryCommand{});
    Inbox.Dispatch();
  }
};
}  // namespace

TEST_CASE("Caravan panel - its lines name its building and where it is "
          "going, and say nothing of its cargo") {
  CHECK_EQ(CaravanPanel::Describe(Laden()),
           CaravanPanel::Lines{"Trading post", "Heading to Brindle"});
  CaravanReport Back = Laden();
  Back.Leg = CaravanLeg::Back;
  CHECK_EQ(CaravanPanel::Describe(Back)[1], "Returning from Brindle");
  Back.Leg = CaravanLeg::Home;
  CHECK_EQ(CaravanPanel::Describe(Back)[1], "Waiting at home");
  for (const std::string& Line : CaravanPanel::Describe(Laden())) {
    CHECK_EQ(Line.find("Iron"), std::string::npos);
  }
}

TEST_CASE("Caravan panel - the inventory table lists its money as an item "
          "beside what it carries, and says what its trip was expected to "
          "earn") {
  CHECK_EQ(CaravanPanel::Inventory(Laden()),
           CaravanPanel::InventoryRows{{{"Money", "50"}, {"Iron", "10"}}});
  CHECK_EQ(CaravanPanel::Profit(Laden()), "Expected profit: 12");
  CaravanReport Empty = Laden();
  Empty.Cargo = 0;
  Empty.Expected = -3;
  CHECK_EQ(CaravanPanel::Inventory(Empty),
           CaravanPanel::InventoryRows{{{"Money", "50"}, {"", ""}}});
  CHECK_EQ(CaravanPanel::Profit(Empty), "Expected profit: -3");
}

TEST_CASE("Caravan panel - shown titled with its home city in the bottom "
          "left, and hidden with none selected") {
  PanelWorld World;
  CHECK_FALSE(World.Find("caravan_panel").Visible);
  CHECK_FALSE(World.Panel.IsOpen());

  World.Panel.ShowCaravan(Laden());
  CHECK(World.Panel.IsOpen());
  const UiElement& Box = World.Find("caravan_panel");
  CHECK(Box.Visible);
  CHECK_EQ(World.Find("caravan_panel_title").Caption, "Ashford city caravan");
  CHECK_GE(Box.Left, 0.f);
  CHECK_GT(Box.Top, 0.5f);
  CHECK_LE(Box.Top + Box.Height, 1.f);
  CHECK_EQ(World.Find("caravan_panel_line_0").Caption, "Trading post");
  CHECK_EQ(World.Find("caravan_panel_line_1").Caption, "Heading to Brindle");
  CHECK(World.Find("caravan_panel_inventory").Visible);

  // another caravan's home retitles it
  CaravanReport Other = Laden();
  Other.Home = "Sargot";
  World.Panel.ShowCaravan(Other);
  CHECK_EQ(World.Find("caravan_panel_title").Caption, "Sargot city caravan");

  World.Panel.ShowCaravan(std::nullopt);
  CHECK_FALSE(World.Panel.IsOpen());
  CHECK_FALSE(World.Find("caravan_panel").Visible);
  CHECK_FALSE(World.Find("caravan_panel_line_0").Visible);
  CHECK_FALSE(World.Find("caravan_panel_inventory").Visible);
}

TEST_CASE("Caravan panel - the contents show only once the Inventory "
          "button is pressed, and again hide when it is") {
  PanelWorld World;
  World.Panel.ShowCaravan(Laden());
  CHECK_FALSE(World.Panel.InventoryOpen());
  CHECK_FALSE(World.Find("caravan_inventory").Visible);
  CHECK_FALSE(World.Find("caravan_inventory_item_0").Visible);

  World.Press();
  CHECK(World.Panel.InventoryOpen());
  CHECK(World.Find("caravan_inventory").Visible);
  CHECK_EQ(World.Find("caravan_inventory_title").Caption, "Inventory");
  CHECK_EQ(World.Find("caravan_inventory_head_item").Caption, "Item");
  CHECK_EQ(World.Find("caravan_inventory_item_0").Caption, "Money");
  CHECK_EQ(World.Find("caravan_inventory_amount_0").Caption, "50");
  CHECK_EQ(World.Find("caravan_inventory_item_1").Caption, "Iron");
  CHECK_EQ(World.Find("caravan_inventory_amount_1").Caption, "10");
  CHECK_EQ(World.Find("caravan_inventory_profit").Caption,
           "Expected profit: 12");
  // clear of the panel it opens over
  const UiElement& Window = World.Find("caravan_inventory");
  CHECK_LE(Window.Top + Window.Height, World.Find("caravan_panel").Top);

  CaravanReport Emptied = Laden();
  Emptied.Cargo = 0;
  World.Panel.ShowCaravan(Emptied);
  CHECK_EQ(World.Find("caravan_inventory_item_1").Caption, "");
  CHECK_EQ(World.Find("caravan_inventory_item_0").Caption, "Money");

  World.Press();
  CHECK_FALSE(World.Panel.InventoryOpen());
  CHECK_FALSE(World.Find("caravan_inventory").Visible);
}

TEST_CASE("Caravan panel - the inventory closes with the panel, and the "
          "button does nothing with no caravan selected") {
  PanelWorld World;
  World.Press();
  CHECK_FALSE(World.Panel.InventoryOpen());
  CHECK_FALSE(World.Find("caravan_inventory").Visible);

  World.Panel.ShowCaravan(Laden());
  World.Press();
  CHECK(World.Panel.InventoryOpen());
  World.Panel.ShowCaravan(std::nullopt);
  CHECK_FALSE(World.Panel.InventoryOpen());
  CHECK_FALSE(World.Find("caravan_inventory").Visible);
  // a new selection starts closed
  World.Panel.ShowCaravan(Laden());
  CHECK_FALSE(World.Panel.InventoryOpen());
}
