// Copyright (c) 2025 Henry Frodsham
#include "input/InputTranslator.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/input/SharedInputEvent.h"

#include "input/InputAnalyser.h"

InputTranslator::InputTranslator(InputDevice* Device, float VPWidth,
                                 float VPHeight, int ThreadNum,
                                 std::vector<float> SDim)
    : ManagedDevice(Device),
      ScreenDimensions(SDim),
      ViewPortWidth(VPWidth),
      ViewPortHeight(VPHeight),
      ThreadNumber(ThreadNum),
      TranslationErrorReporter(std::make_unique<ErrorReporter>()),
      InputConfig(std::make_unique<ConfigManager>(
          "InputSettings", TranslationErrorReporter.get(),
          std::to_string(ThreadNum))) {
  LoadConfiguration();
  BuildKeyBindings();
  BuildPadButtonBindings();
  CreateReconnectPrompt();

  InputAnalyser::GetInstance().RegisterNew(this);
}

void InputTranslator::Listen(EventBus& InstanceBus) {
  InstanceBus.Subscribe<RawKBEvent>(
      std::bind(&InputTranslator::TranslateRawKB, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawButtonEvent>(std::bind(
      &InputTranslator::TranslateRawButton, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawCursorEvent>(std::bind(
      &InputTranslator::TranslateRawCursor, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawAxisEvent>(std::bind(
      &InputTranslator::TranslateRawAxis, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawMouseButtonEvent>(std::bind(
      &InputTranslator::TranslateRawMouseButton, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawTriggerEvent>(std::bind(
      &InputTranslator::TranslateRawTriggerEvent, this, std::placeholders::_1));
  InstanceBus.Subscribe<RawMouseWheelEvent>(
      std::bind(&InputTranslator::TranslateRawMouseWheelEvent, this,
                std::placeholders::_1));
  InstanceBus.Subscribe<RawTextEvent>([this](const RawTextEvent& Event) {
    PublishTypedText(TextEdit::Insert, Event.Text);
  });
  InstanceBus.Subscribe<ReconnectControllerPromptEvent>(std::bind(
      &InputTranslator::HandleReconnectPrompt, this, std::placeholders::_1));
  InstanceBus.Subscribe<ReconnectControllerSuccessEvent>(std::bind(
      &InputTranslator::HideReconnectPrompt, this, std::placeholders::_1));
  InstanceBus.Subscribe<ResizedViewPortEvent>(
      std::bind(&InputTranslator::ResizeViewPortDimensions, this,
                std::placeholders::_1));
  InstanceBus.Subscribe<ConfigAppliedEvent>(std::bind(
      &InputTranslator::ReloadConfiguration, this, std::placeholders::_1));
}

std::vector<InstanceAction> InputTranslator::TakeActions() {
  std::vector<InstanceAction> Taken;
  Taken.swap(PendingActions);
  return Taken;
}

// sensitivity, deadzones and the prompt layout were all hardcoded in the
// constructor. they live in config/default/InputSettings.json now, and each
// instance can override them with config/custom/InputSettings<N>.json
void InputTranslator::LoadConfiguration() {
  CursorSensitivity =
      InputConfig->GetValueOrDefault<float>("CursorSensitivity");
  ControllerOrbitSensitivity =
      InputConfig->GetValueOrDefault<float>("ControllerOrbitSensitivity");
  JoystickDeadzone = InputConfig->GetValueOrDefault<float>("JoystickDeadzone");
  TriggerThreshold = InputConfig->GetValueOrDefault<float>("TriggerThreshold");
  RelativeMotionScale =
      InputConfig->GetValueOrDefault<float>("RelativeMotionScale");
  RightDragThresholdPixels =
      InputConfig->GetValueOrDefault<float>("RightDragThresholdPixels");
  SelectDragThresholdPixels =
      InputConfig->GetValueOrDefault<float>("SelectDragThresholdPixels");
  RightClickOpensContextWheel =
      InputConfig->GetValueOrDefault<bool>("RightClickOpensContextWheel");
  // LB/RB "held button" zoom speed, expressed as scroll wheel notches per
  // second so it lines up with GetMouseWheelY. see the ZOOM CONTROL comment
  // in InputTranslator.h
  ShoulderZoomNotchesPerSecond =
      InputConfig->GetValueOrDefault<float>("ShoulderZoomNotchesPerSecond");

  PromptPosition =
      InputConfig->GetValueOrDefault<std::vector<float>>("PromptPosition");
  PromptDimensions =
      InputConfig->GetValueOrDefault<std::vector<float>>("PromptDimensions");
  PromptBorderMaterial =
      InputConfig->GetValueOrDefault<std::string>("PromptBorderMaterial");
  PromptTextMaterial =
      InputConfig->GetValueOrDefault<std::string>("PromptTextMaterial");

  // a missing or malformed key returns a default constructed value, which for
  // a divisor or a coordinate pair would be quietly catastrophic
  if (RelativeMotionScale <= 0.f) {
    RelativeMotionScale = 100.f;
  }
  if (ControllerOrbitSensitivity <= 0.f) {
    ControllerOrbitSensitivity = 1.2f;
  }
  if (ShoulderZoomNotchesPerSecond <= 0.f) {
    ShoulderZoomNotchesPerSecond = 6.f;
  }
  // a zero here would make every click a box drag over the whole viewport
  if (SelectDragThresholdPixels <= 0.f) {
    SelectDragThresholdPixels = 6.f;
  }
  if (PromptPosition.size() < 2) {
    PromptPosition = {0.2f, 0.3f};
  }
  if (PromptDimensions.size() < 2) {
    PromptDimensions = {0.24f, 0.03f};
  }
  if (PromptBorderMaterial.empty()) {
    PromptBorderMaterial = "RED";
  }
  if (PromptTextMaterial.empty()) {
    PromptTextMaterial = "WHITE";
  }
}

// an options page has written this instance's settings file. every value read
// in LoadConfiguration is a cached copy of what was in that file, so all of
// them are stale and all of them are read again - along with the bindings and
// the prompt, which are built out of the same file
//
// this arrives on the input bus rather than being called directly, because the
// page runs on the application thread and this object runs on its instance's.
// GameInstance puts it on the queue that Update drains, so by the time it gets
// here it is on the one thread that owns these members
void InputTranslator::ReloadConfiguration(ConfigAppliedEvent Event) {
  // every instance's file is announced the same way, so a page belonging to
  // somebody else's split screen is not this translator's business
  if (Event.ConfigName != "InputSettings" ||
      Event.InstanceName != std::to_string(ThreadNumber)) {
    return;
  }

  InputConfig->LoadOrReload();

  LoadConfiguration();
  BuildKeyBindings();
  RefreshReconnectPrompt();
}

// key names are the SDL names ("E", "Q", "Space", "Left Shift"), see
// SDL_GetKeyName for the exact spelling of anything unusual
void InputTranslator::BuildKeyBindings() {
  KeyBindings.clear();

  const std::pair<const char*, GameAction> Wanted[] = {
      {"KeyBindUse", GameAction::USE},
      {"KeyBindBack", GameAction::BACK},
      {"KeyBindPause", GameAction::TOGGLE_PAUSE},
      {"KeyBindContext", GameAction::CONTXT}};

  for (const auto& [ConfigKey, Action] : Wanted) {
    const std::string KeyName =
        InputConfig->GetValueOrDefault<std::string>(ConfigKey);
    const SDL_Keycode Code = SDL_GetKeyFromName(KeyName.c_str());

    if (Code == SDLK_UNKNOWN) {
      TranslationErrorReporter->Report(ErrorDetail::CreateError(
          ErrorCode::UNRECOGNISED,
          fmt::format("\"{}\" is not a key SDL recognises, the binding for {} "
                      "has been dropped",
                      KeyName, ConfigKey)));
      continue;
    }

    KeyBindings[Code] = Action;
  }

  // the add-to-selection modifier isnt a GameAction - it has no command of its
  // own, it only colours the meaning of a select gesture - so it is resolved
  // here into its own latch rather than going through KeyBindings
  AdditiveSelectKeys.clear();
  AdditiveSelectKeyHeld = false;

  const std::string ModifierName =
      InputConfig->GetValueOrDefault<std::string>("KeyBindAddToSelection");
  const SDL_Keycode ModifierCode = SDL_GetKeyFromName(ModifierName.c_str());

  if (ModifierCode == SDLK_UNKNOWN) {
    TranslationErrorReporter->Report(ErrorDetail::CreateError(
        ErrorCode::UNRECOGNISED,
        fmt::format("\"{}\" is not a key SDL recognises, add-to-selection has "
                    "fallen back to either shift key",
                    ModifierName)));
    AdditiveSelectKeys = {SDLK_LSHIFT, SDLK_RSHIFT};
    return;
  }

  AdditiveSelectKeys.push_back(ModifierCode);

  // binding one shift binds the other. nobody means "the left one only" when
  // they write "Left Shift", and the same goes for ctrl and alt
  switch (ModifierCode) {
    case SDLK_LSHIFT: AdditiveSelectKeys.push_back(SDLK_RSHIFT); break;
    case SDLK_RSHIFT: AdditiveSelectKeys.push_back(SDLK_LSHIFT); break;
    case SDLK_LCTRL: AdditiveSelectKeys.push_back(SDLK_RCTRL); break;
    case SDLK_RCTRL: AdditiveSelectKeys.push_back(SDLK_LCTRL); break;
    case SDLK_LALT: AdditiveSelectKeys.push_back(SDLK_RALT); break;
    case SDLK_RALT: AdditiveSelectKeys.push_back(SDLK_LALT); break;
    default: break;
  }
}

// a pad's buttons are SDL_GamepadButton values, named by where they sit
// (south is A on an Xbox pad, cross on a PlayStation one), whatever the pad's
// own numbering. Y (north) and the shoulders aren't actions: they're read
// straight out of ButtonStates, see HoldingAdditiveSelect and IsShoulderHeld
void InputTranslator::BuildPadButtonBindings() {
  PadButtonBindings.clear();
  PadButtonBindings[SDL_GAMEPAD_BUTTON_SOUTH] = GameAction::USE;
  PadButtonBindings[SDL_GAMEPAD_BUTTON_EAST] = GameAction::BACK;
  PadButtonBindings[SDL_GAMEPAD_BUTTON_WEST] = GameAction::CONTXT;
  // the guide button: the Xbox, PS or Home button in the middle of the pad,
  // the one button every common pad has in the same place
  PadButtonBindings[SDL_GAMEPAD_BUTTON_GUIDE] = GameAction::TOGGLE_PAUSE;
}

std::string InputTranslator::PromptOverlayName() const {
  return "PROMPT_OVERLAY_" + std::to_string(ThreadNumber);
}
std::string InputTranslator::PromptBorderName() const {
  return "PROMPT_BORDER_" + std::to_string(ThreadNumber);
}
std::string InputTranslator::PromptTextName() const {
  return "PROMPT_TEXT_" + std::to_string(ThreadNumber);
}

void InputTranslator::CreateReconnectPrompt() {
  RenderSystem& Rs = RenderSystem::GetInstance();

  Rs.RenderQueue->Enqueue(
      CreateOverlayEvent(PromptOverlayName(), ManagedDevice));

  Rs.RenderQueue->Enqueue(
      OverlayAddBoxEvent(PromptPosition, PromptDimensions, PromptBorderName(),
                         PromptBorderMaterial, PromptOverlayName()));

  Rs.RenderQueue->Enqueue(
      OverlayAddTextToPanelEvent{PromptBorderName(),
                                 PromptTextName(),
                                 "DEVICE " + std::to_string(ThreadNumber) +
                                     " press any key, queue pos: 0 ",
                                 PromptTextMaterial,
                                 {0.f, 0.f},
                                 {1.f, 1.f}});

  Rs.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      PromptOverlayName(), PromptBorderName(), false));
}

// the prompt is already on screen by the time its layout can be changed, so a
// reload edits the elements rather than making them again - creating them a
// second time would collide with the names the first set still holds
void InputTranslator::RefreshReconnectPrompt() {
  RenderSystem& Rs = RenderSystem::GetInstance();

  Rs.RenderQueue->Enqueue(
      OverlayEditPanelEvent(PromptBorderName(), PromptOverlayName(),
                            PromptDimensions, PromptPosition,
                            PromptBorderMaterial));

  Rs.RenderQueue->Enqueue(OverlayEditTextEvent(PromptTextName(),
                                               PromptOverlayName(),
                                               {-1.f, -1.f}, {-1.f, -1.f},
                                               PromptTextMaterial));
}

bool InputTranslator::HasAction(GameAction Action) {
  return ActiveActions.contains(Action);
}

ActionContext InputTranslator::GetActionContext(GameAction Action) {
  auto Found = ActiveActions.find(Action);
  if (Found != ActiveActions.end()) {
    return Found->second;
  }

  TranslationErrorReporter->Report(ErrorDetail::CreateError(
      ErrorCode::INVALID_ORDER_OF_OPERATIONS,
      fmt::format("Action context could not be provided because action {} is "
                  "not currently active",
                  static_cast<int>(Action))));

  // the old version fell off the end of the function on this path, which is
  // undefined behaviour. an inert context is checkable via JustPressed
  return ActionContext(0.f, 0.f, false, ThreadNumber, ManagedDevice);
}

bool InputTranslator::getKeyState(char Key) { return KeyStates.contains(Key); }

// every consumer reads MouseX/MouseY in normalised viewport space:
// Ogre::OverlayElement::findElementAt and Camera::getCameraToViewportRay both
// want 0-1. the keyboard and pad paths used to hand over raw pixels here
ActionContext InputTranslator::MakeContext(bool JustPressed) const {
  const float X = (ViewPortWidth > 0.f) ? CursorPos[0] / ViewPortWidth : 0.f;
  const float Y = (ViewPortHeight > 0.f) ? CursorPos[1] / ViewPortHeight : 0.f;
  return ActionContext(X, Y, JustPressed, ThreadNumber, ManagedDevice);
}

void InputTranslator::ApplyDigitalAction(GameAction Action, bool Pressed) {
  if (!Pressed) {
    ActiveActions.erase(Action);
    return;
  }

  auto Existing = ActiveActions.find(Action);
  if (Existing == ActiveActions.end()) {
    const ActionContext Context = MakeContext(true);
    ActiveActions.emplace(Action, Context);
    PublishActionCommand(Action, Context);
    return;
  }

  // already held, this is a key repeat or a second down for the same press.
  // refresh the position but stop reporting it as new
  const ActionContext Refreshed = MakeContext(false);
  Existing->second.JustPressed = false;
  Existing->second.MouseX = Refreshed.MouseX;
  Existing->second.MouseY = Refreshed.MouseY;
}

void InputTranslator::PublishActionCommand(GameAction Action,
                                           const ActionContext& Context) {
  switch (Action) {
    case GameAction::USE:
      // bound, but nothing on the instance side acts on it yet
      break;
    case GameAction::BACK:
      PendingActions.emplace_back(BackActionCommand(Context));
      break;
    case GameAction::CONTXT:
      PendingActions.emplace_back(ContextActionCommand(Context));
      break;
    case GameAction::TOGGLE_PAUSE:
      PendingActions.emplace_back(PauseActionCommand(Context));
      break;
    default:
      TranslationErrorReporter->Report(ErrorDetail::CreateError(
          ErrorCode::UNRECOGNISED,
          fmt::format("no command exists for game action {}",
                      static_cast<int>(Action))));
      break;
  }
}

// left mouse and the right trigger are the same verb, so they share one path.
// it drives OverlayController::OverlayPressedCheck on the main thread;
// nothing on the instance side listens for a press (the select gesture is
// DragSelectCommand)
void InputTranslator::PublishPressCommand(bool Released) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(PressActionCommand(MakeContext(!Released), Released));
}

// like a press, typing goes to the render side, which knows what is focused
void InputTranslator::PublishTypedText(TextEdit Edit,
                                       const std::string& Text) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      TypedTextCommand(ThreadNumber, Edit, Text));
}

// ---- select gesture ----------------------------------------------------
// opened by the select verb going down (left mouse, right trigger). the
// origin is where it went down, and the modifier is latched here so a shift
// let go of halfway through a drag cant turn a replace into an add
void InputTranslator::BeginSelectDrag() {
  SelectDragOrigin = CursorPos;
  SelectDragActive = true;
  SelectDragExceeded = false;
  SelectDragAdditive = HoldingAdditiveSelect();

  PublishSelectDragCommand(DragPhase::Begin);
}

// the cursor moved. only meaningful while a gesture is open, and only worth
// publishing once it has become a box - a click that wobbles a pixel is
// still a click and nothing downstream needs to hear about it
void InputTranslator::UpdateSelectDrag() {
  if (!SelectDragActive) {
    return;
  }

  if (!SelectDragExceeded) {
    const float DX = CursorPos[0] - SelectDragOrigin[0];
    const float DY = CursorPos[1] - SelectDragOrigin[1];
    if ((DX * DX + DY * DY) <=
        SelectDragThresholdPixels * SelectDragThresholdPixels) {
      return;
    }
    SelectDragExceeded = true;
  }

  PublishSelectDragCommand(DragPhase::Update);
}

// closed by the verb coming back up. the End phase is published whether or
// not the gesture ever became a box, because thats the edge a plain click
// acts on
void InputTranslator::EndSelectDrag(bool Cancelled) {
  if (!SelectDragActive) {
    return;
  }

  PublishSelectDragCommand(Cancelled ? DragPhase::Cancel : DragPhase::End);

  SelectDragActive = false;
  SelectDragExceeded = false;
  SelectDragAdditive = false;
}

void InputTranslator::PublishSelectDragCommand(DragPhase Phase) {
  const float OriginX =
      (ViewPortWidth > 0.f) ? SelectDragOrigin[0] / ViewPortWidth : 0.f;
  const float OriginY =
      (ViewPortHeight > 0.f) ? SelectDragOrigin[1] / ViewPortHeight : 0.f;

  PendingActions.emplace_back(DragSelectCommand(
      MakeContext(Phase == DragPhase::Begin), OriginX, OriginY, Phase,
      SelectDragAdditive, SelectDragExceeded));
}

void InputTranslator::TranslateRawKB(RawKBEvent Event) {
  const SDL_Keycode Key = Event.Key.key;

  // editing keys for a focused text entry. a held backspace keeps erasing,
  // as SDL repeats it, but a held enter finishes once
  if (!Event.KeyUp) {
    if (Key == SDLK_BACKSPACE) {
      PublishTypedText(TextEdit::Erase);
    } else if ((Key == SDLK_RETURN || Key == SDLK_KP_ENTER) &&
               !Event.Key.repeat) {
      PublishTypedText(TextEdit::Submit);
    }
  }

  auto Bound = KeyBindings.find(Key);
  if (Bound != KeyBindings.end() && (Event.KeyUp || !CapturingText)) {
    ApplyDigitalAction(Bound->second, !Event.KeyUp);
  }

  // a key let go of is always let go of, but one pressed while text is being
  // typed is not held
  constexpr SDL_Keycode kOrbitKeys[] = {SDLK_W, SDLK_A, SDLK_S, SDLK_D};
  for (size_t i = 0; i < OrbitKeysHeld.size(); ++i) {
    if (Key == kOrbitKeys[i]) {
      OrbitKeysHeld[i] = !Event.KeyUp && !CapturingText;
    }
  }

  // held modifier, not an action - see the AdditiveSelectKeys comment in
  // BuildKeyBindings. SDL repeats a held key, so this is written as an
  // assignment rather than a counter
  if (std::find(AdditiveSelectKeys.begin(), AdditiveSelectKeys.end(), Key) !=
      AdditiveSelectKeys.end()) {
    AdditiveSelectKeyHeld = !Event.KeyUp;
    PublishAdditive();
  }

  // SDL's key codes are lower case, so check the state of shift and capslock
  const SDL_Keymod Modifiers = Event.Key.mod;

  if (Key >= 32 && Key <= 126) {
    char C = static_cast<char>(Key);

    // check state of shift and capslock
    // if pressed then convert to upper case
    if (C >= 'a' && C <= 'z' &&
        ((Modifiers & SDL_KMOD_SHIFT) || (Modifiers & SDL_KMOD_CAPS))) {
      C = C - 32;
    }

    // only store the pressed keys so remove if keys been released
    if (Event.KeyUp) {
      KeyStates.erase(C);
    } else {
      KeyStates.insert(C);
    }
  }
}

void InputTranslator::TranslateRawMouseButton(RawMouseButtonEvent Event) {
  const Uint8 Button = Event.Button.button;

  // indexed directly by the SDL constant, so LEFT/MIDDLE/RIGHT can never be
  // shuffled by a remapping step. some X11 setups report side buttons as 8/9
  // rather than SDL_BUTTON_X1/X2, those simply arent bound
  if (Button == 0 || Button >= MouseButtonCount) {
    return;
  }

  const bool Pressed = !Event.Released;
  if (MouseButtonStates[Button] == Pressed) {
    // SDL can repeat a state, only act on genuine edges
    return;
  }
  MouseButtonStates[Button] = Pressed;

  switch (Button) {
    case SDL_BUTTON_LEFT:
      // select / interact, mirrors the right trigger on a pad. the press
      // command is what the overlay hit test reads; the select gesture is
      // what the world reads
      PublishPressCommand(Event.Released);
      if (Pressed) {
        BeginSelectDrag();
      } else {
        EndSelectDrag();
      }
      break;

    case SDL_BUTTON_RIGHT:
      // right mouse is the camera orbit modifier (HoldingRMBorLT), so a right
      // *click* only counts as a context action when the cursor stayed put.
      // a right drag orbits and opens nothing
      if (Pressed) {
        RightDragOrigin = CursorPos;
        RightButtonDragged = false;
      } else if (RightClickOpensContextWheel && !RightButtonDragged) {
        PublishActionCommand(GameAction::CONTXT, MakeContext(true));
      }
      break;

    default:
      // middle and the side buttons are tracked for IsMouseButtonDown but
      // arent bound to an action yet
      break;
  }
}

void InputTranslator::TranslateRawTriggerEvent(RawTriggerEvent Event) {
  if (ManagedDevice == nullptr) {
    return;
  }

  const Uint8 IncomingAxis = Event.AxisEvent.axis;
  const bool Pressed = (Event.NormalizedValue > TriggerThreshold);

  if (IncomingAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
    if (Pressed != TriggerStates[RightTriggerSlot]) {
      TriggerStates[RightTriggerSlot] = Pressed;
      // Released is !Pressed. the old code passed false on both edges, so a
      // trigger release arrived at OverlayController as a second press
      PublishPressCommand(!Pressed);
      if (Pressed) {
        BeginSelectDrag();
      } else {
        EndSelectDrag();
      }
    }
    return;
  }

  if (IncomingAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) {
    // left trigger is a held modifier only, see HoldingRMBorLT
    TriggerStates[LeftTriggerSlot] = Pressed;
  }
}

void InputTranslator::TranslateRawButton(RawButtonEvent Event) {
  const Uint8 RawIndex = Event.Button.button;

  auto Bound = PadButtonBindings.find(static_cast<int>(RawIndex));
  if (Bound != PadButtonBindings.end()) {
    ApplyDigitalAction(Bound->second, !Event.ButtonUp);
  }

  if (Event.ButtonUp) {
    ButtonStates.erase(RawIndex);
  } else {
    ButtonStates.insert(RawIndex);
  }
  PublishAdditive();
}

void InputTranslator::PublishAdditive() {
  if (ManagedDevice != nullptr) {
    ManagedDevice->AdditiveHeld = HoldingAdditiveSelect();
  }
}

void InputTranslator::TranslateRawCursor(RawCursorEvent Event) {
  const SDL_MouseMotionEvent& Motion = Event.Cursor;

  std::vector<float> CursorVec{static_cast<float>(Motion.x),
                               static_cast<float>(Motion.y)};
  CursorVec[0] = std::clamp(CursorVec[0], 0.f, ViewPortWidth);
  CursorVec[1] = std::clamp(CursorVec[1], 0.f, ViewPortHeight);

  RelativeMotion =
      Vec2((CursorVec[0] - CursorPos[0]) / RelativeMotionScale,
                     (CursorVec[1] - CursorPos[1]) / RelativeMotionScale);

  CursorPos = CursorVec;

  if (MouseButtonStates[SDL_BUTTON_RIGHT] && !RightButtonDragged) {
    const float DX = CursorPos[0] - RightDragOrigin[0];
    const float DY = CursorPos[1] - RightDragOrigin[1];
    if ((DX * DX + DY * DY) >
        RightDragThresholdPixels * RightDragThresholdPixels) {
      RightButtonDragged = true;
    }
  }

  // notify interested classes (like overlayController) on movement events
  // since we cant have direct access of the mouse position from other threads
  // (classes running in this thread can do that just fine though)
  RenderSystem& RS = RenderSystem::GetInstance();
  const ActionContext Normalised = MakeContext(false);
  const std::vector<float> RelativeCoordinates{Normalised.MouseX,
                                               Normalised.MouseY};
  RS.RenderQueue->Enqueue(CursorMovementEvent(CursorVec, RelativeCoordinates,
                                              ThreadNumber, ManagedDevice));

  // while the button is held, re-run the overlay hit test at the new
  // position on every move so a held UI element (e.g. a slider being
  // dragged) keeps updating instead of only reacting to the initial press.
  // flagged as a hold repeat: the UI must not treat it as the press
  // firing again, or one click would act on every element it wobbles over.
  // deliberately RenderQueue-only, not an InstanceAction - nothing on the world
  // side wants a press repeated on every move frame. the world side of a
  // held drag is the select gesture below, which is a different command
  // precisely so the two can never be confused for one another
  if (MouseButtonStates[SDL_BUTTON_LEFT]) {
    RS.RenderQueue->Enqueue(PressActionCommand(Normalised, false, true));
  }

  UpdateSelectDrag();
}

void InputTranslator::TranslateRawAxis(RawAxisEvent Event) {
  if (ManagedDevice == nullptr) {
    return;
  }

  const SDL_GamepadAxisEvent& SDL_Ev = Event.Axis;
  const float NormalizedValue =
      std::clamp(static_cast<float>(SDL_Ev.value) / 32767.0f, -1.0f, 1.0f);

  // the left stick moves the cursor, the right one isn't bound
  if (SDL_Ev.axis == SDL_GAMEPAD_AXIS_LEFTX) {
    JoyStickStates[0] = NormalizedValue;
  } else if (SDL_Ev.axis == SDL_GAMEPAD_AXIS_LEFTY) {
    JoyStickStates[1] = NormalizedValue;
  }

  // the cursor movement notification used to be sent from here with the *old*
  // cursor position, before Update had integrated the stick. its sent from
  // Update now, with the position it actually moved to
}

// ZOOM CONTROL: this is the "real" half of the zoom input, see the comment
// above GetMouseWheelY in InputTranslator.h. LB/RB (InputTranslator::Update)
// feed the exact same ScrollWheelY member so nothing downstream needs to
// know there are two ways to trigger a zoom notch
void InputTranslator::TranslateRawMouseWheelEvent(RawMouseWheelEvent Event) {
  // y is in notches, with fractions on hardware that reports them
  const float Delta = (Event.WheelEvent.direction == SDL_MOUSEWHEEL_FLIPPED)
                          ? -Event.WheelEvent.y
                          : Event.WheelEvent.y;

  // accumulate. more than one wheel event can land in a single frame and a
  // plain assignment threw all but the last one away
  ScrollWheelY += Delta;
}

int InputTranslator::GetNumPressedKeys() {
  if (ManagedDevice != nullptr &&
      ManagedDevice->InputType == InputDeviceType::KBM) {
    return static_cast<int>(KeyStates.size());
  }
  return static_cast<int>(ButtonStates.size());
}

std::vector<float> InputTranslator::GetCurrentAxis() { return CursorPos; }

// converts a joystick float to one that takes into account the deadzone
float InputTranslator::ApplyDeadzone(float Value, float Deadzone) const {
  // ignore movements smaller than the deadzone
  if (std::abs(Value) < Deadzone) {
    return 0.0f;
  }

  // velocity scaling starts at the end of the deadzone
  // stops a sudden accelleration when leaving deadzone
  const float Sign = (Value > 0.0f) ? 1.0f : -1.0f;
  return Sign * ((std::abs(Value) - Deadzone) / (1.0f - Deadzone));
}

void InputTranslator::HandleReconnectPrompt(
    ReconnectControllerPromptEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  Rs.RenderQueue->Enqueue(OverlayEditTextEvent(
      PromptTextName(), PromptOverlayName(), {-1.f, -1.f}, {-1.f, -1.f},
      "USE_OLD",
      "DEVICE " + std::to_string(ThreadNumber) + " press any key, queue pos: " +
          std::to_string(Event.PositionInQueue)));

  Rs.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      PromptOverlayName(), PromptBorderName(), true));
}

void InputTranslator::HideReconnectPrompt(
    ReconnectControllerSuccessEvent Event) {
  // whatever was held on the pad that left is let go of. the pad that came
  // back may be another model, but SDL names its controls the same, so the
  // bindings stand
  ActiveActions.clear();
  ButtonStates.clear();
  TriggerStates.fill(false);
  JoyStickStates = {0.f, 0.f};

  // the trigger that opened a select gesture is never going to report its
  // release, so close it here rather than leaving a rubber band on screen.
  // cancelled rather than ended - the player never let go of anything, so
  // there is no order in it to carry out
  EndSelectDrag(/*Cancelled=*/true);

  RenderSystem& Rs = RenderSystem::GetInstance();
  Rs.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      PromptOverlayName(), PromptBorderName(), false));
}

void InputTranslator::BeginFrame() {
  // reset relative motion before events are processed, so if theres a tick
  // without motion then its cleared
  RelativeMotion = Vec2(0.f, 0.f);
  ScrollWheelY = 0.f;
}

void InputTranslator::Update(float DeltaTime) {
  KeyOrbit = Vec2(0.f, 0.f);
  if (!KeyOrbitLocked) {
    const float Turn = ControllerOrbitSensitivity * DeltaTime;
    // the globe turns the opposite way to the key, so the player's view of
    // it moves that way: W turns it down and the view goes up
    KeyOrbit = Vec2(
        (OrbitKeysHeld[1] - OrbitKeysHeld[3]) * Turn,
        (OrbitKeysHeld[0] - OrbitKeysHeld[2]) * Turn);
  }
  if (IsShoulderHeld(/*LeftShoulder=*/true)) {
    ScrollWheelY -= ShoulderZoomNotchesPerSecond * DeltaTime;
  }
  if (IsShoulderHeld(/*LeftShoulder=*/false)) {
    ScrollWheelY += ShoulderZoomNotchesPerSecond * DeltaTime;
  }

  if (ManagedDevice != nullptr &&
      ManagedDevice->InputType == InputDeviceType::CONTROLLER) {
    const float StickX = ApplyDeadzone(JoyStickStates[0], JoystickDeadzone);
    const float StickY = ApplyDeadzone(JoyStickStates[1], JoystickDeadzone);

    // cursor ICON movement - unrelated to orbit, kept exactly as before
    const float VelocityX = StickX * CursorSensitivity * DeltaTime;
    const float VelocityY = StickY * CursorSensitivity * DeltaTime;

    // update and clamp both axis
    CursorPos[0] = std::clamp(CursorPos[0] + VelocityX, 0.f, ViewPortWidth);
    CursorPos[1] = std::clamp(CursorPos[1] + VelocityY, 0.f, ViewPortHeight);

    if (VelocityX != 0.f || VelocityY != 0.f) {
      RenderSystem& RS = RenderSystem::GetInstance();
      const ActionContext Normalised = MakeContext(false);
      const std::vector<float> RelativeCoordinates{Normalised.MouseX,
                                                   Normalised.MouseY};
      RS.RenderQueue->Enqueue(CursorMovementEvent(
          CursorPos, RelativeCoordinates, ThreadNumber, ManagedDevice));

      // same continuous-update rationale as TranslateRawCursor's mouse path,
      // for a held right trigger dragging the stick across a UI element.
      // a hold repeat, so the UI never reads it as the press firing again
      if (TriggerStates[RightTriggerSlot]) {
        RS.RenderQueue->Enqueue(PressActionCommand(Normalised, false, true));
      }

      UpdateSelectDrag();
    }

    // orbit motion - driven directly by stick deflection at a fixed
    // radians/sec rate, deliberately independent of CursorSensitivity /
    // RelativeMotionScale above (see ControllerOrbitSensitivity comment in
    // InputTranslator.h for why those were the wrong source for this)
    if (StickX != 0.f || StickY != 0.f) {
      RelativeMotion =
          Vec2(StickX * ControllerOrbitSensitivity * DeltaTime,
                         StickY * ControllerOrbitSensitivity * DeltaTime);
    }
  }

  CursorPos[0] = std::clamp(CursorPos[0], 0.f, ViewPortWidth);
  CursorPos[1] = std::clamp(CursorPos[1], 0.f, ViewPortHeight);
}

Vec2 InputTranslator::GetRelativeMotion() { return RelativeMotion; }

bool InputTranslator::HasRelativeMotion() {
  return RelativeMotion != Vec2(0.f, 0.f);
}

bool InputTranslator::IsMouseButtonDown(Uint8 SdlButton) const {
  if (SdlButton == 0 || SdlButton >= MouseButtonCount) {
    return false;
  }
  return MouseButtonStates[SdlButton];
}

bool InputTranslator::HoldingRMBorLT() const {
  return MouseButtonStates[SDL_BUTTON_RIGHT] || TriggerStates[LeftTriggerSlot];
}

// shift on a keyboard, Y on a pad. Y is read straight out of ButtonStates for
// the same reason LB/RB are (see IsShoulderHeld) - every pad button that is
// down is tracked there whether or not a GameAction claims it, and nothing
// claims Y
bool InputTranslator::HoldingAdditiveSelect() const {
  if (AdditiveSelectKeyHeld) {
    return true;
  }

  if (ManagedDevice == nullptr ||
      ManagedDevice->InputType != InputDeviceType::CONTROLLER) {
    return false;
  }

  return ButtonStates.contains(static_cast<Uint8>(SDL_GAMEPAD_BUTTON_NORTH));
}

// ButtonStates tracks every pad button thats currently down regardless of
// whether its bound to a GameAction (see TranslateRawButton), so LB/RB can be
// read here even though neither is in PadButtonBindings
bool InputTranslator::IsShoulderHeld(bool LeftShoulder) const {
  if (ManagedDevice == nullptr ||
      ManagedDevice->InputType != InputDeviceType::CONTROLLER) {
    return false;
  }

  const SDL_GamepadButton Shoulder = LeftShoulder
                                        ? SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
                                        : SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
  return ButtonStates.contains(static_cast<Uint8>(Shoulder));
}

int InputTranslator::GetMouseWheelY() {
  return static_cast<int>(std::lround(ScrollWheelY));
}

float InputTranslator::GetPreciseMouseWheelY() const { return ScrollWheelY; }

std::vector<float> InputTranslator::GetViewPortDimensions() {
  return std::vector<float>{ViewPortWidth, ViewPortHeight};
}

void InputTranslator::ResizeViewPortDimensions(ResizedViewPortEvent Event) {
  // keep the cursor where it was proportionally rather than letting it jump
  if (ViewPortWidth > 0.f && ViewPortHeight > 0.f && Event.X > 0.f &&
      Event.Y > 0.f) {
    CursorPos[0] = (CursorPos[0] / ViewPortWidth) * Event.X;
    CursorPos[1] = (CursorPos[1] / ViewPortHeight) * Event.Y;
  }

  ViewPortWidth = Event.X;
  ViewPortHeight = Event.Y;
}

std::vector<float> InputTranslator::GetScreenDimensions() {
  return ScreenDimensions;
}
