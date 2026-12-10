// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

// calls the handlers subscribed to an event's type, on the publishing thread.
// handlers run outside the lock, so one may publish, subscribe or
// unsubscribe on the same bus. each type's handler list is copied on write,
// so a publish already under way keeps calling the list it started with
class EventBus {
 public:
  using SubscriptionId = uint64_t;

  EventBus() = default;
  EventBus(const EventBus&) = delete;
  EventBus& operator=(const EventBus&) = delete;

  // the returned id is only needed to unsubscribe
  template <typename EventType>
  SubscriptionId Subscribe(std::function<void(const EventType&)> Handler) {
    std::lock_guard<std::mutex> Lock(BusMutex);
    const SubscriptionId Id = NextId++;
    auto Updated = CopyHandlers(typeid(EventType));
    Updated->push_back({Id, [Handler = std::move(Handler)](const void* Event) {
                          Handler(*static_cast<const EventType*>(Event));
                        }});
    Handlers[typeid(EventType)] = std::move(Updated);
    return Id;
  }

  // does nothing for an id that isn't subscribed
  void Unsubscribe(SubscriptionId Id) {
    std::lock_guard<std::mutex> Lock(BusMutex);
    for (auto& [Type, List] : Handlers) {
      auto Updated = std::make_shared<HandlerList>(*List);
      const auto IsId = [Id](const Entry& E) { return E.Id == Id; };
      if (std::erase_if(*Updated, IsId) > 0) {
        List = std::move(Updated);
        return;
      }
    }
  }

  template <typename EventType>
  void Publish(const EventType& Event) {
    std::shared_ptr<const HandlerList> List;
    {
      std::lock_guard<std::mutex> Lock(BusMutex);
      const auto It = Handlers.find(typeid(EventType));
      if (It == Handlers.end()) {
        return;
      }
      List = It->second;
    }
    for (const Entry& E : *List) {
      E.Call(&Event);
    }
  }

 private:
  struct Entry {
    SubscriptionId Id;
    std::function<void(const void*)> Call;
  };
  using HandlerList = std::vector<Entry>;

  std::shared_ptr<HandlerList> CopyHandlers(std::type_index Type) const {
    const auto It = Handlers.find(Type);
    return It == Handlers.end() ? std::make_shared<HandlerList>()
                                : std::make_shared<HandlerList>(*It->second);
  }

  std::unordered_map<std::type_index, std::shared_ptr<const HandlerList>>
      Handlers;
  SubscriptionId NextId = 1;
  mutable std::mutex BusMutex;
};
