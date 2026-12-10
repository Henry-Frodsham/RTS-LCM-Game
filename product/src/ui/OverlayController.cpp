// Copyright (c) 2025 Henry Frodsham
#include "ui/OverlayController.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderColours.h"
#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

OverlayController::OverlayController(OverlayMirror::ContextFinder Contexts)
    : Mirror(std::move(Contexts)) {}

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
  if (Element == nullptr || !IsKnownMaterial(Material)) {
    return;
  }
  Element->Material = Material;
  Redraw(Name);
}

void OverlayController::EnsureOverlay(const std::string& Name,
                                      ViewPortController* Viewport) {
  if (Model.FindOverlay(Name) != nullptr) {
    return;
  }
  Model.AddOverlay(Name, Viewport);
  Model.FindOverlay(Name)->Visible = true;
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

void OverlayController::PlaceElement(const std::string& Name, float Left,
                                     float Top, float Width, float Height) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Left = Left;
    Element->Top = Top;
    Element->Width = Width;
    Element->Height = Height;
    Redraw(Name);
  }
}

void OverlayController::SetVisible(const std::string& Name, bool Visible) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Visible = Visible;
    Redraw(Name);
  }
}

// an overlay belongs to the viewport its device controls, and is drawn over
// that one only. one made for no device, or for a device with no viewport, is
// drawn over every viewport once something is put in it
void OverlayController::CreateOverlay(CreateOverlayEvent Event) {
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
      RefitGroups(Event.OverlayName);
    }
  }
}

// add a 2d mesh to the scene, to a preexisting overlay
void OverlayController::AddBox(OverlayAddBoxEvent Event) {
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
  Model.AddElement(Box);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;
  Redraw(Box.Name);
}

// add text to scene, standalone by default. attached to a transparent panel
void OverlayController::AddText(OverlayAddTextEvent Event) {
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
  }
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
  }
  Redraw(Event.NameOfExisting);
  RefitGroups(Event.OverlayToFindIn);
}

void OverlayController::FitPanelToText(OverlayFitPanelToTextEvent Event) {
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

  ApplyFit(Event);
  RefitGroups(Event.OverlayToFindIn);
  Fits.insert_or_assign(Event.PanelName, std::move(Event));
}

void OverlayController::ApplyFit(const OverlayFitPanelToTextEvent& Fit) {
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
  const float PanelWidth =
      Mirror.MeasureCaption(Model, Fit.TextName) + (PadX * 2.f);
  const float PanelHeight = Text->CharHeight + (PadY * 2.f);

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
  Redraw(Fit.PanelName);
  Redraw(Fit.TextName);
}

void OverlayController::RefitContext(Rml::Context* Context) {
  for (const auto& [PanelName, Fit] : Fits) {
    const Rml::Element* Drawn = Mirror.Find(Model, PanelName);
    if (Drawn != nullptr && Drawn->GetContext() == Context) {
      ApplyFit(Fit);
    }
  }
  RefitGroups("");
}

void OverlayController::GroupElements(OverlayGroupEvent Event) {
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
  Box.Layer = -(Made.Depth + 1);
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
  const UiElement* Element = Model.Find(Name);
  if (Element == nullptr || !Element->Visible) {
    return false;
  }
  UiBox Own = Model.DerivedBox(Name);
  if (Element->Kind == UiElementKind::Text) {
    // a caption can run past the width it was given, and is as tall as its
    // font whatever height it was given
    Own.Width =
        std::max(Own.Width, Mirror.MeasureCaption(Model, Name, false));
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
    Box->Visible = Any;
    if (Any) {
      // in viewport heights, as a button's padding is, so the gap is the
      // same few pixels each way whatever the viewport's shape
      const float PadX = 2.f * Style.ButtonPaddingX *
                         Mirror.HeightToWidth(Model, Fitted.Name);
      // the same clear space above and below as either side
      const float PadY = 2.f * Style.ButtonPaddingX;
      Box->Left = Bounds.Left - PadX;
      Box->Top = Bounds.Top - PadY;
      Box->Width = Bounds.Width + (PadX * 2.f);
      Box->Height = Bounds.Height + (PadY * 2.f);
    }
    Redraw(Fitted.Name);
  }
}

void OverlayController::EditText(OverlayEditTextEvent Event) {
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
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
    if (HasOwnPanel) {
      SetMaterial(PanelName, Event.NewMaterialName);
    }
  }
  Redraw(Event.NameOfExisting);
  if (HasOwnPanel) Redraw(PanelName);
  RefitGroups(Event.OverlayToFindIn);
}

void OverlayController::ChangeOverlayVisibility(
    ChangeOverlayVisibilityEvent Event) {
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

  Element->Visible = Event.Visibility;
  if (Group* Shown = FindGroup(Event.ObjectName)) {
    Shown->Shown = Event.Visibility;
  }
  Redraw(Event.ObjectName);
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
void OverlayController::OverlayCursorCheck(CursorMovementEvent Event) {
  // only the overlay of the device being moved, rather than everything for
  // each device
  const UiOverlay* SpecificOverlay =
      Model.FindOverlay("UI_Overlay_" + std::to_string(Event.ThreadNumber));
  if (SpecificOverlay == nullptr) {
    return;
  }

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

    if (Model.Contains(Name, Event.RelativeXY[0], Event.RelativeXY[1])) {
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
      Model.FindOverlay("UI_Overlay_" + std::to_string(Cntxt.ThreadId));
  if (SpecificOverlay == nullptr) {
    return;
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

    if (Model.Contains(Name, Cntxt.MouseX, Cntxt.MouseY) && !Cmd.Released) {
      Info->Pressed = true;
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
}
