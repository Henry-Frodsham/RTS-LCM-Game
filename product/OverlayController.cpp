// Copyright (c) 2025 Henry Frodsham
#include "OverlayController.h"

#include <string>
#include <vector>

#include "RenderSystem.h"

OverlayController::OverlayController() : OverlayErrorReporter() {
  OverlayMngr = Ogre::OverlayManager::getSingletonPtr();
  InitFont();
}

Ogre::OverlayElement* OverlayController::OgreElement(
    const std::string& Name) const {
  if (!OverlayMngr || !OverlayMngr->hasOverlayElement(Name)) {
    return nullptr;
  }
  return OverlayMngr->getOverlayElement(Name);
}

void OverlayController::SetMaterial(const std::string& Name,
                                    const std::string& Material) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Material = Material;
  }
  if (Ogre::OverlayElement* Mirror = OgreElement(Name)) {
    try {
      Mirror->setMaterialName(Material, "Overlay");
    } catch (const std::exception&) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::MATERIAL_NOT_FOUND,
          fmt::format("material {} not found in resource group \"Overlay\"",
                      Material)));
    }
  }
}

Ogre::Overlay* OverlayController::EnsureOverlay(const std::string& Name,
                                               ViewPortController* Viewport) {
  auto Existing = ManagedOverlays.find(Name);
  if (Existing != ManagedOverlays.end()) {
    return Existing->second;
  }
  Ogre::Overlay* Made = OverlayMngr->getByName(Name);
  if (Made == nullptr) {
    Made = OverlayMngr->create(Name);
  }
  ManagedOverlays.emplace(Name, Made);
  // shown over its own viewport, by ViewPortUpdateListener once it has been
  // told which that is
  Model.AddOverlay(Name, Viewport);
  Model.FindOverlay(Name)->Visible = true;
  return Made;
}

bool OverlayController::AddPanel(const UiElement& Panel) {
  if (Panel.Kind != UiElementKind::Panel || OgreElement(Panel.Name) ||
      !ManagedOverlays.contains(Panel.Overlay)) {
    return false;
  }
  Ogre::OverlayContainer* Parent = nullptr;
  if (!Panel.Parent.empty()) {
    Parent = dynamic_cast<Ogre::OverlayContainer*>(OgreElement(Panel.Parent));
    if (Parent == nullptr) {
      return false;
    }
  }
  if (Model.AddElement(Panel) == nullptr) {
    return false;
  }

  Ogre::OverlayContainer* Mirror = static_cast<Ogre::OverlayContainer*>(
      OverlayMngr->createOverlayElement("Panel", Panel.Name));
  Mirror->setMetricsMode(Ogre::GMM_RELATIVE);
  Mirror->setPosition(Panel.Left, Panel.Top);
  Mirror->setDimensions(Panel.Width, Panel.Height);
  if (!Panel.Material.empty()) {
    try {
      Mirror->setMaterialName(Panel.Material, "Overlay");
    } catch (const std::exception&) {
      OverlayErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::MATERIAL_NOT_FOUND,
          fmt::format("material {} not found in resource group \"Overlay\"",
                      Panel.Material)));
    }
  }
  if (!Panel.Visible) {
    Mirror->hide();
  }
  if (Parent != nullptr) {
    Parent->addChild(Mirror);
  } else {
    ManagedOverlays.at(Panel.Overlay)->add2D(Mirror);
  }
  return true;
}

void OverlayController::PlaceElement(const std::string& Name, float Left,
                                     float Top, float Width, float Height) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Left = Left;
    Element->Top = Top;
    Element->Width = Width;
    Element->Height = Height;
  }
  if (Ogre::OverlayElement* Mirror = OgreElement(Name)) {
    Mirror->setPosition(Left, Top);
    Mirror->setDimensions(Width, Height);
  }
}

void OverlayController::SetVisible(const std::string& Name, bool Visible) {
  if (UiElement* Element = Model.Find(Name)) {
    Element->Visible = Visible;
  }
  if (Ogre::OverlayElement* Mirror = OgreElement(Name)) {
    Mirror->setVisible(Visible);
  }
}

// create an ogre::overlay, link to scenemanager and viewport
// register as a managed overlay
void OverlayController::CreateOverlay(CreateOverlayEvent Event) {
  if (OverlayMngr->getByName(Event.OverlayName) == nullptr) {
    ManagedOverlays.emplace(Event.OverlayName,
                            OverlayMngr->create(Event.OverlayName));
  }

  RenderSystem& Render = RenderSystem::GetInstance();
  ViewPortController* Viewport = Event.InstanceViewPort;
  if (Viewport == nullptr && Event.InstanceDevice != nullptr) {
    Viewport = Render.FindViewPortFromDevice(Event.InstanceDevice);
  }
  Model.AddOverlay(Event.OverlayName, Viewport);

  if (Event.InstanceDevice != nullptr) {
    Render.RenderQueue->Enqueue(RegisterOverlayToViewPortEvent(
        ManagedOverlays.at(Event.OverlayName),
        Render.FindViewPortFromDevice(Event.InstanceDevice)));
  }
}

// add a 2d mesh to the scene, to a preexisting overlay
void OverlayController::AddBox(OverlayAddBoxEvent Event) {
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }
  Ogre::Overlay* OverlayUsed = nullptr;
  try {
    OverlayUsed = ManagedOverlays.at(Event.OverlayToUse);
  } catch (const std::out_of_range& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the overlay {} is not a managed overlay",
                    Event.OverlayToUse)));
    return;
  }
  OverlayInfo* Info =
      new OverlayInfo(false, false, Event.OverlayToUse, Event.MaterialName);

  OverlayInfos.emplace(Event.Name, Info);
  Ogre::OverlayContainer* Panel = static_cast<Ogre::OverlayContainer*>(
      OverlayMngr->createOverlayElement("Panel", Event.Name));

  // GMM_RELATIVE coordinates are already parametrics of the viewport the
  // overlay is attached to, so they must be used verbatim. scaling them by
  // window/viewport doubled every element's x in split screen and made the
  // drawn box drift away from the caller's own coordinates
  Panel->setMetricsMode(Ogre::GMM_RELATIVE);
  Panel->setPosition(Event.Position[0], Event.Position[1]);
  Panel->setDimensions(Event.Dimensions[0], Event.Dimensions[1]);
  try {
    Panel->setMaterialName(Event.MaterialName, "Overlay");
  } catch (const std::exception& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::MATERIAL_NOT_FOUND,
        fmt::format("material {} not found in resource group \"Overlay\"",
                    Event.MaterialName)));
    // dont add an incomplete overlay container
    return;
  }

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

  OverlayUsed->add2D(Panel);
  OverlayUsed->show();
}

// add text to scene, standalone by default. attached to a transparent panel
void OverlayController::AddText(OverlayAddTextEvent Event) {
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }
  Ogre::Overlay* OverlayUsed = nullptr;
  try {
    OverlayUsed = ManagedOverlays.at(Event.OverlayToUse);
  } catch (const std::out_of_range& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the overlay {} is not a managed overlay",
                    Event.OverlayToUse)));
    return;
  }

  OverlayInfo* Info = new OverlayInfo(false, false, Event.OverlayToUse);
  OverlayInfos.emplace(Event.Name, Info);

  Ogre::TextAreaOverlayElement* TextArea =
      static_cast<Ogre::TextAreaOverlayElement*>(
          OverlayMngr->createOverlayElement("TextArea", Event.Name));

  TextArea->setMetricsMode(Ogre::GMM_RELATIVE);
  TextArea->setPosition(Event.Position[0], Event.Position[1]);
  TextArea->setDimensions(Event.Dimensions[0], Event.Dimensions[1]);
  TextArea->setCaption(Event.Text);
  TextArea->setCharHeight(0.025f);
  TextArea->setColour(Ogre::ColourValue(1.0f, 1.0f, 1.0f, 1.0f));

  try {
    TextArea->setMaterialName(Event.MaterialName, "Overlay");
  } catch (const std::exception& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::MATERIAL_NOT_FOUND,
        fmt::format("material {} not found in resource group \"Overlay\"",
                    Event.MaterialName)));
    return;
  }

  TextArea->setFontName("OverlayFont");

  // text for overlays in ogre3d needs to be attached to a panel
  // id rather have freestanding text so ill just make the panel transparent
  Ogre::OverlayContainer* TextPanel = static_cast<Ogre::OverlayContainer*>(
      OverlayMngr->createOverlayElement("Panel", Event.Name + "_Panel"));
  TextPanel->setMetricsMode(Ogre::GMM_RELATIVE);
  TextPanel->setPosition(Event.Position[0], Event.Position[1]);
  TextPanel->setDimensions(Event.Dimensions[0], Event.Dimensions[1]);
  TextPanel->setParameter("transparent", "true");
  TextPanel->addChild(TextArea);
  OverlayInfo* PanelInfo = new OverlayInfo(false, false, Event.OverlayToUse);
  OverlayInfos.emplace(Event.Name + "_Panel", PanelInfo);

  // the text sits in its panel at its own position, so it is drawn at twice
  // that from the viewport's corner. kept as it was drawn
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
  // no material: setting the font above replaced it with the font's own, so
  // the text is drawn white whatever the event asked for
  Text.Caption = Event.Text;
  Model.AddElement(Panel);
  Model.AddElement(Text);
  Model.FindOverlay(Event.OverlayToUse)->Visible = true;

  OverlayUsed->add2D(TextPanel);
  OverlayUsed->show();
}
void OverlayController::AddTextToPanel(OverlayAddTextToPanelEvent Event) {
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }

  Ogre::OverlayElement* Found = OgreElement(Event.PanelName);
  const UiElement* Parent = Model.Find(Event.PanelName);
  if (Found == nullptr || Parent == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("panel {} not found for text attachment",
                    Event.PanelName)));
    return;
  }

  Ogre::OverlayContainer* Panel = dynamic_cast<Ogre::OverlayContainer*>(Found);
  if (!Panel || Parent->Kind != UiElementKind::Panel) {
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

  Ogre::TextAreaOverlayElement* TextArea =
      static_cast<Ogre::TextAreaOverlayElement*>(
          OverlayMngr->createOverlayElement("TextArea", Event.TextName));

  TextArea->setMetricsMode(Ogre::GMM_RELATIVE);
  TextArea->setPosition(Event.Position[0], Event.Position[1]);
  TextArea->setDimensions(Event.Dimensions[0], Event.Dimensions[1]);
  TextArea->setCaption(Event.Text);
  TextArea->setCharHeight(0.025f);
  TextArea->setColour(Ogre::ColourValue(1.0f, 1.0f, 1.0f, 1.0f));
  TextArea->setFontName("OverlayFont");
  Panel->addChild(TextArea);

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
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }

  Ogre::OverlayElement* Found = OgreElement(Event.PanelName);
  const UiElement* Parent = Model.Find(Event.PanelName);
  if (Found == nullptr || Parent == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("panel {} not found for box attachment", Event.PanelName)));
    return;
  }

  Ogre::OverlayContainer* Panel = dynamic_cast<Ogre::OverlayContainer*>(Found);
  if (!Panel || Parent->Kind != UiElementKind::Panel) {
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

  Ogre::OverlayContainer* ChildBox = static_cast<Ogre::OverlayContainer*>(
      OverlayMngr->createOverlayElement("Panel", Event.BoxName));

  ChildBox->setMetricsMode(Ogre::GMM_RELATIVE);
  ChildBox->setPosition(Event.Position[0], Event.Position[1]);
  ChildBox->setDimensions(Event.Dimensions[0], Event.Dimensions[1]);

  try {
    ChildBox->setMaterialName(Event.MaterialName, "Overlay");
  } catch (const std::exception& e) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::MATERIAL_NOT_FOUND,
        fmt::format("material {} not found in resource group \"Overlay\"",
                    Event.MaterialName)));
    return;
  }

  Panel->addChild(ChildBox);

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
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }
  if (!ManagedOverlays.contains(Event.OverlayToFindIn)) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to edit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }
  UiElement* Element = Model.Find(Event.NameOfExisting);
  Ogre::OverlayElement* Mirror = OgreElement(Event.NameOfExisting);
  if (Element == nullptr || Mirror == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to edit {} failed since {} didnt contain it",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }
  // see AddBox - GMM_RELATIVE values are viewport parametrics, never scaled
  Mirror->setMetricsMode(Ogre::GMM_RELATIVE);
  if (Event.NewDimensions != std::vector<float>{-1.f, -1.f}) {
    Element->Width = Event.NewDimensions[0];
    Element->Height = Event.NewDimensions[1];
    Mirror->setDimensions(Element->Width, Element->Height);
  }
  if (Event.NewPosition != std::vector<float>{-1.f, -1.f}) {
    Element->Left = Event.NewPosition[0];
    Element->Top = Event.NewPosition[1];
    Mirror->setPosition(Element->Left, Element->Top);
  }
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
  }
}

// the caption laid out in the same relative space as the panel holding it,
// against the viewport the overlays were last drawn on
float OverlayController::MeasureCaptionWidth(const UiElement& Text) const {
  const int ViewPortWidth = OverlayMngr->getViewportWidth();
  const int ViewPortHeight = OverlayMngr->getViewportHeight();

  // before the first frame is drawn there is no viewport to measure against
  if (!Font.IsLoaded() || ViewPortWidth <= 0 || ViewPortHeight <= 0) {
    return 0.f;
  }
  return Font.MeasureWidth(Text.Caption, Text.CharHeight,
                           static_cast<float>(ViewPortWidth) /
                               static_cast<float>(ViewPortHeight));
}

void OverlayController::FitPanelToText(OverlayFitPanelToTextEvent Event) {
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }

  if (!ManagedOverlays.contains(Event.OverlayToFindIn)) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to fit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.PanelName, Event.OverlayToFindIn)));
    return;
  }

  UiElement* Panel = Model.Find(Event.PanelName);
  UiElement* Text = Model.Find(Event.TextName);
  Ogre::OverlayElement* PanelMirror = OgreElement(Event.PanelName);
  Ogre::OverlayElement* TextMirror = OgreElement(Event.TextName);
  if (Panel == nullptr || Text == nullptr || PanelMirror == nullptr ||
      TextMirror == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to fit {} to {} failed since {} didnt "
                    "contain both",
                    Event.PanelName, Event.TextName, Event.OverlayToFindIn)));
    return;
  }

  Ogre::TextAreaOverlayElement* TextArea =
      dynamic_cast<Ogre::TextAreaOverlayElement*>(TextMirror);
  if (!TextArea || Text->Kind != UiElementKind::Text) {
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

  // see AddBox - GMM_RELATIVE values are viewport parametrics, never scaled.
  // setting the metrics mode of the TextArea as well would throw away the
  // character height it was created with, so only the panel is touched
  PanelMirror->setMetricsMode(Ogre::GMM_RELATIVE);
  PanelMirror->setDimensions(Panel->Width, Panel->Height);
  PanelMirror->setPosition(Panel->Left, Panel->Top);
  TextArea->setAlignment(Ogre::TextAreaOverlayElement::Center);
  TextArea->setPosition(Text->Left, Text->Top);
  TextArea->setDimensions(Text->Width, Text->Height);
}

void OverlayController::EditText(OverlayEditTextEvent Event) {
  if (!OverlayMngr) {
    OverlayErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::OVERLAY_UNITIALISED));
    return;
  }
  if (!ManagedOverlays.contains(Event.OverlayToFindIn)) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::OVERLAY_NOT_FOUND,
        fmt::format("the request to edit {} specified overlay {} which is not "
                    "a managed overlay",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }

  // the text element must always exist regardless of how it was created
  UiElement* Text = Model.Find(Event.NameOfExisting);
  Ogre::OverlayElement* FoundText = OgreElement(Event.NameOfExisting);
  if (Text == nullptr || FoundText == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("the request to edit {} failed since {} didnt contain it",
                    Event.NameOfExisting, Event.OverlayToFindIn)));
    return;
  }

  Ogre::TextAreaOverlayElement* TextArea =
      dynamic_cast<Ogre::TextAreaOverlayElement*>(FoundText);
  if (!TextArea || Text->Kind != UiElementKind::Text) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} exists but is not a TextArea", Event.NameOfExisting)));
    return;
  }

  // text made by AddText has a panel of its own that moves with it
  const std::string PanelName = Event.NameOfExisting + "_Panel";
  UiElement* Panel = Model.Find(PanelName);
  Ogre::OverlayElement* FoundPanel = OgreElement(PanelName);
  const bool HasOwnPanel = Panel != nullptr && FoundPanel != nullptr;

  if (Event.NewDimensions != std::vector<float>{-1.f, -1.f}) {
    Text->Width = Event.NewDimensions[0];
    Text->Height = Event.NewDimensions[1];
    TextArea->setDimensions(Text->Width, Text->Height);
    if (HasOwnPanel) {
      Panel->Width = Text->Width;
      Panel->Height = Text->Height;
      FoundPanel->setDimensions(Panel->Width, Panel->Height);
    }
  }
  if (Event.NewPosition != std::vector<float>{-1.f, -1.f}) {
    Text->Left = Event.NewPosition[0];
    Text->Top = Event.NewPosition[1];
    TextArea->setPosition(Text->Left, Text->Top);
    if (HasOwnPanel) {
      Panel->Left = Text->Left;
      Panel->Top = Text->Top;
      FoundPanel->setPosition(Panel->Left, Panel->Top);
    }
  }
  if (Event.NewText != "USE_OLD") {
    Text->Caption = Event.NewText;
    TextArea->setCaption(Event.NewText);
  }
  if (Event.NewMaterialName != "USE_OLD") {
    SetMaterial(Event.NameOfExisting, Event.NewMaterialName);
    if (HasOwnPanel) {
      SetMaterial(PanelName, Event.NewMaterialName);
    }
  }
}

void OverlayController::InitFont() {
  Ogre::FontManager* fontMgr = Ogre::FontManager::getSingletonPtr();
  Ogre::ResourcePtr customFont = fontMgr->create("OverlayFont", "Font");
  customFont->setParameter("type", "truetype");
  customFont->setParameter("source", "verdana.ttf");
  customFont->setParameter("size", std::to_string(UiFont::kSize));
  customFont->setParameter("resolution", std::to_string(UiFont::kResolution));
  customFont->load();

  // the same face, for measuring captions without Ogre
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
  Ogre::OverlayElement* Mirror = OgreElement(Event.ObjectName);
  if (Element == nullptr || Mirror == nullptr) {
    OverlayErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::ELEMENT_NOT_FOUND,
        fmt::format("{} cant be shown or hidden, it doesnt exist",
                    Event.ObjectName)));
    return;
  }

  Element->Visible = Event.Visibility;
  Mirror->setVisible(Event.Visibility);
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
