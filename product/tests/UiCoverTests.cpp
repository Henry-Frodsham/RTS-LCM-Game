// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "engine/core/CameraSnapshot.h"
#include "engine/core/ErrorReporter.h"
#include "input/ActionCommand.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "instance/PlayerGeneralControl.h"
#include "engine/render/RenderSystem.h"
#include "sim/ECSHelper.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/InteractionWheel.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/OverlayName.h"

// a press on the player's UI is the UI's: the render side sends each player
// where their UI showed (CameraFrameEvent::UiCover), and a select gesture
// that begins there selects nothing behind it

namespace {
int NextThreadNumber() {
  return NextTestThread();
}

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// a player's select gesture, with the simulation's queue it sends to
struct Gesture {
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  EventBus Bus;
  EventQueue Inbox{&Bus};
  int PlayerId = NextThreadNumber();
  Player Owner{PlayerId};
  InputTranslator Translator{&Device, 800.f, 600.f, PlayerId, {800.f, 600.f}};
  InteractionWheel Wheel{&Translator, PlayerId, &Factory, &Owner};
  PlayerGeneralControl Control{&Translator, &Inbox, &Wheel};

  // the UI showed over Cover in the latest frame
  void Frame(std::vector<ScreenRect> Cover) {
    Control.OnCameraFrame(CameraFrameEvent(CameraSnapshot{}, nullptr,
                                           std::move(Cover)));
  }

  // a select gesture from one point to another, and how many selections
  // it sent the simulation
  size_t Select(float FromX, float FromY, float ToX, float ToY) {
    Factory.LocalQueue->Take();
    const bool Box = FromX != ToX || FromY != ToY;
    const auto At = [this](float X, float Y) {
      return ActionContext(X, Y, true, PlayerId, nullptr);
    };
    Control.OnSelectDrag(DragSelectCommand(At(FromX, FromY), FromX, FromY,
                                           DragPhase::Begin, false, false));
    if (Box) {
      Control.OnSelectDrag(DragSelectCommand(At(ToX, ToY), FromX, FromY,
                                             DragPhase::Update, false, true));
    }
    Control.OnSelectDrag(DragSelectCommand(At(ToX, ToY), FromX, FromY,
                                           DragPhase::End, false, Box));
    return Factory.LocalQueue->Take().size();
  }

  size_t Click(float X, float Y) { return Select(X, Y, X, Y); }
};

const ScreenRect kPanel{0.1f, 0.1f, 0.2f, 0.2f};
}  // namespace

TEST_CASE("UI cover - a player's visible, drawn top level UI, and nothing "
          "hidden, inside another element, transparent or another's") {
  OverlayController& Control = Overlays();
  const int Thread = NextThreadNumber();
  const std::string Own = PlayerOverlayName(Thread);
  const std::string Other = PlayerOverlayName(Thread + 1000);
  // element names are shared by every overlay
  const std::string Id = "T" + std::to_string(Thread) + "_";
  Control.CreateOverlay(CreateOverlayEvent(Own));
  Control.CreateOverlay(CreateOverlayEvent(Other));
  const auto Box = [&](float At, float Size, const std::string& Name,
                        const std::string& Overlay) {
    Control.AddBox(OverlayAddBoxEvent({At, At}, {Size, Size}, Id + Name,
                                      "#404040", Overlay));
  };
  Box(0.1f, 0.3f, "C_shown", Own);
  Box(0.5f, 0.1f, "C_hidden", Own);
  Control.SetVisible(Id + "C_hidden", false);
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      Id + "C_shown", Id + "C_child", "hi", "WHITE", {0.f, 0.f},
      {0.1f, 0.02f}));
  Control.AddText(OverlayAddTextEvent({0.6f, 0.6f}, {0.1f, 0.05f},
                                      Id + "C_text", "WHITE", Own, "loose"));
  Box(0.7f, 0.1f, "C_theirs", Other);

  const std::vector<ScreenRect> Cover = Control.CoverOf(Thread);
  REQUIRE_EQ(Cover.size(), 1);
  CHECK(Cover[0].Left == doctest::Approx(0.1f));
  CHECK(Cover[0].Top == doctest::Approx(0.1f));
  CHECK(Cover[0].Width == doctest::Approx(0.3f));
  CHECK(Cover[0].Height == doctest::Approx(0.3f));

  CHECK(Control.CoverOf(Thread + 2000).empty());
}

TEST_CASE("UI cover - a click on the UI selects nothing behind it, and one "
          "beside it does") {
  Gesture Player;
  Player.Frame({kPanel});
  CHECK_EQ(Player.Click(0.2f, 0.2f), 0);
  // its edge is the UI's too
  CHECK_EQ(Player.Click(0.1f, 0.3f), 0);
  CHECK_EQ(Player.Click(0.6f, 0.6f), 1);
}

TEST_CASE("UI cover - a box dragged from the UI selects nothing, though it "
          "ends in the world; one dragged from the world over it does") {
  Gesture Player;
  Player.Frame({kPanel});
  CHECK_EQ(Player.Select(0.2f, 0.2f, 0.8f, 0.8f), 0);
  CHECK_EQ(Player.Select(0.8f, 0.8f, 0.2f, 0.2f), 1);
}

TEST_CASE("UI cover - after a gesture the UI took, the next one in the "
          "world selects, and UI gone from the next frame blocks nothing") {
  Gesture Player;
  Player.Frame({kPanel});
  CHECK_EQ(Player.Click(0.2f, 0.2f), 0);
  CHECK_EQ(Player.Click(0.6f, 0.6f), 1);

  // a cancelled gesture forgets the UI it began on too
  Player.Control.OnSelectDrag(DragSelectCommand(
      ActionContext(0.2f, 0.2f, true, Player.PlayerId, nullptr), 0.2f, 0.2f,
      DragPhase::Begin, false, false));
  Player.Control.OnSelectDrag(DragSelectCommand(
      ActionContext(0.2f, 0.2f, true, Player.PlayerId, nullptr), 0.2f, 0.2f,
      DragPhase::Cancel, false, false));
  CHECK_EQ(Player.Click(0.6f, 0.6f), 1);

  Player.Frame({});
  CHECK_EQ(Player.Click(0.2f, 0.2f), 1);
}
