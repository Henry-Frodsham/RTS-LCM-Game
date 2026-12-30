// Copyright (c) 2025 Henry Frodsham
#include "input/InputAnalyser.h"

#include <string>

#include "ui/ScreenLayout.h"

InputAnalyser::InputAnalyser() {}

// an FPS counter in an overlay of the device's own, at the left just below
// the game's top bar
void InputAnalyser::RegisterNew(InputTranslator* NewTranslator) {
  Translators.push_back(NewTranslator);
  const std::string Number = std::to_string(Translators.size());

  RenderSystem& Renderer = RenderSystem::GetInstance();
  Renderer.RenderQueue->Enqueue(
      CreateOverlayEvent("DEBUG_" + Number, NewTranslator->ManagedDevice));
  Renderer.RenderQueue->Enqueue(OverlayAddTextEvent(
      {0.01f, kTopBarHeight + 0.005f}, {1.f, 1.f}, "M_FPS" + Number, "RED",
      "DEBUG_" + Number, "FPS - 0"));
}

// the counter, each time the average frame rate is new
void InputAnalyser::Update(float DeltaTime) {
  if (!FrameRate.AddFrame(DeltaTime)) {
    return;
  }
  RenderSystem& Renderer = RenderSystem::GetInstance();
  for (std::size_t i = 0; i < Translators.size(); i++) {
    const std::string Number = std::to_string(i + 1);
    Renderer.RenderQueue->Enqueue(OverlayEditTextEvent(
        "M_FPS" + Number, "DEBUG_" + Number, {-1.f, -1.f}, {-1.f, -1.f},
        "USE_OLD",
        fmt::format("FPS - {:.0f} ({:.2f} ms)", FrameRate.Fps(),
                    FrameRate.FrameMs())));
  }
}

InputAnalyser& InputAnalyser::GetInstance() {
  static InputAnalyser Instance;
  return Instance;
}
