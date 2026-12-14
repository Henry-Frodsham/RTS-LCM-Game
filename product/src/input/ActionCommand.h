// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <string>
#include <utility>
#include <variant>

#include "input/GameAction.h"

// show the interaction wheel command
struct ContextActionCommand {
  ActionContext Context;
  explicit ContextActionCommand(ActionContext Cntx) : Context(Cntx) {}
};
struct UseActionCommand {
  ActionContext Context;
  explicit UseActionCommand(ActionContext Cntx) : Context(Cntx) {}
};
struct BackActionCommand {
  ActionContext Context;
  explicit BackActionCommand(ActionContext Cntx) : Context(Cntx) {}
};

// the pause button. the instance hands it up to the main thread, which owns
// the application's state
struct PauseActionCommand {
  ActionContext Context;
  explicit PauseActionCommand(ActionContext Cntx) : Context(Cntx) {}
};

// what typing does to the text entry the player has focused, if any: put
// Text in after what is there, take the last character away (backspace), or
// finish (enter), which unfocuses it. goes to the render side, which owns the
// focus as it owns every other UI hit test
enum class TextEdit { Insert, Erase, Submit };
struct TypedTextCommand {
  int ThreadId;
  TextEdit Edit;
  std::string Text;
  TypedTextCommand(int Thread, TextEdit What, std::string Typed = "")
      : ThreadId(Thread), Edit(What), Text(std::move(Typed)) {}
};

// mouse button or left trigger pressed
struct PressActionCommand {
  ActionContext Context;
  bool Released;

  // a hold repeat, not a new press: the button was already down and this
  // only carries the cursor's new position (a slider drag, a window drag).
  // consumers must not treat it as the press firing again
  bool Repeat;

  explicit PressActionCommand(ActionContext Cntx, bool Release,
                              bool Repeated = false)
      : Context(Cntx), Released(Release), Repeat(Repeated) {}
};

// where a select gesture is in its life. the three edges a mouse drag has, so
// a listener can put a rubber band on screen (Begin/Update) and act on the
// rectangle it finished with (End), plus the case where the gesture is taken
// away rather than finished - a pad unplugged mid drag is never going to
// report the release that would have ended it. Cancel means clean up whatever
// was on screen and pick nothing
enum class DragPhase { Begin, Update, End, Cancel };

// the select verb (left mouse / right trigger) being pressed, dragged and
// released, reported as one gesture rather than as two unrelated press
// edges.
//
// a click and a box drag are the same gesture at different lengths, so
// theres deliberately no separate "click" command - a listener reads
// ExceededThreshold on the End phase to tell them apart. that also means the
// world is only picked once per click, on release, instead of once on each
// edge
struct DragSelectCommand {
  // the cursor now, in the normalised 0-1 viewport space every ActionContext
  // uses (see InputTranslator::MakeContext)
  ActionContext Context;

  // where the gesture started, same space
  float OriginX;
  float OriginY;

  DragPhase Phase;

  // the add-to-selection modifier was held when the gesture started - shift
  // on a keyboard, the unbound Y face button on a pad. latched at Begin so
  // letting go of shift mid drag cant change what the drag means
  bool Additive;

  // the cursor has travelled far enough from the origin for this to be a box
  // rather than a click. once true it stays true for the rest of the gesture
  bool ExceededThreshold;

  DragSelectCommand(ActionContext Cntx, float OX, float OY, DragPhase P,
                    bool Add, bool Exceeded)
      : Context(Cntx),
        OriginX(OX),
        OriginY(OY),
        Phase(P),
        Additive(Add),
        ExceededThreshold(Exceeded) {}
};

// a game action the translator has produced this frame for something else on
// its own instance thread to act on, in the order they happened. taken with
// InputTranslator::TakeActions and handed straight to whoever handles it
// (GameInstance::HandleAction) - it used to go round a queue and a bus on the
// same thread. USE has no handler on the instance side and PRESS only goes to
// the main thread (the overlay hit test), so neither is here
using InstanceAction = std::variant<ContextActionCommand, BackActionCommand,
                                    DragSelectCommand, PauseActionCommand>;
