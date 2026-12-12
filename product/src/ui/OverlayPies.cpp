// Copyright (c) 2026 Henry Frodsham
// OverlayController's pie charts (OverlayAddPieEvent), and the label shown
// beside the cursor over one of their slices
#include <fmt/core.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "ui/OverlayController.h"
#include "ui/PieChart.h"
#include "ui/UiStyle.h"

namespace {
// how many strips a pie is cut into down its height
constexpr std::size_t kPieRows = 64;
// over everything else in its overlay, windows included
constexpr int kTooltipLayer = std::numeric_limits<int>::max() / 2;
// the label's left edge, and its middle, from the cursor
constexpr float kTooltipOffsetX = 0.012f;
constexpr float kTooltipOffsetY = -0.03f;

std::string StripName(const std::string& Pie, std::size_t Strip) {
  return Pie + "_strip_" + std::to_string(Strip);
}
std::string TooltipName(const std::string& Overlay) {
  return Overlay + "_tooltip";
}
}  // namespace

OverlayController::Pie* OverlayController::FindPie(const std::string& Name) {
  for (Pie& Chart : Pies) {
    if (Chart.Name == Name) return &Chart;
  }
  return nullptr;
}

void OverlayController::AddPie(OverlayAddPieEvent Event) {
  if (Event.Centre.size() < 2 || FindPie(Event.Name) != nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ILLEGAL_OVERLAY_COMMAND,
        fmt::format("the pie {} needs a centre of two values and a name of "
                    "its own",
                    Event.Name)));
    return;
  }
  UiElement Panel;
  Panel.Name = Event.Name;
  Panel.Overlay = Event.OverlayToUse;
  Panel.Transparent = true;
  // sized round its centre by LayoutPie
  Panel.Left = Event.Centre[0];
  Panel.Top = Event.Centre[1];
  if (!AddPanel(Panel)) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the pie {} can't be added to {}", Event.Name,
                    Event.OverlayToUse)));
    return;
  }
  Pies.push_back({Event.Name, Event.OverlayToUse, Event.Radius, {}, 0});
  LayoutPie(&Pies.back());
}

void OverlayController::SetPie(OverlaySetPieEvent Event) {
  Pie* Chart = FindPie(Event.Name);
  if (Chart == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("there is no pie {} to slice", Event.Name)));
    return;
  }
  for (PieSlice& Slice : Event.Slices) {
    // drawn in the style's first group colour rather than not at all
    if (!IsKnownMaterial(Slice.Colour)) {
      Slice.Colour = UiStyle::Game().GroupColour(0);
    }
  }
  Chart->Slices = std::move(Event.Slices);
  LayoutPie(Chart);
}

void OverlayController::LayoutPie(Pie* Chart) {
  UiElement* Panel = Model.Find(Chart->Name);
  if (Panel == nullptr) return;
  // round in its viewport, about the centre it has now, which a window
  // dragging it moves
  const float CentreX = Panel->Left + Panel->Width * 0.5f;
  const float CentreY = Panel->Top + Panel->Height * 0.5f;
  Panel->Width = 2.f * Chart->Radius * Mirror.HeightToWidth(Model, Chart->Name);
  Panel->Height = 2.f * Chart->Radius;
  Panel->Left = CentreX - Panel->Width * 0.5f;
  Panel->Top = CentreY - Panel->Height * 0.5f;
  Redraw(Chart->Name);

  std::vector<int64_t> Shares;
  for (const PieSlice& Slice : Chart->Slices) Shares.push_back(Slice.Share);
  const std::vector<PieSpan> Spans = PieSpans(Shares, kPieRows);
  const float RowHeight = Panel->Height / static_cast<float>(kPieRows);
  for (std::size_t s = 0; s < std::max(Spans.size(), Chart->Strips); ++s) {
    const std::string Name = StripName(Chart->Name, s);
    if (s >= Chart->Strips) {
      UiElement Strip;
      Strip.Name = Name;
      Strip.Overlay = Chart->Overlay;
      Strip.Parent = Chart->Name;
      Strip.Material = UiStyle::Game().GroupColour(0);
      AddPanel(Strip);
      ++Chart->Strips;
    }
    UiElement* Strip = Model.Find(Name);
    if (Strip == nullptr) continue;
    Strip->Visible = s < Spans.size();
    if (Strip->Visible) {
      const PieSpan& Span = Spans[s];
      Strip->Left = Span.Left * Panel->Width;
      Strip->Width = (Span.Right - Span.Left) * Panel->Width;
      Strip->Top = static_cast<float>(Span.Row) * RowHeight;
      Strip->Height = RowHeight;
      Strip->Material = Chart->Slices[Span.Slice].Colour;
    }
    Redraw(Name);
  }
}

void OverlayController::HideTooltip(const std::string& Overlay) {
  UiElement* Tooltip = Model.Find(TooltipName(Overlay));
  if (Tooltip == nullptr || !Tooltip->Visible) return;
  Tooltip->Visible = false;
  Redraw(Tooltip->Name);
}

void OverlayController::PointAtPies(const std::string& Overlay, float X,
                                    float Y) {
  const UiOverlay* Owner = Model.FindOverlay(Overlay);
  const Pie* Over = nullptr;
  int Slice = -1;
  for (const Pie& Chart : Pies) {
    const UiElement* Panel = Model.Find(Chart.Name);
    if (Chart.Overlay != Overlay || Owner == nullptr || Panel == nullptr ||
        !Model.Contains(Chart.Name, X, Y) ||
        TopLayerAt(*Owner, X, Y) > Panel->Layer) {
      continue;
    }
    std::vector<int64_t> Shares;
    for (const PieSlice& Each : Chart.Slices) Shares.push_back(Each.Share);
    // in radii from its centre
    Slice = PieSliceAt(Shares, (X - Panel->Left) / Panel->Width * 2.f - 1.f,
                       (Y - Panel->Top) / Panel->Height * 2.f - 1.f);
    if (Slice >= 0) {
      Over = &Chart;
      break;
    }
  }
  if (Over == nullptr) {
    HideTooltip(Overlay);
    return;
  }

  const UiStyle& Style = UiStyle::Game();
  const std::string Name = TooltipName(Overlay);
  const std::string Text = Name + "_text";
  if (Model.Find(Name) == nullptr) {
    UiElement Box;
    Box.Name = Name;
    Box.Overlay = Overlay;
    Box.Material = Style.PopupColour;
    Box.Bordered = true;
    Box.Layer = kTooltipLayer;
    UiElement Caption;
    Caption.Name = Text;
    Caption.Kind = UiElementKind::Text;
    Caption.Overlay = Overlay;
    Caption.Parent = Name;
    Caption.CharHeight = Style.TextHeight;
    if (!AddPanel(Box) || !AddCaption(Caption)) return;
  }
  UiElement* Box = Model.Find(Name);
  UiElement* Caption = Model.Find(Text);
  Caption->Caption = Over->Slices[static_cast<std::size_t>(Slice)].Label;
  Box->Visible = true;
  Redraw(Text);
  ApplyFit(OverlayFitPanelToTextEvent(
      Name, Text, Overlay, {X + kTooltipOffsetX, Y + kTooltipOffsetY},
      {Style.ButtonPaddingX, Style.ButtonPaddingY}, 0.f));
}
