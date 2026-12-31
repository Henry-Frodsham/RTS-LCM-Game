// Copyright (c) 2026 Henry Frodsham
#include "ui/ResourceTable.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "engine/ui/UiTable.h"
#include "sim/CityBuildings.h"
#include "sim/Deposits.h"
#include "ui/ScreenLayout.h"

namespace {
// in the viewport's 0-1 space, clear of the top bar and of the biome label
// in the bottom right corner
constexpr float kWidth = 0.25f;
constexpr float kLeft = 0.98f - kWidth;
constexpr float kTop = kTopBarHeight + 0.03f;
constexpr float kLowest = 0.94f;
constexpr float kTextInsetX = 0.006f;
// a line's height, in text heights, unless there are too many to fit
constexpr float kRowSpacing = 1.3f;
constexpr char kAbsentColour[] = "#606060";
// the richness, in percent, a resource is fully red at or below and fully
// green at or above. ordinary ground, between them, is yellow
constexpr int32_t kPoorRichness = 50;
constexpr int32_t kRichRichness = 180;

struct Column {
  const char* Heading;
  const char* Suffix;
  // across the table
  float Left;
};
constexpr std::array<Column, ResourceTable::kColumns> kTable = {{
    {"Resource", "_good", 0.f},
    {"Levels", "_levels", 0.4f},
    {"Richness", "_richness", 0.7f},
}};

float RowHeight(std::size_t Goods) {
  return std::min(UiStyle::Game().TextHeight * kRowSpacing,
                  (kLowest - kTop) / static_cast<float>(Goods + 1));
}

std::string RichnessColour(int32_t Percent) {
  constexpr int kFull = 255;
  constexpr int kLeast = 64;
  const int32_t Richness = std::clamp(Percent, kPoorRichness, kRichRichness);
  int Red = kFull;
  int Green = kFull;
  if (Richness < kNeutralRichness) {
    Green = kLeast + (kFull - kLeast) * (Richness - kPoorRichness) /
                         (kNeutralRichness - kPoorRichness);
  } else {
    Red = kFull - (kFull - kLeast) * (Richness - kNeutralRichness) /
                      (kRichRichness - kNeutralRichness);
  }
  char Hex[8];
  std::snprintf(Hex, sizeof(Hex), "#%02X%02X%02X", Red, Green, kLeast);
  return Hex;
}
}  // namespace

ResourceTable::ResourceTable(const std::string& Name,
                             const std::vector<PlacementResource>& Resources,
                             int ThreadId)
    : Box(Name, {kLeft, kTop},
          {kWidth, RowHeight(Resources.size()) *
                       static_cast<float>(Resources.size() + 1)},
          ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      Rows(Resources) {
  const float Text = UiStyle::Game().TextHeight;
  const float Height = RowHeight(Rows.size());
  const std::string Panel = Box.BoundedNames().front();
  const std::string Suffix = "_" + std::to_string(ThreadId);

  TableRules Rules;
  Rules.Panel = Panel;
  Rules.Name = Name + "_rules";
  Rules.Suffix = Suffix;
  for (const Column& Each : kTable) {
    Rules.ColumnLefts.push_back(kWidth * Each.Left);
  }
  Rules.Width = kWidth;
  Rules.Height = Height * static_cast<float>(Rows.size() + 1);
  Rules.FirstTop = (Height - Text) * 0.5f;
  Rules.RowHeight = Height;
  Rules.Rows = Rows.size() + 1;
  Parts = DrawTableRules(Rules);

  // the heading is line 0
  const auto AddLine = [&](const std::string& Line, std::size_t Index) {
    std::array<std::string, kColumns> Names;
    for (std::size_t c = 0; c < kColumns; ++c) {
      const float Right = c + 1 < kColumns ? kTable[c + 1].Left : 1.f;
      Names[c] = Name + Line + kTable[c].Suffix + Suffix;
      RenderSystem::GetInstance().RenderQueue->Enqueue(
          OverlayAddTextToPanelEvent(
              Panel, Names[c], Index == 0 ? kTable[c].Heading : "", "WHITE",
              {kWidth * kTable[c].Left + kTextInsetX,
               Rules.FirstTop + Height * static_cast<float>(Index)},
              {kWidth * (Right - kTable[c].Left) - kTextInsetX * 2.f, Text}));
      Parts.push_back(Names[c]);
    }
    return Names;
  };
  AddLine("_heading", 0);
  for (std::size_t Row = 0; Row < Rows.size(); ++Row) {
    Cells.push_back(AddLine("_" + std::to_string(Row), Row + 1));
    WriteRow(Row);
  }
  Shown = true;
  ChangeVisibility(false);
}

bool ResourceTable::Lists(
    const std::vector<PlacementResource>& Resources) const {
  return std::equal(Rows.begin(), Rows.end(), Resources.begin(),
                    Resources.end(),
                    [](const PlacementResource& A, const PlacementResource& B) {
                      return A.Good == B.Good;
                    });
}

void ResourceTable::Update(const std::vector<PlacementResource>& Resources) {
  for (std::size_t Row = 0; Row < std::min(Rows.size(), Resources.size());
       ++Row) {
    // only a line that changed is written again
    if (Rows[Row] == Resources[Row]) continue;
    Rows[Row] = Resources[Row];
    WriteRow(Row);
  }
}

void ResourceTable::WriteRow(std::size_t Row) const {
  const PlacementResource& Resource = Rows[Row];
  const bool Present = Resource.Levels > 0;
  const std::string Colour =
      Present ? RichnessColour(Resource.Richness) : kAbsentColour;
  const std::array<std::string, kColumns> Texts = {
      Resource.Good,
      !Present                         ? "-"
      : Resource.Levels == kNoLevelCap ? "No limit"
                                       : std::to_string(Resource.Levels),
      Present ? std::to_string(Resource.Richness) + "%" : "-"};
  for (std::size_t c = 0; c < kColumns; ++c) {
    OverlayEditTextEvent Edit(Cells[Row][c], OverlayName, {-1.f, -1.f},
                              {-1.f, -1.f}, "USE_OLD", Texts[c]);
    Edit.NewTextColour = Colour;
    RenderSystem::GetInstance().RenderQueue->Enqueue(std::move(Edit));
  }
}

void ResourceTable::ChangeVisibility(bool Visible) {
  if (Visible == Shown) return;
  Shown = Visible;
  Box.ChangeVisibility(Visible);
  for (const std::string& Part : Parts) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
}
