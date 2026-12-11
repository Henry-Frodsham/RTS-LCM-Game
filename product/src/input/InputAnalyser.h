// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <vector>

#include "input/FrameRateAverage.h"
#include "input/InputDevice.h"
#include "input/InputTranslator.h"
#include "render/RenderSystem.h"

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
