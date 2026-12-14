// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <atomic>

#include "instance/Player.h"

// stores which input device it is to control how the input should be read
enum InputDeviceType { NONE, KBM, CONTROLLER };

// binds a device to a specific player using a device
struct InputDevice {
  // the pad driving this device, opened and closed by InputListener. null
  // for the keyboard and mouse, and for a pad's seat while it is parked
  SDL_Gamepad* Controller;

  InputDeviceType InputType;

  // the additive modifier (shift, or Y on a pad) is held, kept up to date by
  // the device's InputTranslator for UI that reads it from another thread
  std::atomic<bool> AdditiveHeld{false};

  InputDevice(SDL_Gamepad* Pad, InputDeviceType Type)
      : Controller(Pad), InputType(Type) {}
};
