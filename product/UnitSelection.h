// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <cstddef>  // NOLINT(build/include_order)
#include <vector>   // NOLINT(build/include_order)

#include "ECSHelper.h"

// the units one player has selected, as the simulation last reported them.
//
// the selection itself is the simulation's (SelectedComponent): a click, a
// box drag and BACK are commands to it (WorldEvent.h), and it answers each
// with the player's whole selection (SelectionResult), which ReplaceWith
// copies in here. the interaction wheel reads this copy to know what its
// orders are for and what the path preview is drawn from.
//
// this used to hold the selection itself and ask the simulation to approve
// each member through a callback; a click on somebody else's unit was told
// apart by reading the registry from the instance thread
class UnitSelection {
 public:
  explicit UnitSelection(ECSHelper* Interactor);

  bool Contains(entt::entity Entity) const;
  bool IsEmpty() const { return Selected.empty(); }
  std::size_t Size() const { return Selected.size(); }

  // the entity that stands in for the group where only one will do - the path
  // preview draws one line, not one per unit. the longest selected, as the
  // simulation orders the selection, so it doesnt wander between frames while
  // units are added
  entt::entity Lead() const;

  const std::vector<entt::entity>& Entities() const { return Selected; }

  // the selection as the simulation reported it, longest selected first
  void ReplaceWith(std::vector<entt::entity> Reported);

  // empty the set without telling the simulation. for the case where the
  // entities are on their way out anyway - there is no material left to
  // restore on something that is being destroyed
  void Reset() { Selected.clear(); }

  // drop handles the registry has since destroyed. combat kills units out
  // from under a selection, and a stale handle is not safe to ask about
  // components, so this runs before anything walks the set.
  //
  // still reads the registry from the instance thread (see 2.1e in
  // documents/SoftRestartPlan.md) until the simulation reports deaths in the
  // selection itself
  void PruneDestroyed();

 private:
  ECSHelper* Factory;

  // insertion ordered rather than a set - Lead() means "the first one still
  // here", and a selection is a handful of units, not a collection worth
  // hashing
  std::vector<entt::entity> Selected;
};
