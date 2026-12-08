// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "UnitSelection.h"

// UnitSelection is the instance's copy of the selection the simulation holds
// (see ClickSelectionTests.cpp for how the simulation changes it). all it has
// to do is take what it is told, answer questions about it, and drop units
// that have since died

namespace {
struct SelectionFixture {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  UnitSelection Selection{&Factory};
};
}  // namespace

TEST_CASE("UnitSelection - a fresh selection is empty and has no lead") {
  SelectionFixture Fixture;
  const UnitSelection& Selection = Fixture.Selection;

  CHECK(Selection.IsEmpty());
  CHECK(Selection.Size() == 0);
  // compared into a bool first - doctest's expression decomposition cannot
  // pick between entt::null's comparison operators on its own
  const bool HasNoLead = (Selection.Lead() == entt::null);
  CHECK(HasNoLead);
  CHECK_FALSE(Selection.Contains(entt::null));
}

TEST_CASE("UnitSelection - ReplaceWith takes the reported selection, and the "
         "first reported leads") {
  SelectionFixture Fixture;
  const entt::entity First = Fixture.Registry.create();
  const entt::entity Second = Fixture.Registry.create();

  Fixture.Selection.ReplaceWith({Second, First});

  CHECK(Fixture.Selection.Size() == 2);
  CHECK(Fixture.Selection.Contains(First));
  CHECK(Fixture.Selection.Contains(Second));
  CHECK(Fixture.Selection.Lead() == Second);
  CHECK(Fixture.Selection.Entities() ==
        std::vector<entt::entity>{Second, First});
}

TEST_CASE("UnitSelection - ReplaceWith replaces rather than adds") {
  SelectionFixture Fixture;
  const entt::entity Old = Fixture.Registry.create();
  const entt::entity New = Fixture.Registry.create();

  Fixture.Selection.ReplaceWith({Old});
  Fixture.Selection.ReplaceWith({New});

  CHECK(Fixture.Selection.Size() == 1);
  CHECK_FALSE(Fixture.Selection.Contains(Old));
  CHECK(Fixture.Selection.Lead() == New);

  Fixture.Selection.ReplaceWith({});
  CHECK(Fixture.Selection.IsEmpty());
}

TEST_CASE("UnitSelection - Reset empties the set") {
  SelectionFixture Fixture;
  Fixture.Selection.ReplaceWith(
      {Fixture.Registry.create(), Fixture.Registry.create()});

  Fixture.Selection.Reset();

  CHECK(Fixture.Selection.IsEmpty());
}

TEST_CASE("UnitSelection - PruneDestroyed drops handles the registry has "
         "thrown away and keeps the rest") {
  SelectionFixture Fixture;
  const entt::entity Casualty = Fixture.Registry.create();
  const entt::entity Survivor = Fixture.Registry.create();
  Fixture.Selection.ReplaceWith({Casualty, Survivor});

  Fixture.Registry.destroy(Casualty);
  Fixture.Selection.PruneDestroyed();

  CHECK(Fixture.Selection.Size() == 1);
  CHECK(Fixture.Selection.Contains(Survivor));
  CHECK(Fixture.Selection.Lead() == Survivor);
}
