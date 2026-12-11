# City Economy

Copyright (c) 2026 Henry Frodsham

How a city's people turn its land into goods, and what is deliberately left for later.

## What exists

- **Population by class** (`src/sim/CityPopulation.h`): unskilled, skilled, nobles, wealthy and garrison. A city grows one head at a time towards its blueprint's mix.
- **Resources** (`src/sim/CityResources.h`): wood, stone, iron, meat, bones and fur from the land, and tools, weapons and armour made from them. Every city keeps a whole-unit stock of each.
- **Jobs** (`src/sim/CityJobs.h`), after Stellaris: a city has `jobs.slots` job slots (75 for the game's city, with 100 people), and only a filled slot brings anything in. Each kind of job belongs to one class:
  - **Garrison**: *guards* (10 fixed slots, 2 security each) and *hunters* (meat, bones and fur).
  - **Skilled**: *toolmakers* (tools from wood and iron, 6 fixed slots), *weaponsmiths* (weapons from iron, 3 fixed) and *armourers* (armour from iron and fur, 3 fixed).
  - **Unskilled**: *lumberjacks* (wood), *miners* (iron) and *gatherers* (stone).
- **Land**: a city's land is its own tile and every tile within `jobs.rings` steps of it, counted by biome once, when the city is founded. Fixed slots come first; the rest are shared between the other jobs by their `weights` per tile of each biome (forest makes lumberjacks, mountain miners, and so on). Shares are whole slots, the leftovers going to the largest remainders.
- **Filling**: each tick, each class fills its own jobs in the blueprint's order, so earlier jobs are filled first (guards before hunters) and later ones go empty when a class is short. Each job's `per_minute` is what one worker brings in a minute, to the hundredth, worked in integers so lockstep simulations stay identical.
- **Soft caps**: each job also has a cap the player sets, from 0 up to its slots (where it starts). Workers over a cap go to their class's later jobs, or are unemployed. Moving a cap is a lockstep command (`AdjustJobCapCommand`).
- **Inputs and upkeep**: a job's `inputs` are what one worker uses up a minute to make its `per_minute`. While the stock can't cover them the job makes nothing. Its `upkeep` is what one worker wears out a minute: unskilled and skilled workers wear out tools, hunters wear out weapons, and guards wear out weapons and armour. A job works on without its upkeep. Jobs take from the stock in priority order, so earlier jobs get scarce goods first.
- **Supply, demand and prices**: each tick a city's market totals, per resource, its *supply* (what its workers made a minute) and its *demand* (what its filled jobs' inputs and upkeep want a minute, met or not). Each resource's price is its base price (`kResources`) times demand over supply. The stock counts towards supply as if it were sold off over 10 minutes. A price stays between a quarter of its base and four times it. A good nobody makes, keeps or wants stays at its base.
- **Unemployed**: everyone without a job, by class. Classes with no jobs yet (nobles, wealthy) are all unemployed.
- **Security**: the sum of what filled jobs keep (guards, for now), shown as the last line of the city tab's population box. It has no effect yet.
- **Jobs window**: the city tab's JOBS button opens a window with the city's jobs filled out of its slots; each kind of job's filled out of its cap, with a - and + either side to move the cap; and an UNEMPLOYED section by class.
- **Money**: the bar along the top of the screen shows the player's money. Nothing earns or spends it yet, so it shows 0.
- **Housing and capacity** (`src/sim/CityHousing.h`): a city holds at most `population.capacity` people (500 for the game's city) and stops growing when it is full.
- **City zone**: a city is no longer a mesh. It is a disc of ground whose radius is `zone.radius` at its starting capacity. The disc grows with capacity, so each person keeps the same amount of ground. A brown house (`zone.house_mesh`, a plain box for now) is drawn for every `zone.people_per_house` people. Clicking anywhere on the disc selects the city. While the city is selected, its owner sees the zone's edge as a faint red line.
- **Projects**: the city's `projects` list in the blueprint. The projects window shows a button and a progress bar for each one. A city builds one project at a time. BUILD HOUSING takes 30 seconds and adds 250 capacity. Starting a project is a lockstep command (`StartCityProjectCommand`), so every machine builds in step.
- **Market window**: the city tab's MARKET button opens a window listing each resource with the city's stock, supply and demand a minute, and price.

## Deferred

These are intended features that were explicitly put off. Pick them up from here.

1. **More skilled labour**: beyond making tools, weapons and armour, skilled workers will run construction, writing and similar work. They will probably feed the PROJECTS window.
2. **Nobles and wealthy as traders**: they will buy and sell commodities, at better rates than other classes. They do nothing yet.
3. **Buy and sell orders**: the market will hold buy and sell orders. Today prices come only from supply and demand within the city; nothing is bought, sold or traded between cities.
4. **More uses for resources**: only jobs' inputs and upkeep use resources. Construction (skilled labour) and the market (orders) are the next expected consumers. Stone, meat and bones have no demand yet.
5. **Housing cost and details**: building housing is free and needs no workers. Its cost, its labour (likely skilled) and finer rules come next.
6. **Tiered housing**: poor housing packs many people into each house. Fine housing holds fewer. Today there is one kind of housing, worth 250 people.
7. **House models**: houses are plain brown boxes. They need real models, and probably different ones for each housing tier.
8. **Jobs from buildings and projects**: a city's slots are fixed at founding. Buildings and projects will add slots and new kinds of job.
9. **Security's effects**: security will lower crime and bring other benefits. Today it is only a number.
10. **Unemployment and job changes**: the unemployed have no effect yet, and people never move to a class with open jobs.
11. **Money**: where money comes from (taxes, trade) and what it pays for. Only its display exists.
12. **Tool prices and productivity**: the price of tools (and, likely, weapons and armour) will set how productive their users are. Today a worker short of upkeep works just as well.
13. **Tuning**: base prices, rates and the 10-minute stock horizon are first guesses, to be adjusted from play.
