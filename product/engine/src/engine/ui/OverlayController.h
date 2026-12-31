// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <fmt/core.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>
#include <memory>
#include <string>

#include "engine/core/CameraSnapshot.h"
#include "engine/core/ErrorReporter.h"
#include "engine/input/InputCommand.h"
#include "engine/ui/OverlayEvent.h"
#include "engine/ui/OverlayInfo.h"
#include "engine/ui/OverlayMirror.h"
#include "engine/ui/OverlayModel.h"
#include "engine/input/SharedInputEvent.h"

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

  // what the UI was last told to do, for a watcher (UiDump.h)
  std::deque<UiNote> Notes;
  uint64_t FrameCount = 0;
  void Record(std::string What);

  // the model's element as RmlUi draws it, after any change to it
  void Redraw(const std::string& Name) { Mirror.Sync(Model, Name); }

  // every panel fitted to its text, by panel name, refitted when its
  // viewport changes size (RefitContext)
  std::unordered_map<std::string, OverlayFitPanelToTextEvent> Fits;
  // each fitted panel and its text as the fit left them
  std::unordered_map<std::string, std::pair<UiElement, UiElement>> FitResults;
  // by overlay, the draggable element a held press began on. it is sent
  // every press until the release, wherever the cursor goes
  std::unordered_map<std::string, std::string> Grabbed;
  // UpdateFirst: bring the caption's styles up to date before measuring it
  void ApplyFit(const OverlayFitPanelToTextEvent& Fit, bool UpdateFirst = true);

  // false, reported, for a material that isn't one of the UI's colours
  bool IsKnownMaterial(const std::string& Material) const;

  // a grouped bound box (OverlayGroupEvent)
  struct Group {
    std::string Name;
    std::vector<std::string> Members;
    // 0 round no other group, else one more than the deepest it encloses
    int Depth = 0;
    // as it was last shown or hidden. hidden anyway while no member shows
    bool Shown = true;
  };
  // in the order they were made. a group's members are made before it, so
  // refitting in this order fits a group after every group inside it
  std::vector<Group> Groups;
  Group* FindGroup(const std::string& Name);
  // fits every shown group in Overlay, or in every overlay for an empty
  // name, round its members as they are now
  void RefitGroups(const std::string& Overlay);
  void RefitGroupsNow(const std::string& Overlay);
  // inside a batch a refit is only asked for, and done once when it ends:
  // opening a window shows hundreds of elements, and refitting after each
  // laid the whole context out again each time
  bool Batching = false;
  std::vector<std::string> RefitsWanted;
  // panels whose fit waits for the batch's end, so their captions are all
  // measured after one layout of the context, not one each
  std::vector<std::string> FitsWanted;
  // a window dragged by its margin (OverlayWindowEvent)
  struct Window {
    std::string Name;
    std::string Overlay;
    std::vector<std::string> Members;
    // how far its members are raised (OverlayWindowEvent::Depth)
    int Raise = 0;
    // how far it has been dragged from where it was made
    float OffsetX = 0.f;
    float OffsetY = 0.f;
  };
  std::vector<Window> Windows;
  // the window Name is the window or a member of, or null
  Window* WindowOf(const std::string& Name);
  // the window in Overlay drawn topmost at the point, or null
  const Window* WindowAt(const std::string& Overlay, float X, float Y) const;
  // by overlay, the window a held press is dragging, and where it holds it
  struct Drag {
    std::string Window;
    float X = 0.f;
    float Y = 0.f;
  };
  std::unordered_map<std::string, Drag> Dragging;
  // moves Name and its fit, if it has one, by DX, DY
  void Shift(const std::string& Name, float DX, float DY);
  // grabs, drags or lets go of a window in Overlay. true if the press was
  // its, so goes to nothing else
  bool DragWindow(const std::string& Overlay, const PressActionCommand& Cmd);
  // a pie chart (OverlayAddPieEvent), drawn as strips inside its panel
  struct Pie {
    std::string Name;
    std::string Overlay;
    float Radius = 0.f;
    std::vector<PieSlice> Slices;
    // the strips made inside it, the first Used of them shown
    std::size_t Strips = 0;
    // the slice under the cursor, drawn darker, if the pie can be pressed
    int Hovered = -1;
    std::function<void(EventQueue&, int32_t)> OnPress;
    EventQueue* CallQueue = nullptr;
  };
  std::vector<Pie> Pies;
  Pie* FindPie(const std::string& Name);
  // sizes Chart round about its centre in its viewport, and cuts its strips
  void LayoutPie(Pie* Chart);
  // shows the label of the slice of a pie in Overlay under the cursor beside
  // it, or hides it with none there
  void PointAtPies(const std::string& Overlay, float X, float Y);
  void HideTooltip(const std::string& Overlay);
  // calls the press callback of the slice of a pie in Overlay at the point
  void PressPie(const std::string& Overlay, float X, float Y);
  // the pie in Overlay with a slice at the point, and the slice, or null
  Pie* PieAt(const std::string& Overlay, float X, float Y, int* Slice);
  // a line graph (OverlayAddLineEvent), drawn as a strip a column inside its
  // panel
  struct LineGraph {
    std::string Name;
    float Width = 0.f;
    float Height = 0.f;
    // the strips made inside it, the first of them as many as it has spans
    // shown
    std::size_t Strips = 0;
  };
  std::vector<LineGraph> Lines;
  // a text entry (OverlayAddTextEntryEvent)
  struct TextEntry {
    std::string Box;
    std::string Text;
    std::string Caret;
    std::string Overlay;
    // its width unfocused, and the least it is focused
    float Width = 0.f;
    size_t MaxLength = 0;
    std::function<void(EventQueue&, const std::string&)> OnChange;
    std::function<void(EventQueue&, const std::string&)> OnSubmit;
    EventQueue* CallQueue = nullptr;
    bool DigitsOnly = false;
    bool Focused = false;
    // seconds into the caret's blink, which restarts whenever it moves
    float Blink = 0.f;
  };
  std::vector<TextEntry> Entries;
  // lays Entry out round its text, as wide as its focus allows, with its
  // caret after the text, shown if it is focused and the blink is on
  void FitEntry(TextEntry* Entry);
  // focuses the entry in Overlay that the point is on, and no other. Top is
  // the layer of what is topmost at the point: an entry under it isn't hit
  void FocusEntryAt(const std::string& Overlay, float X, float Y, int Top);

  // the box Name and everything inside it cover as drawn, with its context's
  // styles already current. false if none of it shows
  bool DrawnExtent(const std::string& Name, UiBox* Extent);

 public:
  // handlers for OverlayEvents on the renderQueue

  // Contexts says which RmlUi context an overlay is drawn in
  explicit OverlayController(OverlayMirror::ContextFinder Contexts);

  // the events handled between Begin and End have their groups fitted once,
  // at End, as they are then, rather than after each. a handler called
  // outside one fits at once
  void BeginBatch() { Batching = true; }
  void EndBatch();

  void AddBox(OverlayAddBoxEvent Event);

  void AddText(OverlayAddTextEvent Event);
  void AddTextToPanel(OverlayAddTextToPanelEvent Event);
  void AddBoxToPanel(OverlayAddBoxToPanelEvent Event);
  void EditPanel(OverlayEditPanelEvent Event);
  void FitPanelToText(OverlayFitPanelToTextEvent Event);
  void GroupElements(OverlayGroupEvent Event);
  void AddWindow(OverlayWindowEvent Event);
  void AddPie(OverlayAddPieEvent Event);
  void SetPie(OverlaySetPieEvent Event);
  void SetPiePress(OverlayPiePressEvent Event);
  void AddLine(OverlayAddLineEvent Event);
  void SetLine(OverlaySetLineEvent Event);
  void AddTextEntry(OverlayAddTextEntryEvent Event);
  void FocusTextEntry(FocusTextEntryEvent Event);
  // typing, to whichever entry in the typist's overlay is focused
  void TypeText(TypedTextCommand Cmd);
  // moves every focused entry's caret blink on by Seconds. once a frame, so
  // it counts them too (Frames)
  void AdvanceCaret(float Seconds);
  // an entry is focused, so the platform should be sending typed text
  bool IsTyping() const;
  // redoes the fit of every panel drawn in Context, and every group, once it
  // is laid out at a new size: a caption's share of the viewport changes with
  // the viewport
  void RefitContext(Rml::Context* Context);

  void EditText(OverlayEditTextEvent Event);

  void CreateOverlay(CreateOverlayEvent Event);

  void ChangeOverlayVisibility(ChangeOverlayVisibilityEvent Event);

  void OverlayCursorCheck(CursorMovementEvent Event);
  void OverlayPressedCheck(PressActionCommand Cmd);
  void RegisterOnPressCallBack(RegisterOnPressCallBackEvent Event);
  void OverlayHovered(const std::string& Name, OverlayInfo* Info);
  // the highest Layer of Overlay's pressable elements at the point, or
  // INT_MIN for none. only those on it are pointed at or pressed, so a list
  // drawn over others takes a press and what is under it doesn't
  int TopLayerAt(const UiOverlay& Overlay, float X, float Y);
  void OverlayPressed(const std::string& Name, OverlayInfo* Info, float MouseX,
                      float MouseY);
  void OverlayReleased(const std::string& Name, OverlayInfo* Info);

  // for the main thread's own screen space pieces, the health bars, which
  // are laid out every frame rather than built from events. none of them get
  // an OverlayInfo, so nothing is ever pressed through them

  // the overlay drawn over Viewport and no other, at Layer (UiOverlay::Layer),
  // made the first time it is asked for
  void EnsureOverlay(const std::string& Name, ViewPortController* Viewport,
                     int Layer = 0);

  // where player ThreadId's UI (UI_Overlay_<id>) shows: each of its visible,
  // drawn top level elements' boxes. a child sits inside its parent, so those
  // cover it
  std::vector<ScreenRect> CoverOf(int ThreadId) const;
  // adds a panel, in its overlay or in its parent panel. false, with nothing
  // added, if the model refuses it
  bool AddPanel(const UiElement& Panel);
  // the same for a piece of text, drawn in the style's text colour
  bool AddCaption(const UiElement& Text);
  // changes a piece of text's words, their height and their colour (empty
  // for the style's)
  void SetCaption(const std::string& Name, const std::string& Caption,
                  float CharHeight, const std::string& TextColour = "");
  void PlaceElement(const std::string& Name, float Left, float Top,
                    float Width, float Height);
  void SetVisible(const std::string& Name, bool Visible);
  // how solid an element and what it holds is, 0 to 1
  void SetOpacity(const std::string& Name, float Opacity);
  // recolours an element. a material that isn't one of the UI's colours is
  // reported and the element keeps the one it had
  void SetMaterial(const std::string& Name, const std::string& Material);

  const OverlayModel& GetModel() const { return Model; }
  // the last few things the UI was told to do (shows, hides, edits, fits and
  // refits of groups), oldest first, each with the frame it came in
  const std::deque<UiNote>& Trail() const { return Notes; }
  // the frames drawn so far
  uint64_t Frames() const { return FrameCount; }
  // the RmlUi element drawing Name, or null. for tests
  Rml::Element* FindDrawn(const std::string& Name) const {
    return Mirror.Find(Model, Name);
  }
  // how Name is drawn differently from the model, or empty. for tests
  std::string DrawnMismatch(const std::string& Name) const {
    return Mirror.Mismatch(Model, Name);
  }
};
