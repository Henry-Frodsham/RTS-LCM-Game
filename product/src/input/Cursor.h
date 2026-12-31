// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "engine/render/RenderSystem.h"
#include "input/InputTranslator.h"

class Cursor {
 public:
  // shows or hides a pad's cursor. nothing calls it yet: it used to be
  // subscribed to ChangeCursorVisibilityEvent, which nothing sent
  void ChangeVisibility(bool Visible);

  Cursor(InputTranslator* ControlingDevice, int CursorNumber);

  void Update();

 private:
  InputTranslator* DeviceState;

  int CursorID;
};
