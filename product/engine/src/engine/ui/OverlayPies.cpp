// Copyright (c) 2026 Henry Frodsham
// OverlayController's pie charts (OverlayAddPieEvent), and the label shown
// beside the cursor over one of their slices
#include <fmt/core.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderColours.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/PieChart.h"
#include "engine/ui/UiStyle.h"

namespace {
// how many strips a pie is cut into down its height
constexpr std::size_t kPieRows = 128;
// over everything else in its overlay, windows included
constexpr int kTooltipLayer = std::numeric_limits<int>::max() / 2;
// the label's left edge, and its middle, from the cursor
constexpr float kTooltipOffsetX = 0.012f;
constexpr float kTooltipOffsetY = -0.03f;

// a hovered slice's colour: its own, darker
std::string Darker(const std::string& Colour) {
  constexpr float kDarker = 0.7f;
  Rgba Rgb;
  if (!RenderColours::FlatColour(Colour, &Rgb)) return Colour;
  const auto Channel = [](float Value) {
    return static_cast<int>(Value * kDarker * 255.f + 0.5f);
  };
  return fmt::format("#{:02X}{:02X}{:02X}", Channel(Rgb.R), Channel(Rgb.G),
                     Channel(Rgb.B));
}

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
  // decorative, like a box: no press, nothing to recolour
  OverlayInfos.try_emplace(Event.Name, std::make_unique<OverlayInfo>(
                                           false, false, Event.OverlayToUse));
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
  if (Chart->Hovered >= static_cast<int>(Chart->Slices.size())) {
    Chart->Hovered = -1;
  }
  LayoutPie(Chart);
}

void OverlayController::SetPiePress(OverlayPiePressEvent Event) {
  Pie* Chart = FindPie(Event.Name);
  if (Chart == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("there is no pie {} to press", Event.Name)));
    return;
  }
  Chart->OnPress = std::move(Event.OnPress);
  Chart->CallQueue = Event.CallQueue;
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
      OverlayInfos.try_emplace(
          Name, std::make_unique<OverlayInfo>(false, false, Chart->Overlay));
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
      const std::string& Colour = Chart->Slices[Span.Slice].Colour;
      Strip->Material = static_cast<int>(Span.Slice) == Chart->Hovered
                            ? Darker(Colour)
                            : Colour;
    }
    Redraw(Name);
    // what is drawn is what the model says, or the pie shows wrongly while
    // hover, which reads the model, still works
    const std::string Drift = Mirror.Mismatch(Model, Name);
    if (!Drift.empty()) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::OVERLAY_MIRROR_DRIFT,
          fmt::format("pie {} strip {} (row {} of {} slices): {}", Chart->Name,
                      s, s < Spans.size() ? Spans[s].Row : 0,
                      Chart->Slices.size(), Drift)));
    }
  }
}

void OverlayController::HideTooltip(const std::string& Overlay) {
  UiElement* Tooltip = Model.Find(TooltipName(Overlay));
  if (Tooltip == nullptr || !Tooltip->Visible) return;
  Tooltip->Visible = false;
  Redraw(Tooltip->Name);
}

OverlayController::Pie* OverlayController::PieAt(const std::string& Overlay,
                                                float X, float Y, int* Slice) {
  const UiOverlay* Owner = Model.FindOverlay(Overlay);
  for (Pie& Chart : Pies) {
    const UiElement* Panel = Model.Find(Chart.Name);
    if (Chart.Overlay != Overlay || Owner == nullptr || Panel == nullptr ||
        !Model.Contains(Chart.Name, X, Y) ||
        TopLayerAt(*Owner, X, Y) > Panel->Layer) {
      continue;
    }
    std::vector<int64_t> Shares;
    for (const PieSlice& Each : Chart.Slices) Shares.push_back(Each.Share);
    // in radii from its centre
    *Slice = PieSliceAt(Shares, (X - Panel->Left) / Panel->Width * 2.f - 1.f,
                        (Y - Panel->Top) / Panel->Height * 2.f - 1.f);
    if (*Slice >= 0) return &Chart;
  }
  *Slice = -1;
  return nullptr;
}

void OverlayController::PressPie(const std::string& Overlay, float X,
                                 float Y) {
  int Slice = -1;
  const Pie* Over = PieAt(Overlay, X, Y, &Slice);
  if (Over != nullptr && Over->OnPress && Over->CallQueue != nullptr) {
    Over->OnPress(*Over->CallQueue,
                  Over->Slices[static_cast<std::size_t>(Slice)].Id);
  }
}

void OverlayController::PointAtPies(const std::string& Overlay, float X,
                                    float Y) {
  int Slice = -1;
  const Pie* Over = PieAt(Overlay, X, Y, &Slice);
  // a pie that can be pressed darkens the slice under the cursor
  for (Pie& Chart : Pies) {
    const int Now = &Chart == Over && Chart.OnPress ? Slice : -1;
    if (Chart.Overlay == Overlay && Chart.Hovered != Now) {
      Chart.Hovered = Now;
      LayoutPie(&Chart);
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
    for (const std::string& Part : {Name, Text}) {
      OverlayInfos.try_emplace(
          Part, std::make_unique<OverlayInfo>(false, false, Overlay));
    }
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
