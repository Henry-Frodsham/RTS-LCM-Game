// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "TestThreadIds.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UiDump.h"

namespace {
using nlohmann::json;

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}

// a button of this test's own, drawn and laid out, and the name of its box
struct Button {
  // first, so the render system is up before the button asks it for anything
  OverlayController& Control = Overlays();
  int Thread = NextTestThread();
  GenericButton Made{"dump_button", "Ready", std::vector<float>{0.5f, 0.2f},
                     nullptr, [](EventQueue&, float, float) {}, nullptr,
                     Thread};
  std::string Box = "dump_button_" + std::to_string(Thread);

  Button() { Settle(); }
  // what the queue holds is drawn, and laid out as a frame does it
  void Settle() const {
    RenderSystem::GetInstance().RenderQueue->Dispatch();
    Control.FindDrawn(Box)->GetContext()->Update();
  }
  // its entry in a dump, or null
  static const json* In(const json& Dump, const std::string& Name) {
    for (const json& Overlay : Dump["overlays"]) {
      if (!Overlay.contains("elements")) continue;
      for (const json& Element : Overlay["elements"]) {
        if (Element["name"] == Name) return &Element;
      }
    }
    return nullptr;
  }
};
}  // namespace

TEST_CASE("DumpUi - a shown element is listed with the box the model gives it "
          "and the box RmlUi laid out, and they agree") {
  Button Each;
  const json Dump = DumpUi(Overlays());
  const json* Box = Button::In(Dump, Each.Box);
  REQUIRE(Box != nullptr);
  CHECK_EQ((*Box)["model"]["shows"], true);
  CHECK_EQ((*Box)["drawn"]["shows"], true);
  CHECK_EQ((*Box)["diverged"], false);
  CHECK_GT((*Box)["drawn"]["width"].get<float>(), 0.f);
  const float Wide = (*Box)["model"]["width"].get<float>();
  CHECK_EQ((*Box)["drawn"]["width"].get<float>(),
           doctest::Approx(Wide).epsilon(0.05));
  // its caption is listed under it
  const json* Text = Button::In(Dump, "dump_button_text_" +
                                          std::to_string(Each.Thread));
  REQUIRE(Text != nullptr);
  CHECK_EQ((*Text)["caption"], "Ready");
}

TEST_CASE("DumpUi - an element hidden in the model and in RmlUi is left "
          "out, and the hiding is in the trail") {
  Button Each;
  Each.Made.ChangeVisibility(false);
  Each.Settle();
  const json Dump = DumpUi(Overlays());
  CHECK_EQ(Button::In(Dump, Each.Box), nullptr);
  bool Told = false;
  for (const json& Note : Dump["trail"]) {
    Told = Told || Note["what"] == "hide " + Each.Box;
  }
  CHECK(Told);
}

TEST_CASE("DumpUi - an element RmlUi shows against the model's word is "
          "marked diverged") {
  Button Each;
  Overlays().FindDrawn(Each.Box)->SetProperty("display", "none");
  Each.Settle();
  const json Dump = DumpUi(Overlays());
  const json* Box = Button::In(Dump, Each.Box);
  REQUIRE(Box != nullptr);  // the model still shows it
  CHECK_EQ((*Box)["model"]["shows"], true);
  CHECK_EQ((*Box)["drawn"]["shows"], false);
  CHECK_EQ((*Box)["diverged"], true);
}

TEST_CASE("DumpUi - the trail keeps the latest events with their frames, "
          "oldest dropped") {
  Button Each;
  OverlayController& Controller = Overlays();
  Controller.AdvanceCaret(0.f);
  Controller.AdvanceCaret(0.f);
  for (int i = 0; i < 400; ++i) {
    Each.Made.ChangeVisibility(i % 2 == 0);
  }
  RenderSystem::GetInstance().RenderQueue->Dispatch();
  CHECK_EQ(Controller.Trail().size(), 256);
  CHECK_EQ(Controller.Trail().back().Frame, Controller.Frames());
  const json Dump = DumpUi(Controller);
  CHECK_EQ(Dump["trail"].size(), 256);
  CHECK_EQ(Dump["frame"], Controller.Frames());
  CHECK_GE(Controller.Frames(), 2);
}
