// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "CommonGameObjectComponents.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "Player.h"
#include "SimMath.h"
#include "TransformComponent.h"
#include "UnitComponents.h"

// a unit shows its health bar and facing arrow while it is selected or has
// recently been in a fight. that rule reads two pieces of registry state, and
// these cover the half of it that is reachable without a running world: that
// selecting and deselecting a unit actually puts SelectedComponent into the
// registry and takes it out again, since the rule is worthless if the state
// it reads is never written.
//
// the combat half is set in WorldManager's combat pass and aged out in
// RefreshUnitIndicators, neither of which can be reached from outside
// WorldManager - the component's own behaviour is covered below instead

namespace {
// what the select commands insist on before they will select something: an
// owner to check, and a pick shape standing somewhere (only a selectable
// entity is one). a selection also queues a material change for the render
// side, which nothing here dispatches
entt::entity MakeSelectableEntity(entt::registry* Registry, Player* Owner,
                                  int PlayerID) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<OwnershipComponent>(Entity, PlayerID, Owner);
  Registry->emplace<SelectableComponent>(Entity, 0.01f, 0.1f);
  Registry->emplace<TransformComponent>(Entity, Vec3::Zero(), Vec3::UnitY());
  return Entity;
}

// PlayerId clicks straight down onto the entity MakeSelectableEntity made
void ClickOnIt(ECSHelper* Factory, int PlayerId, bool Additive) {
  Factory->CommandQueue->Enqueue(SelectAtCursorCommand(
      PlayerId, SimRay(Vec3(0.f, 1.f, 0.f), -Vec3::UnitY()), Additive));
  Factory->CommandQueue->Dispatch();
}
}  // namespace

TEST_CASE("Indicator policy - selecting a unit records who selected it") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(4);

  const entt::entity Entity = MakeSelectableEntity(&Registry, &Owner, 4);

  ClickOnIt(&Factory, 4, false);

  SelectedComponent* Selected =
      Factory.TryGetComponent<SelectedComponent>(Entity);
  REQUIRE(Selected != nullptr);
  // the player id, not a bare tag - a bar held open by a selection is private
  // to the player who made it
  CHECK(Selected->PlayerID == 4);
}

TEST_CASE("Indicator policy - deselecting a unit takes the record away "
         "again") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);

  const entt::entity Entity = MakeSelectableEntity(&Registry, &Owner, 1);

  ClickOnIt(&Factory, 1, false);
  REQUIRE(Factory.TryGetComponent<SelectedComponent>(Entity) != nullptr);

  Factory.CommandQueue->Enqueue(ClearSelectionCommand(1));
  Factory.CommandQueue->Dispatch();

  CHECK(Factory.TryGetComponent<SelectedComponent>(Entity) == nullptr);
}

TEST_CASE("Indicator policy - a rejected selection records nothing, so an "
         "enemy unit never shows a bar for the wrong player") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Rival(2);

  const entt::entity Enemy = MakeSelectableEntity(&Registry, &Rival, 2);

  ClickOnIt(&Factory, 1, false);

  CHECK(Factory.TryGetComponent<SelectedComponent>(Enemy) == nullptr);
}

TEST_CASE("Indicator policy - selecting an already selected unit leaves one "
         "record, not two") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(3);

  const entt::entity Entity = MakeSelectableEntity(&Registry, &Owner, 3);

  // without the add modifier: with it, a second click would take the unit
  // back out
  for (int Attempt = 0; Attempt < 3; ++Attempt) {
    ClickOnIt(&Factory, 3, false);
  }

  SelectedComponent* Selected =
      Factory.TryGetComponent<SelectedComponent>(Entity);
  REQUIRE(Selected != nullptr);
  CHECK(Selected->PlayerID == 3);
  CHECK(Factory.SelectionOf(3) == std::vector<entt::entity>{Entity});
}

TEST_CASE("Indicator policy - clearing a selection that was never made is "
         "harmless") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);

  const entt::entity Entity = MakeSelectableEntity(&Registry, &Owner, 1);

  Factory.CommandQueue->Enqueue(ClearSelectionCommand(1));
  CHECK_NOTHROW(Factory.CommandQueue->Dispatch());
  CHECK(Factory.TryGetComponent<SelectedComponent>(Entity) == nullptr);
}

TEST_CASE("Indicator policy - the combat window carries the seconds it was "
         "opened with") {
  entt::registry Registry;
  const entt::entity Entity = Registry.create();

  Registry.emplace<InCombatComponent>(Entity, 3.f);
  REQUIRE(Registry.all_of<InCombatComponent>(Entity));
  CHECK(Registry.get<InCombatComponent>(Entity).Remaining ==
        doctest::Approx(3.f));
}

TEST_CASE("Indicator policy - being hit again restarts the window rather "
         "than stacking a second one") {
  entt::registry Registry;
  const entt::entity Entity = Registry.create();

  // emplace_or_replace is what the combat pass uses, so a unit under
  // sustained attack keeps its indicators up for the full window after the
  // LAST hit rather than the first
  Registry.emplace_or_replace<InCombatComponent>(Entity, 3.f);
  Registry.get<InCombatComponent>(Entity).Remaining = 0.4f;
  Registry.emplace_or_replace<InCombatComponent>(Entity, 3.f);

  CHECK(Registry.get<InCombatComponent>(Entity).Remaining ==
        doctest::Approx(3.f));
}
