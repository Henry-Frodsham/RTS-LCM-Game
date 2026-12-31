// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "engine/ui/UiTable.h"

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// a panel to rule, 0.5 by 0.3, on Thread's overlay
std::string Panel(int Thread) {
  const std::string Overlay = PlayerOverlayName(Thread);
  const std::string Name = "T_table_" + std::to_string(Thread);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(CreateOverlayEvent(Overlay));
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.1f, 0.1f}, {0.5f, 0.3f}, Name,
                                             "#2E2E2E", Overlay, true));
  return Name;
}
}  // namespace

TEST_CASE("HundredthsText - written no more exactly than it is") {
  CHECK_EQ(HundredthsText(0), "0");
  CHECK_EQ(HundredthsText(100), "1");
  CHECK_EQ(HundredthsText(150), "1.5");
  CHECK_EQ(HundredthsText(105), "1.05");
  CHECK_EQ(HundredthsText(5), "0.05");
  CHECK_EQ(HundredthsText(1234500), "12345");
  CHECK_EQ(HundredthsText(-40), "-0.4");
  CHECK_EQ(HundredthsText(-1), "-0.01");
  CHECK_EQ(HundredthsText(-300), "-3");
  // the lowest there is has a magnitude too
  CHECK_EQ(HundredthsText(std::numeric_limits<int64_t>::min()),
           "-92233720368547758.08");
}

TEST_CASE("SignColour - green above none, red below, the style's for none") {
  CHECK_EQ(std::string(SignColour(5)), "#6FCF6F");
  CHECK_EQ(std::string(SignColour(-1)), "#E06060");
  CHECK_EQ(std::string(SignColour(0)), "");
  CHECK_EQ(std::string(SignColour(std::numeric_limits<int64_t>::min())),
           "#E06060");
}

TEST_CASE("DrawTableRules - a band behind the heading line, a rule at "
          "each column's start but the first, one under each line") {
  OverlayController& Control = Controller();
  const std::string Box = Panel(981);
  const std::vector<std::string> Names =
      DrawTableRules({Box, "T_rules", "", {0.f, 0.2f, 0.35f}, 0.5f, 0.3f,
                      0.01f, 0.04f, 3});
  CHECK_EQ(Names[0], "T_rules_heading_band");
  Controller();
  // a band, two column rules and three line rules
  REQUIRE_EQ(Names.size(), 6u);
  const OverlayModel& Model = Control.GetModel();
  for (const std::string& Name : Names) {
    REQUIRE(Model.Find(Name) != nullptr);
    CHECK_EQ(Model.Find(Name)->Parent, Box);
  }
  const UiStyle& Style = UiStyle::Game();
  const UiElement* Band = Model.Find("T_rules_heading_band");
  REQUIRE(Band != nullptr);
  CHECK_EQ(Band->Material, Style.GroupColour(1));
  CHECK_EQ(Band->Top, 0.f);
  // the heading's text, 0.01 down, is inside it
  CHECK_GE(Band->Height, 0.01f + Style.TextHeight);
  const UiElement* Column = Model.Find("T_rules_column_1");
  REQUIRE(Column != nullptr);
  CHECK_EQ(Column->Left, 0.2f);
  CHECK(Column->Height ==
        doctest::Approx(Model.Find("T_rules_row_2")->Top));
  CHECK(Model.Find("T_rules_column_2")->Left == doctest::Approx(0.35f));
  CHECK(Model.Find("T_rules_row_1")->Top - Model.Find("T_rules_row_0")->Top ==
        doctest::Approx(0.04f));
  CHECK(Model.Find("T_rules_row_0")->Width == doctest::Approx(0.5f));
}

TEST_CASE("DrawTableRules - nothing for no lines, and no rule past the "
          "panel's bottom") {
  Controller();
  const std::string Box = Panel(982);
  CHECK(DrawTableRules({Box, "T_none", "_1", {0.f, 0.2f}, 0.5f, 0.3f, 0.01f,
                        0.04f, 0})
            .empty());
  // 20 lines 0.04 apart in a panel 0.3 tall: the first seven fit
  const std::vector<std::string> Names = DrawTableRules(
      {Box, "T_many", "_982", {0.f, 0.2f}, 0.5f, 0.3f, 0.01f, 0.04f, 20});
  OverlayController& Control = Controller();
  CHECK_EQ(Names.size(), 2u + 7u);
  const UiElement* Column = Control.GetModel().Find("T_many_column_1_982");
  REQUIRE(Column != nullptr);
  CHECK(Column->Height == doctest::Approx(0.3f));
  CHECK(Control.GetModel().Find("T_many_row_6_982") != nullptr);
  CHECK(Control.GetModel().Find("T_many_row_7_982") == nullptr);
}
