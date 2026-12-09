// Copyright (c) 2025 Henry Frodsham
#pragma once

// one of the interaction wheel's buttons was pressed, on the render thread,
// and sent to the instance's inbox. Slot is the button's place on the wheel
// as it was last opened, which InteractionWheel maps back to the option it
// was showing there
struct WheelSlotPressedCommand {
  int Slot;
  explicit WheelSlotPressedCommand(int Index) : Slot(Index) {}
};
