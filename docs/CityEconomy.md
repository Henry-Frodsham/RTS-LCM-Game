# City Economy

Copyright (c) 2026 Henry Frodsham

How a city's people turn its land into goods, and what is deliberately left for later.

## Target design (being decided, December 2026)

Where the economy is heading, settled a few questions at a time. It replaces parts of what exists below; the plan to get there comes once the design is settled.

- **Local economies**: every settlement has its own market and prices. There is no shared player market; goods move between settlements only by caravan.
- **Production is buildings**, after Victoria 3: a building (lumber mill, smithy) employs people and makes goods. Unskilled labour makes raw and low goods; skilled labour makes products from them.
- **Open-ended goods chains**: the data defines how deep a chain goes (raw, refined, products, later luxuries); the code assumes no fixed tiers.
- **One recipe per building, upgraded by tech**: each building has a single production method, and research upgrades it. Owners don't switch between methods.
- **Construction sector**: construction buildings employ workers and use up materials to produce construction points, which the player's queue and the investors' queue share.
- **Needs in strata**: everyone needs basics (food, clothing); comfort goods (furniture, tools) and luxuries (fur, wine) are bought as wealth allows. The more strata a pop meets, the higher its standard of living.
- **Buildings are levels in a list**: a settlement has "Smithy level 3", and nothing is placed by hand. Its zone draws houses and buildings by itself.
- **Open ownership**: nobles and wealthy may own any kind of building; neither is restricted to land or industry.
- **State investment**: the player can invest treasury money in any building, alongside private owners, and the state takes its share of the profit as income, as a government investing in an industry for cash flow.
- **Percentage shares**: owners hold percentages of a whole building, and profit is paid out by share. Private groups invest only through the empire-wide pool and don't trade shares among themselves; when the pool builds a level, its shares go to each class-of-settlement group in proportion to what it paid in. The state can fund new levels or buy existing shares from private owners at a price based on profit.
- **Private investment**: wealthy and noble pops pay into one investment pool per player, which builds in whichever city gives the best return. It ranks options by expected profit per level over cost, adjusted by subsidies, plus a bonus for goods the city is short of, so needs are met faster. Owners keep a building's profit by share.
- **Pops have money**: workers earn wages and owners earn profits, and pops buy their needs on their market with that money. Richer pops buy luxuries.
- **Standard of living** drives growth (well-off pops grow, poor ones shrink), unrest (a falling standard breeds unrest, then riots, tied to security) and productivity (well-fed workers work faster).
- **Migration by cost of living**: as a settlement's prices rise and it fills with nobles and wealthy, the poor who can no longer afford it are pushed out to cheaper settlements on the network, so cities stratify into high-class and working ones.
- **Migrants carry savings**: moving heads take their per-head share of their group's savings, shifting the receiving group's average.
- **Absentee owners**: nobles and wealthy needn't live where they own buildings; profits flow to wherever the owner lives. A shareholder is a class of a settlement ("the wealthy of city X"), the state, or later perhaps a named character (still to be decided).
- **Prices and wages drift**: each tick they move a small step towards balance, with no solver. Smooth, and deterministic for lockstep.
- **Spending when short**: a pop first switches to cheaper goods within a stratum (fish instead of meat), then gives up strata from the top: luxury, then comfort, then basics.
- **Savings**: every pop group keeps savings that cushion bad times; nobles' and wealthy savings feed the investment pool.
- **Taxes**: income tax on wages and profits at a rate per class the player sets, plus a tax on market sales and tariffs on caravans.
- **Labour market**: each settlement has a wage per class, set by open jobs against unemployment. A building that can't pay the going wage shrinks.
- **Treasury spending each minute**: army upkeep, the wages and losses of state buildings, subsidies, and administration (each settlement costs upkeep, growing with the size of the empire).
- **Finance, after real banking**: each player has a central bank (like the Bank of England) that sets the base interest rate the player chooses. Commercial banks borrow from it at that rate and lend on to investors, and pops' savings earn interest. The treasury can borrow too, at the rate plus a risk premium. Lending creates money, so the rate works indirectly: a low rate encourages borrowing, building and growth but feeds inflation, and a high rate cools both. Plain money comes first; banking is a later stage, but the design keeps room for it.
  - The central bank is controlled only by the state. Commercial banks are buildings in cities, owned by shareholders like any other; their lending grows with level and deposits, and they keep the spread as profit.
  - **Defaults cascade**: a failed building's loan hits its bank, and enough losses make the bank fail and freeze credit, so real crises can happen.
  - **State debt**: a state that can't pay chooses to default (its credit rating falls, the risk premium soars and the elites grow unhappy) or to have the central bank print money to cover it (inflation).
  - **Own currencies**: each player has its own currency, with exchange rates set by trade and interest rates.
- **Mixed staffing**: a building level employs several classes (say a smithy level needs 3 skilled, 6 unskilled and part of a wealthy manager), each paid its class's wage.
- **Class mobility**: pops promote or demote towards open jobs over time. Unskilled to skilled is paid for out of the group's savings (training), schools speed it up, and open skilled jobs pull the rate up. Skilled pops with large savings become wealthy; nobles come only from birth or titles the player grants.
- **Nobles' roles**: besides owning, nobles staff administration buildings (lowering settlement upkeep), officer units, and carry political weight: their satisfaction matters for stability.
- **Villages**: founded by the player near a city and bound to it. A village is a small settlement with its own mostly unskilled population, which grows, eats and works its specialist resource (the one on its tile). It has its own small market and prices like any settlement, and caravans may trade with it from anywhere; it leans on its city but isn't tied to selling there. A city has at most 3 villages. A village's population cap scales with its city's size. Being bound gives it the city's protection (its security keeps bandits away), cheaper trade with its city (lower costs and tariffs) and much less administration upkeep.
- **Caravans**: goods physically travel on caravans that can be seen on the map and raided. A trading building (trading post, merchant guild) employs pops and sends caravans on its own, buying where a good is cheap and selling where it is dear; its owner keeps the trade profit. Roads will make caravans faster or larger later.
- **Caravans are units**: a caravan is a real entity on the map, with cargo, speed and capacity, following paths. It can be attacked, escorted and seen in transit.
- **A caravan per level**: each trading building level supports one caravan, which buys its cargo with the building's money; the profit goes to its shareholders.
- **Escorts**: caravans hire guards by themselves on dangerous routes, which raises their cost, and the player can also order units to escort or patrol a route.
- **Roads**: the state builds roads tile by tile, with treasury money and materials. They speed caravans and units and raise security.
- **Trade by profit after costs**: a caravan sets out only if the price gap beats its travel cost and risk, so distance, roads and danger shape the network.
- **One pop group per class per settlement**: for performance, each class of each settlement is a single aggregated group with one pool of wealth and needs. Different wages from different buildings feed the class's average income rather than splitting it into separate groups.
- **Soldiers replace garrison**: soldiers are a class employed by barracks (a state building) and paid from the treasury.
- **Market stock**: each market keeps a stockpile, as now. Caravans buy from it and sell into it, and warehouses raise the cap.
- **Sea trade**: ports send trade ships between coastal settlements, cheaper per unit over long distances.
- **Raiders**: bandit camps spawn where security is low and routes are long; enemy units intercept caravans in war; pirates raid at sea.
- **Visibility, layered**: each city shows its top problems first, and there is a player-wide ledger with map overlays for prices and trade flow; full tables for buildings, pops and goods are one click deeper.
- **Foreign trade**: caravans trade with other players' or neutral settlements only under a treaty.
- **Tech tree**: research points come from skilled pops or universities. Techs unlock buildings, upgrade recipes and unlock banking.
- **Land never runs out**: deposits and soil are infinite; only tile counts cap land buildings. No seasons or disasters for now.
- **Scale and pacing**: the game is an ultra high performance RTS, so the economy must cope with any number of settlements. It ticks about once a second, apart from movement, with settlements updated in a staggered round-robin, so its cost grows smoothly with the empire. A save should hold attention for at least 24 hours, so the economy needs a long arc (village to banking crises) and slow systems (migration, promotion, inflation) that keep changing late on.
- **Getting there**: evolve today's code in steps, with every step playable and tested. Milestone 1 is buildings and wages inside one city: job slots become building levels with owners, a labour market sets wages, and pops buy their needs with their own money. Split markets, caravans and villages come after.
  - **Founding**: a new city's land picks its starting buildings (forest gives a lumber camp, mountain a mine), at first owned by the state; investors take over later.
  - **Land caps**: land buildings are capped by the matching tiles nearby (mines by mountains, lumber camps by forest). Workshops have no cap.
  - **First goods** (data, not code):
    - *Food (basic, substitutable)*: farms make grain, a mill makes flour, and a bakery makes bread; hunters and ranches make meat; fishing makes fish.
    - *Clothing and comfort*: wool or flax, then a weaver (cloth), then a tailor (clothes); wood, then a carpenter (furniture); clay, then a potter (pottery); iron and wood, then a toolmaker (tools, also building inputs).
    - *Luxuries*: fur from hunters; wine and ale from a winery or brewery; jewellery from gold or silver ore; spices only from certain biomes, so they need trade.
    - *Military*: weapons and armour stay goods, which barracks and units use up as upkeep, so the army weighs on the economy.
  - **Losses**: a building losing money cuts wages first, then lays off workers, and its owners can let levels fall into disrepair.
- **Laws**: trade policy (free trade, protectionism or bans, which set tariffs and what caravans may carry) and labour laws (minimum wage or serfdom, which change wages, mobility and noble satisfaction). The player also sets a base interest rate.
- **Subsidies**: the treasury either subsidises a building type empire-wide (covering part of its wages, which raises its return for investors) or guarantees a good's price (buying any surplus at that price).
- **Unrest escalates**: first lower productivity, then strikes (buildings stop), then riots (damage), then revolt (rebel units).
- **The player's levers**: taxes and laws (tax rates per class, tariffs, bans), state buildings from the treasury (roads, warehouses, barracks, markets), founding settlements, and subsidies that make an industry attractive to investors without commanding them.
- **UI**: a BUILDINGS window replaces JOBS. The city tab shows only heads per class; a separate POPULATION window shows each class's standard of living, average income and savings.

## Milestone 1: buildings and wages in one city

Each step leaves the game playable, with doctests for normal, edge and failing cases, and passes the pipeline (lint, Windows, Linux). The player's market pooling stays until caravans replace it in milestone 2.

1. *(done)* **Economy tick**: the economy runs once a second, apart from movement, with settlements spread across the second in a fixed round-robin by entity order, so the same cities tick on the same frames on every peer. Rates stay per minute, so balance is unchanged. Comes first because every later step's cost depends on it.
2. *(done)* **Buildings replace jobs**: `CityJobsComponent` becomes a list of buildings, each a blueprint `buildings` entry with a key, label, staffing per level by class, recipe (`inputs`, `outputs`), `upkeep` and an optional land biome that caps its levels at the matching tiles nearby. A new city's land picks its starting levels, all owned by the state. Workers fill levels as jobs fill slots today. Job modes (AUTO, FIRST, OFF) are retired: from step 3 workers follow wages instead. The JOBS window becomes a read-only BUILDINGS window (level, staffed, made).
3. *(done, but for profits by share, which wait for owners in step 7)* **Pop money and wages**: each class of a city keeps savings. Each city has a wage per class, drifting each tick towards balance: up while its jobs go unfilled, down while its heads go unemployed. A building sells what it makes and buys its inputs and upkeep at the market price, pays wages, and what is left is profit, paid to its owners by share (the state's share to the treasury). Workers go to the building paying best first. A building that can't pay the going wage loses its workers, then levels fall into disrepair. Income tax per class replaces the per-head tax.
4. *(done)* **Buying needs**: needs move into strata (basic, comfort, luxury) with substitution groups (bread, meat or fish for food). Each class buys down its strata with its income and savings at market prices, cheaper substitutes taking more, and what it buys is the market's demand. Its standard of living is how far down its strata it buys, and it drives growth in place of today's share of needs met.
5. *(done, but for wine, silver and barracks)* **First goods and buildings**: the food, clothing, comfort, luxury and military chains above, as data. The check that every good is made and used stays.
6. *(done, but for housing and warehouses as building levels)* **Construction sector**: construction buildings employ workers and use up materials to make construction points, which build levels over time. Projects become levels of state buildings (housing, warehouse) built this way.
7. **State and private investment** *(done, but for buying shares from private owners and the shortage bonus)*:
   - In the BUILDINGS window, the player can fund a new level of any building from the treasury, or buy shares from private owners at a price based on profit.
   - Nobles and wealthy pay a share of their savings into the player's investment pool. It builds the level with the best expected profit over cost, plus a bonus for goods its city is short of, and gives out the shares by what each group paid in.
   - The BUILDINGS window shows each building's wage, profit and owners.
8. *(done)* **POPULATION window**: per class: heads, standard of living, average income and savings. The city tab keeps heads only.

Left for later milestones:
- **2**: a market of its own for every settlement, trading buildings and caravan units, roads, escorts and raiders, ships.
- **3**: villages.
- **4**: promotion, migration, absentee owners and unrest.
- **5**: laws, subsidies, administration, soldiers and barracks, and the tech tree.
- **6**: banking, interest, currencies and exchange.

## What exists

- **Economy turns** (`kTicksPerWork` in `src/sim/CityBuildings.h`): a game city works once a second, covering the whole second, and cities' turns are spread across the second by entity, so the economy costs about the same every tick. A player's pooled market trades on its first city's turn.
- **Population by class** (`src/sim/CityPopulation.h`): unskilled, skilled, nobles, wealthy and garrison. A city grows one head at a time towards its blueprint's mix, as fast as its needs are met.
- **Needs** (`population.needs`): what one head of each class buys a minute, in three strata: `basic`, `comfort` and `luxury`. A need's key names a good, or goods that substitute for each other joined by a bar (`"armour|weapons"`). In the game everyone eats meat; skilled workers also want tools, the garrison armour or weapons, and everyone some fur as a luxury. On each turn, after the buildings, each class buys down its strata with its savings at market prices: each need spread over its substitutes by the inverse of their prices (after Victoria 3), so the cheaper take more without a whole class switching at once, and a stratum it can't wholly afford is the last it buys. What it buys is the market's demand, the stock left is shared among the classes by what each buys of each good, and it pays only for what it gets (the money leaves the economy, as a building's earnings enter it). A class's *standard of living* is the share of each stratum it got, added up (up to 3); its share of basics met paces the city's growth, weighing each class by its heads, so with no basics met it stops growing. The city tab shows a class's percent of basics met beside its heads, only while it is short. Each class starts with `population.savings` coins a head (the game: nobles and wealthy 200, so they can live until they own buildings).
- **Resources**: the catalogue's `resources` list in `resources/entities/blueprints.json`, each with a `key`, a `label` and a `base_price` (its price when supply meets demand). Today: wood, stone, iron, meat, bones and fur from the land, and tools, weapons and armour made from them. Adding a good is a new entry there; nothing in the code names one. Every city keeps a whole-unit stock of each (`src/sim/CityResources.h`), and its market carries the list, so lockstep peers agree on it.
- **Buildings** (`src/sim/CityBuildings.h`), after Victoria 3: a city's blueprint lists kinds of building (`buildings.list`), each at a level, each level employing its `staff` by class; only filled places bring anything in. In the game:
  - **Garrison**: *guard posts* (2 levels of 5, 2 security a guard) and *hunting lodges* (meat, bones and fur).
  - **Skilled**: *toolmakers* (tools from wood and iron), *weaponsmiths* and *armourers* (weapons and armour from iron and fur), *bakeries* (bread from flour), *weavers* (cloth from wool) and *tailors* (clothes from cloth), *potters* (pottery from clay), *carpenters* (furniture from wood), a *brewery* (ale from grain) and a *goldsmith* (jewellery from gold).
  - **Unskilled**: on the land, *lumber camps*, *mines*, *quarries*, *farms* (grain), *ranches* (meat and wool), *fishing huts* (fish, on ocean), *clay pits*, *gold mines* and *spice farms* (desert only); and a *mill* (flour from grain).
  - Each is tuned to add about twice its workers' wages at base prices. All of it is data: a new good or building needs no code.
- **Land**: a city's land is its own tile and every tile within `buildings.rings` steps of it, counted by biome once, when the city is founded. A land building's `land` gives the levels each tile of a biome allows, to the hundredth, and the total caps its levels (forest allows lumber camps, mountain mines, and so on). It starts at `buildings.land_start` percent of its cap (50 in the game), rounded up, unless it gives `levels`; any other building starts at its `levels`. Projects add levels, up to the cap.
- **Filling**: on each turn, each class fills the places its buildings have for it, buildings worth most a worker first. What a building's work is worth is what a worker makes a minute less what they use up, at the city's market prices. A city re-ranks its buildings every 30 seconds (`kSecondsBetweenRanks`), so workers drift towards what pays without chasing every price change; ties keep list order.
- **Inputs and upkeep**: a building's `inputs` are what one worker uses up a minute to make its `per_minute`. A job works only the share of each tick that the stock covers its inputs, so a shortage slows it rather than stopping it. Its `upkeep` is what one worker wears out a minute: unskilled and skilled workers wear out tools, hunters wear out weapons, and guards wear out weapons and armour. With none of its upkeep a worker keeps the city's `jobs.without_upkeep` percent of its pace (50 for the game's city, 100 if left out), rising evenly to its full pace with all of it. A slower worker uses up its inputs, and makes, at its pace, and upkeep is worn only for the share of the tick a job works. Jobs take from the stock in priority order, so earlier jobs get scarce goods first.
- **Supply, demand and prices**: on each turn a city's market totals, per resource, its *supply* (what its workers made a minute) and its *demand* (what its filled jobs' inputs and upkeep want a minute, met or not). Each resource's price is its base price times demand over supply, taken over the player's whole market (below). The stock counts towards supply as if it were sold off over 10 minutes. A price stays between a quarter of its base and four times it. A good nobody makes, keeps or wants stays at its base.
- **One market per player** (`TradeMarkets` in `src/sim/CityBuildings.h`): after each tick's work, a player's cities trade as one market. Each good has one price, from all their supply, demand and stock together, and their stock is shared out by what each city wants of it, so one city's surplus meets another's shortage at once (no loss for distance yet). A city's own supply and demand stay its own on its market window. A city with no owner is a market of its own, as is one whose goods differ from its player's other cities.
- **Wages** (`DriftWages` in `src/sim/CityBuildings.h`): each class of a city has a wage, what an employed head is paid a minute, starting at the blueprint's `population.wages` (the game: unskilled and garrison 1, skilled 2, nobles and wealthy 4). Once a second it drifts 1% (at least a hundredth) towards balance: down while some of the class are unemployed, up while none are and a building that can pay has places for more. A building hires only while a worker's work is worth its staff's average wage at market prices; a service (one that makes nothing, as a guard post) always hires, its owner paying. A building with levels that can't pay for 5 minutes (`kSecondsToDecay`) loses a level to disrepair.
- **Unemployed**: everyone without a job, by class. Nobles and wealthy have no buildings to work yet, so they are all unemployed until they own some (step 7).
- **Security**: the sum of what filled places keep (guards, for now), shown as the last line of the city tab's population box. It has no effect yet.
- **Buildings window**: the city tab's BUILDINGS button opens a window with the city's jobs filled out of all its buildings' places; each building with its level, its filled out of its places, its profit a minute and the state's share of it, and a button ("+100") that funds a level of it from the treasury while it has room; and an UNEMPLOYED section by class, with each class's wage.
- **Population window**: the city tab's POPULATION button, under MARKET, opens a window with a line for each class: its heads, its standard of living (100 a stratum it buys whole, so up to 300), its income (what a head took home a minute after taxes, as of the last second's work) and its savings a head, in whole coins.
- **Money** (`src/sim/Treasury.h`): each player's money is the simulation's, kept in the registry's context and seen by the state hash. Every player starts with the catalogue's `starting_money` (200 in the game). It comes from its cities, and only a city with an owner pays it:
  - **Profits**: each building sells what it makes and buys what it uses up and wears out at its market's prices, and pays its workers their class's wage. What is left, or lost, is its owner's: for now always the city's owner. A service is all loss. Money can go below nothing (the state's debt) until banking comes.
  - **Taxes**: each class's pay is taxed at its `population.taxes` percent (the game: unskilled and garrison 10, skilled 15, nobles and wealthy 20). The rest is the class's savings, which buy nothing yet (step 4).
  - Surplus beyond what the market keeps now leaves it paying no one, since its makers were paid already when they made it.
  It pays for whatever has a `cost`: a blueprint (the game's unit 50, boat 60, city free) and a project (BUILD HOUSING 150). The simulation refuses what a player can't afford, and the wheel hides it. A project's button shows its cost. The bar along the top shows the money, sent when it changes (`MoneyEvent`).
- **Housing and capacity** (`src/sim/CityHousing.h`): a city holds at most `population.capacity` people (500 for the game's city) and stops growing when it is full.
- **City zone**: a city is no longer a mesh. It is a disc of ground whose radius is `zone.radius` at its starting capacity. The disc grows with capacity, so each person keeps the same amount of ground. A brown house (`zone.house_mesh`, a plain box for now) is drawn for every `zone.people_per_house` people. Clicking anywhere on the disc selects the city. While the city is selected, its owner sees the zone's edge as a faint red line.
- **Projects**: the city's `projects` list in the blueprint. The projects window shows a button for each one; while a project is under way its button is replaced by a progress bar, and comes back when it is done. A city builds one project at a time. A project costs money (`cost`) to start, takes `points` of construction, and when done adds capacity, storage or `levels` to buildings, up to their caps. BUILD HOUSING takes 20 points and adds 250 capacity; BUILD WORKSHOPS 30 points, adding levels to the skilled workshops; BUILD CAMPS 30 points, adding a level to the common land buildings. Each button shows what its project costs and the points it takes. Starting a project is a lockstep command (`StartCityProjectCommand`), so every machine builds in step.
- **Construction** (`construction` on a building): a construction building's workers each make its `construction` points a minute from its inputs, its materials, but only while its city has a project under way; it hires no one otherwise, and points made with nothing under way are lost. It makes no goods, so it is a service its owner pays for. The game's builders' yard (2 levels of 4 unskilled and a skilled) makes 2 points a worker a minute from a stone, half a wood and a fifth of a bone, so housing takes a minute with the yard full. Short of materials, it builds as much slower as its inputs are short.
- **Owners** (`cost` and `points` on a building): each building has owners, each a class of a city or the state, with what they paid in. At founding the state owns every building by its levels' cost, and levels a project adds are the state's too. A building's profit, or loss, is paid out by what each owner paid in: a class's share to its savings (a loss takes them no lower than none), and the state's, with what rounding leaves, to its city's owner. A funded level (`FundBuildingCommand`, from the player's treasury, for its `cost`) is queued in its city, if there's room for it counting those queued already, and built from `points` of construction once no project is under way; then its funder owns a share. The game's land buildings cost 100 and take 10 points, its workshops 150 and 15.
- **Investment pool** (`invests` in a population, by class): each class puts its `invests` percent of its savings a minute into its city's pool (the game's nobles and wealthy 20%). Once the pool holds the cost of the best investment, and no level is queued, it funds a level of it, and each class that put in owns a share by what it put in. The best investment is the building with room for a level whose level is expected to earn most for its cost: its work's worth less its wage bill, over its cost. Services are never invested in. The bonus for goods the city is short of is still to come.
- **Market window**: the city tab's MARKET button opens a window listing each resource with the city's stock, supply and demand a minute, their net (green while more is made than wanted, red while less) and price.
- **Problems** (`FindProblems` in `src/sim/CityBuildings.h`): the city tab's last box lists the city's worst three problems, or "No problems". In order: a class short of a good it needs ("Meat short: Unskilled at 60%"), a job slowed by a good it lacks ("Iron short: Armourer at 40%"; a missing input counts before worn upkeep), a good its stores are full of, housing full, and a class with jobs but heads out of work. The worst of each kind comes first. Each job keeps the share of its work it did and what held it back, and each class the good it is shortest of, as of the last tick.
- **Storage**: a city stores at most its blueprint's `storage` of each good (200 for the game's city; no limit without one). A player's market keeps no more than its cities can store between them and lets the rest go; each city is filled to its limit and no further. A city with no owner loses what it can't store.
- **Starting stock**: a new city starts with its blueprint's `starting_stock` of every good (50 for the game's city), so it isn't short of anything at once. Its market keeps that much back too: it lets go only of what is beyond the larger of 10 minutes of demand and the cities' starting stock, and what nothing wants is shared between the cities by their starting stock. BUILD WAREHOUSE (80 money, 20 points) adds 200 to each good's limit (a project's `storage`).

## Review (December 2026)

Worked through for a plains city at founding (100 people, 75 slots):

| Good | Made /min | Wanted /min | Result |
|---|---|---|---|
| Stone | ~18 | 0 | Piles up without end, price at its floor |
| Meat | ~9 | 0 | The same |
| Bones | ~3 | 0 | The same |
| Iron | ~3.75 | 5.1 | Armourers, last in line, stop for good |
| Weapons | 0.75 | 1.25 | Always short, to no effect |
| Tools | 2.4 | ~2.55 | Slightly short, to no effect |

- **Goods with no use**: a third of the goods are never consumed, and people don't eat.
- **Prices drive nothing**: no money, no workers moving between jobs, no trade.
- **Shortages have no consequences**: missing upkeep, security and unemployment change nothing.
- **Inputs are checked a tick at a time**: a job short of inputs makes nothing that tick. Output already followed supply over a minute, so this was a smaller problem than it first looked.
- **Growth is meaningless**: slots are fixed at founding, so a city of 500 has some 425 unemployed. Nobles and wealthy are always idle. *(Step 6: they trade. Step 7: slots grow with people and buildings.)*
- **Management grows with the empire**: a cap per job per city, moved one step at a time. *(Step 5: jobs now follow prices; the player only marks exceptions.)*

## Plan (first economy, mostly done)

The rule: **deep simulation, shallow controls**. The player states intent; the simulation, through prices, works out the detail.

1. **Resources as data** *(done)*: the list of goods lives in `blueprints.json`, not in code.
2. **Gradual shortages** *(done)*: a job makes in proportion to the share of its inputs on hand (`min(stock / wanted)`), and a worker without upkeep works at a fixed fraction, likely 50%. Replaces deferred item 12's price-coupled productivity.
3. **Needs by class** *(done, but for unrest)*: every class eats (meat, later other food); skilled want tools or goods; nobles and wealthy want finished or luxury goods. Needs met: growth and taxes. Unmet: stalled growth and unrest. Every good must have a source and a use, checked when the blueprints load.
4. **Money** *(done)*: taxes per employed head by class, and sales on the market. It pays for projects and units. One number.
5. **Jobs that follow prices** *(done, but for the city focus, which waits until per-job modes prove too fiddly)*: labour drifts every 30 seconds towards the jobs whose output is worth most (output value less input cost). Caps become a per-job **Auto / First / Off**, with an optional city focus (Military, Industry, Growth).
6. **One market per player** *(done, but for a distance loss and trade with other players)*: a player's cities pool into one market, with a loss for distance later if needed. Nobles and wealthy work as traders, passively: each one cuts the pooling loss or improves the price on sales to other players.
7. **Construction and growing slots** *(done)*: construction uses stone and bones; buildings and population add job slots, so a bigger city makes more rather than idling more.
8. **Show problems, not tables** *(done, but for the player-wide ledger)*: the city tab lists its top one to three problems ("Iron short: armourers at 0%"); the market shows each good's net, red or green; later a player-wide ledger. Storage limits, or decay, cap hoards and give warehouses a purpose.

One part of step 3 waits: *unrest* waits for security to have effects (deferred item 9), so the two arrive together. The *source-and-use check* came with step 7: the game's catalogue is refused on load unless every good is made by a job and used by a job, a need or a project (`EveryGoodMadeAndUsed`). Steps 1 to 3 give every good a use and the player something to react to. Step 5 is what keeps the system manageable as the empire grows.

## Deferred

These are intended features that were explicitly put off. Pick them up from here; the plan above says which come first.

1. **More skilled labour**: beyond making tools, weapons and armour, skilled workers will run construction, writing and similar work. They will probably feed the PROJECTS window.
2. **Nobles and wealthy as traders**: they trade passively today (plan step 6), raising sale prices. Still to come: trade with other players, and a loss for distance that traders cut.
3. **Buy and sell orders**: the market will hold buy and sell orders. Today prices come only from supply and demand within the city; a player's cities pool, but nothing is traded between players.
4. **More uses for resources**: jobs' inputs and upkeep, and people's needs, use resources. Construction (skilled labour) and the market (orders) are the next expected consumers. Stone and bones are used by construction.
5. **Housing cost and details**: building housing costs money and takes stone and bones (plan step 7), but needs no workers. Its labour (likely skilled) and finer rules come next.
6. **Tiered housing**: poor housing packs many people into each house. Fine housing holds fewer. Today there is one kind of housing, worth 250 people.
7. **House models**: houses are plain brown boxes. They need real models, and probably different ones for each housing tier.
8. **Jobs from buildings and projects**: slots grow with people and with projects (plan step 7), but only fixed jobs keep their numbers: new slots go to the land jobs. Still to come: buildings adding particular jobs (a workshop adding smiths, so skilled workers stop idling) and new kinds of job.
9. **Security's effects**: security will lower crime and bring other benefits. Today it is only a number.
10. **Unemployment and job changes**: the unemployed have no effect yet, and people never move to a class with open jobs.
11. **Money**: taxes and surplus sales earn it, and units, cities and projects spend it. Still to come: upkeep costs for buildings or units, and an income-per-minute readout.
12. **Upkeep and productivity**: a worker short of upkeep works slower (`buildings.without_upkeep`), which replaced tying productivity to the price of tools. Better tools, or tiers of upkeep, could raise pace above 100% later.
13. **Tuning**: base prices, rates, needs and the 10-minute stock horizon are first guesses, to be adjusted from play. With today's needs, a plains city of about 130 runs short of meat: growth slows there. Since step 7, hunter slots grow with the city, which should ease this; to be checked in play.
14. **Player-wide ledger**: one view of a player's whole economy, income and spending a minute and every city's problems together. The city tab shows one city's problems (plan step 8); the ledger comes next.
