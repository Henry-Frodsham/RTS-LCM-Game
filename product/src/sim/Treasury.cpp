// Copyright (c) 2026 Henry Frodsham
#include "sim/Treasury.h"

namespace {
Treasury& Of(entt::registry* Registry) {
  if (Treasury* Found = Registry->ctx().find<Treasury>()) return *Found;
  return Registry->ctx().emplace<Treasury>();
}
}  // namespace

void SetStartingMoney(entt::registry* Registry, int64_t Starting) {
  Of(Registry).Starting = Starting;
}

int64_t MoneyOf(const entt::registry& Registry, int32_t PlayerId) {
  const Treasury* Found = Registry.ctx().find<Treasury>();
  if (Found == nullptr) return 0;
  const auto Player = Found->Money.find(PlayerId);
  return Player == Found->Money.end() ? Found->Starting : Player->second;
}

void AddMoney(entt::registry* Registry, int32_t PlayerId, int64_t Amount) {
  Treasury& Books = Of(Registry);
  Books.Money.try_emplace(PlayerId, Books.Starting).first->second += Amount;
}

void ClearMoney(entt::registry* Registry) {
  if (Treasury* Books = Registry->ctx().find<Treasury>()) {
    Books->Money.clear();
  }
}

bool Spend(entt::registry* Registry, int32_t PlayerId, int64_t Amount) {
  if (Amount == 0) return true;
  if (MoneyOf(*Registry, PlayerId) < Amount) return false;
  AddMoney(Registry, PlayerId, -Amount);
  return true;
}
