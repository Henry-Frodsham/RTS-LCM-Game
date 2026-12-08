// Copyright (c) 2026 Henry Frodsham
#include "UnitSelection.h"

#include <algorithm>
#include <utility>
#include <vector>

UnitSelection::UnitSelection(ECSHelper* Interactor) : Factory(Interactor) {}

bool UnitSelection::Contains(entt::entity Entity) const {
  return std::find(Selected.begin(), Selected.end(), Entity) != Selected.end();
}

entt::entity UnitSelection::Lead() const {
  return Selected.empty() ? entt::null : Selected.front();
}

void UnitSelection::ReplaceWith(std::vector<entt::entity> Reported) {
  Selected = std::move(Reported);
}

// a destroyed handle is dropped outright - there is nothing left to put a
// material back on
void UnitSelection::PruneDestroyed() {
  if (!Factory) {
    return;
  }

  Selected.erase(std::remove_if(Selected.begin(), Selected.end(),
                                [this](entt::entity Entity) {
                                  return !Factory->IsValidEntity(Entity);
                                }),
                 Selected.end());
}
