// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include "engine/core/EventBus.h"

namespace {
struct EventA {};
struct EventB {};
}  // namespace

TEST_CASE("EventBus - publishing an event with no subscribers does not "
         "throw") {
  EventBus Bus;
  CHECK_NOTHROW(Bus.Publish(EventA{}));
}

TEST_CASE("EventBus - multiple handlers for the same event type all run") {
  EventBus Bus;
  int Calls = 0;

  Bus.Subscribe<EventA>([&Calls](const EventA&) { Calls += 1; });
  Bus.Subscribe<EventA>([&Calls](const EventA&) { Calls += 1; });

  Bus.Publish(EventA{});

  CHECK_EQ(Calls, 2);
}

TEST_CASE("EventBus - handlers only fire for their own event type") {
  EventBus Bus;
  bool AHandlerCalled = false;
  bool BHandlerCalled = false;

  Bus.Subscribe<EventA>([&AHandlerCalled](const EventA&) {
    AHandlerCalled = true;
  });
  Bus.Subscribe<EventB>([&BHandlerCalled](const EventB&) {
    BHandlerCalled = true;
  });

  Bus.Publish(EventA{});

  CHECK(AHandlerCalled);
  CHECK_FALSE(BHandlerCalled);
}

// a handler used to run with the bus locked, so one that published or
// subscribed on the same bus deadlocked
TEST_CASE("EventBus - a handler can publish on the bus it was called from") {
  EventBus Bus;
  int BCalls = 0;
  Bus.Subscribe<EventB>([&](const EventB&) { ++BCalls; });
  Bus.Subscribe<EventA>([&](const EventA&) { Bus.Publish(EventB{}); });

  Bus.Publish(EventA{});

  CHECK_EQ(BCalls, 1);
}

TEST_CASE("EventBus - a handler subscribed during a publish is first called "
          "by the next one") {
  EventBus Bus;
  int LateCalls = 0;
  bool Subscribed = false;
  Bus.Subscribe<EventA>([&](const EventA&) {
    if (!Subscribed) {
      Subscribed = true;
      Bus.Subscribe<EventA>([&](const EventA&) { ++LateCalls; });
    }
  });

  Bus.Publish(EventA{});
  CHECK_EQ(LateCalls, 0);
  Bus.Publish(EventA{});
  CHECK_EQ(LateCalls, 1);
}

TEST_CASE("EventBus - an unsubscribed handler is not called again, and the "
          "others still are") {
  EventBus Bus;
  int First = 0;
  int Second = 0;
  const EventBus::SubscriptionId Id =
      Bus.Subscribe<EventA>([&](const EventA&) { ++First; });
  Bus.Subscribe<EventA>([&](const EventA&) { ++Second; });

  Bus.Unsubscribe(Id);
  Bus.Publish(EventA{});

  CHECK_EQ(First, 0);
  CHECK_EQ(Second, 1);
}

TEST_CASE("EventBus - unsubscribing an id twice, or one never given, does "
          "nothing") {
  EventBus Bus;
  int Calls = 0;
  const EventBus::SubscriptionId Id =
      Bus.Subscribe<EventA>([&](const EventA&) { ++Calls; });

  Bus.Unsubscribe(Id);
  Bus.Unsubscribe(Id);
  Bus.Unsubscribe(Id + 1000);
  Bus.Publish(EventA{});

  CHECK_EQ(Calls, 0);
}

TEST_CASE("EventBus - a handler can unsubscribe itself while being called") {
  EventBus Bus;
  int Calls = 0;
  EventBus::SubscriptionId Id = 0;
  Id = Bus.Subscribe<EventA>([&](const EventA&) {
    ++Calls;
    Bus.Unsubscribe(Id);
  });

  Bus.Publish(EventA{});
  Bus.Publish(EventA{});

  CHECK_EQ(Calls, 1);
}

TEST_CASE("EventBus - the handler sees the published event itself, not a "
          "copy") {
  struct Counted {
    int* Copies;
    explicit Counted(int* C) : Copies(C) {}
    Counted(const Counted& O) : Copies(O.Copies) { ++*Copies; }
  };
  EventBus Bus;
  int Copies = 0;
  const Counted* Seen = nullptr;
  Bus.Subscribe<Counted>([&](const Counted& E) { Seen = &E; });

  const Counted Event(&Copies);
  Bus.Publish(Event);

  CHECK_EQ(Seen, &Event);
  CHECK_EQ(Copies, 0);
}
