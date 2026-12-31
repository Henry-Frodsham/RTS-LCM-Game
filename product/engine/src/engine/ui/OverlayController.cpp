// Copyright (c) 2025 Henry Frodsham
#include "engine/ui/OverlayController.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/PerfZones.h"
#include "engine/render/RenderColours.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/UiStyle.h"
#include "engine/core/Utf8Text.h"
#include "engine/ui/OverlayName.h"

OverlayController::OverlayController(OverlayMirror::ContextFinder Contexts)
    : Mirror(std::move(Contexts)) {}

namespace {
constexpr std::size_t kTrailLength = 256;
}  // namespace

void OverlayController::Record(std::string What) {
  if (Notes.size() >= kTrailLength) Notes.pop_front();
  Notes.push_back({FrameCount, std::move(What)});
}

bool OverlayController::IsKnownMaterial(const std::string& Material) const {
  // the UI's flat colours, and the other materials Ogre had loaded, which it
  // accepted for an element too. text is given WHITE, a unit material, and is
  // drawn in the font's colour whatever it is given
  static const char* const kOtherMaterials[] = {
      "WHITE",          "RED_UNIT",     "PRIM_UNIT", "FACING_ARROW",
      "HEALTHBAR_BG",   "HEALTHBAR_FILL", "PATH_PREVIEW"};
  if (RenderColours::FlatColour(Material, nullptr)) {
    return true;
  }
  for (const char* Other : kOtherMaterials) {
    if (Material == Other) {
      return true;
    }
  }
  OverlayErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::MATERIAL_NOT_FOUND,
      fmt::format("material {} is not one of the UI's colours", Material)));
  return false;
}

void OverlayController::SetMaterial(const std::string& Name,
                                    const std::string& Material) {
  UiElement* Element = Model.Find(Name);
  // every element the cursor isn't on is let go of each time it moves, so
  // most of these change nothing
  if (Element == nullptr || Element->Material == Material ||
      !IsKnownMaterial(Material)) {
    return;
  }
  Element->Material = Material;
  Redraw(Name);
}

void OverlayController::EnsureOverlay(const std::string& Name,
                                      ViewPortController* Viewport,
                                      int Layer) {
  if (Model.FindOverlay(Name) != nullptr) {
    return;
  }
  Model.AddOverlay(Name, Viewport);
  UiOverlay* Made = Model.FindOverlay(Name);
  Made->Visible = true;
  Made->Layer = Layer;
}

std::vector<ScreenRect> OverlayController::CoverOf(int ThreadId) const {
  std::vector<ScreenRect> Cover;
  const UiOverlay* Overlay =
      Model.FindOverlay(PlayerOverlayName(ThreadId));
  if (Overlay == nullptr) {
    return Cover;
  }
  for (const std::string& Name : Overlay->Elements) {
    const UiElement* Element = Model.Find(Name);
    // a transparent panel only holds a text's place, and covers nothing
    if (Element != nullptr && Element->Visible && Element->Parent.empty() &&
        !Element->Transparent && Element->Width > 0.f &&
        Element->Height > 0.f) {
      Cover.push_back(
          {Element->Left, Element->Top, Element->Width, Element->Height});
    }
  }
  return Cover;
}

bool OverlayController::AddPanel(const UiElement& Panel) {
  if (Panel.Kind != UiElementKind::Panel ||
      Model.FindOverlay(Panel.Overlay) == nullptr) {
    return false;
  }
  if (Model.AddElement(Panel) == nullptr) return false;
  Redraw(Panel.Name);
  return true;
}

bool OverlayController::AddCaption(const UiElement& Text) {
  if (Text.Kind != UiElementKind::Text ||
      Model.FindOverlay(Text.Overlay) == nullptr) {
    return false;
  }
  if (Model.AddElement(Text) == nullptr) return false;
  Redraw(Text.Name);
  return true;
}

void OverlayController::SetCaption(const std::string& Name,
                                   const std::string& Caption,
                                   float CharHeight,
                                   const std::string& TextColour) {
  UiElement* Element = Model.Find(Name);
  if (Element == nullptr || Element->Kind != UiElementKind::Text ||
      (!TextColour.empty() && !IsKnownMaterial(TextColour))) {
    return;
  }
  Element->Caption = Caption;
  Element->CharHeight = CharHeight;
  Element->TextColour = TextColour;
  Redraw(Name);
}

void OverlayController::PlaceElement(const std::string& Name, float Left,
                                     float Top, float Width, float Height) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Left = Left;
    Element->Top = Top;
    Element->Width = Width;
    Element->Height = Height;
    Mirror.Place(Model, Name);
  }
}

void OverlayController::SetVisible(const std::string& Name, bool Visible) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Visible = Visible;
    Redraw(Name);
  }
}

void OverlayController::SetOpacity(const std::string& Name, float Opacity) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Opacity = std::clamp(Opacity, 0.f, 1.f);
    Redraw(Name);
  }
}

// an overlay belongs to the viewport its device controls, and is drawn over
// that one only. one made for no device, or for a device with no viewport, is
// drawn over every viewport once something is put in it
void OverlayController::CreateOverlay(CreateOverlayEvent Event) {
  PERF_ZONE("ui/CreateOverlay");
  RenderSystem& Render = RenderSystem::GetInstance();
  ViewPortController* Viewport = Event.InstanceViewPort;
  if (Viewport == nullptr && Event.InstanceDevice != nullptr) {
    Viewport = Render.FindViewPortFromDevice(Event.InstanceDevice);
    if (Viewport == nullptr) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::ATTEMPT_ASSIGN_OVERLAY_TO_UNSET_VIEWPORT));
    }
  }

  // every button on a page asks for its player's overlay again. the first
  // viewport it is given sticks
  if (!Model.AddOverlay(Event.OverlayName, Viewport)) {
    UiOverlay* Existing = Model.FindOverlay(Event.OverlayName);
    if (Existing->Viewport == nullptr && Viewport != nullptr) {
      Existing->Viewport = Viewport;
      // the main menu makes player 1's overlay before player 1 has a
      // viewport, so what it already holds is on the layer drawn over every
      // viewport. it moves to its own, and is measured again there
      Mirror.Rehome(Model, Event.OverlayName);
      for (const auto& [PanelName, Fit] : Fits) {
        if (Fit.OverlayToFindIn == Event.OverlayName) ApplyFit(Fit);
      }
      for (TextEntry& Entry : Entries) {
        if (Entry.Overlay == Event.OverlayName) FitEntry(&Entry);
      }
      RefitGroups(Event.OverlayName);
    }
  }
}

// add a 2d mesh to the scene, to a preexisting overlay
void OverlayController::AddBox(OverlayAddBoxEvent Event) {
  PERF_ZONE("ui/AddBox");
  if (Model.FindOverlay(Event.OverlayToUse) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the overlay {} is not a managed overlay",
                    Event.OverlayToUse)));
    return;
  }
  OverlayInfos.try_emplace(
      Event.Name,
      std::make_unique<OverlayInfo>(false, false, Event.OverlayToUse,
                                    Event.MaterialName));

  if (!IsKnownMaterial(Event.MaterialName)) {
    // dont add an incomplete box
    return;
  }

  // relative coordinates are already parametrics of the viewport the overlay
  // is drawn over, so they are used verbatim. scaling them by window/viewport
  // doubled every element's x in split screen and made the drawn box drift
  // away from the caller's own coordinates
  UiElement Box;
  Box.Name = Event.Name;
  Box.Overlay = Event.OverlayToUse;
  Box.Left = Event.Position[0];
  Box.Top = Event.Position[1];
  Box.Width = Event.Dimensions[0];
  Box.Height = Event.Dimensions[1];
  Box.Material = Event.MaterialName;
  Box.Bordered = Event.Bordered;
  Box.Layer = Event.Layer;
  Model.AddElement(Box);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;
  Redraw(Box.Name);
}

// add text to scene, standalone by default. attached to a transparent panel
void OverlayController::AddText(OverlayAddTextEvent Event) {
  PERF_ZONE("ui/AddText");
  if (Model.FindOverlay(Event.OverlayToUse) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the overlay {} is not a managed overlay",
                    Event.OverlayToUse)));
    return;
  }

  OverlayInfos.try_emplace(
      Event.Name,
      std::make_unique<OverlayInfo>(false, false, Event.OverlayToUse));

  // the material is checked, as it always was, though the text is drawn in
  // the font's colour whatever it names
  if (!IsKnownMaterial(Event.MaterialName)) {
    return;
  }

  OverlayInfos.try_emplace(
      Event.Name + "_Panel",
      std::make_unique<OverlayInfo>(false, false, Event.OverlayToUse));

  // the text sits in a transparent panel of its own, at its own position, so
  // it is drawn at twice that from the viewport's corner. kept as Ogre drew
  // it, whose text had to be in a panel
  UiElement Panel;
  Panel.Name = Event.Name + "_Panel";
  Panel.Overlay = Event.OverlayToUse;
  Panel.Left = Event.Position[0];
  Panel.Top = Event.Position[1];
  Panel.Width = Event.Dimensions[0];
  Panel.Height = Event.Dimensions[1];
  Panel.Transparent = true;
  UiElement Text;
  Text.Name = Event.Name;
  Text.Kind = UiElementKind::Text;
  Text.Overlay = Event.OverlayToUse;
  Text.Parent = Panel.Name;
  Text.Left = Event.Position[0];
  Text.Top = Event.Position[1];
  Text.Width = Event.Dimensions[0];
  Text.Height = Event.Dimensions[1];
  Text.CharHeight = UiStyle::Game().TextHeight;
  // no material: text is drawn in the style's colour whatever the event asked
  Text.Caption = Event.Text;
  Model.AddElement(Panel);
  Model.AddElement(Text);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;
  Redraw(Panel.Name);
  Redraw(Text.Name);
}

void OverlayController::AddTextToPanel(OverlayAddTextToPanelEvent Event) {
  PERF_ZONE("ui/AddTextToPanel");
  const UiElement* Parent = Model.Find(Event.PanelName);
  if (Parent == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("panel {} not found for text attachment",
                    Event.PanelName)));
    return;
  }

  if (Parent->Kind != UiElementKind::Panel) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} exists but is not a container", Event.PanelName)));
    return;
  }

  // track it using the parent panel's overlay name from OverlayInfos
  OverlayInfo* ParentInfo = FindInfo(Event.PanelName);
  if (ParentInfo == nullptr) {
    return;
  }

  // the material is never applied to text in a panel, it is drawn in the
  // style's text colour
  UiElement Text;
  Text.Name = Event.TextName;
  Text.Kind = UiElementKind::Text;
  Text.Overlay = Parent->Overlay;
  Text.Parent = Event.PanelName;
  Text.Left = Event.Position[0];
  Text.Top = Event.Position[1];
  Text.Width = Event.Dimensions[0];
  Text.Height = Event.Dimensions[1];
  Text.CharHeight = UiStyle::Game().TextHeight;
  Text.Caption = Event.Text;
  Text.Centred = Event.Centred;
  Text.Ellipsis = Event.Ellipsis;
  Model.AddElement(Text);
  Redraw(Text.Name);

  OverlayInfos.try_emplace(
      Event.TextName,
      std::make_unique<OverlayInfo>(false, false, ParentInfo->OwnedByOverlay));
}

// add a plain coloured box as a child of an existing panel - unlike AddBox,
// this isn't one of the overlay's own elements, so it isn't hover/press
// checked by OverlayCursorCheck/OverlayPressedCheck. that keeps things like
// a slider's fill purely visual while still letting it be resized via
// EditPanel, since element names are global regardless of nesting
void OverlayController::AddBoxToPanel(OverlayAddBoxToPanelEvent Event) {
  PERF_ZONE("ui/AddBoxToPanel");
  const UiElement* Parent = Model.Find(Event.PanelName);
  if (Parent == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("panel {} not found for box attachment", Event.PanelName)));
    return;
  }

  if (Parent->Kind != UiElementKind::Panel) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} exists but is not a container", Event.PanelName)));
    return;
  }

  // track it using the parent panel's overlay name from OverlayInfos, same
  // as AddTextToPanel
  OverlayInfo* ParentInfo = FindInfo(Event.PanelName);
  if (ParentInfo == nullptr) {
    return;
  }

  if (!IsKnownMaterial(Event.MaterialName)) {
    return;
  }

  UiElement Box;
  Box.Name = Event.BoxName;
  Box.Overlay = Parent->Overlay;
  Box.Parent = Event.PanelName;
  Box.Left = Event.Position[0];
  Box.Top = Event.Position[1];
  Box.Width = Event.Dimensions[0];
  Box.Height = Event.Dimensions[1];
  Box.Material = Event.MaterialName;
  Model.AddElement(Box);
  Redraw(Box.Name);

  OverlayInfos.try_emplace(
      Event.BoxName,
      std::make_unique<OverlayInfo>(false, false, ParentInfo->OwnedByOverlay));
}

void OverlayController::EditPanel(OverlayEditPanelEvent Event) {
  PERF_ZONE("ui/EditPanel");
  if (Model.FindOverlay(Event.OverlayToFindIn) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to edit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }
  UiElement* Element = Model.Find(Event.NameOfExisting);
  if (Element == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to edit {} failed since {} didnt contain it",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }
  // see AddBox - relative values are viewport parametrics, never scaled
  if (Event.NewDimensions != std::vector<float>{-1.f, -1.f}) {
    Element->Width = Event.NewDimensions[0];
    Element->Height = Event.NewDimensions[1];
  }
  if (Event.NewPosition != std::vector<float>{-1.f, -1.f}) {
    Element->Left = Event.NewPosition[0];
    Element->Top = Event.NewPosition[1];
    // placed where it would be had its window never been dragged
    const Window* Holder = WindowOf(Event.NameOfExisting);
    if (Holder != nullptr && Element->Parent.empty()) {
      Element->Left += Holder->OffsetX;
      Element->Top += Holder->OffsetY;
    }
  }
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
    // what a pressable element goes back to when it is let go of
    OverlayInfo* Info = FindInfo(Event.NameOfExisting);
    if (Info != nullptr && IsKnownMaterial(Event.NewMaterialName)) {
      Info->BaseMaterial = Event.NewMaterialName;
    }
  }
  Record("edit " + Event.NameOfExisting);
  Redraw(Event.NameOfExisting);
  RefitGroups(Event.OverlayToFindIn);
}

void OverlayController::FitPanelToText(OverlayFitPanelToTextEvent Event) {
  PERF_ZONE("ui/FitPanelToText");
  if (Model.FindOverlay(Event.OverlayToFindIn) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to fit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.PanelName, Event.OverlayToFindIn)));
    return;
  }

  UiElement* Panel = Model.Find(Event.PanelName);
  UiElement* Text = Model.Find(Event.TextName);
  if (Panel == nullptr || Text == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to fit {} to {} failed since {} didnt "
                    "contain both",
                    Event.PanelName, Event.TextName, Event.OverlayToFindIn)));
    return;
  }

  if (Text->Kind != UiElementKind::Text) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} exists but is not a TextArea", Event.TextName)));
    return;
  }

  if (Event.Centre.size() < 2 || Event.Padding.size() < 2) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ILLEGAL_OVERLAY_COMMAND,
        fmt::format("the fit of {} needs a centre and a padding of two values",
                    Event.PanelName)));
    return;
  }

  if (const Window* Holder = WindowOf(Event.PanelName);
      Holder != nullptr && Panel->Parent.empty()) {
    Event.Centre[0] += Holder->OffsetX;
    Event.Centre[1] += Holder->OffsetY;
  }
  Record("fit " + Event.PanelName + " to " + Event.TextName);
  const std::string PanelName = Event.PanelName;
  const std::string Overlay = Event.OverlayToFindIn;
  const auto Asked = Fits.find(PanelName);
  const auto Done = FitResults.find(PanelName);
  // the same fit of the same caption, already made
  if (Asked != Fits.end() && Asked->second == Event &&
      Done != FitResults.end() && Done->second.first == *Panel &&
      Done->second.second == *Text) {
    return;
  }
  Fits.insert_or_assign(PanelName, std::move(Event));
  if (!Batching) {
    ApplyFit(Fits.at(PanelName));
  } else if (std::find(FitsWanted.begin(), FitsWanted.end(), PanelName) ==
             FitsWanted.end()) {
    FitsWanted.push_back(PanelName);
  }
  RefitGroups(Overlay);
}

void OverlayController::ApplyFit(const OverlayFitPanelToTextEvent& Fit,
                                 bool UpdateFirst) {
  PERF_ZONE("ui/ApplyFit");
  UiElement* Panel = Model.Find(Fit.PanelName);
  UiElement* Text = Model.Find(Fit.TextName);
  if (Panel == nullptr || Text == nullptr) {
    return;
  }

  // the caption as RmlUi lays it out in the overlay's viewport, and padding
  // in the text's own unit, viewport heights, so it is the same few pixels
  // around the caption however wide the viewport is
  const float PadX = Fit.Padding[0] * Mirror.HeightToWidth(Model, Fit.TextName);
  const float PadY = Fit.Padding[1];
  float PanelWidth = std::max(
      Mirror.MeasureCaption(Model, Fit.TextName, UpdateFirst) + (PadX * 2.f),
      Fit.MinWidth);
  float PanelHeight = Text->CharHeight + (PadY * 2.f);
  // a square takes the longer side for both
  if (Fit.Square) {
    PanelWidth = std::max(PanelWidth, PanelHeight);
    PanelHeight = PanelWidth;
  }

  Panel->Width = PanelWidth;
  Panel->Height = PanelHeight;
  Panel->Left = Fit.Centre[0] - (PanelWidth * Fit.AnchorX);
  Panel->Top = Fit.Centre[1] - (PanelHeight * 0.5f);

  // a child is offset from its parent's corner rather than scaled by its box,
  // and centred text grows either side of its own position, so half the
  // panel width puts the caption in the middle of it
  Text->Centred = true;
  Text->Left = PanelWidth * 0.5f;
  Text->Top = PadY;
  Text->Width = PanelWidth;
  Text->Height = PanelHeight;
  FitResults.insert_or_assign(Fit.PanelName, std::make_pair(*Panel, *Text));
  Redraw(Fit.PanelName);
  Redraw(Fit.TextName);
}

void OverlayController::RefitContext(Rml::Context* Context) {
  PERF_ZONE("ui/RefitContext");
  for (const auto& [PanelName, Fit] : Fits) {
    const Rml::Element* Drawn = Mirror.Find(Model, PanelName);
    if (Drawn != nullptr && Drawn->GetContext() == Context) {
      ApplyFit(Fit);
    }
  }
  for (TextEntry& Entry : Entries) FitEntry(&Entry);
  for (Pie& Chart : Pies) LayoutPie(&Chart);
  RefitGroups("");
  Mirror.RefitCaptions(Model, Context);
}

void OverlayController::AddWindow(OverlayWindowEvent Event) {
  PERF_ZONE("ui/AddWindow");
  const UiElement* Panel = Model.Find(Event.WindowName);
  if (Panel == nullptr || Panel->Overlay != Event.OverlayToUse) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} can't be a window, {} doesn't contain it",
                    Event.WindowName, Event.OverlayToUse)));
    return;
  }
  Window* Held = WindowOf(Event.WindowName);
  if (Held == nullptr) {
    const int Raise = Event.Depth * OverlayWindowEvent::kLayersPerDepth;
    Windows.push_back({Event.WindowName, Event.OverlayToUse, {}, Raise});
    Held = &Windows.back();
    if (Raise != 0) {
      Model.Find(Event.WindowName)->Layer += Raise;
      Redraw(Event.WindowName);
    }
  } else if (Held->Name != Event.WindowName) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ILLEGAL_OVERLAY_COMMAND,
        fmt::format("{} can't be a window, it is in {}", Event.WindowName,
                    Held->Name)));
    return;
  }
  for (const std::string& Name : Event.Members) {
    const UiElement* Member = Model.Find(Name);
    if (Member == nullptr || Member->Overlay != Event.OverlayToUse) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::ELEMENT_NOT_FOUND,
          fmt::format("{} can't be in window {}, {} doesn't contain it",
                      Name, Event.WindowName, Event.OverlayToUse)));
      continue;
    }
    if (WindowOf(Name) != nullptr) continue;
    Held->Members.push_back(Name);
    if (Member->Parent.empty()) Model.Find(Name)->Layer += Held->Raise;
    Shift(Name, Held->OffsetX, Held->OffsetY);
  }
  RefitGroups(Event.OverlayToUse);
}

OverlayController::Window* OverlayController::WindowOf(
    const std::string& Name) {
  for (Window& Each : Windows) {
    if (Each.Name == Name ||
        std::find(Each.Members.begin(), Each.Members.end(), Name) !=
            Each.Members.end()) {
      return &Each;
    }
  }
  return nullptr;
}

const OverlayController::Window* OverlayController::WindowAt(
    const std::string& Overlay, float X, float Y) const {
  const Window* Top = nullptr;
  int TopLayer = std::numeric_limits<int>::min();
  for (const Window& Each : Windows) {
    if (Each.Overlay != Overlay || !Model.Contains(Each.Name, X, Y)) continue;
    // a later one at the same layer draws over an earlier
    const int Layer = Model.Find(Each.Name)->Layer;
    if (Layer >= TopLayer) {
      Top = &Each;
      TopLayer = Layer;
    }
  }
  return Top;
}

void OverlayController::Shift(const std::string& Name, float DX, float DY) {
  UiElement* Element = Model.Find(Name);
  // one inside a panel is placed from the panel's corner, so moves with it
  if (Element == nullptr || !Element->Parent.empty()) return;
  Element->Left += DX;
  Element->Top += DY;
  const auto Fit = Fits.find(Name);
  if (Fit != Fits.end()) {
    Fit->second.Centre[0] += DX;
    Fit->second.Centre[1] += DY;
  }
  Redraw(Name);
}

bool OverlayController::DragWindow(const std::string& Overlay,
                                   const PressActionCommand& Cmd) {
  const float X = Cmd.Context.MouseX;
  const float Y = Cmd.Context.MouseY;
  const auto Held = Dragging.find(Overlay);
  if (Held != Dragging.end()) {
    Window* Dragged = WindowOf(Held->second.Window);
    const UiElement* Panel = Model.Find(Held->second.Window);
    if (Cmd.Released || Dragged == nullptr || Panel == nullptr ||
        !Panel->Visible) {
      Dragging.erase(Held);
      return Cmd.Released;
    }
    // kept whole inside the viewport, the cursor keeping its hold on the
    // same point of it
    const float DX = std::clamp(Panel->Left + X - Held->second.X, 0.f,
                                std::max(1.f - Panel->Width, 0.f)) -
                     Panel->Left;
    const float DY = std::clamp(Panel->Top + Y - Held->second.Y, 0.f,
                                std::max(1.f - Panel->Height, 0.f)) -
                     Panel->Top;
    Held->second.X += DX;
    Held->second.Y += DY;
    Dragged->OffsetX += DX;
    Dragged->OffsetY += DY;
    Shift(Dragged->Name, DX, DY);
    for (const std::string& Name : Dragged->Members) Shift(Name, DX, DY);
    RefitGroups(Overlay);
    return true;
  }
  if (Cmd.Released || Cmd.Repeat) return false;
  const UiOverlay* Owner = Model.FindOverlay(Overlay);
  const Window* Top = WindowAt(Overlay, X, Y);
  // nothing pressable over it, nor anything it holds at the point
  if (Owner == nullptr || Top == nullptr ||
      TopLayerAt(*Owner, X, Y) > Model.Find(Top->Name)->Layer) {
    return false;
  }
  for (const std::string& Name : Top->Members) {
    if (Model.Contains(Name, X, Y)) return false;
  }
  Dragging[Overlay] = {Top->Name, X, Y};
  return true;
}

void OverlayController::GroupElements(OverlayGroupEvent Event) {
  PERF_ZONE("ui/GroupElements");
  if (Model.FindOverlay(Event.OverlayToUse) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the group {} specified overlay {} which is not a "
                    "managed overlay",
                    Event.GroupName, Event.OverlayToUse)));
    return;
  }

  Group Made;
  Made.Name = Event.GroupName;
  for (const std::string& Member : Event.Members) {
    const UiElement* Element = Model.Find(Member);
    if (Element == nullptr || Element->Overlay != Event.OverlayToUse) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::UI_GROUP_MEMBER_INVALID,
          fmt::format("{} can't be grouped in {}, it isn't in {}", Member,
                      Event.GroupName, Event.OverlayToUse)));
      continue;
    }
    if (const Group* Inner = FindGroup(Member)) {
      Made.Depth = std::max(Made.Depth, Inner->Depth + 1);
    }
    Made.Members.push_back(Member);
  }

  UiElement Box;
  Box.Name = Event.GroupName;
  Box.Overlay = Event.OverlayToUse;
  Box.Material = UiStyle::Game().GroupColour(Made.Depth);
  Box.Bordered = true;
  Box.Layer = Event.Raise - (Made.Depth + 1);
  if (Model.AddElement(Box) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ILLEGAL_OVERLAY_COMMAND,
        fmt::format("the group {} can't be made, its name is taken",
                    Event.GroupName)));
    return;
  }
  // never pressed, but every element of an overlay is looked up as the
  // cursor moves
  OverlayInfos.try_emplace(
      Event.GroupName, std::make_unique<OverlayInfo>(
                           false, false, Event.OverlayToUse, Box.Material));
  Groups.push_back(std::move(Made));
  Redraw(Event.GroupName);
  RefitGroups(Event.OverlayToUse);
}

namespace {
// how long the caret is shown, then hidden, as it blinks
constexpr float kCaretBlinkSeconds = 0.53f;
// the caret's thickness, in viewport heights
constexpr float kCaretWidth = 0.002f;

bool CaretBlinkOn(float Blink) {
  return std::fmod(Blink, kCaretBlinkSeconds * 2.f) < kCaretBlinkSeconds;
}
}  // namespace

void OverlayController::AddTextEntry(OverlayAddTextEntryEvent Event) {
  PERF_ZONE("ui/AddTextEntry");
  if (Model.FindOverlay(Event.OverlayToUse) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the text entry {} specified overlay {} which is not a "
                    "managed overlay",
                    Event.BoxName, Event.OverlayToUse)));
    return;
  }
  for (const std::string* Name :
       {&Event.BoxName, &Event.TextName, &Event.CaretName}) {
    if (Model.Find(*Name) != nullptr || Event.Position.size() < 2) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::ILLEGAL_OVERLAY_COMMAND,
          fmt::format("the text entry {} can't be made: {} is taken, or it "
                      "has no position",
                      Event.BoxName, *Name)));
      return;
    }
  }

  const UiStyle& Style = UiStyle::Game();
  UiElement Box;
  Box.Name = Event.BoxName;
  Box.Overlay = Event.OverlayToUse;
  Box.Left = Event.Position[0];
  Box.Top = Event.Position[1];
  Box.Width = Event.Width;
  Box.Material = Style.TextEntryColour;
  Box.Bordered = true;
  UiElement Text;
  Text.Name = Event.TextName;
  Text.Kind = UiElementKind::Text;
  Text.Overlay = Event.OverlayToUse;
  Text.Parent = Event.BoxName;
  Text.CharHeight = Style.TextHeight;
  Text.Caption = Utf8AppendWithin(
      "", Event.DigitsOnly ? DigitsIn(Event.Text) : Event.Text,
      Event.MaxLength);
  Text.Clipped = true;
  // not in the box, whose border would move it off the text it follows
  UiElement Caret;
  Caret.Name = Event.CaretName;
  Caret.Overlay = Event.OverlayToUse;
  Caret.Material = Style.TextColour;
  Caret.Visible = false;
  for (const UiElement* Made : {&Box, &Text, &Caret}) {
    Model.AddElement(*Made);
    Redraw(Made->Name);
    // never pressed through, but every element of an overlay is looked up as
    // the cursor moves
    OverlayInfos.try_emplace(
        Made->Name, std::make_unique<OverlayInfo>(
                        false, false, Event.OverlayToUse, Made->Material));
  }
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;

  TextEntry Entry;
  Entry.Box = Event.BoxName;
  Entry.Text = Event.TextName;
  Entry.Caret = Event.CaretName;
  Entry.Overlay = Event.OverlayToUse;
  Entry.Width = Event.Width;
  Entry.MaxLength = Event.MaxLength;
  Entry.OnChange = std::move(Event.OnChange);
  Entry.OnSubmit = std::move(Event.OnSubmit);
  Entry.CallQueue = Event.CallQueue;
  Entry.DigitsOnly = Event.DigitsOnly;
  Entries.push_back(std::move(Entry));
  FitEntry(&Entries.back());
}

void OverlayController::FitEntry(TextEntry* Entry) {
  UiElement* Box = Model.Find(Entry->Box);
  UiElement* Text = Model.Find(Entry->Text);
  UiElement* Caret = Model.Find(Entry->Caret);
  if (Box == nullptr || Text == nullptr || Caret == nullptr) {
    return;
  }
  // a button's padding and its border's thickness, both in viewport heights
  const UiStyle& Style = UiStyle::Game();
  const float Ratio = Mirror.HeightToWidth(Model, Entry->Box);
  const float PadX = Style.ButtonPaddingX * Ratio;
  const float PadY = Style.ButtonPaddingY;
  const float CaretWidth = kCaretWidth * Ratio;
  const float Caption = Mirror.MeasureCaption(Model, Entry->Text);

  Box->Height = Text->CharHeight + (PadY * 2.f);
  Box->Width = Entry->Focused
                   ? std::max(Entry->Width, Caption + CaretWidth + PadX * 2.f)
                   : Entry->Width;
  Text->Left = PadX;
  Text->Top = PadY;
  Text->Width = std::max(Box->Width - PadX * 2.f, 0.f);
  Text->Height = Text->CharHeight;
  Caret->Left = Box->Left + PadX + Caption;
  Caret->Top = Box->Top + PadY;
  Caret->Width = CaretWidth;
  Caret->Height = Text->CharHeight;
  Caret->Visible = Entry->Focused && Box->Visible && CaretBlinkOn(Entry->Blink);
  Redraw(Entry->Box);
  Redraw(Entry->Text);
  Redraw(Entry->Caret);
  RefitGroups(Entry->Overlay);
}

void OverlayController::FocusEntryAt(const std::string& Overlay, float X,
                                     float Y, int Top) {
  for (TextEntry& Entry : Entries) {
    if (Entry.Overlay != Overlay) continue;
    // something drawn over the entry, a window it isn't in, takes the press
    const UiElement* Box = Model.Find(Entry.Box);
    const bool Hit = Box != nullptr && Top <= Box->Layer &&
                     Model.Contains(Entry.Box, X, Y);
    if (Hit != Entry.Focused) {
      Entry.Focused = Hit;
      Entry.Blink = 0.f;
      FitEntry(&Entry);
    }
  }
}

void OverlayController::FocusTextEntry(FocusTextEntryEvent Event) {
  const auto Found = std::find_if(
      Entries.begin(), Entries.end(),
      [&Event](const TextEntry& E) { return E.Box == Event.BoxName; });
  const UiElement* Box =
      Found == Entries.end() ? nullptr : Model.Find(Found->Box);
  if (Box == nullptr || !Box->Visible) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} can't be focused: it isn't a text entry on show",
                    Event.BoxName)));
    return;
  }
  for (TextEntry& Entry : Entries) {
    if (Entry.Overlay != Found->Overlay) continue;
    const bool Focus = &Entry == &*Found;
    if (Focus != Entry.Focused) {
      Entry.Focused = Focus;
      Entry.Blink = 0.f;
      FitEntry(&Entry);
    }
  }
}

void OverlayController::TypeText(TypedTextCommand Cmd) {
  const std::string Overlay = PlayerOverlayName(Cmd.ThreadId);
  for (TextEntry& Entry : Entries) {
    UiElement* Text = Model.Find(Entry.Text);
    if (!Entry.Focused || Entry.Overlay != Overlay || Text == nullptr) {
      continue;
    }
    const std::string Before = Text->Caption;
    switch (Cmd.Edit) {
      case TextEdit::Insert:
        Text->Caption = Utf8AppendWithin(
            Text->Caption, Entry.DigitsOnly ? DigitsIn(Cmd.Text) : Cmd.Text,
            Entry.MaxLength);
        break;
      case TextEdit::Erase:
        Utf8EraseLast(&Text->Caption);
        break;
      case TextEdit::Submit:
        Entry.Focused = false;
        break;
    }
    // the caret shows wherever it has just moved to
    Entry.Blink = 0.f;
    FitEntry(&Entry);
    if (Text->Caption != Before && Entry.OnChange && Entry.CallQueue) {
      Entry.OnChange(*Entry.CallQueue, Text->Caption);
    }
    if (Cmd.Edit == TextEdit::Submit && Entry.OnSubmit && Entry.CallQueue) {
      Entry.OnSubmit(*Entry.CallQueue, Text->Caption);
    }
    return;
  }
}

void OverlayController::AdvanceCaret(float Seconds) {
  ++FrameCount;
  for (TextEntry& Entry : Entries) {
    if (!Entry.Focused) continue;
    const bool WasOn = CaretBlinkOn(Entry.Blink);
    Entry.Blink = std::fmod(Entry.Blink + Seconds, kCaretBlinkSeconds * 2.f);
    UiElement* Caret = Model.Find(Entry.Caret);
    if (Caret != nullptr && CaretBlinkOn(Entry.Blink) != WasOn) {
      Caret->Visible = CaretBlinkOn(Entry.Blink);
      Redraw(Entry.Caret);
    }
  }
}

bool OverlayController::IsTyping() const {
  return std::any_of(Entries.begin(), Entries.end(),
                     [](const TextEntry& Entry) { return Entry.Focused; });
}

OverlayController::Group* OverlayController::FindGroup(
    const std::string& Name) {
  for (Group& Found : Groups) {
    if (Found.Name == Name) return &Found;
  }
  return nullptr;
}

namespace {
UiBox Union(const UiBox& A, const UiBox& B) {
  const float Left = std::min(A.Left, B.Left);
  const float Top = std::min(A.Top, B.Top);
  return {Left, Top,
          std::max(A.Left + A.Width, B.Left + B.Width) - Left,
          std::max(A.Top + A.Height, B.Top + B.Height) - Top};
}
}  // namespace

bool OverlayController::DrawnExtent(const std::string& Name, UiBox* Extent) {
  PERF_ZONE("ui/DrawnExtent");
  const UiElement* Element = Model.Find(Name);
  if (Element == nullptr || !Element->Visible) {
    return false;
  }
  UiBox Own = Model.DerivedBox(Name);
  if (Element->Kind == UiElementKind::Text) {
    // a caption can run past the width it was given, and is as tall as its
    // font whatever height it was given
    if (!Element->Clipped) {
      Own.Width =
          std::max(Own.Width, Mirror.MeasureCaption(Model, Name, false));
    }
    Own.Height = Element->CharHeight;
    if (Element->Centred) Own.Left -= Own.Width * 0.5f;
  }
  // a transparent panel draws nothing of its own, and an empty one (a button
  // not yet fitted) nothing at all
  bool Any = !Element->Transparent && Own.Width > 0.f && Own.Height > 0.f;
  *Extent = Own;
  for (const std::string& Child : Element->Children) {
    UiBox Inner;
    if (DrawnExtent(Child, &Inner)) {
      *Extent = Any ? Union(*Extent, Inner) : Inner;
      Any = true;
    }
  }
  return Any;
}

void OverlayController::RefitGroups(const std::string& Overlay) {
  if (!Batching) {
    RefitGroupsNow(Overlay);
  } else if (std::find(RefitsWanted.begin(), RefitsWanted.end(), Overlay) ==
             RefitsWanted.end()) {
    RefitsWanted.push_back(Overlay);
  }
}

void OverlayController::EndBatch() {
  Batching = false;
  // fitting moves boxes, never a font, so one layout serves every measure
  std::vector<std::string> Fitting = std::move(FitsWanted);
  FitsWanted.clear();
  Rml::Context* UpToDate = nullptr;
  for (const std::string& PanelName : Fitting) {
    const auto Fit = Fits.find(PanelName);
    const Rml::Element* Drawn = Mirror.Find(Model, PanelName);
    if (Fit == Fits.end() || Drawn == nullptr) continue;
    if (Drawn->GetContext() != UpToDate) {
      UpToDate = Drawn->GetContext();
      UpToDate->Update();
    }
    ApplyFit(Fit->second, false);
  }
  // every overlay at once covers any one of them
  std::vector<std::string> Wanted = std::move(RefitsWanted);
  RefitsWanted.clear();
  if (std::find(Wanted.begin(), Wanted.end(), "") != Wanted.end()) {
    RefitGroupsNow("");
    return;
  }
  for (const std::string& Overlay : Wanted) RefitGroupsNow(Overlay);
}

void OverlayController::RefitGroupsNow(const std::string& Overlay) {
  PERF_ZONE("ui/RefitGroups");
  const UiStyle& Style = UiStyle::Game();
  // captions are measured with their styles current, and one layout of the
  // context does for all of them: one each made a page of sliders crawl
  Rml::Context* UpToDate = nullptr;
  for (const Group& Fitted : Groups) {
    UiElement* Box = Model.Find(Fitted.Name);
    // a hidden group is fitted again when it is shown
    if (Box == nullptr || !Fitted.Shown ||
        (!Overlay.empty() && Box->Overlay != Overlay)) {
      continue;
    }
    const Rml::Element* Drawn = Mirror.Find(Model, Fitted.Name);
    if (Drawn != nullptr && Drawn->GetContext() != UpToDate) {
      UpToDate = Drawn->GetContext();
      UpToDate->Update();
    }
    UiBox Bounds;
    bool Any = false;
    for (const std::string& Member : Fitted.Members) {
      UiBox Extent;
      if (DrawnExtent(Member, &Extent)) {
        Bounds = Any ? Union(Bounds, Extent) : Extent;
        Any = true;
      }
    }
    const UiElement Was = *Box;
    Box->Visible = Any;
    Record("refit " + Fitted.Name + (Any ? "" : " (empty)"));
    if (Any) {
      // in viewport heights, as a button's padding is, so the gap is the
      // same few pixels each way whatever the viewport's shape
      const float PadX =
          Style.GroupPad() * Mirror.HeightToWidth(Model, Fitted.Name);
      // the same clear space above and below as either side
      const float PadY = Style.GroupPad();
      Box->Left = Bounds.Left - PadX;
      Box->Top = Bounds.Top - PadY;
      Box->Width = Bounds.Width + (PadX * 2.f);
      Box->Height = Bounds.Height + (PadY * 2.f);
    }
    if (*Box != Was) Redraw(Fitted.Name);
  }
}

void OverlayController::EditText(OverlayEditTextEvent Event) {
  PERF_ZONE("ui/EditText");
  if (Model.FindOverlay(Event.OverlayToFindIn) == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to edit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }

  // the text element must always exist regardless of how it was created
  UiElement* Text = Model.Find(Event.NameOfExisting);
  if (Text == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to edit {} failed since {} didnt contain it",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }

  if (Text->Kind != UiElementKind::Text) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} exists but is not a TextArea", Event.NameOfExisting)));
    return;
  }

  // text made by AddText has a panel of its own that moves with it
  const std::string PanelName = Event.NameOfExisting + "_Panel";
  UiElement* Panel = Model.Find(PanelName);
  const bool HasOwnPanel = Panel != nullptr;
  const UiElement TextWas = *Text;
  const UiElement PanelWas = HasOwnPanel ? *Panel : UiElement();

  if (Event.NewDimensions != std::vector<float>{-1.f, -1.f}) {
    Text->Width = Event.NewDimensions[0];
    Text->Height = Event.NewDimensions[1];
    if (HasOwnPanel) {
      Panel->Width = Text->Width;
      Panel->Height = Text->Height;
    }
  }
  if (Event.NewPosition != std::vector<float>{-1.f, -1.f}) {
    Text->Left = Event.NewPosition[0];
    Text->Top = Event.NewPosition[1];
    if (HasOwnPanel) {
      Panel->Left = Text->Left;
      Panel->Top = Text->Top;
    }
  }
  if (Event.NewText != "USE_OLD") {
    Text->Caption = Event.NewText;
  }
  if (Event.NewTextColour != "USE_OLD" &&
      (Event.NewTextColour.empty() || IsKnownMaterial(Event.NewTextColour))) {
    Text->TextColour = Event.NewTextColour;
  }
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
    if (HasOwnPanel) {
      SetMaterial(PanelName, Event.NewMaterialName);
    }
  }
  Record("text " + Event.NameOfExisting + " \"" + Text->Caption + "\"");
  // a page may write all it shows every tick, most of it as it already was
  if (*Text == TextWas && (!HasOwnPanel || *Panel == PanelWas)) return;
  Redraw(Event.NameOfExisting);
  if (HasOwnPanel) Redraw(PanelName);
  for (TextEntry& Entry : Entries) {
    if (Entry.Text == Event.NameOfExisting) FitEntry(&Entry);
  }
  RefitGroups(Event.OverlayToFindIn);
}

void OverlayController::ChangeOverlayVisibility(
    ChangeOverlayVisibilityEvent Event) {
  PERF_ZONE("ui/ChangeOverlayVisibility");
  if (Model.FindOverlay(Event.OverlayName) == nullptr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_NOT_FOUND));
  }

  UiElement* Element = Model.Find(Event.ObjectName);
  if (Element == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} cant be shown or hidden, it doesnt exist",
                    Event.ObjectName)));
    return;
  }

  Record((Event.Visibility ? "show " : "hide ") + Event.ObjectName);
  // a group told to show may not be showing, having no member that is
  const Group* Asked = FindGroup(Event.ObjectName);
  if ((Asked ? Asked->Shown : Element->Visible) == Event.Visibility) return;
  Element->Visible = Event.Visibility;
  // a hidden pie's label goes with it
  if (!Event.Visibility && FindPie(Event.ObjectName) != nullptr) {
    HideTooltip(Element->Overlay);
  }
  if (Group* Shown = FindGroup(Event.ObjectName)) {
    Shown->Shown = Event.Visibility;
  }
  Redraw(Event.ObjectName);
  // a hidden entry can't be typed into, and its caret goes with it
  for (TextEntry& Entry : Entries) {
    if (Entry.Box != Event.ObjectName) continue;
    if (!Event.Visibility) Entry.Focused = false;
    FitEntry(&Entry);
  }
  RefitGroups(Element->Overlay);
}

void OverlayController::OverlayHovered(const std::string& Name,
                                       OverlayInfo* Info) {
  if (!Info->HighlightOnInteraction) {
    return;
  }
  SetMaterial(Name, UiStyle::Game().HoverColour);
}
void OverlayController::OverlayReleased(const std::string& Name,
                                        OverlayInfo* Info) {
  if (!Info->HighlightOnInteraction) {
    return;
  }
  SetMaterial(Name, Info->BaseMaterial);
}
void OverlayController::OverlayPressed(const std::string& Name,
                                       OverlayInfo* Info, float MouseX,
                                       float MouseY) {
  if (Info->HighlightOnInteraction) {
    SetMaterial(Name, UiStyle::Game().PressedColour);
  }

  if (Info->PressCallBack != nullptr && Info->CallQueue != nullptr) {
    Info->PressCallBack(*Info->CallQueue, MouseX, MouseY);
  }
}
int OverlayController::TopLayerAt(const UiOverlay& Overlay, float X,
                                  float Y) {
  int Top = std::numeric_limits<int>::min();
  // a window covers what is under it, pressable or not
  if (const Window* Over = WindowAt(Overlay.Name, X, Y)) {
    Top = Model.Find(Over->Name)->Layer;
  }
  for (const std::string& Name : Overlay.Elements) {
    const OverlayInfo* Info = FindInfo(Name);
    if (Info != nullptr && Info->PressCallBack && Model.Contains(Name, X, Y)) {
      Top = std::max(Top, Model.Find(Name)->Layer);
    }
  }
  return Top;
}

void OverlayController::OverlayCursorCheck(CursorMovementEvent Event) {
  // only the overlay of the device being moved, rather than everything for
  // each device
  const UiOverlay* SpecificOverlay =
      Model.FindOverlay(PlayerOverlayName(Event.ThreadNumber));
  if (SpecificOverlay == nullptr) {
    return;
  }
  const float X = Event.RelativeXY[0];
  const float Y = Event.RelativeXY[1];
  const int Top = TopLayerAt(*SpecificOverlay, X, Y);
  PointAtPies(SpecificOverlay->Name, X, Y);

  for (const std::string& Name : SpecificOverlay->Elements) {
    OverlayInfo* Info = FindInfo(Name);
    if (Info == nullptr) {
      continue;
    }

    // a purely decorative element (a progress bar track) has no callback and
    // must not be recoloured by a cursor passing over it
    if (!Info->PressCallBack) {
      continue;
    }

    if (Model.Contains(Name, X, Y) && Model.Find(Name)->Layer == Top) {
      Info->Hovered = true;
      // pressing the overlay should always override hovering
      if (!Info->Pressed) {
        OverlayHovered(Name, Info);
      }
    } else {
      Info->Hovered = false;
      OverlayReleased(Name, Info);
    }
  }
}
void OverlayController::OverlayPressedCheck(PressActionCommand Cmd) {
  ActionContext Cntxt = Cmd.Context;

  const UiOverlay* SpecificOverlay =
      Model.FindOverlay(PlayerOverlayName(Cntxt.ThreadId));
  if (SpecificOverlay == nullptr) {
    return;
  }

  // a hold repeat (the button was already down, this carries its new
  // position) only serves what that press already holds: a grabbed element
  // or a dragged window. it never starts a new press, so pie, focus and the
  // element hit test below are skipped and one physical press fires a
  // callback exactly once
  if (Cmd.Repeat && !Grabbed.count(SpecificOverlay->Name) &&
      !Dragging.count(SpecificOverlay->Name)) {
    return;
  }

  // a held drag goes to what it grabbed, wherever the cursor is, until the
  // release or until what it grabbed is hidden
  const auto Grab = Grabbed.find(SpecificOverlay->Name);
  if (Grab != Grabbed.end()) {
    const std::string Held = Grab->second;
    const UiElement* Element = Model.Find(Held);
    OverlayInfo* Info = Element != nullptr ? FindInfo(Held) : nullptr;
    if (Cmd.Released || Info == nullptr || !Element->Visible) {
      Grabbed.erase(Grab);
      if (Info != nullptr) Info->Pressed = false;
    } else {
      OverlayPressed(Held, Info, Cntxt.MouseX, Cntxt.MouseY);
      return;
    }
  }

  if (DragWindow(SpecificOverlay->Name, Cmd)) return;

  // a repeat that survives this far holds nothing new: pie, focus and the
  // element states below were all settled on the press edge, and re-running
  // them would fire a callback again or unpress a button still held
  if (Cmd.Repeat) {
    return;
  }

  if (!Cmd.Released) {
    PressPie(SpecificOverlay->Name, Cntxt.MouseX, Cntxt.MouseY);
  }

  // a press on an entry focuses it, and one anywhere else, or on something
  // drawn over it, unfocuses it
  const int Top = TopLayerAt(*SpecificOverlay, Cntxt.MouseX, Cntxt.MouseY);
  if (!Cmd.Released) {
    FocusEntryAt(SpecificOverlay->Name, Cntxt.MouseX, Cntxt.MouseY, Top);
  }

  for (const std::string& Name : SpecificOverlay->Elements) {
    OverlayInfo* Info = FindInfo(Name);
    if (Info == nullptr) {
      continue;
    }

    // skip this element, never the rest of the overlay - an earlier
    // callbackless element used to abort the whole check and swallow presses
    // aimed at everything behind it
    if (!Info->PressCallBack) {
      continue;
    }

    if (Model.Contains(Name, Cntxt.MouseX, Cntxt.MouseY) &&
        Model.Find(Name)->Layer == Top && !Cmd.Released) {
      Info->Pressed = true;
      if (Info->Draggable) Grabbed[SpecificOverlay->Name] = Name;
      OverlayPressed(Name, Info, Cntxt.MouseX, Cntxt.MouseY);
    } else {
      Info->Pressed = false;
      if (Info->Hovered) {
        OverlayHovered(Name, Info);
      }
    }
  }
}

OverlayInfo* OverlayController::FindInfo(const std::string& Name) {
  const auto Found = OverlayInfos.find(Name);
  if (Found == OverlayInfos.end()) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_MISSING_INFO,
        fmt::format("no OverlayInfo found for {}", Name)));
    return nullptr;
  }
  return Found->second.get();
}

void OverlayController::RegisterOnPressCallBack(
    RegisterOnPressCallBackEvent Event) {
  OverlayInfo* Info = FindInfo(Event.ObjectName);
  if (Info == nullptr) {
    return;
  }

  Info->PressCallBack = Event.Callback;
  Info->CallQueue = Event.CallQueue;
  Info->HighlightOnInteraction = Event.Highlight;
  Info->Draggable = Event.Drag;
}
