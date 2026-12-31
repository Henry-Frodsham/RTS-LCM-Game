# Save and Load Plan

Copyright (c) 2026 Henry Frodsham

How a game is written to a file and read back so that the simulation carries on exactly as it would have, and what keeps that from turning into a list of component names that has to be edited every time something new is added. This is a plan: no code in it yet, except what already exists and is named.

## What a save is

The simulation is a pure function of its state and the commands of each tick (`product/src/sim/SimCommand.h`). A save is that state at a tick boundary, plus the few things the state can't say for itself: the terms of the globe it was played on, the catalogue it was played with, and where in the game it was.

- **Loading is the clear, then a restore.** Leaving a game for the menu now empties the simulation and every instance (`ClearWorldEvent`, `ClearPlayerEvent` in `product/src/sim/ECSHelper.cpp` and `product/src/instance/GameInstance.cpp`). A load uses that same path and puts a saved world into the empty one. There is never a second way to empty the world.
- **Nothing of the renderer, the UI or the input devices is saved.** An instance is told what to show by the simulation once it is loaded, as it is when a new game starts, and the clear leaves every instance as it was when it was made. The one thing a player might miss is where their camera was and what they had selected; neither is part of the game every machine computes, and both are cheap to add later as a per-player block in the file.
- **Bit for bit.** The test of a save is that the game it is loaded into hashes the same as the game it was saved from (`StateHash.h`), at the tick it was saved and at every tick after it given the same commands. In a match that is what keeps the machines in step after a load.

## What there is to save

### In the registry

Every entity and the components on it. Three kinds:

| Kind | Examples | What a save does |
|---|---|---|
| State | `TransformComponent`, `FacingComponent`, `HealthComponent`, `OwnershipComponent`, `MovableComponent` (including its `Path`), `CityPopulationComponent`, `CityStockComponent`, `CityBuildingsComponent` (its `Owners`, `Queue` and `Pool` among them), `CityProjectsComponent`, `CityZoneComponent`, `CaravanComponent`, `InCombatComponent`, `AttackedByComponent` | Written and read back as it is |
| Derived | `RangeCacheComponent::EntitiesInRange` (refilled every tick by `WorldManager::RefreshUnitRanges`, before anything reads it), `FacingArrowComponent::Shown` (what the render side was last told), `MovableComponent::PreviewPath` (a line on screen) | Not written; rebuilt on the first tick after the load |
| This machine's own | `SelectedComponent` (a selection is applied from `LocalQueue` and never leaves the machine) | Not written; a player starts a loaded game with nothing selected |

The handles between entities (`Stake::City`, `CaravanComponent::Home` and `Market`, `AttackedByComponent::Attacker`) are saved as their 32-bit value and come back valid, because the entity ids are saved too.

**Entity ids are part of the state.** The simulation's own results depend on them: `StaggerWork` picks a city's first turn from its id, `HashSimulation` hashes it, and several walks are "in entity order". So the entity storage is saved and restored as it stands, ids, versions and free list alike, and a game played after a clear hands out the same ids a new simulation would. EnTT's `snapshot` and `snapshot_loader` (`entt/entity/snapshot.hpp`) already do this: `get<entt::entity>(archive)` writes the storage, and the loader puts each id back with `generate(hint)`.

**The registry's context** holds `Treasury` (what every player starts with and what each has). It is saved with the entities.

### Outside the registry

What the world thread keeps of a game that is not an entity:

| Where | What | In the save |
|---|---|---|
| `ECSHelper` | `CommandInbox`'s `OpenTick` and each player's next sequence number | Numbers. Commands are applied in (tick, player, sequence) order, so a loaded match goes on from the same counts |
| `ECSHelper` | `NextSelectionOrder` | A number |
| `WorldManager` | `MoveTurn`, `PreviewTurn` | Numbers. They decide which path search is stepped first when there are more than a tick's budget |
| `WorldManager` | `MoveSearches`, `PreviewSearches` | Each `AStarState`, as it stands |
| `WorldManager` | `Trips`, `Pathfinder::RegionCache` | Not saved. Caches of the globe, kept across a load as they are across a clear |
| `ECSHelper` | Player inboxes, held selection results, what each player was last sent, production waiting to be sent | Not saved. A loaded game registers its players and tells them everything afresh, as a new one does |
| `Globe` | The globe | Not saved. Rebuilt from its terms, which takes step 3 below |
| `ECSHelper` | The catalogue | Not saved. The save records which one it was |

A search under way is plain data (`AStarState`: two tile ids, an open set, a map of tiles, a set of starts and a vector), and nothing in `Pathfinder::Step` depends on the order its hash containers happen to store things in, so it can be written and read exactly. Dropping it and letting the request run again would be simpler, and would still be the same on every machine that loads the same file, but the units waiting on it would set off a few ticks later than they would have: a loaded game would then not be the game that was saved. Save the searches.

**The globe is built once per run today.** `GlobeInterface::BeginGeneration` refuses a second build, so every game after the first is played on the first one's map, whatever the settings or the next host's terms say. The clear that leaves a game now empties the simulation and the instances but leaves the globe, and a later game is played on it. A load needs the globe its save was made on, so step 3 makes the globe go when a game is left and be built again from the terms of the next one.

### What the header says

- The format version, and the game build it was made by.
- The tick, for the load menu and for a match.
- The globe's terms: seed, subdivisions, radius, and a fingerprint of the globe built from them (tile count, and a hash over each tile's biome, neighbours and surface position, as `tests/DeterminismTests.cpp` hashes the test globe). A load refuses a globe that doesn't match the fingerprint, rather than walking units over tiles that have moved.
- A content hash of `resources/entities/blueprints.json` and of `resources/globe/deposits.json`.
- The player ids in play, for seating a loaded game.

The catalogue is checked rather than embedded, to begin with: a save made with a different `blueprints.json` is refused with a message saying so. A city's own goods and buildings are saved with it (`CityStockComponent::Goods`, `CityBuildingsComponent::Buildings`), so its indices still mean what they meant; what a changed catalogue would break is everything looked up afresh after the load (what a unit costs, what the wheel offers, what a new city starts with). Embedding the catalogue in the save is the later answer if old saves should stay playable through data changes; it means the game can be asked to run on rules that are no longer its own.

## The file

- **One file per save**, in a `saves/` folder beside `config/`, made by the game as `config/custom` is. The first line is the header as one JSON object; the rest is the body. The load menu reads the first line of each file and nothing else.
- **JSON**, through nlohmann (already linked, MIT). A small `Writer` and `Reader` pair, as `product/src/net/CommandCodec.cpp` has for commands, is what component codecs are written against, so no codec names nlohmann and the container can become binary later without touching one.
- **The body**: `context` (each value by name) and `entities`, in entity order, each with its id and its components by name. A component's fields are an object keyed by field name, not a positional list, so a field added later takes its default in an old save and a field no longer there is ignored.
- **Numbers** are written so that they read back exactly: integers as integers, and floats as the shortest text that parses to the same double, which a float widened and narrowed again survives. A non-finite float is refused at save time rather than written as `null`. The round-trip test below is what proves this, on both platforms.
- **Names are chosen strings** ("city.buildings"), never `typeid(T).name()` or EnTT's type hash, which differ between MSVC and GCC.
- **Written whole or not at all**: beside the file, then renamed over it, as `StateWatch::Write` does.

## What keeps it extendable

1. **A component is saved by a codec registered beside it.** The saver holds no list of component types. It walks the registry's pools (`registry.storage()`), asks each for its type, and looks that up in a codec registry: name, a function to write a pool, a function to read one back. Adding a component means adding its codec where the component is defined, and nothing else.
2. **Not knowing a component is an error, not a silence.** A pool with entities in it and no codec stops the save with the type's name. A component that needn't be saved is opted out beside its definition, with the reason and what rebuilds it. That is the only way to be left out, and it is deliberately more work than being included.
3. **Plain aggregates need no codec at all.** The archive handles arithmetic, enums, entity handles, strings, `vector`, `array`, `deque`, `map`, `unordered_map`, `optional` and `pair`, and takes an aggregate apart field by field, so a component made of those is written without code of its own. Anything else gets a codec: a type with a constructor of its own (such as `MovableComponent`), one holding a pointer, and the bigger components anyway, since they are the ones that will grow and a codec names its fields.
4. **Context values are listed once.** There is one today. A compile-time list in `sim/SaveContext.h` is enough, and adding to it is adding a context value.
5. **State outside the registry has one home.** Step 2 below moves the first four rows of the table above into one struct with `Clear`, `Save` and `Load`. Nothing of a game then lives anywhere but the registry and that struct, so there is nowhere for new state to hide from the save.
6. **One format version, and migrations by name.** A save from a newer format is refused. An older one is stepped up by registered functions, each taking a body from one version to the next. With no migration for a version, the load says which version it found and stops.

## Threads

- **Saving.** The main thread sends `SaveGameEvent{Name}` on `ECSHelper::LinkInbox`. The world thread takes it at the start of a tick, so nothing is half applied, serialises the world to bytes, and posts them back as data (`SaveGameResult{Name, Bytes}`, or the reason it couldn't) on the main thread's inbox. The main thread, or a worker, writes the file. The simulation never touches the filesystem: the bytes are plain data, so a tick stays a tick, and a test can save and load without a disk.
- **Loading.** The main thread reads the file and its header. If the header is good it asks for the save's globe (`GlobeInterface::FixSettings`, then `GenerateGlobeEvent`, as a match does for the host's settings) and goes through `LOADING`; until step 3, a save whose terms aren't those of the globe already built is refused. Once the globe is built and the simulation has been sent it, the main thread sends `LoadGameEvent{Bytes}` on the sim's inbox: the sim clears itself and restores, then answers `LoadGameResult`. Only then are player ids given out and inboxes registered, and the game starts. If the load fails, the world is empty either way and the application goes back to the menu.
- **No instance can act during a load.** `LOADING` is not `GAME`, so every instance is out of the game (`GameplayActiveEvent`), and the clear takes whatever was queued.
- **Autosave** is the main thread asking on a timer. One on leaving for the menu is a separate decision: the clear still happens, the save is a copy taken first.

## The player sees

- Main menu: `LOAD` opens the list of saves (name, when it was saved, how long the game has been going, how many players, the globe's seed), and `DELETE` removes one.
- Pause menu: `SAVE` asks for a name (the date and the player's first city by default) and says when it is written; `LOAD` goes to the same list.
- A save made in a match is marked as one.

All of it is built from the same states and elements as the rest of the menus (`product/application/`, `product/src/ui/`). The simulation knows nothing about any of it.

## Errors

New codes in `product/src/core/GameErrorManifest.h`, in the established pattern: `SAVE_WRITE_FAILED`, `SAVE_READ_FAILED`, `SAVE_BAD_FORMAT`, `SAVE_TOO_NEW`, `SAVE_CATALOGUE_MISMATCH`, `SAVE_GLOBE_MISMATCH`, `SAVE_UNSAVED_COMPONENT`, `SAVE_UNKNOWN_COMPONENT`, `SAVE_NOT_FINITE`, `LOAD_FAILED`.

## Tests

- **Round trip**: a played world (cities with people, buildings, owners, queues and pools, units on paths, caravans, money) is saved, the simulation is cleared, the save is loaded, and the state hash is the same as before the save. Then both the loaded world and the original are stepped with the same commands and hash the same at every tick.
- **Two loads of one save** evolve alike.
- **A loaded game is a game**: the hash after a load and N ticks equals the hash of a new simulation given the same commands, for a world that has no in-flight searches (those live in the session struct of step 2).
- **Failing cases**: a truncated file, a file that isn't one, a newer format, an unknown component name, a component in the registry with no codec, a catalogue or globe that doesn't match the header, a non-finite float.
- **Edge cases**: an empty world, a world with no player, entity ids that have been recycled (versions), a save taken with searches under way, a save taken with a command waiting in the inbox.
- **Across platforms**: the same game saved on Windows and on Linux gives the same bytes, pinned by hash as `DeterminismTests.cpp` pins the simulation.

## Order of work

Each step leaves the game playable and passes the pipeline.

0. **The clear** *(done)*. Leaving a game empties the simulation and every instance, and a game after a clear is the game a new simulation would play (`tests/GameplayFreezeTests.cpp`).
1. **The archive and the codec registry**: `Writer` and `Reader`, the registry, the generic field-by-field path, the context list, and a save and load of the registry to and from memory. Tests: round trip, and each refusal.
2. **One home for the state outside the registry**: a `SimSession` struct holding the inbox counters, the selection order, the search turns and the searches, with `Clear`, `Save` and `Load`. Tests: exact continuation with searches under way.
3. **The header, and a globe per game**: globe terms and fingerprint, catalogue hashes, tick, players. Leaving a game lets the globe go (`GlobeInterface` back to `NotBuilt`, its fixed match settings forgotten, the simulation's pointer with it), so the next game builds the globe its own terms ask for. That is what a load needs to honour a save's terms, and it also puts right a second online match in one run, which today is played on whatever globe the first one built rather than on the new host's. Tests: each mismatch is refused, and a game after a clear builds its own globe.
4. **Events and the file**: `SaveGameEvent`, `LoadGameEvent`, their results, the atomic write, the error codes.
5. **The menus**: save from the pause menu, load from the main menu, through `LOADING`.
6. **Autosave**.
7. **Online**: a load is a match that starts from a save. The host picks the file, every machine has the same bytes before the first lockstep tick, and each loads at the same point, as it already waits for the globe.

## Still to decide

- **Saves made with a catalogue that has since changed**: refuse (the first version) or embed the old catalogue in the file.
- **The globe between games**: keep the one already built for the next game (quick, and the same map every time) or build each game's from its settings (the globe options then apply to the next game, as the options pages imply).
- **Seats and players**: a save with more players than the machine has seats. Load it with the extra players uncontrolled, or refuse until they are seated.
- **Where the saves live and how many**: one folder and as many named files as the player makes, or a fixed set of slots.
- **How big a late save is, and how long a tick takes to write it.** The economy is meant to run for a day of play, so measure a large world before choosing JSON over a binary body (the archive is what would change, not the codecs).
