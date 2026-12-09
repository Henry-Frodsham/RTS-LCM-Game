// Copyright (c) 2025 Henry Frodsham
#include "OverlayController.h"

#include <string>
#include <vector>

#include "RenderColours.h"
#include "RenderSystem.h"

OverlayController::OverlayController() : OverlayErrorReporter() {
  InitFont();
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
  if (Element == nullptr || !IsKnownMaterial(Material)) {
    return;
  }
  Element->Material = Material;
}

void OverlayController::SetMeasuringViewport(int Width, int Height) {
  MeasureWidth = Width;
  MeasureHeight = Height;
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
  return Model.AddElement(Panel) != nullptr;
}

void OverlayController::PlaceElement(const std::string& Name, float Left,
                                     float Top, float Width, float Height) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Left = Left;
    Element->Top = Top;
    Element->Width = Width;
    Element->Height = Height;
  }
}

void OverlayController::SetVisible(const std::string& Name, bool Visible) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Visible = Visible;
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
    if (Existing->Viewport == nullptr) {
      Existing->Viewport = Viewport;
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
  OverlayInfo* Info =
      new OverlayInfo(false, false, Event.OverlayToUse, Event.MaterialName);

  OverlayInfos.emplace(Event.Name, Info);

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
  Model.AddElement(Box);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;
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

  OverlayInfo* Info = new OverlayInfo(false, false, Event.OverlayToUse);
  OverlayInfos.emplace(Event.Name, Info);

  // the material is checked, as it always was, though the text is drawn in
  // the font's colour whatever it names
  if (!IsKnownMaterial(Event.MaterialName)) {
    return;
  }

  OverlayInfo* PanelInfo = new OverlayInfo(false, false, Event.OverlayToUse);
  OverlayInfos.emplace(Event.Name + "_Panel", PanelInfo);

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
  // no material: text is drawn white whatever the event asked for
  Text.Caption = Event.Text;
  Model.AddElement(Panel);
  Model.AddElement(Text);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;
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
  OverlayInfo* ParentInfo = nullptr;
  try {
    ParentInfo = OverlayInfos.at(Event.PanelName);
  } catch (std::exception& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_MISSING_INFO,
        fmt::format("no OverlayInfo found for parent panel {}",
                    Event.PanelName)));
    return;
  }

  // the material is never applied to text in a panel, it is drawn white
  UiElement Text;
  Text.Name = Event.TextName;
  Text.Kind = UiElementKind::Text;
  Text.Overlay = Parent->Overlay;
  Text.Parent = Event.PanelName;
  Text.Left = Event.Position[0];
  Text.Top = Event.Position[1];
  Text.Width = Event.Dimensions[0];
  Text.Height = Event.Dimensions[1];
  Text.Caption = Event.Text;
  Model.AddElement(Text);

  OverlayInfo* Info = new OverlayInfo(false, false, ParentInfo->OwnedByOverlay);
  OverlayInfos.emplace(Event.TextName, Info);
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
  OverlayInfo* ParentInfo = nullptr;
  try {
    ParentInfo = OverlayInfos.at(Event.PanelName);
  } catch (std::exception& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_MISSING_INFO,
        fmt::format("no OverlayInfo found for parent panel {}",
                    Event.PanelName)));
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

  OverlayInfo* Info = new OverlayInfo(false, false, ParentInfo->OwnedByOverlay);
  OverlayInfos.emplace(Event.BoxName, Info);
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
}

// the caption laid out in the same relative space as the panel holding it,
// against the viewport the overlays were last drawn on
float OverlayController::MeasureCaptionWidth(const UiElement& Text) const {
  // before the first frame is drawn there is no viewport to measure against
  if (!Font.IsLoaded() || MeasureWidth <= 0 || MeasureHeight <= 0) {
    return 0.f;
  }
  return Font.MeasureWidth(Text.Caption, Text.CharHeight,
                           static_cast<float>(MeasureWidth) /
                               static_cast<float>(MeasureHeight));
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

  const float PanelWidth =
      MeasureCaptionWidth(*Text) + (Event.Padding[0] * 2.f);
  const float PanelHeight = Text->CharHeight + (Event.Padding[1] * 2.f);

  Panel->Width = PanelWidth;
  Panel->Height = PanelHeight;
  Panel->Left = Event.Centre[0] - (PanelWidth * 0.5f);
  Panel->Top = Event.Centre[1] - (PanelHeight * 0.5f);

  // a child is offset from its parent's corner rather than scaled by its box,
  // and centred text grows either side of its own position, so half the
  // panel width puts the caption in the middle of it
  Text->Centred = true;
  Text->Left = PanelWidth * 0.5f;
  Text->Top = Event.Padding[1];
  Text->Width = PanelWidth;
  Text->Height = PanelHeight;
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
}

void OverlayController::InitFont() {
  std::string Why;
  if (!Font.Load(UiFont::DefaultPath(), &Why)) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::ELEMENT_NOT_FOUND, Why));
  }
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
}

void OverlayController::OverlayHovered(const std::string& Name,
                                       OverlayInfo* Info) {
  if (!Info->HighlightOnInteraction) {
    return;
  }
  SetMaterial(Name, "BLUE");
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
    SetMaterial(Name, "PURPLE");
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
    OverlayInfo* Info = nullptr;
    try {
      Info = OverlayInfos.at(Name);
    } catch (std::exception e) {
      OverlayErrorReporter.Report(
          ErrorDetail::CreateError(ErrorCode::OVERLAY_MISSING_INFO));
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
    OverlayInfo* Info = nullptr;
    try {
      Info = OverlayInfos.at(Name);
    } catch (std::exception e) {
      OverlayErrorReporter.Report(
          ErrorDetail::CreateError(ErrorCode::OVERLAY_MISSING_INFO));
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

void OverlayController::RegisterOnPressCallBack(
    RegisterOnPressCallBackEvent Event) {
  OverlayInfo* Info = nullptr;
  try {
    Info = OverlayInfos.at(Event.ObjectName);
  } catch (std::exception e) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_MISSING_INFO));
    return;
  }

  Info->PressCallBack = Event.Callback;
  Info->CallQueue = Event.CallQueue;
  Info->HighlightOnInteraction = Event.Highlight;
}
