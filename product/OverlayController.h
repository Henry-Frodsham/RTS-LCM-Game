// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>
#include <OGRE/OgrePrerequisites.h>
#include <OGRE/Overlay/OgreFontManager.h>
#include <OGRE/Overlay/OgreOverlay.h>
#include <OGRE/Overlay/OgreOverlayManager.h>
#include <OGRE/Overlay/OgrePanelOverlayElement.h>
#include <OGRE/Overlay/OgreTextAreaOverlayElement.h>
#include <fmt/core.h>

#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <string>

#include "ActionCommand.h"
#include "ErrorReporter.h"
#include "OverlayEvent.h"
#include "OverlayInfo.h"
#include "OverlayModel.h"
#include "SharedInputEvent.h"
#include "UiFont.h"

// owned by RenderSystem exclusively
// exclusively handles Overlay item creation and management
//
// the UI is kept as plain data in an OverlayModel: every handler changes the
// model, and the hit tests and caption fitting work on it. the model is then
// mirrored into Ogre's overlays, which draw it. overlays are made at startup
// and never deleted, just hidden
class OverlayController {
 private:
  std::unordered_map<std::string, Ogre::Overlay*> ManagedOverlays;
  std::unordered_map<std::string, OverlayInfo*> OverlayInfos;
  ErrorReporter OverlayErrorReporter;

  Ogre::OverlayManager* OverlayMngr;

  OverlayModel Model;
  UiFont Font;

  // how wide an element's caption is, from the model's font. 0 before
  // there is a viewport to measure against
  float MeasureCaptionWidth(const UiElement& Text) const;

  // the Ogre element mirroring a model element, or null
  Ogre::OverlayElement* OgreElement(const std::string& Name) const;


 public:
  // handlers for OverlayEvents on the renderQueue

  OverlayController();

  void AddBox(OverlayAddBoxEvent Event);

  void AddText(OverlayAddTextEvent Event);
  void AddTextToPanel(OverlayAddTextToPanelEvent Event);
  void AddBoxToPanel(OverlayAddBoxToPanelEvent Event);
  void EditPanel(OverlayEditPanelEvent Event);
  void FitPanelToText(OverlayFitPanelToTextEvent Event);

  void EditText(OverlayEditTextEvent Event);

  void CreateOverlay(CreateOverlayEvent Event);

  void ChangeOverlayVisibility(ChangeOverlayVisibilityEvent Event);

  void OverlayCursorCheck(CursorMovementEvent Event);
  void OverlayPressedCheck(PressActionCommand Cmd);
  void RegisterOnPressCallBack(RegisterOnPressCallBackEvent Event);
  void OverlayHovered(const std::string& Name, OverlayInfo* Info);
  void OverlayPressed(const std::string& Name, OverlayInfo* Info, float MouseX,
                      float MouseY);
  void OverlayReleased(const std::string& Name, OverlayInfo* Info);

  void InitFont();

  // for the render thread's own screen space pieces, the health bars, which
  // are laid out every frame rather than built from events. none of them get
  // an OverlayInfo, so nothing is ever pressed through them

  // the overlay drawn over Viewport, made the first time it is asked for
  Ogre::Overlay* EnsureOverlay(const std::string& Name,
                               ViewPortController* Viewport);
  // adds a panel, in its overlay or in its parent panel, to the model and to
  // Ogre. false, with nothing added, if the model refuses it
  bool AddPanel(const UiElement& Panel);
  void PlaceElement(const std::string& Name, float Left, float Top,
                    float Width, float Height);
  void SetVisible(const std::string& Name, bool Visible);
  // recolours an element in the model and in Ogre
  void SetMaterial(const std::string& Name, const std::string& Material);

  const OverlayModel& GetModel() const { return Model; }
  const UiFont& GetFont() const { return Font; }
};
