// Copyright (c) 2026 Henry Frodsham
#include "ui/UnitSelection.h"

#include <algorithm>
#include <utility>
#include <vector>

bool UnitSelection::Contains(entt::entity Entity) const {
  return std::find(Selected.begin(), Selected.end(), Entity) != Selected.end();
}

entt::entity UnitSelection::Lead() const {
  return Selected.empty() ? entt::null : Selected.front();
}

void UnitSelection::ReplaceWith(std::vector<entt::entity> Reported) {
  Selected = std::move(Reported);
}
