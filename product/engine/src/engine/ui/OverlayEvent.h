// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/render/ViewPortController.h"
// an event used to add a rectangle to the screen
// the event is queued then handled by the overlay manager
// from there it is attached to a scenenode and visible on the screen
// the overlays colour depends on the material used
struct OverlayAddBoxEvent {
  std::vector<float> Position;
  std::vector<float> Dimensions;

  std::string Name;
  std::string MaterialName;
  std::string OverlayToUse;
  // outlined in the UiStyle's border, as a button is
  bool Bordered;
  // UiElement::Layer: below 0 draws it behind the rest of its overlay
  int Layer;

  OverlayAddBoxEvent(std::vector<float> Position, std::vector<float> Dimensions,
                     std::string Name, std::string MaterialName,
                     std::string OverlayToUse, bool Bordered = false,
                     int Layer = 0)
      : Position(Position),
        Dimensions(Dimensions),
        Name(Name),
        MaterialName(MaterialName),
        OverlayToUse(OverlayToUse),
        Bordered(Bordered),
        Layer(Layer) {}
};

// an event used to add text to the screen
// a font isnt specified each time, rather all text uses the same cached font
// the event is queued elsewhere then handled by overlay manager
struct OverlayAddTextEvent {
  std::vector<float> Position;
  std::vector<float> Dimensions;

  std::string Name;
  std::string Text;
  std::string MaterialName;
  std::string OverlayToUse;

  OverlayAddTextEvent(std::vector<float> Position,
                      std::vector<float> Dimensions, std::string Name,
                      std::string MaterialName, std::string OverlayToUse,
                      std::string Text)
      : Position(Position),
        Dimensions(Dimensions),
        Name(Name),
        MaterialName(MaterialName),
        OverlayToUse(OverlayToUse),
        Text(Text) {}
};

// an event used to edit a prexisting rectangle overlay
// the overlay to edit is found by the name of the overlay container inside ogre
// and the name of the overlay itself
// queued on an event queue elsewhere then handled by overlay manager
struct OverlayEditPanelEvent {
  std::string NameOfExisting;
  std::string OverlayToFindIn;

  std::vector<float> NewPosition;
  std::vector<float> NewDimensions;

  std::string NewMaterialName;

  OverlayEditPanelEvent(std::string Name, std::string OverlayToUse,
                        std::vector<float> Dimensions = {-1.f, -1.f},
                        std::vector<float> Position = {-1.f, -1.f},
                        std::string MaterialName = "USE_OLD")
      : NewPosition(Position),
        NewDimensions(Dimensions),
        NewMaterialName(MaterialName),
        OverlayToFindIn(OverlayToUse),
        NameOfExisting(Name) {}
};

// an event used to edit a prexisting text overlay
// found by getting the overlay container by name from inside ogre
// overlay containers exist inside overlays so that is specified too
// queued on an event queue elsewhere then handled by overlay manager
struct OverlayEditTextEvent {
  std::string NameOfExisting;
  std::string OverlayToFindIn;

  std::string NewText;

  std::vector<float> NewPosition;
  std::vector<float> NewDimensions;

  std::string NewMaterialName;
  // the colour its text is drawn in (RenderColours): "" for the style's,
  // and USE_OLD to keep it
  std::string NewTextColour = "USE_OLD";

  OverlayEditTextEvent(std::string Name, std::string OverlayToUse,
                       std::vector<float> Position = {-1.f, -1.f},
                       std::vector<float> Dimensions = {-1.f, -1.f},
                       std::string MaterialName = "USE_OLD",
                       std::string Text = "USE_OLD")
      : NewPosition(Position),
        NewDimensions(Dimensions),
        NewMaterialName(MaterialName),
        OverlayToFindIn(OverlayToUse),
        NewText(Text),
        NameOfExisting(Name) {}
};

// add a new text overlay to an existing panel. Centred and Ellipsis are as
// UiElement has them
struct OverlayAddTextToPanelEvent {
  std::string PanelName;
  std::string TextName;
  std::string Text;
  std::string MaterialName;
  std::vector<float> Position;
  std::vector<float> Dimensions;
  bool Centred = false;
  bool Ellipsis = false;
  OverlayAddTextToPanelEvent(std::string Pn, std::string Tn, std::string txt,
                             std::string Mname, std::vector<float> Pos,
                             std::vector<float> Dim)
      : PanelName(Pn),
        TextName(Tn),
        Text(txt),
        MaterialName(Mname),
        Position(Pos),
        Dimensions(Dim) {}
};
struct CreateOverlayEvent {
  std::string OverlayName;
  // to prevent a long chain of communication requests, an overlay can be made
  // with either the viewport or device
  InputDevice* InstanceDevice;
  ViewPortController* InstanceViewPort;

  // allow cases without either for a global overlay though
  CreateOverlayEvent(std::string Overlay, InputDevice* Device = nullptr,
                     ViewPortController* Viewport = nullptr)
      : OverlayName(Overlay),
        InstanceDevice(Device),
        InstanceViewPort(Viewport) {}
};

// change visibility of an overlay, true:visible false:not visible
struct ChangeOverlayVisibilityEvent {
  std::string OverlayName;
  std::string ObjectName;
  bool Visibility;

  ChangeOverlayVisibilityEvent(std::string OName, std::string ObName, bool Vis)
      : OverlayName(OName), ObjectName(ObName), Visibility(Vis) {}
};

struct RegisterOnPressCallBackEvent {
  std::string OverlayName;
  std::string ObjectName;

  // mouse position (in the same normalised viewport space as
  // ActionContext::MouseX/Y) is bundled in alongside the queue so a callback
  // can react to where the press landed, e.g. GenericSlider using it to
  // compute a value
  std::function<void(EventQueue&, float, float)> Callback;
  EventQueue* CallQueue;

  // false leaves the element's material alone on hover/press, for controls
  // whose colour already means something (a slider track)
  bool Highlight;
  // a press that begins on it holds it, and every press after goes to it,
  // wherever the cursor is, until the release (OverlayInfo::Draggable)
  bool Drag;

  RegisterOnPressCallBackEvent(
      std::string Overlay, std::string Object,
      std::function<void(EventQueue&, float, float)> Call, EventQueue* Queue,
      bool HighlightOnPress = true, bool Draggable = false)
      : OverlayName(Overlay),
        ObjectName(Object),
        Callback(Call),
        CallQueue(Queue),
        Highlight(HighlightOnPress),
        Drag(Draggable) {}
};

// add a new box as a child of an existing panel, e.g. a slider fill rendered
// on top of its track - same convention as OverlayAddTextToPanelEvent, but
// for a plain coloured panel instead of text. position/dimensions are
// relative to the parent panel's own box (GMM_RELATIVE), not the overlay
struct OverlayAddBoxToPanelEvent {
  std::string PanelName;
  std::string BoxName;
  std::string MaterialName;
  std::vector<float> Position;
  std::vector<float> Dimensions;
  OverlayAddBoxToPanelEvent(std::string Pn, std::string Bn, std::string Mname,
                            std::vector<float> Pos, std::vector<float> Dim)
      : PanelName(Pn),
        BoxName(Bn),
        MaterialName(Mname),
        Position(Pos),
        Dimensions(Dim) {}
};

// resize a panel so the text it already holds fits inside it, with Padding
// left clear on each edge, then centre the pair on Centre. only the render
// side knows the font and the viewport it is measured against, so an element
// asks for a fit rather than guessing a box size for its own caption.
//
// Padding is {horizontal, vertical} in viewport heights, the unit the text is
// sized in, so a button keeps its proportions in a viewport of any shape. the
// fit is kept: the render side redoes it whenever the viewport changes size,
// and sending it again (after a new caption) replaces it.
//
// AnchorX is how far across the box Centre[0] falls: 0.5 centres it there,
// 0 puts its left edge there. it is never narrower than MinWidth
struct OverlayFitPanelToTextEvent {
  std::string PanelName;
  std::string TextName;
  std::string OverlayToFindIn;

  std::vector<float> Centre;
  std::vector<float> Padding;
  float AnchorX = 0.5f;
  float MinWidth = 0.f;
  // both sides made the longer of the two, for a box that is a square
  bool Square = false;

  OverlayFitPanelToTextEvent(std::string Panel, std::string Text,
                             std::string OverlayToUse,
                             std::vector<float> CentredOn,
                             std::vector<float> EdgePadding,
                             float Anchor = 0.5f, float Narrowest = 0.f,
                             bool MakeSquare = false)
      : PanelName(Panel),
        TextName(Text),
        OverlayToFindIn(OverlayToUse),
        Centre(CentredOn),
        Padding(EdgePadding),
        AnchorX(Anchor),
        MinWidth(Narrowest),
        Square(MakeSquare) {}

  bool operator==(const OverlayFitPanelToTextEvent&) const = default;
};


// a panel behind Members, sized to enclose them and everything inside them,
// with twice a button's side padding clear on every side. it is kept round
// them as they move, resize, show and hide, and hidden while none of them
// shows.
//
// a member may itself be a group, which puts this one a level deeper: further
// behind, in the next of the style's GroupColours, and padded clear of it so
// the two edges never meet. members must already be in OverlayToUse
struct OverlayGroupEvent {
  std::string GroupName;
  std::string OverlayToUse;
  std::vector<std::string> Members;
  // how far the box is raised (UiElement::Layer), for a page that draws over
  // everything else
  int Raise;

  OverlayGroupEvent(std::string Group, std::string OverlayName,
                    std::vector<std::string> Grouped, int Raise = 0)
      : GroupName(Group),
        OverlayToUse(OverlayName),
        Members(Grouped),
        Raise(Raise) {}
};

// makes Window, a panel, a window that a held press on its margin drags:
// on it, but on none of its Members or anything pressable. Members are the
// elements drawn on it, moved with it. sending it again adds more, moved to
// where the window is now. a member inside another panel moves with that.
//
// a window Depth deep, and all it holds, draws over every window shallower
// and takes the presses on it: a window opened from another is a level
// deeper. its depth is the one it was first sent with
struct OverlayWindowEvent {
  std::string WindowName;
  std::string OverlayToUse;
  std::vector<std::string> Members;
  int Depth;

  // how far a window a level deeper is raised (UiElement::Layer)
  static constexpr int kLayersPerDepth = 1000;

  OverlayWindowEvent(std::string Window, std::string OverlayName,
                     std::vector<std::string> Carried, int WindowDepth = 0)
      : WindowName(std::move(Window)),
        OverlayToUse(std::move(OverlayName)),
        Members(std::move(Carried)),
        Depth(WindowDepth) {}
};

// a pie chart in OverlayToUse centred on Centre, Radius viewport heights
// across, so it stays round in a viewport of any shape. it shows nothing
// until it is given slices (OverlaySetPieEvent). a cursor over a slice shows
// the slice's label beside it, over everything else
struct OverlayAddPieEvent {
  std::string Name;
  std::string OverlayToUse;
  std::vector<float> Centre;
  float Radius;

  OverlayAddPieEvent(std::string PieName, std::string OverlayName,
                     std::vector<float> At, float Size)
      : Name(std::move(PieName)),
        OverlayToUse(std::move(OverlayName)),
        Centre(std::move(At)),
        Radius(Size) {}
};

// a pie's slices, clockwise from the top: each Share of their total, in
// Colour (a UI colour or hex), labelled for the cursor
// Id is whatever the slice stands for, handed to a press on it
// (OverlayPiePressEvent)
struct PieSlice {
  std::string Label;
  int64_t Share;
  std::string Colour;
  int32_t Id = -1;
  bool operator==(const PieSlice&) const = default;
};

// makes the slices of the pie Name pressable: pressing one calls OnPress, with
// CallQueue, as a press callback is, and the slice's Id. a slice under the
// cursor is drawn darker, to show it can be
struct OverlayPiePressEvent {
  std::string Name;
  std::string OverlayToUse;
  std::function<void(EventQueue&, int32_t)> OnPress;
  EventQueue* CallQueue;

  OverlayPiePressEvent(std::string PieName, std::string OverlayName,
                       std::function<void(EventQueue&, int32_t)> Call,
                       EventQueue* Queue)
      : Name(std::move(PieName)),
        OverlayToUse(std::move(OverlayName)),
        OnPress(std::move(Call)),
        CallQueue(Queue) {}
};
struct OverlaySetPieEvent {
  std::string Name;
  std::string OverlayToUse;
  std::vector<PieSlice> Slices;

  OverlaySetPieEvent(std::string PieName, std::string OverlayName,
                     std::vector<PieSlice> Cut)
      : Name(std::move(PieName)),
        OverlayToUse(std::move(OverlayName)),
        Slices(std::move(Cut)) {}
};

// a line graph (LineChart.h) in the panel PanelName: its top left at Position
// and Size across and down, both from the panel's top left, in the viewport's
// 0-1 space. it shows nothing until it is given values (OverlaySetLineEvent)
struct OverlayAddLineEvent {
  std::string Name;
  std::string PanelName;
  std::vector<float> Position;
  std::vector<float> Size;

  OverlayAddLineEvent(std::string LineName, std::string Panel,
                      std::vector<float> At, std::vector<float> Dimensions)
      : Name(std::move(LineName)),
        PanelName(std::move(Panel)),
        Position(std::move(At)),
        Size(std::move(Dimensions)) {}
};

// the values a line graph joins, left to right, drawn in Colour (a UI colour
// or hex). none, or sending it again, replaces what it drew
struct OverlaySetLineEvent {
  std::string Name;
  std::vector<int32_t> Values;
  std::string Colour;

  OverlaySetLineEvent(std::string LineName, std::vector<int32_t> Points,
                      std::string Colouring)
      : Name(std::move(LineName)),
        Values(std::move(Points)),
        Colour(std::move(Colouring)) {}
};

// a box to type into (UITextEntry): Width wide, a line of text tall, its top
// left at Position. pressing it focuses it, showing a blinking caret after its
// text, and pressing anywhere else unfocuses it. typed text (TypedTextCommand)
// goes to the focused one, which grows to fit it, and shrinks back to Width
// when unfocused, its text cut off there. at most MaxLength characters.
//
// OnChange is called with the whole text whenever typing changes it, with
// CallQueue, as a press callback is. a DigitsOnly entry drops anything typed
// that isn't 0 to 9. OnSubmit, if set, is called the same way with the whole
// text when enter finishes it
struct OverlayAddTextEntryEvent {
  std::string BoxName;
  std::string TextName;
  std::string CaretName;
  std::string OverlayToUse;
  std::vector<float> Position;
  float Width;
  std::string Text;
  size_t MaxLength;
  std::function<void(EventQueue&, const std::string&)> OnChange;
  EventQueue* CallQueue;
  bool DigitsOnly;
  std::function<void(EventQueue&, const std::string&)> OnSubmit;

  OverlayAddTextEntryEvent(
      std::string Box, std::string TextElement, std::string Caret,
      std::string Overlay, std::vector<float> TopLeft, float BoxWidth,
      std::string Initial, size_t Longest,
      std::function<void(EventQueue&, const std::string&)> Changed,
      EventQueue* Queue, bool Digits = false)
      : BoxName(std::move(Box)),
        TextName(std::move(TextElement)),
        CaretName(std::move(Caret)),
        OverlayToUse(std::move(Overlay)),
        Position(std::move(TopLeft)),
        Width(BoxWidth),
        Text(std::move(Initial)),
        MaxLength(Longest),
        OnChange(std::move(Changed)),
        CallQueue(Queue),
        DigitsOnly(Digits) {}
};

// focuses the text entry BoxName, and unfocuses every other in its overlay,
// as pressing it would. an entry that is hidden can't be focused
struct FocusTextEntryEvent {
  std::string BoxName;
  explicit FocusTextEntryEvent(std::string Box) : BoxName(std::move(Box)) {}
};
