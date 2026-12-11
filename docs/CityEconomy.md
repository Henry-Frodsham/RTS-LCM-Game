# City Economy

Copyright (c) 2026 Henry Frodsham

How a city's people turn its land into goods, and what is deliberately left for later.

## What exists

- **Population by class** (`src/sim/CityPopulation.h`): unskilled, skilled, nobles, wealthy and garrison. A city grows one head at a time towards its blueprint's mix.
- **Resources** (`src/sim/CityResources.h`): wood, stone and iron are gathered by the **unskilled**. Meat, bones and fur are hunted by the **garrison**. Every city keeps a whole-unit stock of each.
- **Land**: a city's land is its own tile and every tile within `gathering.rings` steps of it. The land is counted by biome once, when the city is founded.
- **Yields**: `gathering.per_minute` in `resources/entities/blueprints.json` gives, for each biome, the units a minute that 100 gatherers bring in from land that is all of that biome. Land with several biomes yields their average, weighted by tile count. Ocean yields nothing unless the blueprint says so. Gathering runs every tick in integers, so lockstep simulations stay identical.
- **Housing and capacity** (`src/sim/CityHousing.h`): a city holds at most `population.capacity` people (500 for the game's city) and stops growing when it is full.
- **City zone**: a city is no longer a mesh. It is a disc of ground whose radius is `zone.radius` at its starting capacity. The disc grows with capacity, so each person keeps the same amount of ground. A brown house (`zone.house_mesh`, a plain box for now) is drawn for every `zone.people_per_house` people. Clicking anywhere on the disc selects the city. While the city is selected, its owner sees the zone's edge as a faint red line.
- **Projects**: the city's `projects` list in the blueprint. The projects window shows a button and a progress bar for each one. A city builds one project at a time. BUILD HOUSING takes 30 seconds and adds 250 capacity. Starting a project is a lockstep command (`StartCityProjectCommand`), so every machine builds in step.
- **Market window**: the city tab's MARKET button opens a window listing each resource and the city's stock of it. Resources are only used there for now.

## Deferred

These are intended features that were explicitly put off. Pick them up from here.

1. **Skilled labour**: will run construction, writing and similar work. It gathers nothing today. It will probably feed the PROJECTS window.
2. **Nobles and wealthy as traders**: they will buy and sell commodities, at better rates than other classes. They do nothing yet.
3. **Buy and sell orders**: the market will hold buy and sell orders, and these will set each resource's price. Today the market only shows stock. There are no prices and no orders.
4. **Using resources**: nothing consumes resources yet. Construction (skilled labour) and the market (orders) are the expected consumers.
5. **Housing cost and details**: building housing is free and needs no workers. Its cost, its labour (likely skilled) and finer rules come next.
6. **Tiered housing**: poor housing packs many people into each house. Fine housing holds fewer. Today there is one kind of housing, worth 250 people.
7. **House models**: houses are plain brown boxes. They need real models, and probably different ones for each housing tier.
