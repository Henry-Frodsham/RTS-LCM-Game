// Copyright (c) 2025 Henry Frodsham
#pragma once

// one of the interaction wheel's buttons was pressed, on the main thread,
// and sent to the instance's inbox. Slot is the button's place on the wheel
// as it was last opened, which InteractionWheel maps back to the option it
// was showing there
struct WheelSlotPressedCommand {
  int Slot;
  explicit WheelSlotPressedCommand(int Index) : Slot(Index) {}
};

// the city naming prompt (CityNamePrompt) was answered, on the main thread:
// its OK button, or enter in its name box, confirms the name typed, and its
// cancel button drops the city
struct CityNameConfirmedCommand {};
struct CityNameCancelledCommand {};

// the road prompt (RoadPrompt) asked "Build road?", and its CONFIRM or CANCEL
// button was pressed, on the main thread
struct RoadBuildConfirmedCommand {};
struct RoadBuildCancelledCommand {};
