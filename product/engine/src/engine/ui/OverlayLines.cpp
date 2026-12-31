// Copyright (c) 2026 Henry Frodsham
// OverlayController's line graphs (OverlayAddLineEvent)
#include <fmt/core.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/ui/LineChart.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UiStyle.h"

namespace {
// the grid a line is drawn on: a strip for each column, as tall as the rows
// it covers there
constexpr std::size_t kLineColumns = 24;
constexpr std::size_t kLineRows = 16;

std::string StripName(const std::string& Line, std::size_t Strip) {
  return Line + "_strip_" + std::to_string(Strip);
}
}  // namespace

void OverlayController::AddLine(OverlayAddLineEvent Event) {
  const UiElement* Parent = Model.Find(Event.PanelName);
  const auto Known = std::find_if(
      Lines.begin(), Lines.end(),
      [&Event](const LineGraph& Each) { return Each.Name == Event.Name; });
  if (Event.Position.size() < 2 || Event.Size.size() < 2 ||
      Known != Lines.end()) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ILLEGAL_OVERLAY_COMMAND,
        fmt::format("the line {} needs a position and size of two values and "
                    "a name of its own",
                    Event.Name)));
    return;
  }
  if (Parent == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("panel {} not found for the line {}", Event.PanelName,
                    Event.Name)));
    return;
  }
  UiElement Panel;
  Panel.Name = Event.Name;
  Panel.Overlay = Parent->Overlay;
  Panel.Parent = Event.PanelName;
  Panel.Transparent = true;
  Panel.Left = Event.Position[0];
  Panel.Top = Event.Position[1];
  Panel.Width = Event.Size[0];
  Panel.Height = Event.Size[1];
  const std::string Overlay = Panel.Overlay;
  if (!AddPanel(Panel)) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the line {} can't be added to {}", Event.Name,
                    Event.PanelName)));
    return;
  }
  // decorative, like a pie: no press, nothing to recolour
  OverlayInfos.try_emplace(
      Event.Name, std::make_unique<OverlayInfo>(false, false, Overlay));
  Lines.push_back({Event.Name, Event.Size[0], Event.Size[1], 0});
}

void OverlayController::SetLine(OverlaySetLineEvent Event) {
  const auto Found = std::find_if(
      Lines.begin(), Lines.end(),
      [&Event](const LineGraph& Each) { return Each.Name == Event.Name; });
  const UiElement* Panel = Model.Find(Event.Name);
  if (Found == Lines.end() || Panel == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("there is no line {} to draw", Event.Name)));
    return;
  }
  LineGraph& Graph = *Found;
  const std::string Overlay = Panel->Overlay;
  // drawn in the style's fill colour rather than not at all
  // (a line with no colour of its own, as a market's with no net, is that
  // without being reported)
  const std::string Colour =
      !Event.Colour.empty() && IsKnownMaterial(Event.Colour)
          ? Event.Colour
          : UiStyle::Game().ProgressFillColour;
  const std::vector<LineSpan> Spans =
      LineSpans(Event.Values, kLineColumns, kLineRows);
  const float ColumnWidth = Graph.Width / static_cast<float>(kLineColumns);
  const float RowHeight = Graph.Height / static_cast<float>(kLineRows);
  for (std::size_t s = 0; s < std::max(Spans.size(), Graph.Strips); ++s) {
    const std::string Name = StripName(Graph.Name, s);
    if (s >= Graph.Strips) {
      UiElement Strip;
      Strip.Name = Name;
      Strip.Overlay = Overlay;
      Strip.Parent = Graph.Name;
      Strip.Material = Colour;
      AddPanel(Strip);
      OverlayInfos.try_emplace(
          Name, std::make_unique<OverlayInfo>(false, false, Overlay));
      ++Graph.Strips;
    }
    UiElement* Strip = Model.Find(Name);
    if (Strip == nullptr) continue;
    Strip->Visible = s < Spans.size();
    if (Strip->Visible) {
      const LineSpan& Span = Spans[s];
      Strip->Left = static_cast<float>(Span.Column) * ColumnWidth;
      Strip->Width = ColumnWidth;
      Strip->Top = static_cast<float>(Span.Top) * RowHeight;
      Strip->Height =
          static_cast<float>(Span.Bottom - Span.Top + 1) * RowHeight;
      Strip->Material = Colour;
    }
    Redraw(Name);
  }
}
