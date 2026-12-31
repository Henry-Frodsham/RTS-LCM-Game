// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UiTable.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/UiStyle.h"

std::string HundredthsText(int64_t Hundredths) {
  // unsigned, so the lowest int64_t still has a magnitude
  const uint64_t Whole = Hundredths < 0
                             ? 0 - static_cast<uint64_t>(Hundredths)
                             : static_cast<uint64_t>(Hundredths);
  std::string Text =
      (Hundredths < 0 ? "-" : "") + std::to_string(Whole / 100);
  const uint64_t Cents = Whole % 100;
  if (Cents == 0) return Text;
  Text += "." + std::to_string(Cents / 10);
  if (Cents % 10 != 0) Text += std::to_string(Cents % 10);
  return Text;
}

const char* SignColour(int64_t Value) {
  return Value > 0 ? "#6FCF6F" : Value < 0 ? "#E06060" : "";
}

std::vector<std::string> DrawTableRules(const TableRules& Table) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  std::vector<std::string> Names;
  const auto Add = [&](const std::string& Suffix, const std::string& Colour,
                       float Left, float Top, float Width, float Height) {
    Names.push_back(Table.Name + Suffix + Table.Suffix);
    RS.RenderQueue->Enqueue(OverlayAddBoxToPanelEvent(
        Table.Panel, Names.back(), Colour, {Left, Top}, {Width, Height}));
  };
  // a line's text sits in the middle of its cell
  const float CellTop =
      std::max(Table.FirstTop - (Table.RowHeight - Style.TextHeight) * 0.5f,
               0.f);
  const auto Under = [&](std::size_t Row) {
    return CellTop + Table.RowHeight * static_cast<float>(Row + 1);
  };
  if (Table.Rows == 0) return Names;
  const float Bottom = std::min(Under(Table.Rows - 1), Table.Height);
  Add("_heading_band", Style.GroupColour(1), 0.f, 0.f, Table.Width,
      std::min(Under(0), Table.Height));
  for (std::size_t c = 1; c < Table.ColumnLefts.size(); ++c) {
    Add("_column_" + std::to_string(c), Style.BorderColour,
        Table.ColumnLefts[c], 0.f, Style.BorderWidth, Bottom);
  }
  for (std::size_t Row = 0; Row < Table.Rows; ++Row) {
    // the last line's rule would sit on the panel's own border
    if (Under(Row) + Style.BorderWidth >= Table.Height) break;
    Add("_row_" + std::to_string(Row), Style.BorderColour, 0.f, Under(Row),
        Table.Width, Style.BorderWidth);
  }
  return Names;
}
