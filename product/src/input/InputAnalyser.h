// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <unordered_map>
#include <vector>

#include "input/FrameRateAverage.h"
#include "input/InputDevice.h"
#include "input/InputTranslator.h"
#include "input/Metrics.h"
#include "render/RenderSystem.h"

// a debug overlay visible only when built in debug
// shows the activity of input devices

// class used to gather metrics of registered input devices and manage a unique
// overlay for each
class InputAnalyser {
 private:
  InputAnalyser();

  std::vector<InputTranslator*> Translators;
  std::unordered_map<InputMetric, InputTranslator*> InputMetrics;
  FrameRateAverage FrameRate;

 public:
  static InputAnalyser& GetInstance();

  void RegisterNew(InputTranslator* NewTranslator);

  void Update(float DeltaTime);
};
