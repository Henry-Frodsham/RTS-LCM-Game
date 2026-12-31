// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UIBackdrop.h"
#include "engine/ui/UiStyle.h"
#include "sim/Caravans.h"

// the Inventory button, pressed on the main thread, as it reaches the
// instance's inbox
struct ToggleCaravanInventoryCommand {};

// the player's selected caravan: a panel down in the bottom left titled with
// whose it is ("Sargot city caravan"), with a line each for its building and
// where it is going, and an Inventory button that opens a second window over
// it with a table of what the caravan carries, its money among the items,
// and what its trip was expected to earn. both are hidden with no caravan
// selected
class CaravanPanel {
 public:
  static constexpr std::size_t kLines = 2;
  // the table's rows under its heading: money, and its cargo
  static constexpr std::size_t kInventoryRows = 2;
  using Lines = std::array<std::string, kLines>;
  struct InventoryRow {
    std::string Item;
    std::string Amount;
    bool operator==(const InventoryRow&) const = default;
  };
  using InventoryRows = std::array<InventoryRow, kInventoryRows>;

  explicit CaravanPanel(int ThreadId);

  // builds the Inventory button, which presses into Inbox and is answered on
  // InstanceBus. the panel has no button until then
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device);

  // Caravan's report, as CaravanEvent sends it, or none to hide the panel
  // and close the inventory
  void ShowCaravan(const std::optional<CaravanReport>& Caravan);
  // opens the inventory if it is closed, and closes it if it is open. nothing
  // with no caravan selected
  void ToggleInventory();
  bool IsOpen() const { return Open; }
  bool InventoryOpen() const { return Open && InventoryShown; }

  // the panel's lines for Caravan: its building, and where it is
  static Lines Describe(const CaravanReport& Caravan);
  // the inventory table's rows for Caravan: its money in coins, then what it
  // carries, blank with no cargo
  static InventoryRows Inventory(const CaravanReport& Caravan);
  // the line under the table
  static std::string Profit(const CaravanReport& Caravan);

 private:
  void Show(bool Visible);
  void ShowInventory(bool Visible);
  void AddInventoryTable(const UiStyle& Style);

  int Thread;
  UIBackdrop Panel;
  UIBackdrop InventoryWindow;
  std::unique_ptr<GenericButton> InventoryButton;
  std::string OverlayName;
  std::string BoxName;
  std::string InventoryBoxName;
  Lines LineNames;
  std::array<std::string, kInventoryRows> ItemNames;
  std::array<std::string, kInventoryRows> AmountNames;
  std::string ProfitName;
  // the inventory's rules and headings, shown with it
  std::vector<std::string> InventoryParts;
  bool Open = false;
  bool InventoryShown = false;
};
