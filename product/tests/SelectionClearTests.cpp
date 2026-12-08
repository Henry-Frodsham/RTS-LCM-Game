// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <string>
#include <vector>

#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "InteractionWheel.h"
#include "InputTranslator.h"
#include "Player.h"
#include "RenderSystem.h"

// BACK (Q on a keyboard, B on a pad) is what empties the selection: a click
// away from your units is an order to face (see ClickSelectionTests.cpp).
// these cover the interaction wheel's side of that: it passes the gesture to
// the simulation as a command, and its selection only changes when the
// simulation's answer comes back

namespace {
// thread numbers are baked into every overlay name an InputTranslator and an
// InteractionWheel create, and ogre refuses a second element by the same
// name. starting well clear of the numbers real instances and other tests use
// keeps these from colliding with anything
int NextThreadNumber() {
  static int Next = 720;
  return Next++;
}

struct WheelFixture {
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  ECSHelper Factory{&Registry, &Reporter,
                    RenderSystem::GetInstance().LinksForSimulation()};

  // the wheel's thread number is also its player's id in the simulation
  int PlayerId;
  Player* Owner;
  InputTranslator* Translator;
  InteractionWheel* Wheel;

  WheelFixture() {
    RenderSystem::GetInstance().Init();
    PlayerId = NextThreadNumber();
    Owner = new Player(PlayerId);
    Translator = new InputTranslator(&Device, 800.f, 600.f, PlayerId,
                                     {800.f, 600.f});
    Wheel = new InteractionWheel(Translator, PlayerId, &Factory, Owner);
  }

  ~WheelFixture() {
    delete Wheel;
    delete Translator;
    delete Owner;
  }

  // one frame of the instance, then one tick of the simulation, then the
  // next frame of the instance: the wheel sends whatever it was asked, the
  // simulation answers, and the wheel takes the answer
  void RoundTrip() {
    Wheel->UpdateAndWarmupContext();
    Factory.FactoryQueue->Dispatch();
    Wheel->UpdateAndWarmupContext();
  }

  entt::entity MakeUnit(int OwnerId) {
    const entt::entity Unit = Registry.create();
    Registry.emplace<OwnershipComponent>(Unit, OwnerId, Owner);
    Registry.emplace<SelectableComponent>(Unit, 0.01f, 0.1f);
    Registry.emplace<TransformComponent>(Unit, Vec3::Zero(), Vec3::UnitY());
    return Unit;
  }

  // puts one owned unit into the selection the way a box drag around it
  // would: the drag's result goes to the wheel, which passes it on
  entt::entity SelectAUnit() {
    const entt::entity Unit = MakeUnit(PlayerId);
    Wheel->ForeignNotifQueue->Enqueue(NotifyBoxSelectResult({Unit}, true));
    RoundTrip();
    return Unit;
  }

  void PressBack() {
    const ActionContext Context(0.5f, 0.5f, true, 0, nullptr);
    Wheel->OnBackActionCommand(BackActionCommand(Context));
  }
};
}  // namespace

TEST_CASE("Selection - the wheel's selection is what the simulation "
         "reports") {
  WheelFixture Fixture;
  const entt::entity Unit = Fixture.SelectAUnit();

  CHECK(Fixture.Wheel->HasSelection());
  CHECK(Fixture.Factory.SelectionOf(Fixture.PlayerId) ==
        std::vector<entt::entity>{Unit});
}

TEST_CASE("Selection - a box drag only changes the selection once the "
         "simulation has answered") {
  WheelFixture Fixture;
  const entt::entity Unit = Fixture.MakeUnit(Fixture.PlayerId);

  Fixture.Wheel->ForeignNotifQueue->Enqueue(
      NotifyBoxSelectResult({Unit}, false));
  Fixture.Wheel->UpdateAndWarmupContext();
  CHECK_FALSE(Fixture.Wheel->HasSelection());

  Fixture.Factory.FactoryQueue->Dispatch();
  Fixture.Wheel->UpdateAndWarmupContext();
  CHECK(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection - a box around only somebody else's unit selects "
         "nothing") {
  WheelFixture Fixture;
  const entt::entity Enemy = Fixture.MakeUnit(Fixture.PlayerId + 1000);

  Fixture.Wheel->ForeignNotifQueue->Enqueue(
      NotifyBoxSelectResult({Enemy}, false));
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK empties the selection") {
  WheelFixture Fixture;
  Fixture.SelectAUnit();
  REQUIRE(Fixture.Wheel->HasSelection());

  Fixture.PressBack();
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
  CHECK(Fixture.Factory.SelectionOf(Fixture.PlayerId).empty());
}

TEST_CASE("Selection clearing - BACK empties a selection holding several "
         "units at once") {
  WheelFixture Fixture;
  Fixture.SelectAUnit();
  Fixture.SelectAUnit();
  Fixture.SelectAUnit();
  REQUIRE(Fixture.Factory.SelectionOf(Fixture.PlayerId).size() == 3);

  Fixture.PressBack();
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK with nothing selected is harmless") {
  WheelFixture Fixture;
  REQUIRE_FALSE(Fixture.Wheel->HasSelection());

  CHECK_NOTHROW(Fixture.PressBack());
  CHECK_NOTHROW(Fixture.RoundTrip());
  CHECK_FALSE(Fixture.Wheel->HasSelection());
}
