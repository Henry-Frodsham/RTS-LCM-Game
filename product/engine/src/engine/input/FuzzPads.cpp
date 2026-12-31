// Copyright (c) 2026 Henry Frodsham
#include "engine/input/FuzzPads.h"

int FuzzPads::Plug(int Count) {
  while (static_cast<int>(Pads.size()) < Count) {
    SDL_VirtualJoystickDesc Desc;
    SDL_INIT_INTERFACE(&Desc);
    Desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    Desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    Desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    Desc.name = "fuzz pad";
    const SDL_JoystickID Id = SDL_AttachVirtualJoystick(&Desc);
    if (Id == 0) break;
    SDL_Joystick* Joystick = SDL_OpenJoystick(Id);
    if (Joystick == nullptr) {
      SDL_DetachVirtualJoystick(Id);
      break;
    }
    Pads.push_back({Id, Joystick});
  }
  return static_cast<int>(Pads.size());
}

void FuzzPads::Unplug(std::size_t Index) {
  if (Index >= Pads.size()) return;
  SDL_CloseJoystick(Pads[Index].Joystick);
  SDL_DetachVirtualJoystick(Pads[Index].Id);
  Pads.erase(Pads.begin() + static_cast<std::ptrdiff_t>(Index));
}

void FuzzPads::UnplugAll() {
  while (!Pads.empty()) Unplug(Pads.size() - 1);
}

void FuzzPads::Play(FuzzRandom* Random) {
  if (Pads.empty()) return;
  const Pad& Chosen = Pads[Random->Roll(static_cast<uint32_t>(Pads.size()))];
  if (Random->Roll(3) == 0) {
    const int Axis = static_cast<int>(Random->Roll(SDL_GAMEPAD_AXIS_COUNT));
    const int Value = static_cast<int>(Random->Roll(65536)) - 32768;
    SDL_SetJoystickVirtualAxis(Chosen.Joystick, Axis,
                               static_cast<Sint16>(Value));
  } else {
    const int Button = static_cast<int>(Random->Roll(SDL_GAMEPAD_BUTTON_COUNT));
    SDL_SetJoystickVirtualButton(Chosen.Joystick, Button,
                                 SDL_GetJoystickButton(Chosen.Joystick,
                                                       Button) == 0);
  }
}

void FuzzPads::PressA(bool Down) {
  for (const Pad& Each : Pads) {
    SDL_SetJoystickVirtualButton(Each.Joystick, SDL_GAMEPAD_BUTTON_SOUTH,
                                 Down);
  }
}
