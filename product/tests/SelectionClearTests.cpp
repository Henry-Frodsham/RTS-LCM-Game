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

// clicking away from your units used to empty the selection. it does not any
// more - that click is an order to face - and emptying it is BACK's job
// instead (Q on a keyboard, B on a pad). these cover the swap from both
// sides, since getting either half wrong loses the player their group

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
  Player Owner{1};

  InputTranslator* Translator;
  InteractionWheel* Wheel;

  WheelFixture() {
    RenderSystem::GetInstance().Init();
    const int ThreadNumber = NextThreadNumber();
    Translator = new InputTranslator(&Device, 800.f, 600.f, ThreadNumber,
                                     {800.f, 600.f});
    Wheel = new InteractionWheel(Translator, ThreadNumber, &Factory, &Owner);
  }

  ~WheelFixture() {
    delete Wheel;
    delete Translator;
  }

  // puts one owned unit into the wheel's selection, the same round trip a
  // click on it would take: the wheel asks, ECSHelper approves, the answer
  // comes back over the notify queue
  entt::entity SelectAUnit(const std::string& Name) {
    const entt::entity Unit = Registry.create();
    Registry.emplace<OwnershipComponent>(Unit, 1, &Owner);
    Registry.emplace<MeshComponent>(Unit, "mesh");
    // standing at the origin on a surface facing +Y, so turning it to look
    // at a point is a turn in the XZ plane
    Registry.emplace<TransformComponent>(Unit, Vec3::Zero(), Vec3::UnitY());
    Registry.emplace<FacingComponent>(Unit, Vec3(0.f, 0.f, 1.f));

    Wheel->ForeignNotifQueue->Enqueue(NotifyEntityResult(Unit, false));
    Wheel->UpdateAndWarmupContext();
    Factory.FactoryQueue->Dispatch();
    Wheel->UpdateAndWarmupContext();

    return Unit;
  }
};
}  // namespace

TEST_CASE("Selection clearing - a click on open ground leaves the selection "
         "alone") {
  WheelFixture Fixture;
  Fixture.SelectAUnit("clear_ground_unit");
  REQUIRE(Fixture.Wheel->HasSelection());

  // exactly what PlayerGeneralControl sends after a click that hit terrain
  // and nothing else
  Fixture.Wheel->ForeignNotifQueue->Enqueue(
      NotifyRayResult(Ogre::Vector3f(5.f, 0.f, 0.f),
                      Ogre::Vector3f(0.f, 1.f, 0.f), BiomeType::Plains));
  Fixture.Wheel->UpdateAndWarmupContext();

  CHECK(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - a click on open ground turns the selection "
         "to face it") {
  WheelFixture Fixture;
  const entt::entity Unit = Fixture.SelectAUnit("face_ground_unit");
  REQUIRE(Fixture.Wheel->HasSelection());

  Fixture.Wheel->ForeignNotifQueue->Enqueue(
      NotifyRayResult(Ogre::Vector3f(5.f, 0.f, 0.f),
                      Ogre::Vector3f(0.f, 1.f, 0.f), BiomeType::Plains));
  Fixture.Wheel->UpdateAndWarmupContext();
  Fixture.Factory.FactoryQueue->Dispatch();

  FacingComponent* Facing =
      Fixture.Factory.TryGetComponent<FacingComponent>(Unit);
  REQUIRE(Facing != nullptr);
  // started facing +Z, ordered to look at +X
  CHECK(Facing->Forward.x == doctest::Approx(1.f));
}

TEST_CASE("Selection clearing - a click on somebody else's unit leaves the "
         "selection alone") {
  WheelFixture Fixture;
  Fixture.SelectAUnit("clear_enemy_unit");
  REQUIRE(Fixture.Wheel->HasSelection());

  Player Rival(2);
  const entt::entity Enemy = Fixture.Registry.create();
  Fixture.Registry.emplace<OwnershipComponent>(Enemy, 2, &Rival);
  Fixture.Registry.emplace<MeshComponent>(Enemy, "mesh");

  Fixture.Wheel->ForeignNotifQueue->Enqueue(NotifyEntityResult(
      Enemy, false, Ogre::Vector3f(5.f, 0.f, 0.f), true));
  Fixture.Wheel->UpdateAndWarmupContext();

  CHECK(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK empties the selection") {
  WheelFixture Fixture;
  Fixture.SelectAUnit("back_clears_unit");
  REQUIRE(Fixture.Wheel->HasSelection());

  const ActionContext Context(0.5f, 0.5f, true, 0, nullptr);
  Fixture.Wheel->OnBackActionCommand(BackActionCommand(Context));

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK empties a selection holding several "
         "units at once") {
  WheelFixture Fixture;
  Fixture.SelectAUnit("back_many_a");
  Fixture.SelectAUnit("back_many_b");
  Fixture.SelectAUnit("back_many_c");
  REQUIRE(Fixture.Wheel->HasSelection());

  const ActionContext Context(0.5f, 0.5f, true, 0, nullptr);
  Fixture.Wheel->OnBackActionCommand(BackActionCommand(Context));

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK with nothing selected is harmless") {
  WheelFixture Fixture;
  REQUIRE_FALSE(Fixture.Wheel->HasSelection());

  const ActionContext Context(0.5f, 0.5f, true, 0, nullptr);
  CHECK_NOTHROW(
      Fixture.Wheel->OnBackActionCommand(BackActionCommand(Context)));
  CHECK_FALSE(Fixture.Wheel->HasSelection());
}
