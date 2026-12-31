// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

#include "TestThreadIds.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "sim/Deposits.h"
#include "ui/LensBar.h"

// the lens panel in the very bottom left of the screen: an "enable lens"
// checkbox, which lights the globe by how rich its ground is in the deposit
// the drop down beside it names, until it is unchecked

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
  void Enable(bool On) {
    Inbox.Enqueue(SetLensEnabledCommand{On});
    Inbox.Dispatch();
  }
  void Choose(int32_t Deposit) {
    Inbox.Enqueue(ChooseLensCommand{Deposit});
    Inbox.Dispatch();
  }
};
}  // namespace

TEST_CASE("Lens panel - it starts hidden with the lens off") {
  BarWorld World;
  CHECK_FALSE(World.Bar.IsVisible());
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens panel - enabling lights the chosen deposit, and unchecking "
          "puts it out") {
  BarWorld World;
  World.Enable(true);
  CHECK_EQ(World.Bar.Active(), 0);
  World.Enable(false);
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens panel - choosing a deposit from the drop down turns the lens "
          "on with it, and one it has none of leaves things as they are") {
  BarWorld World;
  // the choice itself lights the lens, and unchecking keeps it for the next
  // enabling
  World.Choose(1);
  CHECK_EQ(World.Bar.Active(), 1);
  World.Enable(false);
  CHECK_EQ(World.Bar.Active(), -1);
  World.Enable(true);
  CHECK_EQ(World.Bar.Active(), 1);
  World.Choose(0);
  CHECK_EQ(World.Bar.Active(), 0);
  World.Choose(7);
  CHECK_EQ(World.Bar.Active(), 0);
  World.Choose(-1);
  CHECK_EQ(World.Bar.Active(), 0);
}

TEST_CASE("Lens panel - a choice it has none of never lights anything") {
  BarWorld Empty({});
  Empty.Enable(true);
  CHECK_EQ(Empty.Bar.Active(), -1);
  Empty.Choose(0);
  CHECK_EQ(Empty.Bar.Active(), -1);
}

TEST_CASE("Lens panel - leaving the game hides it and puts the lens out, "
          "and it starts off again when it comes back") {
  BarWorld World;
  World.Bar.Show(true);
  CHECK(World.Bar.IsVisible());
  World.Enable(true);
  World.Bar.Show(false);
  CHECK_FALSE(World.Bar.IsVisible());
  CHECK_EQ(World.Bar.Active(), -1);
  World.Bar.Show(true);
  CHECK_EQ(World.Bar.Active(), -1);
}

TEST_CASE("Lens panel - the title says which lens is on, and how to read "
          "it") {
  CHECK_EQ(LensBar::Title(nullptr), "Lens");
  const std::vector<DepositSpec> Deposits = Pair();
  const std::string On = LensBar::Title(&Deposits[1]);
  CHECK_NE(On.find("Gold"), std::string::npos);
  CHECK_NE(On.find("poor"), std::string::npos);
  CHECK_NE(On.find("rich"), std::string::npos);
}

TEST_CASE("Lens panel - the caption, drop down, checkbox and their inner box "
          "are built when it listens") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  BarWorld World;
  RS.RenderQueue->Dispatch();
  OverlayController& Overlays = *RS.GetOverlayController();
  const std::string Suffix = "_" + std::to_string(World.Thread);
  CHECK(Overlays.GetModel().Find("lens_caption" + Suffix) != nullptr);
  CHECK(Overlays.GetModel().Find("lens_enable" + Suffix) != nullptr);
  CHECK(Overlays.GetModel().Find("lens_pick" + Suffix) != nullptr);
  CHECK(Overlays.GetModel().Find("lens_group" + Suffix) != nullptr);
}

TEST_CASE("Lens panel - the inner box covers the row, and the checkbox is a "
          "square to the right of the drop down") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  BarWorld World;
  World.Bar.Show(true);
  RS.RenderQueue->Dispatch();
  OverlayController& Overlays = *RS.GetOverlayController();
  const std::string Suffix = "_" + std::to_string(World.Thread);
  const UiElement* Group = Overlays.GetModel().Find("lens_group" + Suffix);
  const UiElement* Caption = Overlays.GetModel().Find("lens_caption" + Suffix);
  const UiElement* Tick = Overlays.GetModel().Find("lens_enable" + Suffix);
  const UiElement* Pick = Overlays.GetModel().Find("lens_pick" + Suffix);
  const UiElement* Bar = Overlays.GetModel().Find("lens_bar" + Suffix);
  const UiElement* Title = Overlays.GetModel().Find("lens_bar_title" + Suffix);
  REQUIRE(Group != nullptr);
  REQUIRE(Caption != nullptr);
  REQUIRE(Tick != nullptr);
  REQUIRE(Pick != nullptr);
  REQUIRE(Bar != nullptr);
  REQUIRE(Title != nullptr);
  // a perfect square, and after the drop down, with clear between them
  CHECK(Tick->Width == doctest::Approx(Tick->Height));
  CHECK_GT(Tick->Left, Pick->Left + Pick->Width);
  // the box encloses the caption, the drop down and the checkbox
  CHECK(Group->Visible);
  CHECK_LE(Group->Left, Caption->Left);
  CHECK_LE(Group->Left, Pick->Left);
  CHECK_GE(Group->Left + Group->Width, Tick->Left + Tick->Width);
  CHECK_LE(Group->Top, Pick->Top);
  CHECK_GE(Group->Top + Group->Height, Pick->Top + Pick->Height);
  // the box sits inside the panel, clear of its edges all round
  CHECK_GT(Group->Left, Bar->Left);
  CHECK_LT(Group->Left + Group->Width, Bar->Left + Bar->Width);
  CHECK_LT(Group->Top + Group->Height, Bar->Top + Bar->Height);
  // and clear of the title written across the panel's top
  const UiBox TitleBox = Overlays.GetModel().DerivedBox(Title->Name);
  CHECK_GE(Group->Top, TitleBox.Top + TitleBox.Height);
}
