// Copyright (c) 2026 Henry Frodsham
#include "ui/CaravanPanel.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "engine/ui/UiTable.h"
#include "ui/ScreenLayout.h"

namespace {
// the panel in the bottom right, as wide as the city management tab, and the
// inventory window just above it
constexpr float kMargin = 0.01f;
constexpr float kWidth = kCityTabRight - kMargin;
constexpr float kLeft = 1.f - kMargin - kWidth;
constexpr float kTop = 0.81f;
constexpr float kHeight = 0.18f;
constexpr float kInventoryHeight = 0.22f;
constexpr float kInventoryTop = kTop - 0.01f - kInventoryHeight;
// a box below the title, clear of its window's sides, and its text clear of
// the box
constexpr float kInset = 0.01f;
constexpr float kBoxTop = 0.045f;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.01f;
// the row of the panel's button under its box
constexpr float kButtonRow = 0.05f;
constexpr float kBoxWidth = kWidth - 2.f * kInset;
constexpr float kBoxHeight = kHeight - kBoxTop - kButtonRow - kInset;
constexpr float kInventoryBoxHeight = kInventoryHeight - kBoxTop - kInset;
// a line's height, in text heights
constexpr float kRowSpacing = 1.25f;
// where the table's amount column starts across the inventory box
constexpr float kAmountLeft = 0.6f;
}  // namespace

void CaravanPanel::AddInventoryTable(const UiStyle& Style) {
  RenderSystem& RS = RenderSystem::GetInstance();
  const std::string Suffix = "_" + std::to_string(Thread);
  const float Row = Style.TextHeight * kRowSpacing;
  const float AmountX = kBoxWidth * kAmountLeft + kTextInsetX;
  const auto AddText = [&](const std::string& Name, const std::string& Text,
                           float X, float Width, std::size_t Line) {
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        InventoryBoxName, Name, Text, "WHITE",
        {X, kTextInsetY + Row * static_cast<float>(Line)},
        {Width, Style.TextHeight}));
    InventoryParts.push_back(Name);
  };
  // the rules first, so the heading band is behind the text
  InventoryParts = DrawTableRules(
      {InventoryBoxName, "caravan_inventory_rules", Suffix,
       {0.f, kBoxWidth * kAmountLeft}, kBoxWidth, kInventoryBoxHeight,
       kTextInsetY, Row, kInventoryRows + 1});
  const float ItemWidth = kBoxWidth * kAmountLeft - 2.f * kTextInsetX;
  const float AmountWidth = kBoxWidth * (1.f - kAmountLeft) - 2.f * kTextInsetX;
  AddText("caravan_inventory_head_item" + Suffix, "Item", kTextInsetX,
          ItemWidth, 0);
  AddText("caravan_inventory_head_amount" + Suffix, "Amount", AmountX,
          AmountWidth, 0);
  for (std::size_t i = 0; i < kInventoryRows; ++i) {
    ItemNames[i] = "caravan_inventory_item_" + std::to_string(i) + Suffix;
    AmountNames[i] = "caravan_inventory_amount_" + std::to_string(i) + Suffix;
    AddText(ItemNames[i], "", kTextInsetX, ItemWidth, i + 1);
    AddText(AmountNames[i], "", AmountX, AmountWidth, i + 1);
  }
  ProfitName = "caravan_inventory_profit" + Suffix;
  AddText(ProfitName, "", kTextInsetX, kBoxWidth - 2.f * kTextInsetX,
          kInventoryRows + 1);
}

CaravanPanel::CaravanPanel(int ThreadId)
    : Thread(ThreadId),
      Panel("caravan_panel", {kLeft, kTop}, {kWidth, kHeight}, ThreadId,
            CaravanTitle("")),
      InventoryWindow("caravan_inventory", {kLeft, kInventoryTop},
                      {kWidth, kInventoryHeight}, ThreadId, "Inventory"),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("caravan_panel_box_" + std::to_string(ThreadId)),
      InventoryBoxName("caravan_inventory_box_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  const auto AddLines = [&](const std::string& Box, const std::string& Base,
                            auto* Names) {
    for (std::size_t i = 0; i < Names->size(); ++i) {
      (*Names)[i] = Base + std::to_string(i) + "_" + std::to_string(ThreadId);
      OverlayAddTextToPanelEvent Line(
          Box, (*Names)[i], "", "WHITE",
          {kTextInsetX, kTextInsetY + Style.TextHeight * kRowSpacing *
                                          static_cast<float>(i)},
          {kBoxWidth - 2.f * kTextInsetX, Style.TextHeight});
      Line.Ellipsis = true;
      RS.RenderQueue->Enqueue(std::move(Line));
    }
  };
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kInset, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      Style.GroupColour(0), OverlayName, true));
  AddLines(BoxName, "caravan_panel_line_", &LineNames);
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kInset, kInventoryTop + kBoxTop},
      {kBoxWidth, kInventoryBoxHeight}, InventoryBoxName,
      Style.GroupColour(0), OverlayName, true));
  AddInventoryTable(Style);
  Panel.Carry({BoxName});
  InventoryWindow.Carry({InventoryBoxName});
  Show(false);
}

void CaravanPanel::Listen(EventBus& InstanceBus, EventQueue* Inbox,
                          InputDevice* Device) {
  // centred in the row under the box
  InventoryButton = std::make_unique<GenericButton>(
      "caravan_panel_inventory", "INVENTORY",
      std::vector<float>{kLeft + kWidth * 0.5f,
                         kTop + kHeight - kInset - kButtonRow * 0.5f},
      Device,
      [](EventQueue& Queue, float, float) {
        Queue.Enqueue(ToggleCaravanInventoryCommand{});
      },
      Inbox, Thread);
  InventoryButton->ChangeVisibility(Open);
  Panel.Carry({InventoryButton->BoundedNames().front()});
  InstanceBus.Subscribe<ToggleCaravanInventoryCommand>(
      [this](const ToggleCaravanInventoryCommand&) { ToggleInventory(); });
}

CaravanPanel::Lines CaravanPanel::Describe(const CaravanReport& Caravan) {
  std::string Where;
  switch (Caravan.Leg) {
    case CaravanLeg::Home:
      Where = "Waiting at home";
      break;
    case CaravanLeg::Out:
      Where = "Heading to " + Caravan.Market;
      break;
    case CaravanLeg::Back:
      Where = "Returning from " + Caravan.Market;
      break;
  }
  return {Caravan.Building, Where};
}

CaravanPanel::InventoryRows CaravanPanel::Inventory(
    const CaravanReport& Caravan) {
  InventoryRows Rows;
  Rows[0] = {"Money", std::to_string(Caravan.Purse)};
  if (Caravan.Cargo > 0) {
    Rows[1] = {Caravan.Good, std::to_string(Caravan.Cargo)};
  }
  return Rows;
}

std::string CaravanPanel::Profit(const CaravanReport& Caravan) {
  return "Expected profit: " + std::to_string(Caravan.Expected);
}

void CaravanPanel::ShowCaravan(const std::optional<CaravanReport>& Caravan) {
  if (Caravan) {
    RenderSystem& RS = RenderSystem::GetInstance();
    const auto Write = [&](const std::string& Name, const std::string& Text) {
      RS.RenderQueue->Enqueue(OverlayEditTextEvent(
          Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
    };
    const Lines Text = Describe(*Caravan);
    for (std::size_t i = 0; i < kLines; ++i) Write(LineNames[i], Text[i]);
    const InventoryRows Held = Inventory(*Caravan);
    for (std::size_t i = 0; i < kInventoryRows; ++i) {
      Write(ItemNames[i], Held[i].Item);
      Write(AmountNames[i], Held[i].Amount);
    }
    Write(ProfitName, Profit(*Caravan));
    Panel.SetTitle(CaravanTitle(Caravan->Home));
  }
  if (Caravan.has_value() != Open) Show(Caravan.has_value());
}

void CaravanPanel::ToggleInventory() {
  if (Open) ShowInventory(!InventoryShown);
}

void CaravanPanel::Show(bool Visible) {
  Open = Visible;
  Panel.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (const std::string& Line : LineNames) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Line, Visible));
  }
  if (InventoryButton) InventoryButton->ChangeVisibility(Visible);
  // it opens closed, and closes with the panel
  ShowInventory(false);
}

void CaravanPanel::ShowInventory(bool Visible) {
  InventoryShown = Visible;
  InventoryWindow.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, InventoryBoxName, Visible));
  for (const std::string& Part : InventoryParts) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
}
