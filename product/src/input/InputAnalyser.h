// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <vector>

#include "engine/input/FrameRateAverage.h"
#include "engine/input/InputDevice.h"
#include "engine/render/RenderSystem.h"
#include "input/InputTranslator.h"

// the frame rate, shown in an overlay of each registered input device's own
class InputAnalyser {
 private:
  InputAnalyser();

  std::vector<InputTranslator*> Translators;
  FrameRateAverage FrameRate;

 public:
  static InputAnalyser& GetInstance();

  void RegisterNew(InputTranslator* NewTranslator);

  void Update(float DeltaTime);
};
