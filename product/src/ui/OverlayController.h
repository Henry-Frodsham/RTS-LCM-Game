// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <fmt/core.h>

#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <memory>
#include <string>

#include "input/ActionCommand.h"
#include "core/ErrorReporter.h"
#include "ui/OverlayEvent.h"
#include "ui/OverlayInfo.h"
#include "ui/OverlayMirror.h"
#include "ui/OverlayModel.h"
#include "input/SharedInputEvent.h"

// owned by RenderSystem exclusively
// exclusively handles Overlay item creation and management
//
// the UI is kept as plain data in an OverlayModel: every handler changes the
// model, and the hit tests and caption fitting work on it. RmlUi draws the
// model (OverlayMirror), and measures captions for the fitting. overlays are
// made at startup and never deleted, just hidden
class OverlayController {
 private:
  std::unordered_map<std::string, std::unique_ptr<OverlayInfo>> OverlayInfos;
  // the info for Name, or null, reported, if there is none
  OverlayInfo* FindInfo(const std::string& Name);
  ErrorReporter OverlayErrorReporter;

  OverlayModel Model;
  OverlayMirror Mirror;

  // the model's element as RmlUi draws it, after any change to it
  void Redraw(const std::string& Name) { Mirror.Sync(Model, Name); }

  // every panel fitted to its text, by panel name, refitted when its
  // viewport changes size (RefitContext)
  std::unordered_map<std::string, OverlayFitPanelToTextEvent> Fits;
  void ApplyFit(const OverlayFitPanelToTextEvent& Fit);

  // false, reported, for a material that isn't one of the UI's colours
  bool IsKnownMaterial(const std::string& Material) const;

 public:
  // handlers for OverlayEvents on the renderQueue

  // Contexts says which RmlUi context an overlay is drawn in
  explicit OverlayController(OverlayMirror::ContextFinder Contexts);

  void AddBox(OverlayAddBoxEvent Event);

  void AddText(OverlayAddTextEvent Event);
  void AddTextToPanel(OverlayAddTextToPanelEvent Event);
  void AddBoxToPanel(OverlayAddBoxToPanelEvent Event);
  void EditPanel(OverlayEditPanelEvent Event);
  void FitPanelToText(OverlayFitPanelToTextEvent Event);
  // redoes the fit of every panel drawn in Context, once it is laid out at a
  // new size: a caption's share of the viewport changes with the viewport
  void RefitContext(Rml::Context* Context);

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

  // for the main thread's own screen space pieces, the health bars, which
  // are laid out every frame rather than built from events. none of them get
  // an OverlayInfo, so nothing is ever pressed through them

  // the overlay drawn over Viewport and no other, made the first time it is
  // asked for
  void EnsureOverlay(const std::string& Name, ViewPortController* Viewport);
  // adds a panel, in its overlay or in its parent panel. false, with nothing
  // added, if the model refuses it
  bool AddPanel(const UiElement& Panel);
  void PlaceElement(const std::string& Name, float Left, float Top,
                    float Width, float Height);
  void SetVisible(const std::string& Name, bool Visible);
  // recolours an element. a material that isn't one of the UI's colours is
  // reported and the element keeps the one it had
  void SetMaterial(const std::string& Name, const std::string& Material);

  const OverlayModel& GetModel() const { return Model; }
  // the RmlUi element drawing Name, or null. for tests
  Rml::Element* FindDrawn(const std::string& Name) const {
    return Mirror.Find(Model, Name);
  }
};
