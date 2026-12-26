# OpenApoc vs original X-COM: Apocalypse (1997, DOS)

- **Reference install:** `E:\SteamLibrary\steamapps\common\XCom Apocalypse`. This is the Steam re-release (the DOS game running in DOSBox 0.72). Game files are in `XCOMA\`.
- **Fork:** `Replica-/openapoc` (`xcom-apoc` until December 2026) at `6bd98d7`. It is identical to upstream OpenApoc master.
- **Sources:** the upstream open issues (269 as of 2026-12-04), roadmap issues #263, #264 and #265, and `framework/options.cpp`. Numbers like #263 below are upstream OpenApoc issue numbers.

## 1. Deliberate deviations that are ON by default (quickest wins)

OpenApoc's "More Options" (`OpenApoc.NewFeature`) turns these non-original behaviours on by default. Turning them off with a "Vanilla" preset would remove most of them without new code.

| Option | Default | Original behaviour |
|---|---|---|
| InstantExplosionDamage | on | Damage spreads with the explosion |
| NoInstantThrows | on | Throws happen instantly |
| GravliftLineOfFire | on | Grav-lift floors block line of fire |
| AIUsesWholeInventory | on | The computer's units attack only with what they hold |
| FerryChecksRelationshipWhenBuying | on | No relationship check |
| AllowManualCityTeleporters | on | Not possible |
| AllowManualCargoFerry | on | Not possible |
| AllowSoldierTaxiUse | on | Not possible |
| AdvancedInventoryControls | on | No clip unloading or quick equip |
| PayloadExplosion | on | Ammo doesn't cook off |
| DisplayUnitPaths | on | No path display |
| AdditionalUnitIcons | on | No fatal-wound or psi icons |
| AllowForceFiringParallel | on | Not possible |
| AllowAttackingOwnedVehicles | on | Not possible |
| CallExistingFerry | on | Ferries spawn |
| AlternateVehicleShieldSound | on | Single sound |
| EnableAgentTemplates | on | No templates |
| StoreDroppedEquipment | on | Dropped equipment is lost |
| CrashingGroundVehicles | on | Vehicles don't crash |
| AllowNearbyVehicleLootPickup | on | Not possible |
| AllowBuildingLootDeposit | on | Not possible |
| ArmoredRoads | on | Roads are not armoured |
| OpenApocCityControls | on | Original city controls |
| MarketOnRight | on | Market on the left |
| CrashingDimensionGate | on | Vehicles don't crash at gates |
| CrashingOutOfFuel | on | Vehicles don't crash when out of fuel |
| RunAndKneel | on | Walk and stand by default |
| SeedRng | on | n/a (harmless) |
| AutoReload, LoadSameAmmo | on | Manual reload |
| BattlescapeVertScroll | on | Mouse wheel doesn't change level |
| ATVUFOMission | on | Not possible |
| ShowCurrentDimensionVehicles, ShowNonXCOMVehiclesPrefix | on | Not shown |
| formatAsCurrency | on | Plain numbers |
| GravliftSounds | on | Check against the original |
| DebugCommandsVisible | on | No debug commands |

`OpenApoc.Mod`'s MaxTileRepair and SceneryRepairCostFactor (5 and 10%) belonged to OpenApoc's nightly repair, which no longer runs: buildings are now rebuilt by the original's rules (see #1141 under Cityscape). They are only used by the debug repair key.

## 2. Gaps and behaviour differences, by area

Counts are approximate. The types are:
- **M**: missing feature.
- **D**: behaves differently from the original.
- **B/C**: bug or crash.

### Cityscape (~33)
- **Alien campaign:**
  - Fixed: no Alien Takeover screen.
    - The original announces a takeover under the title "ALIEN TAKEOVER" with its own text (UFO2P.EXE, the strings at file offset 0x14d331, string table 22, entries 78 and 79).
    - The screen (0x6fe10) is full-screen `ufodata/infilt.pcx`, with the title in bigfont centred at the top, X-COM's funds, then in smalfont at x 28 the date (y 85), the organisation's name (y 110) and the text (y 150, wrapped at x 568), and an OK button at (602, 443) with ENTER and ESCAPE as hotkeys. No logo or picture. The game waits while it is shown.
    - OpenApoc showed a one-line notice ("Aliens have taken over ..."), then a message box. It now shows `AlienTakeoverScreen` (`data/forms/city/alien_takeover.form`) with that layout, pausing the city, and the original's text read from the player's own `ufo2p.exe`. If that file is a different version, it falls back to the old notice.
    - Not checked in the running game: the exact text positions against the original's pictures.
  - Fixed: portal placement and movement (#264, #429).
    - The original keeps 10 gate slots per city (0x1439e0 + city × 0x2d4: x, y, z words, then the linked city and slot); three are used, each human gate linked to one alien gate.
    - **New game** (0x6eb10, three times from 0x6cdd0): each human gate's anchor is `random(99)` across and down and `random(6) + 2` up, rejected unless the 2-tile gate fits (x, y ≤ 97, z ≤ 7) and no tile within 1 of the anchor, on the map, holds scenery. It retries without limit. The alien gates are fixed at (74, 23, 9), (72, 25, 9) and (75, 26, 9) (0x6ee50), which OpenApoc's extractor already had (+20 on each axis).
    - **Moves** (0x70790): not weekly. They come each time the UFO launch timer runs out, right after the wave's mission is chosen and before its UFOs come through (0x6d487, and the 5-minute check at 0x4aa70), so every 24 to 72 hours. Each gate gets 5 tries at an anchor `±(2 × week + 15)` tiles away on each axis (re-rolled until within 10 tiles of the map's edges, which may be off the map) and `random(6) + 2` up, with the same scenery check. If all 5 fail it stays.
    - UFOs come out of a gate picked with `random(2)` (0x6d3f0), at its 2×2 centre (0x6daa0).
    - **Before:** OpenApoc placed the gates by a normal distribution around the city centre (spread 25), on levels 4 to 8 weighted towards the top, checked a wider area for any object, and moved them once a week, kept within tiles 20 to 120.
    - **Now:** `City::generatePortals` follows the original, and `GameState::invasion` moves the gates when the launch timer runs out. `City::canPlacePortal` is the original's check.
    - Linked gates and the gate each UFO uses now match. Gates keep their number when they move, and a craft comes out of the gate with the same number as the one it went in by, as in the original (0x3ac90). Each UFO of a wave takes a gate rolled with `random(2)`, so any of the three (0x6d574, 0x6d694), as OpenApoc already did.
    - Fixed: a craft that would come out where another craft already is waits for the same gate until the way is clear (0x6d9c0, which looks for any craft on the tiles the arriving type would take up, 0x5e3c0). OpenApoc let it appear inside the other craft. `Vehicle::exitGateBlocked` now holds it back; `test_city_dimension_gate` checks it.
  - Fixed: Overspawn deployment (#263 item 28) and the "Apocalypse" mass attack after the Control Chamber falls (#263 item 26); see "UFO launches and the mass attack" in section 4. Not found in the executable: a separate bombing raid the day after X-COM first enter the Alien Dimension (#263 item 27). The mass-attack flag (0xf3c78) is set only by the Control Chamber win (and by 0x70c40, which nothing calls), and the flag that forces attack missions (0xe0cc0) is only ever cleared.
  - Fixed upstream (7602a5f1): UFOs kept growing after their alien building was destroyed (#1717).
    - This matches the original. UFO2P.EXE 0xb52a0 sets a flag when X-COM destroys alien building N (0 to 9, flags at 0xde620–0xde67a).
    - The weekly growth (0x6edd0) does nothing once building 7's flag (0xde62a) is set; 0xb52a0's jump table (0xb5270) sends function 7 there.
    - Corrected: building 7 is the **Control Chamber**, not the Organic Factory. The number is the alien building's function (building record +0xaa), and the alien function names in the CD's UFO2P.EXE (0x14ad23) run Incubator Chamber, Spawning Chamber, Food Chamber, Megapod Chamber, Sleeping Chamber, Organic Factory, Alien Farm, Control Chamber, Maintenance Factory, Dimension Gate Generator. Upstream's fix flagged the Organic Factory; `building_functions.xml` in the common patch now flags the Control Chamber. The same building's fall also starts the mass attack (0xb4095), which matches the roadmap's "after the control centre is destroyed".
  - Not a difference, as far as the executable shows: the "mushroom" preview of next week's UFOs (#264 item 13, #1717).
    - The next week's UFOs are ten counts at UFO2P.EXE 0x143d40. Only five places use them: the new-game setup (0x6cef6), the weekly growth (0x6edd0), the weekly launch that takes UFOs off them (0x6d14b), a raise to minimum counts from a table (0x70ce0, which nothing calls directly), and a debug screen (0xba5cd). None of them changes city scenery.
    - So the mushrooms outside the Organic Factory are fixed parts of the Alien Dimension map; they don't grow with the counts. That fits the report that they stayed the same after new UFOs came out.
  - Fixed: aliens from a crashed UFO don't infiltrate the city (#433).
    - The original adds aliens to a building in one place only: 0x3b165 calls 0x5fb50 with the UFO type's crew, then runs the building's alien movement.
    - The issue reports that a crashed UFO left to self-destruct sends its aliens into a nearby building.
    - Now, when a crashed UFO's self-destruct timer runs out, its type's crew goes into the nearest standing building without an X-COM base, at most 100 of each type, and that building's alien movement runs.
    - Which building the original picks for a crash wasn't traced; nearest is a guess. The self-destruct timers weren't found in the executable either.
  - A UFO landing at a building (UFO2P.EXE 0x3b165) does one of two things:
    - If the building holds an X-COM base, it starts a base defence (0xacb00).
    - Otherwise it adds its type's crew (table 0xdd0ec, 14 alien types) to the building, at most 100 of each type (0x5fb50), then runs that building's alien movement (0x6f830).
    - OpenApoc did the same, but had no cap. It now caps each type at 100.
  - Not a difference: aliens jump straight to their target building with no travel time (#697). The original's hourly move (UFO2P.EXE 0x6f970–0x6f992) subtracts the group from one building's counts and adds it to the other's, for all 14 alien types at once. There is no travel.
  - Fixed: too many illegal flyers in the mid and late game (#1714). Organisation missions now follow the original's tables, with at most 10 pending in the city and at most 2 craft per illegal flyer mission (see section 4, "Organisation missions and illegal flyers").
- **Organisations:**
  - Mostly fixed: upstream said they don't buy or sell vehicles, manage budgets, send illegal flyers based on relations, or retreat damaged craft (#264, #1000, #1053).
    - They now buy combat vehicles each hour from their own money, as in the original (see section 4, "Organisation vehicle purchases").
    - Their missions, illegal flyers included, follow the original's tables (see section 4, "Organisation missions and illegal flyers").
    - Selling vehicles: the original never sells them. Its purchases only count craft in stock at home toward a type's limit, which OpenApoc now does too.
    - Retreating craft: the original's retreat on damage (UFO2P.EXE 0x586c0, run when a craft is hit) only acts on craft with a home base, so X-COM's. A hit that leaves the craft below its threshold, but above its crash level, sends it home with "Vehicle returning to base as damaged", unless it has a target. Ordering an attack lowers the threshold to just under the current constitution (0x4ddfa, 0x536e8).
      - The threshold (0x5db20) is the type's base constitution times its attack mode's share from table 0x12d950: 75% evasive, 50% defensive, 25% standard (the default), 15% aggressive. Civilian types start evasive. Modes 4–6 (33%, 30%, 10%) are used by scripted craft.
      - OpenApoc had the message (`VehicleEscaping`) but never sent it, and damaged craft fought on. Now `Vehicle::checkDamagedRetreat` runs on each hit. The lowered threshold after an attack order isn't kept; a craft that has a target never retreats, which comes to the same thing.
  - Fixed: the long-term relation value is missing (#1457).
    - The original keeps two relation tables: current (UFO2P.EXE 0x16ec28), which play uses, and long-term (0x16f078).
    - The long-term value moves only on events. It's copied from the current one when an organisation asks X-COM for a bribe (0x97472) and in a few other dialogs (0x97b1a, 0x98100), and both would be set to 100 when an organisation allies with X-COM (0x98030), which never happens (see the alliance offer below).
    - The relation text (0x93c60) names the long-term band. When the current band differs, it says "formerly", as in "Megapol: formerly friendly with: X-COM". The diplomacy grid (0x94194) shows long-term relations, with current ones on a toggle, and marks pairs whose bands differ.
    - The bands (0x940e0) are allied above 74, friendly above 24, neutral above −25, unfriendly above −50, and hostile at −50 or below. OpenApoc had −25 as neutral and −50 as unfriendly; it now matches.
    - OpenApoc already kept a long-term relation, re-based by takeovers and treaties. It's now also re-based when an organisation asks for a bribe, and the bribe screen and Ufopaedia name it with "formerly" as the original does.
    - Not a difference: the diplomacy grid. The screen exists (0x932e0: a 27 × 27 grid of `icons.pck` frames 62–77 at (16, 32), 16 pixels a cell, "D" toggling long-term and current relations, and clicks that only open "diplomatic negotiations" boxes that do nothing, or cycle X-COM's relations as a cheat). But its only caller is case 2 of a jump table in the city's input routine (0x4a834) whose index is always 0, with other debug toggles. So the released game can't open it, and OpenApoc doesn't add it.
    - The other copies of current into long-term relations: the "Diplomatic Rift" screen (0x97170, at 0x97472), the "Offer Cash Settlement" bribe screen (0x977f0, at 0x97b1a, for the organisation's attitude to X-COM), and after an alliance with X-COM (0x97e80, daily), 0x98100 copies them for every organisation both new allies are hostile to.
    - The bribe screen's copy is now ported: once the screen has shown the relation, the organisation's long-term relation to X-COM is set to its current one, so "formerly" goes away and raids lose that drive.
    - Not a difference: the alliance offer (0x97e80, daily, per organisation). The released game never makes it, so OpenApoc, which has none, matches.
      - **Conditions:** the organisation's attitude to X-COM rose by more than 15 since the last snapshot, or the organisation and X-COM have at least 3 common enemies (both at −50 or below, 0x98090). It must also be above 24 towards X-COM and not yet allied (75 or more, 0x922b0), and X-COM must be above 24 towards it.
      - **The sender:** it also needs an agent from the 180-slot agent list at 0x144918 (stride 0xce) with owner +0x21 = the organisation, standing +0x22 = 6, +0x7d not −1 (0x7ad00), and not under alien control (+0x20 = 0, checked at 0x97f27). Without one it skips the offer (0x97f21).
      - **The message:** "An alliance with X-COM has been requested by: " (table 37 entry 143), then the record's name, ", " and the organisation's name, with Yes and No.
      - **Accepting:** both sides' current and long-term relations go to 100. Then, for every organisation both are hostile to, both long-term relations are set to the current ones (0x98100).
      - **Why it never happens:** the list is the game's agents. Their score is at +0x38, as in "Promotions", and the agent type is a separate argument of the agent-creation routine (0x79350: `al` indexes the agent type table at 0xf3ed0, `dl` becomes the owner at +0x21, `bl` becomes +0x22). That routine is the only code that writes +0x22, and all 12 of its callers pass 0. The new-game template (`SCENARIO/SAVEGAME.DAT`, list at file offset 134506) also has 0 in every slot. So no agent ever has standing 6.
      - The rest of this unfinished VIP system is dead as well. 0x7ae80 puts an agent under alien control (adds 1 to +0x20) and then calls 0x7ad50. That routine takes an organisation over when its controlled agents' standing (counting only standing above 4) outweighs its free agents' standing, and frees it otherwise. But nothing calls 0x7ae80 or holds its address.
      - The same lookup (0x7ad00) is also made at 0x95975 and always finds nobody there too.
  - Fixed: damage done by other organisations was blamed on X-COM (#776).
    - In the original, the two places that charge city damage (UFO2P.EXE 0x41a72 and 0x56293) add the tile's value (scenery byte +0xc) to score category 6 only when the attacker is organisation 0 or 1, X-COM or the aliens. Other attackers only change relations (0x5f830, −25 or −5).
    - OpenApoc's `Scenery::applyDamage` already does the same, and also counts organisations the aliens have taken over as aliens.
    - Scenery that falls and crashes still counts whoever started it.
  - Fixed: the infiltration graph is now the original's curved graph (#1211, #1537).
    - The original (UFO2P.EXE 0x99db0) keeps each organisation's current value and the 55 daily values before it (0x6fdd0 shifts them once a day). It plots them oldest first, 6 pixels apart, at screen x = 21 + 6 × (55 − day) and y = 347 − 1.5 × value, clipped to the graph, so values up to about 185 show. It joins them with curves (0x46840) from the midpoint of one pair of days to the next, bending towards the day between them.
    - OpenApoc drew straight lines over 42 days, stretched to fill the graph, with values capped at 100. Its history list also grew forever.
    - Now it draws the original's 56 days at the original's scale, with the curves done as quadratic Béziers between midpoints, and keeps 55 days of history.
  - Raid limits (#999): upstream sent `ceil(available vehicles / buildings)` craft, at most 5, as the issue gives. The executable sends at most 2 (UFO2P.EXE 0x92ef5), and OpenApoc now does too (see section 4, "Organisation missions and illegal flyers").
  - Fixed: buildings are rebuilt by OpenApoc's own scheme (#1141): each night `City::repairScenery` mends damaged tiles and, with construction vehicles, rebuilds destroyed ones, paid by the owner. The original's repair code wasn't found: the daily routine (0x4aaf0: recruits, 0x6fdd0 history shift, 0x98180 score) doesn't repair, and no check on the Construction Vehicle (type 13) leads to it.
    - Traced: the original rebuilds in one place, 0x7f690. It's called only from the city's start-up (0x10717), which runs when a game is loaded, including the return from every battle. There is no daily or hourly rebuild.
    - Each pass, every organisation restores up to its rebuilding rate (organisation record +0x10, from the static table at 0xdfdc4 +16) of its own buildings' tiles that differ from the starting map. It goes level by level (0–9), then row by row. Each tile costs 1000 × its tile type's value (0x153074 + type × 0x34), taken from its funds with no check that it can pay; X-COM's funds aren't charged.
    - The pass goes building by building, in the original's building order, and covers every tile inside a building's bounds, not just the building's own parts. X-COM's buildings are rebuilt too, free of charge.
    - **Before:** OpenApoc rebuilt each night with its own scheme (`City::repairScenery`, with construction vehicles and the `OpenApoc.Mod.SceneryRepairCostFactor` and `MaxTileRepair` settings).
    - **Now:** `City::rebuildBuildings` does the original's pass, on loading a game and at the end of every battle, for the city the player is in. The nightly repair no longer runs. Construction vehicles do nothing, as in the original. `City::repairScenery` is kept for the debug repair key.
- **Vehicles:**
  - Fixed: ground traffic has no lanes, overtaking or collisions (#785). What the original does (UFO2P.EXE, the road mover 0x30980 once a frame):
    - **Lanes:** right-hand traffic. A road vehicle follows a fixed curve across each tile, picked by the side it enters and the side it leaves (route table 0xd6a00, index `entry + 4 × exit`, plus slopes). The straights run 4.5/32 of a tile right of the centre line (northbound at x = 20 of 32, southbound at x = 11). Right turns are tight and left turns wide.
    - **Queueing:** one moving vehicle per tile per direction (0x32000; a test there that was meant to allow a gap compiles to always true). A vehicle on the next tile going the same way caps the follower's speed at its own (0x32190).
    - **Junctions:** a vehicle slows to a crawl or stops for one on the junction whose route crosses its own (16 × 16 table at 0xe6a30, where opposite straights don't cross), and of two heading for the same junction the slower, or further back, gives way (0x324b0).
    - **Stalls:** a vehicle held at 0 speed for 60 updates turns round on the spot and finds another way (0x329d0).
    - **No overtaking and no collisions between vehicles:** no code changes a vehicle's lane or damages another vehicle. Vehicles are only destroyed when the road under them goes (0x34b90, 0x33e9e).
    - **Now:** a road vehicle is drawn in the right-hand lane of its heading (`Vehicle::laneOffset`), waits while another going the same way is within a tile ahead, and waits to enter a junction tile while a vehicle crossing its way is on it or is nearer to entering it (`Vehicle::heldUpByTraffic`). OpenApoc's lack of overtaking and collisions already matched.
    - **Routes:** the table at 0xd6a00 has 16 entries of a pointer, a point count and a speed, one for each pair of entry and exit sides (0 north, 1 east, 2 south, 3 west). The points (from 0xd50a0, all 16 routes in table order) are 4 words: x and y in 32nds of the tile, a height (always 2) and a facing in eighths. Straights have 32 points and no speed; right turns 19 points, left turns 34, and the turn round (same side in and out) 54, a loop to the far side of the tile. The mover (0x30d80) puts the vehicle at point `progress / 4` of its route, and each update adds its current speed (+0x6e) to the progress (0x33d74), so a straight tile is 128 units long.
    - **Speed for turns** (0x34049, 0x3277a): on entering a tile, a route with a speed (2 or 3) sets the vehicle's speed (+0x102) to it. On a straight it looks at the next tile: at a junction it slows to 3 if it will turn there (0x34094), and on a bend it takes that route's speed. Otherwise it goes back to full speed, +0x100. That is set at 0x77385 from the engine table at 0x129e90 (the same `top_speed` OpenApoc reads, 3 to 7 for ground engines), plus 4 when the vehicle's +0x176 is under 350, which wasn't identified. So the turn speeds are in OpenApoc's own speed units. The speed changes by +0xfc or +0xfe every other update (0x34220).
    - **Turning round** (0x329d0): after 60 updates at speed 0 (+0x70), a vehicle on a straight route that isn't on a junction switches to the turn-round route of the same entry side, keeping its progress, reverses its heading and plans a new way (0x30bd0). On a junction or a bend it only starts counting again.
    - **Now:** the routes are read from the player's own `ufo2p.exe` (file offset 0x137544, `RoadRoutes`); without that file vehicles keep to their lane in straight lines as before. On a flat road tile a road vehicle is drawn along the route for the side it came in by and the side it will leave by, facing the way the route does, at the same share of the way across the tile as it has gone along OpenApoc's path through the tile's middle (`Vehicle::roadDrawPosition`). It slows to the route's speed on a turn and on the tile before one (`Vehicle::roadSpeedLimit`). Held up for 60 updates on a straight road, it takes the turn-round route on that tile and plans a new path from the tile's middle that doesn't go on the way it was going (`Vehicle::turnRoundInTraffic`, and the new `avoidFirstStep` of `City::findShortestPath`); if there's no other way it plans the old one. Elsewhere it waits again, as in the original, where before it drove on.
    - Fixed along the way: the lane offset added with the queueing rules was never drawn. The city view draws a vehicle at its tile object's position, which was always the vehicle's own position. `TileObjectVehicle` now keeps the offset it was placed at, so the vehicle is drawn, picked and hit in its lane or on its route.
    - Fixed: road vehicles were drawn 6 pixels too low, so cars heading east or north showed on the kerb or the footpath. The original draws a vehicle at its position less the full image position from its type (0x30fc3, copied at 0x5d41e: 16, 16 for road vehicles), and draws height a pixel per sixteenth of a level, with the flat routes at height 2. The extractor used three quarters of the second value (16, 12) and OpenApoc drew no route height. Road vehicles now take the full value (the extractor, and `GameState::initState` for data extracted before), and are drawn 2 pixels up (`TileObjectVehicle::drawStatic`). The car pictures have their ground centre near pixel 16 down, so the car now sits on its lane point. Flying vehicles keep three quarters of 32, which is right: the original keeps a flying craft at the floor of its level (0x30edb: x = tile × 32 + size_x × 16, the same for y, z = level × 16; the sizes are copied from the type at 0x5d3fe), and OpenApoc flies it half a level higher, at the middle of its tile, so the 8 pixels less lands it in the same place. The last moment of a landing, when OpenApoc lowers the craft into the pad's own tile, is drawn 8 pixels lower than the original would draw that height.
    - Fixed: the Alien Battleship and Mothership (2 × 2 × 2) were boxed round the middle of their tile, half a tile and half a level off the grid, so a crashed one sank half a level into the ground. The original places a craft at the middle of its footprint, counted from the tile it is in, on the floor of its level (as above), and a 2 × 2 × 2 craft's anchor (64, 48 in OpenApoc) already assumes its box stands on a floor. A flying craft's box now fills the tiles from its own up (`TileObjectVehicle::getCenterOffset`, half a tile on for each tile of size over 1), so it is drawn, hit and aimed at there. Its position, paths and owning tile are unchanged, and craft one tile in size are not affected. Its shadow, smoke and muzzle are placed from the box. The Overspawn, which has its own anchor, is left alone. `test_traffic_view` with `BIG_UFO=c` places a crashed battleship and scout on open ground and marks the battleship's box.
    - **Acceleration** (0x34220, once a frame for each road vehicle): the speed (+0x6e) moves towards the speed it should go at (+0x102) by the acceleration (+0xfc) or braking (+0xfe) times the game speed setting / 2 (at setting 1, by the whole of it every other frame), without passing it. Slowing down, a speed under that step goes straight to the target. A frame moves the game on by the setting in 36ths of a second, so the speed changes by half the acceleration each 36th of a second. Both values are set together (0x772a0): the first engine's power (engine table 0x129e90, +0) over the vehicle's weight (+0x176: the type's weight, 0x12861a, and its equipment's), kept between 1 and 10. The same routine sets the full speed (+0x100) from the engine's speed, +4 under a weight of 350.
    - **Stopping:** the queueing and junction rules lower the speed a vehicle should go at (0x32000: to the speed of the one ahead in its lane, or 0), and it brakes towards it. A vehicle down to 2 or less that is still held up when it is within 2 points of its route's end stops dead (0x326a0).
    - **Hills:** the route table has 64 entries: the 16 flat routes, then 16 going up and 16 going down (index + 16 when the tile is a hill rising in the direction of travel, + 32 when the vehicle has dropped a level onto a hill, 0x33e4c–0x33ff9). Only the 4 straights of each are filled in: 32 points in the same lanes as the flat straights, climbing from height 2 to 17 (16ths of a level) or back, with facings 8–11 and 12–15 for the climbing and descending pictures. There are no turns or turning round on a hill.
    - **Now:** a road vehicle keeps its current speed (`Vehicle::roadSpeed`), which moves towards its engine's speed, or the route's speed limit, by half its acceleration (`Vehicle::roadAcceleration`) each 36th of a second (`Vehicle::changeRoadSpeed`). Held up by traffic it stops at once, and it starts off again from standing, as do vehicles leaving a building or coming to the end of their way. OpenApoc already climbed a hill by a level across the tile, in its lane, with the climbing and descending pictures, as the original's hill routes do; the tile after a hill now keeps the side the vehicle came in by, so its curve and speed limit apply (it lost them because the vehicle changes level on it), and vehicles don't turn round on a hill.
    - **Pace:** the road mover (0x30980) runs once a frame, from the main loop (0x10f41), and adds speed × the game speed setting to the vehicle's progress (0x33d74), with 128 to a tile. A frame moves the game on by the setting in 36ths of a second, so a road vehicle goes its speed in 128ths of a tile each 36th of a second: at normal speed a speed-7 car crosses about 2 tiles a second. OpenApoc moved ground vehicles like flying ones, speed / (32 × 36) of a tile each 144th of a second, which is 2.25 times slower (under a tile a second at speed 7). The speed numbers themselves match: the engine's speed, +4 under a weight of 350 (0x77385), which is OpenApoc's `getSpeed` for road vehicles, whose types have no speed of their own.
    - **Now:** road vehicles go the original's pace (`ROAD_VELOCITY_SCALE` in the ground mover, and in its tiles-a-tick count for fast-forward). Their velocity is the real one, so craft firing at them lead them by it, and the aiming penalty for a moving craft compares their speed, not their velocity, with their top speed. The Overspawn walks at its own pace, as before.
  - Fixed: flying craft flew at less than half the original's pace.
    - **The original** (UFO2P.EXE 0x39960, once a frame from the main loop at 0x10f46, for each of the 80 vehicle slots at 0x160fd8, 0x276 bytes each): a craft moves a step of its path at a time. Each step (path entries at +0x7e, 8 bytes: x, y, z and a direction) goes one tile across, one level up or down, or both. The direction (+0x66) indexes the table at 0xd7580: 0–7 are north, north-east, east and so on round, and 8 is straight up or down (0x3a74f skips the move across). Each frame adds speed (+0x6e) × 3 × the game speed setting to the step's progress (+0x64), or speed × 2 for an odd, diagonal, direction (0x39d4f), and the step ends at 384 (0x39db8). The drawn position is the step's start plus the direction × progress / 12 in 32nds of a tile, and the level change × progress / 24 in 16ths of a level (0x3a70f).
    - So a straight step, or a climb or descent of a level, takes 128 / speed 36ths of a second, the same pace as a road vehicle's, and a diagonal step (√2 tiles) half as long again. The speed moves towards the speed it should go at by the acceleration, as for road vehicles (0x39bb3, the same as 0x34220). The full speed and acceleration come from the first engine fitted, as for road vehicles (0x772a0); for types 10–19 and 25–32 that routine first clears them, so without an engine those don't move. OpenApoc's `getSpeed` gives the same numbers, except that it adds up every engine rather than taking the first.
    - **Before:** OpenApoc flew a craft in a straight line to each step at speed / (32 × 36) tiles a tick, 2.25 times slower across, and a level (16 to the velocity's 32 across) in half a step's time, about 1.1 times slower than the original. A diagonal step went at the same speed along the line, so in √2 straight steps' time rather than 1.5.
    - **Now:** the flying mover sets the velocity for each step so that it takes the original's time: the larger of the tiles across and levels, plus half the smaller of the x and y moves, × 128 / speed 36ths of a second (`flyingVelocity`). The turbo count of ticks a tile matches. Turning speed was scaled to match, so a craft turns as much in a tile as before, and OpenApoc's own slowdown for sharp turns keeps the same share. A craft that is shot down starts its fall drifting as fast as before. The aiming penalty for a moving craft uses the speed its velocity stands for. `test_city_dimension_gate` flies a Valkyrie Interceptor east and diagonally and checks how far it goes in 4 updates.
    - **Acceleration:** the speed moves towards the speed the craft should go at (+0x102) by the same rule as on roads (0x39bb3). Without an engine, a craft keeps its type's acceleration (the vehicle table's, which the extractor reads as `acceleration`). A craft that arrives keeps its speed while it hovers; only the craft the player has selected in one control mode (0xd4e28 = 9) stops dead (0x3d3ce, 0x3ea00). An X-COM order to a craft standing or in a building sets both speeds to 2 (0x4df5f).
    - **Cruising speeds** (0x596a0, from each craft's combat update 0x586c0, which the vehicle loop runs every few frames): the speed a craft should go at comes from its attack mode's profile (table 0x12d8be, 0x94 bytes a mode; 0 evasive, 1 defensive, 2 standard, 3 aggressive, 6 UFOs).
      - A craft attacking or following another (+0xcf = 1, the craft in +0xd0) keeps at the profile's distance for the target's type (+0x02 by type: evasive 20 tiles, defensive 12, standard 8, aggressive 4, UFOs 5), by the largest gap in tiles and levels (0x5ce00). With m = 2 at 3 tiles or more (1 below): further than 1.5 × the distance, or nearer than the distance − m, it goes at full speed; further than the distance + m at the target's speed (its +0x102) + 1; otherwise at the target's speed. Only UFOs' profile (+0x47) also does this for the craft they picked to fire at (+0x158).
      - Otherwise, a craft that a UFO is going after goes at full speed, and any other at two thirds of full speed (0x59a3f).
      - A craft below its retreat threshold but not crashing (+0x16a, set at 0x58721) goes at full speed.
      - It is kept between 1 and full speed.
    - **Fired on:** a shot fired at a craft marks it with 35 for the shooter's type (+0x136 by type, 0x5a319), counted down by 1 an update (0x57870). While marked, unless its mode is aggressive (whose profile marks no types, +0x6a) or it is crashing, each new step picks two thirds of full speed plus 0 to a third more, at random (0x3d638). The combat update can override it until the next step.
    - **Dead code and other movers:** the fallback step planner (0x3dfa0) has a random 2-to-full-speed pick (0x3ebc7) behind a flag that is cleared at its start and never set before it, so it never runs. A random 2 or 3 (0x40210) belongs to the planner for the other kind of ground vehicle that this loop moves (0x3f770). Wandering from a building picks 1 to 4 (0x3b741), and other one-off settings (going home 0x591b1, retreating 0x58745) last until the next combat update.
    - **Now:** a flying craft keeps its current speed (`Vehicle::currentSpeed`, shared with road vehicles), which moves by its acceleration each update towards the speed it should go at (`Vehicle::aimSpeed`, from `Vehicle::flyingAimSpeed`, or `Vehicle::pickStepSpeed` under fire). Craft that are shot at are marked for 35 updates (`Vehicle::ticksFiredOn`, set in `VEquipment::fire`). A craft setting off from standing starts at 2, and keeps its speed when it arrives. Each step's velocity is set from the current speed, and rescaled as it changes. `test_city_dimension_gate` checks a Valkyrie's speed rising from standing to two thirds of full speed, its pace there, its aim speed at five distances from a UFO it is attacking, and its pick under fire.
    - **UFOs' own targets:** a craft now keeps the craft it last picked to fire at (`Vehicle::fireTarget`, as +0x158, not saved). A UFO keeps 5 tiles from it as from a craft its mission is to attack, and the craft it is after counts as chased. The test checks a UFO aiming for full speed 20 tiles from its target and matching it at 5, and its target aiming for full speed, then two thirds once the UFO lets go.
    - **Group control** (0x596e3, 0x59817): with several craft selected in the city view (the list at 0x182ad4, the first one the leader, 0x183a40), each other selected craft regulates its speed against the leader as if following it: the same thresholds as above, at its attack mode's distance (the profile table gives the same distance for every craft type, 20, 12, 8 or 4), and the leader's speed (+0x102) instead of two thirds of its own. It lasts as long as they stay selected, so it isn't an order. `Vehicle::flyingAimSpeed` now does this from `City::cityViewSelectedOwnedVehicles`, taking the first as the leader, for a craft with no target of its own (how the original orders a craft that is both selected and following wasn't followed through). `test_city_dimension_gate` checks the five distances.
    - **Road vehicles and the combat update** (checked in the running original, DOSBox-X, with logging breakpoints, on a new Easy game): the speed routine 0x596a0 has no check of the vehicle's kind itself; whether it runs depends on its caller, the combat update 0x586c0. Over hours of game time at the fastest speed, with dozens of civilian cars on the roads, the combat update ran only for vehicle slots 5 to 10, which are X-COM's own six craft (37 times each in the window), never for the city's road traffic. The speed routine 0x596a0 was not reached at all while X-COM's Wolfhound APC drove out of its base, though that window was short and a flying craft was not seen to reach it either (no craft got far enough to do so), so this is evidence rather than proof. Road vehicles keep the road rules, as before.
    - **Turning** (0x3a6d0, 0x380a5, 0x381f0, 0x39cda): a craft faces each step's way at once: the mover sets its facing (+0x68) to the step's direction every frame (0x3a762). At a step's start it keeps the way it last went across and the new one together (+0xf8 = last × 8 + new; none for a step only up or down). The table at 0xd6b80 has, for each of the 64 pairs, the picture to show in each 40 units of the step's 384 of progress, ending with -1, and then a slowdown. A 45° turn takes 6 pictures in 2 directions (16ths of a turn) apiece, a quarter turn 5, three eighths 7, and a half turn 9, clockwise; one entry (north-east to north-west) skips a picture. Pictures 24–39 bank right and 40–55 bank left (picture 27 and 51 face north), as the extractor loads them. Past the turn, or past 360 of progress, the craft shows its normal picture: flat, or climbing or descending. On the turn its speed is held to the slowdown over its weight (+0x176), at least 1: 25000 for a quarter turn, 15000 for three eighths or a half, none for 45°. Its shadow turns with it in 8 directions, by the share of the turn's pictures shown, the shorter way round. UFOs (their type's first word is 0) and the Space Liner (type 15, which has no banked pictures) show no turn pictures.
    - **Before:** OpenApoc turned a craft gradually at a turning speed it made up, banked while it turned, and held it at the end of a step until the turn was done, slowing it down on sharp turns by a made-up rule.
    - **Now:** a flying craft faces the step's way at once and keeps the turn (`Vehicle::turnFrom`, `turnTo`, `stepStart`, not saved). It shows the original's turn pictures (`Vehicle::updateSprite`, from the table in `vehicle.cpp`), its shadow turns as in the original, and it is held to the turn's speed for its weight (`Vehicle::turnSpeedCap`). A craft hovering to bring a weapon to bear on an enemy still turns OpenApoc's own way. `test_city_dimension_gate` turns a Valkyrie from north to east and checks its facing, the 5 right-banked pictures from north to east, its speed on the turn and its picture after it. `test_traffic_view` with `TURN` set films a Valkyrie making that turn.
    - **Not the same:** a road vehicle leaving a building starts at speed 4 (or its full speed if lower) in the original, set right after its way is planned (0x4ddb9); OpenApoc's starts from standing. A held-up vehicle stops at once rather than braking to a stop, and the speed isn't saved, so after loading a game moving vehicles start from standing. Where OpenApoc moves the logical vehicle back to the tile's middle to turn it round, the drawn vehicle jumps along the turn-round route, as the original's does when it swaps routes with the same progress. `test_city_dimension_gate` checks the route data, the lane and curve drawn, the slowdown before and on a turn, a car turning round behind one that won't move, the queue, and that traffic keeps flowing. It also checks a police car's acceleration from standing and when slowing down, its pace at full speed, and a car driving up a hill keeping its lane and then its route on the tile above.
  - Fixed: vehicle firing and target leading differ (#152, #153). Accuracy, targeting modules, reload times, firing arcs, range, aim-ahead and target choice now follow the original; see "City combat" in section 4. #153's remaining item, the Brainsucker's leap, now leads its target as the original does; see "Brainsucker leap" in section 4.
  - Fixed: defence array lasers and plasma don't work (#1088). They failed on craft with more than one weapon.
    - A headless harness, `tests/test_point_defence.cpp`, puts a Hawk 12 tiles from an alien craft that fires one guided missile at it. With only a Laser or Plasma Defence Array fitted, the array fired at the missile as soon as it came in range (about 4 and 5¼ tiles, its range of 128 and 168) and shot it down, so the Hawk took no damage.
    - With a Lancer laser gun fitted after the array, the array never fired and the missile hit. `Vehicle::update` set its "has a point defence weapon" flag from each active weapon in turn, so only the last weapon in the list counted. Any active point defence weapon now counts, and the same case shoots the missile down.
    - Fixed: which missiles it goes for. The original picks a point defence target in UFO2P.EXE 0x59530, for each vehicle with a weapon whose point defence flag (weapon table 0x129b3c, field +0x18) is set. It looks through the 50 projectile slots (0x179a5c, 0x15e bytes each) for one from a guided weapon (+0xc) that is aimed at a vehicle (projectile +0x13a; shots at buildings and the ground store −1 there, see the callers of 0x543d0) whose owner is allied with this vehicle's owner: 0x922b0 tests that the target owner's relation to us is 75 or more (0x1277e5), and an owner's relation to itself counts. The nearest such missile becomes the target (+0x164). Who fired it doesn't matter.
    - OpenApoc went for missiles whose *firer* was hostile to the craft, whatever they were aimed at. It now follows the original: missiles aimed at its own or allied craft, from anyone; missiles aimed at other craft, at buildings or at the ground are left alone.
    - Fixed: a point defence weapon only ever fires at its missile target (0x59cc0 sends a point defence weapon to 0x5b2c0 with the target from 0x59530, or skips it). OpenApoc also fired defence arrays at enemy craft.
    - `test_point_defence` adds two cases: a missile from an alien craft aimed at an unarmed civilian craft beside the Hawk is left alone, and a Hawk with only an array doesn't fire at an alien craft 2 tiles away.
    - Kept: OpenApoc still skips missiles outside the array's firing arc when picking one. The original's choice has no arc check, but its firing step (0x5b2c0) does: a missile outside the arc is chosen and the weapon waits 5 updates. Skipping it lets OpenApoc's array pick another missile meanwhile.
    - Fixed, as an option: how far ahead it aims (#153). The main loop (0x10f3c) runs the projectile mover (0x546d0) once a frame, and it moves each missile `speed × setting / 2` steps (0x56365), while the craft updates run `setting / 2` times a frame. So a missile moves its speed in steps each update. But the array's aim (0x5b543) moves on by `t × step × speed / 2`, with `t = distance / shot speed` updates: half of the missile's travel.
      - OpenApoc led by the whole of it. The new option `PointDefenceFullLead` (City tab, on by default, off in vanilla mode) keeps that; with it off, the array aims half as far ahead, as in the original.
      - It only matters for a missile crossing the array's view, aimed at another craft. A missile coming straight at the array is led along the line of fire either way. `test_point_defence` runs the head-on cases both ways (all shot down), and a crossing case where a missile aimed at a second X-COM craft is led by 3.1° with the full lead and 1.5° with the original's.
  - (D) Fixed: vehicles behaved differently returning home and routing through the Alien Dimension (#477, #761, #753).
    - **Two cities, one day each** (main loop 0x105d0): the original only runs the city that's loaded. Each day it runs the alien city (only while an X-COM craft is there or on its way) and then the human city, for the same day. A craft going through a gate (0x3ac90) leaves the map and is "in transit"; at the end of the pass (0x1089c) it becomes ready and comes out at the start of the next day. So a craft coming back from the alien dimension misses the rest of that day in the human city, as #753 says.
    - **Linked gates:** human gate i leads to alien gate i and back (0x6ee50). It comes out on the gate's tile (0x6eef0), or waits while another craft is in the way.
    - **On arrival** (0x6eef0): in the human city the craft returns to base. In the alien city it heads for the landing pad of the first alien building, in the .bld order, whose research is done and whose mission hasn't been won (0x4a1e0); with none, it moves to a random spot up to 5 tiles from the gate. No "Sleeping Chamber first" or hovering rule was found (#761's description).
    - **A target that dies or leaves** (0x581d0, from vehicle death 0x58040 and gate entry): every craft chasing it stops where it is. An X-COM craft in the human city then returns to base if no alien craft is left there (0x58390). This is #477's "frozen" craft.
    - **UFOs going home** are taken off the map and added back to the alien fleet's counts; the alien city places them anew when it loads (0x6e4f7). OpenApoc moves the same craft to a random spot at the top of the alien city, which comes to the same thing.
    - **Before:** OpenApoc's craft came out of a random gate, 1–2 seconds after entering the human gate or 1–2 hours after entering an alien one. In the alien city they just hovered near the gate, and craft whose target was destroyed hovered where they were.
    - **Now:** `Vehicle::dimensionGate` keeps the gate's number, so the craft comes out of the linked gate. The extractor lists the alien gates in the original's slot order. Craft come out at the next midnight (`Vehicle::ticksToDimensionArrival`), head for `Vehicle::nextAlienBuilding` or wander near the gate, and `Vehicle::releaseChasers` stops and sends home craft whose target is gone.
    - Not changed: OpenApoc runs both cities at once on one clock, so the alien city doesn't start each visit at a random morning time. Craft also enter a gate when sent to it, rather than only by an order to the gate's own tile.
  - Not a difference, as far as the data shows: ATVs can't go off-road (#1728). The original's vehicle table (UFO2P.EXE 0x189C8C) gives every ground vehicle, from the Autotaxi to the Griffon AFV, movement type 0; only the Overspawn has its own type (2). OpenApoc's extractor maps type 0 to road vehicles, and its off-road ("ATV") movement is used only by the Overspawn. The original's ground movement code wasn't traced to confirm that it keeps to roads.
  - (B/C) Many stuck-vehicle bugs and crashes. Partly fixed; these are OpenApoc bugs, not rules from the original. `tests/test_stuck_vehicles.cpp` loads a save, checks the road segment map, runs the city in 10-minute steps and lists every vehicle and person outside with an order who hasn't moved. It can also trace one vehicle's orders tick by tick. It is run by hand on the saves attached to the issues.
    - Fixed: a ground vehicle stranded on the Superhuman city's lower highway (#1750). That highway is a closed loop with no junction or ramps. `City::fillRoadSegmentMap` counted the links a road gained in each step from the segment's first step, so a road that started with no links (only a loop does) moved its first link onto the tile split off at its end. The loop's two 250-tile segments kept one link each, and pathfinding read the second link past the end of the list, as the issue's notes say. The map is built once for a new game and then saved, so `City::repairRoadSegments` relinks such roads when a game loads, and pathfinding no longer reads a link a road doesn't have. A road vehicle that falls onto a road with no way to its home's car entrance now crashes and can be recovered, as in the issue's outcome B, instead of driving round the loop for ever. The original destroys a ground vehicle that falls. The issue's save loads with both segments repaired. The Griffon in it is already on the loop, so it stays there: there is no road off. `test_city_dimension_gate` checks every road segment of a new Superhuman city and drops a Griffon onto the loop and onto the main network.
    - Fixed: hired scientists waiting for a ride for ever (#1704). They were waiting at the Recyclotorium for passenger taxis, and the taxis never landed. Three of its six two-pad landing spots have part of the building just above the pad at x 97. A craft looking for a pad took the nearest free one without checking it could come down on it, so its target was lifted into the sky above the pad. A craft already there was sent to its own tile, waited a second and tried again, for ever. Pads with scenery above them are now skipped. In the issue's save, all four waiting scientists reach their bases within 30 minutes of game time and no vehicle is left stuck.
    - Not checked: the older reports (#562, #789, #968, #989), whose saves are from 2019 to 2024.

### Battlescape (~38)
- **AI (largest gap):**
  - (D) No cover use, no evasive/normal/aggressive stances, no wound penalties, no self-heal, no flanking, no smoke use (#264, #265). Partly fixed: the stances now decide whether a unit returns fire in a turn-based reaction, as in the original; see "Behaviour setting in reactions" in section 4. In real time a "normal" unit behind cover now pops up to fire and ducks back down, evasive units fall back to the original's best spot nearby, and aggressive units go after the enemy they were ordered to attack, as in the original; see "Ducking behind cover" and "Evasive and aggressive in real time" in section 4. Normal units also go to and hold their spot, step out for a line of fire and later step back into that tile; see "Normal units: spot and sidestep". Units pick their target by the original's scores; see "Picking a target". Every branch of the original's real-time routine is now ported, with the simplifications listed in those sections. In turn-based play it runs for the computer's units on their own turn, as in the original: that is the original's whole turn-based AI for them. Their psi attacks (0x91c90) are ported too; see "Psi attacks by the computer" in section 4.
  - The rest of the list comes from the wish list in OpenApoc's #265, not from the original. Checked against TACP.EXE:
    - **Wound penalties:** already in. Fatal wounds and lost health spoil aim (see "Firing accuracy", 0x63c90), and leg wounds cost 10 TU a turn (see "Time units each turn", 0xb9920).
    - **Self-heal:** the original's AI never uses a medikit. Healing is command 39 (0x27) in the battle command queue (0x11f118, run by 0x3dd80). Its handler at 0x3ffd5 is the only code that starts a heal: it sets the wound being treated at unit +0x480/+0x484, and 0xa3880 then heals it over time. The only code that queues command 39 is 0xa3750, the medikit screen's click handler, which turns the mouse position (0x1b25a4/a6) on the body picture into a body part.
    - **Smoke:** the original's AI never chooses an item. It fires or throws what the unit holds (the hand slots, unit +0x32 and +0x34; 0x60e69, 0x614c0, 0x613d0). The code that puts an item into a hand runs only when units are created, when equipment is set up and from the player's own commands: 0x59b80 from the new-unit kit routines 0x24640 and 0x250e0, 0x5aa10 and 0x89230 from loading and setup, and 0x57f70 (swap hands) from the command queue. No AI routine calls any of them directly. So an alien throws a smoke grenade only if it starts holding one.
      - OpenApoc's own computer-player AI (`UnitAIVanilla`) goes further: it picks weapons and grenades from the whole inventory, preferring grenades that do impact damage, so it can throw a smoke grenade when it has nothing better. It also moves a cloaking field into the left hand.
      - **Now:** the `AIUsesWholeInventory` option (Battlescape tab, on by default, off in vanilla mode) keeps that. With it off, `UnitAIVanilla` attacks only with weapons, grenades and Mind Benders in a hand (`UnitAIVanilla::canPickItem`), and doesn't move a cloaking field into a hand. Brainsuckers and Poppers still attack with their own bodies. The AI still reloads from its pack, as the original does: when a shot empties a weapon, TACP.EXE (0x61d93 calls 0x578e0) loads it from the unit's own items, the last ammunition type first and then any that fits, for every unit. Read from the code. Fixed: the computer's units used to reload only while the player's `AutoReload` option was on, which vanilla mode turns off. They now reload whatever the options say (`test_battle_ai`). The original reloads the player's units the same way; OpenApoc's squad still follows the options.
      - `test_battle_ai`'s "held items" check goes through all 8 UFO battles: of 141 aliens, 115 carry something to attack with, and all 115 hold it, so the option leaves no alien without a weapon. None of them carries a usable item only in its pack, so in UFO battles the option changes nothing. It only matters for units that start with something usable in their packs. Organisations' forces in building battles weren't checked for that. The test also checks the rule on a grenade put in an alien's pack.
    - **Flanking:** the original's real-time routine (all ported) has no flanking move. Its spot search only looks for cover from enemies facing the unit. In turn-based play the computer's units run the same routine (see "Turn-based play" under "Ducking behind cover"), so there's no flanking there either.
  - Fixed: the AI throws explosives at its own units (#340).
    - Before throwing an explosive, the original (TACP.EXE 0x613d0) simulates the blast at the target (0x7dc50). It looks at every live unit the blast reaches that is on the thrower's side or that the thrower can see, and that the damage type can hurt.
    - With the thrower's relation r to each unit's organisation: units at r > 50 count as friends hit. A score loses `blast power there × r / 100` for each unit, twice for the thrower.
    - It's unsafe to throw when friends would be hit and the unit's stance (+0x222) is evasive (0), or normal (1) with a score under 20, or aggressive (2) with a score under 0. The stance numbers match the stance icons (190–192 in `icons.tab`) that OpenApoc already uses for evasive, normal and aggressive.
    - OpenApoc's AI added up friendly and hostile damage around the *thrower's* own position, not the target's. So it never saw friends next to the target and threw anyway. It now makes the original's check at the target, with the original's blast loss per tile (no walls), and its damage estimate is also centred on the target.
  - Fixed: Hyperworms get unlimited reaction attacks (#1324).
    - The Hyperworm's bite (`AEQUIPMENTTYPE_HYPERWORM_S_BITE`) is an ordinary weapon with a projectile, so it goes through the same firing code as guns.
    - In turn-based play a reacting unit now fires once and then hands the turn back, as in the original (TACP.EXE 0xbcff5–0xbd017; see "Reaction fire" in section 4). That stops a Hyperworm from biting again and again during one interruption.
    - Not checked in a running battle.
- **Line of sight:** partly fixed (#356). Sight now has the original's range, view cone and aim point, its Spitter and Psimorph rules, and smoke costs at its rate; see "Sight" in section 4.
  - The walk of a unit's sight line through the map's voxels now follows the original's (0x73780, see "Sight" in section 4). The map's look at blocks (0x75460) uses the same walk. The line-of-fire bugs are dealt with separately:
    - Grav-lifts (#1330): their floor pads no longer block shots and sight, behind the `GravliftLineOfFire` option (on by default).
    - Doorways, walls and stairs (#1403, #1448, #1353): fixed. A unit could only be targeted if the line to the middle of its bounding box was clear. That point is on the wall for a Multiworm lying across a door frame or with its tail through a wall, and inside the stairs for a unit under the low end of a staircase. Now, when the middle is out of reach, `BattleUnit::findLineToUnit` tries other points of the body (`TileObjectBattleUnit::getAimPoints`): in each of its voxel blocks, the column through the block's filled centre, at filled voxels 4/5, 1/2 and 1/5 of the way up, and only in tiles where shots look for the unit. The player's attack order, the AIs and psi checks all go through it, and the shot flies at the point found, refreshed at each of the attacker's target checks. The original aims at 4/5 of the target's height (TACP.EXE 0x5b6e0), but whether it tries other points wasn't checked, so this is a fix rather than a port.
    - Checked by the "line of fire" scenario of `test_battle_ai`. In an Assault Ship, it found 45 places for an alien and 43 for a Multiworm lying prone where the line to the middle was blocked and another part was in reach. In each, the line to that part meets the target's body before anything else, and the agent can be ordered to attack. The "target under stairs" scenario loads building maps and looks for an alien whose middle is inside a floor or feature part. In Appliances One it found 23 such lines: the alien stands on a stair step (0.75 up) with the next stair piece, a feature on the level above, through its middle. Each line meets the alien and the agent can be ordered to attack. The first three buildings tried have no such place. Since building maps are laid out by the original's sector rules (0xb0f70, see "Maps" below), the first nine buildings have none, and Borstal Block, the tenth, has 18, all of which meet the alien and can be attacked. The scenario now tries up to 20 buildings (`BUILDING_TRIES`).
    - Found while testing: `Battle::placeUnit` put every new unit on the map standing, and the map then worked out its sight from the standing eye height. For a unit that can't stand, such as a Multiworm, that crashed. A new unit now takes the first body state its body has when standing isn't one of them. `Battle::spawnUnit` still asks for a standing body state afterwards, which the game never does for such a unit, so the test places its Multiworm with `placeUnit` instead.
- **Mechanics:**
  - Fixed: agents trained far too fast (#613). Training now follows the original executable (see section 4).
  - Partly fixed: HE rounds and their blast sizes are wrong (#1336, #685). Explosions now spread as far as in the original, with its depletion floor, step costs and gas threshold (see section 4, "How far an explosion spreads"). The payload values themselves come from the original's tables.
  - Fixed: base turret weapons differ (#750). OpenApoc's turrets are written by hand in `data/common_patch`.
    - TACP.EXE 0x243d9 makes a unit of battle type 21 for each gun emplacement (map features 230–237). It's entry 5 of TACP's own type table (0x2b0054): 500 health, 40 accuracy, 44 reactions, 35 natural armour on each part.
    - It arms the unit by the feature: a Megapol plasma gun and two plasma pods (equipment 16 and 17), or a disruptor gun (equipment 41).
    - **Before:**
      - The "laser" turret did 42 plasma damage at 95 accuracy, firing every 84 ticks from 30 recharging rounds.
      - The disruptor turret did 50 at 50 accuracy every 40 ticks.
      - Both turrets had 60 accuracy and no armour.
    - **Now:**
      - The plasma turret fires as a Megapol plasma gun: 35 damage, 55 accuracy, every 120 ticks, with three pods' worth of rounds (126) that don't recharge.
      - The disruptor turret fires as a disruptor gun: 42 damage, 30 accuracy, every 128 ticks, with 28 recharging rounds.
      - Both have the original's accuracy and armour. The type IDs are kept so saves still load. The laser turret is now named the plasma turret.
    - Fixed #1561 (a turret's gun turning up in base stores, then crashing the battle when an agent held it). Turrets belong to the player, so at the end of a battle a destroyed turret's built-in gun was stripped as loot like a dead agent's kit. Built-in weapons are now never looted.
  - Fixed: Megapol autocannon and armour stats differ (#1216, #428).
    - In the original's starting layout (UFO2P.EXE 0xadb4d–0xadb60), each weapon has its own loaded ammo type and round count, besides the clips the agent carries.
    - OpenApoc's starting kits list the gun before its clips, so the gun started empty. At the first battle it loaded whichever clip auto-reload found.
    - Starting weapons now come loaded with a full clip of the first type their kit lists (AP for the autocannon), and the agent still carries all the kit's clips.
    - HE rounds no longer leave a cloud of smoke, and their blast size follows the original (see section 4).
    - The autocannon's and its clips' stats, and the Multiworm's and Hyperworm's health, armour and damage modifiers, match the original's tables.
    - HE felt weaker because of how a hit was dealt, not the numbers (TACP.EXE 0x5d890, 0x5db0f, 0x7d4e1–0x7d684):
      - In the original, an explosive round that hits a unit deals it a direct hit (`damage / 2 + random(0..damage)`) and then sets off its blast where the unit stands. OpenApoc only set off the blast, at the point of impact, so each HE hit did about half the original's damage. Now an explosive round deals the direct hit as well, and the blast is centred on the unit. This applies to every explosive round, rockets and launchers included.
      - A blast deals a unit the blast's strength where it stands, with no roll, to a random body part (0 to 4). OpenApoc rolled 50–150% and chose the body part by the blast's direction. Now `DamageSource::Blast` deals it unrolled, to a random part. Incendiary and stun blasts keep their own rules but also hit a random part.
      - Fixed: limbless units (armour kind 2) have a sixth armour slot in the original, hit 1 time in 6 by a blast. Its natural armour is the agent type record's sixth armour word (`armor_unknown` in the extractor): 3 on the Multiworm, 5 on the Brainsucker, 7 on the Hyperworm and Popper, 12 on the Chrysalis, 30 on the Queenspawn. The unit keeps six armour words and six wound counts (+0x46 to +0x57). Now the extractor reads it into `AgentType::armorSixth`, a blast picks one of six slots for these units (`BattleUnit::pickBlastSlot`), and a hit there, including the blast's stun hit and the Entropy enzyme's sixth hit, goes through that slot's armour, which wears down on its own (`BattleUnit::sixthArmorWear`). Its wounds are counted with the body's, so the two share the cap of 5 that the original keeps apart. Re-run the data extractor to get the values.
    - Fixed #428 (armour stats on the Ufopaedia screen). OpenApoc showed nothing for armour. The original (UFO2P.EXE 0x8b89f) shows the whole set's weight, then "Protection" and each piece by name with its armour value (table 0x139d34), in the item table's order. Megapol 42/45/38/38/44, Marsec 36/35/32/32/38 and X-COM 65/75/65/65/75 (legs, body, right arm, left arm, head). OpenApoc's data already had these values; the page now shows them the same way.
  - Fixed: right-click targeting doesn't fire immediately (#357).
    - The original's action chooser (TACP.EXE 0xbd3e0) makes no line-of-fire test. Before firing it checks only the TU for the shot (fire delay × base TU / 400 at 0xbd896–0xbd91b), and, for explosives, what the blast would do to its own side (0x613d0, which runs 0x7dc50 at the target).
    - So a unit fires at a target it can see, and a shot into low cover hits that cover.
    - OpenApoc held fire unless no map part was in the line, so units stood next to a seen enemy behind a fence without shooting.
    - A unit attacking a unit it can see now fires whatever map parts are in the way, and the shot hits them. It still holds fire if one of its own side's units is in the line (`BattleUnit::hasUnitLineToUnit`).
    - The AI's choice of whom to attack (`canAttackUnit`) still asks for a clear line.
  - Fixed #1395: readying a weapon. As the issue describes the original, with a weapon selected (fire mode), a right click now turns the selected agents to face the spot or unit and raises the weapon without firing (`BattleUnit::readyWeapon`). The weapon stays raised until the agent moves or holds nothing it can fire (`BattleUnit::holdingAim`, saved with the unit), so the next shot needs no raising time. Before, a right click only left fire mode. The original's mouse handling wasn't traced, so this follows the issue's description; `tests/test_ready_weapon.cpp` checks it in a real battle (run by hand).
- **Maps:**
  - Partly fixed: not all of the original maps are generated (#630, #1572).
    - The original lays out the map in the city program: UFO2P.EXE 0xb0f70 reads the map's `building.dat` and `.sdt` sectors, places them and writes `scenario/tactical.map` for TACP.EXE, which only reads it back.
    - The size in chunks (0xb44c0) comes from a table by map number (0xdffbc, four sizes each). The battle's units decide which: every unit but civilians (0x244524) plus half the civilians (0x24452c); 30 or more takes the third size, 15 or more the second, fewer the first. The fourth is only for the scenario editor (0xbb886). For example the slums are 1×1, 1×1 and 1×2; office blocks 3×2, 3×2 and 3×3; the UFOs always 2×2.
    - OpenApoc tried its own sizes from smallest up and took the first that worked, so a building nearly always gave the same small map (#1572).
    - Now `BattleMap::createBattle` first builds the map at the original's size for the battle's participants (`getOriginalBattleSize`), and falls back to OpenApoc's sizes only if that fails.
    - The alien buildings (39–47) are 3×3, but their own three sectors, each used once, only fill 3×2. The original (0xb0fb1) also loads the optional 1×1 filler sectors of 60ALIEN2 (for the Incubator, Sleeping Area, Organic Factory and Maintenance) or 59ALIEN1 (for the others), laid out with the building's own tiles. OpenApoc never used those two map folders. The extractor now adds them to each alien building as sectors `SECA01` onwards (`getSectorFiles`), so those battles are 3×3 too, with more varied rooms.
    - Sector placement (0xb0f70), now ported as `BattleMap::generateOriginalLayout`:
      - Each sector has two use counts, `min` and `max` (.sdt +0xC and +0x10, OpenApoc's `occurrence_min` and `occurrence_max`); placing one takes one off each (`min` only while above 0).
      - **Mandatory phase** (0xb1820): among sectors with `min` left that fit the map's size, the largest by volume, picked by a countdown from `random(n)`, which is 0 to n inclusive, so the first in table order is twice as likely as each of the others. The first that can't be placed ends this phase.
      - **Filler phase** (0xb1a00): any sector with `max` left that fits, the same countdown, no size preference. One that can't be placed is never picked again; once that happens with the map full, the phase ends.
      - **Placing** (0xb1ae0): one random spot, else the first free one scanning x, then y, then z. There's no rule about neighbours.
      - **Before:** OpenApoc's random fill was never used. Every map placed mandatory sectors in a fixed order (only the largest when stacked), then every other sector from largest to smallest up to its `max`, each at a uniformly random free spot.
      - **Now:** at the original's size, maps are laid out this way. The original accepts a map with empty chunks; OpenApoc then falls back to its own layout, which `createBattle` already did when the original's size failed. **Entrance sides (0xb2170), also ported:** in an alien building other than the last (0xd5060 is the current city, 1 being the alien dimension), a map side that a sector of 2×2 chunks lies on is closed to X-COM. The flags start from the map's own (`building.dat` +0x18, `allow_entrance`) and go to the battle, which picks X-COM's side from those left (0xa3fd0). Every alien building has one such sector, its main chamber, so on its 3×3 map two sides are closed. OpenApoc keeps this in `Battle::closedEntranceSides`.
  - (D) Units spawn in blocked spots or too close together. Partly fixed: X-COM now enters from one side of the map, enemies start away from it, and units take the original's tiles, as in the original; see "Where units start a battle" in section 4. The original also packs a squad onto neighbouring free tiles, so units starting close together is faithful.
  - (D) UFO doors don't open and close automatically (#1351). Fixed for the Bomber and Escort; the other six UFOs' doors already worked.
    - The UFO map parts carry the same door flags as building doors. In `maps/51ufo1`, left wall parts 43 and 44 and right wall parts 38 and 39 are closed doors (`is_door` and `is_door_closed` set, 6-frame animations, door sound 4) that change to the open parts 45 and 40.
    - A headless harness, `tests/test_ufo_doors.cpp`, starts a battle at each of the 8 UFOs and walks an X-COM agent through a door. In 6 of them the door opened as the agent reached it and closed again once it had gone.
    - In the Bomber (`55ufo5`) and the Escort (`56ufo6`) the door "opened" but nothing changed on the map: their closed door parts don't name an open part (the `.dat` field `alternative_object_idx` is 0), though the open parts 45 and 40 are there, laid out as in the other UFOs. So the door kept its closed picture and kept blocking sight.
    - The extractor now links those doors to the next open door part after them (`readBattleMapParts`), only in those two tilesets. Several building tilesets also have closed doors with no open part named, but their open parts aren't laid out the same way, so they were left alone. Whether the original opens these doors by another route wasn't traced.
    - The tilesets have to be extracted again (`--Extractor.extract=battle_map_tilesets`) for the fix to show.
- **Scoring:** fixed: civilians killed by X-COM now lower the combat rating, as in the original (#410; see section 4, "Battle score"). Civilians killed by others still cost nothing, as in the original.
- **Pathfinding:** about 12 bugs.
  - Fixed: a move order stopping short, or taking a far longer way than needed (#1327, #1023). These are OpenApoc bugs, not rules from the original, whose own path search wasn't traced. A move searched tile by tile for at most 1000 steps, and from 20 tiles away, or after that, went by line-of-sight blocks. In 37 battle maps, 17 of 6830 short moves and 335 of 3700 long ones found no way although there was one, and 55 long ones were more than half as long again. Move orders and the TU preview now search the whole map, with a priority queue that keeps the old order among equal nodes. `tests/test_battle_paths.cpp` compares the two on every map: none missed or much longer, under 12 ms for the slowest route and under 27 ms for a tile that can't be reached.
  - Fixed: units walking through staircases and off the wrong end of them (#1352, #1465, #502). A unit on the top step of a flight (28/40 high) could step on to the ground under the upper flight or landing, with its head through the floor above, or back up on to the step. Now OpenApoc uses the original's rule for a step between tiles of one level (TACP.EXE 0x4b6a0, head room 0x4fa50), for small walking units. Onto a solid floor a change of up to 21/40 is free. A rise of more than 21/40 is refused. A drop of more than 21/40 is allowed only if the head (32 high), at the height stepped from, has no solid floor above the tile entered. The part height is the byte at +0x51 of the part record, the same as OpenApoc's. The original's rule is stricter than OpenApoc's old one, which allowed changes up to 32/40 freely. Of the 23 maps checked, 17 lose from 1 to 62 reachable tiles, and map 23 loses 268, a raised floor at 30/40 in ground at 3/40. `tests/test_battle_stairs.cpp` counts moves the original refuses (none on those maps now).
    - Checked in a running battle in the original (DOSBox-X, a raid on a car factory, real time): the path search (0x47c7f, 0x482b4) reads the moving unit's flags from +0x2bc and passes them to the dispatcher 0x4b0e0, from 0x48ac6 and 0x49335. Every unit that planned a path there, four agents and three aliens, moved with flags 1. The straight-line walker 0x4c5c0 calls the dispatcher with a constant 2 (0x4c670), which is its caller's argument, not a unit's flags. The type table loaded in memory (0x2b0054, 106 bytes each) gives every human type 1, and alien types 0 (three), 1 (most), 3 (one, the small flyer), 5 and 7 (the large walker and flyer), as read from the code. There was no large unit or flyer in that battle, so the large-unit routine 0xb3940 never ran, and the footprint pairs and the flyers' drop rule are as found by emulating the code, not seen running. The drop test needs the flags to equal 1, so a plain small walker (the AI's sidestep passes a constant 1).
    - Flying units: the movement flags are a byte of the unit (+0x2bc), copied from its type (+0x42 for aliens, +0x68 for agents) when it is made: bit 0 lets it change level, bit 1 is flying, bit 2 is large. In the unit table at 0x2b0054 (106 bytes each) the values are 1 for ordinary walkers, 0 for a few that can't change level, 3 for the one small flyer, 5 and 7 for large walkers and flyers. The same-level checks above don't look at the flags except for the drop test (exactly 1), so a flyer has to keep to floors that rise or drop by at most 21/40 as well, and its diagonal steps need even floors. OpenApoc let flyers cross any floor on a level. It now refuses what the original does, so a flyer meeting a bigger step goes up or down a level instead. `test_battle_stairs` counts it for a small flyer (and a large one's pairs as above).
    - Gravlifts: a unit that is not flying and stands on a gravlift part (type 0x12) gets flags 3 for as long as it does, and a flyer off one drops back to 1 (0x23aa1). So the drop test doesn't apply to a walker stepping off a lift: a step down of more than 21/40 from one is refused outright. A path search takes the unit's flags as they are when it starts, so `BattleUnitTileHelper` now notes whether the unit is standing in a lift (`onLift`). The tile has a lift part, taken to be the same as the original's part type 0x12; not checked beyond that. The flyer-off-a-lift half doesn't apply, as OpenApoc's flying units don't lose flight.
    - Large units (0xb3940, found by running it in an emulator over the flattened TACP.EXE with the small unit's check 0x4b140 logging its calls): a large unit's step is a set of small-unit checks, one per pair of tiles of its 2×2 footprint, each taking the unit's own flags (bit 2 set for large, so never exactly 1). Both the rise rule and the diagonal rule apply to each pair, and a drop of more than 21/40 is refused outright, since the head test is only for flags equal to 1. The pairs are the footprint's tiles, counting from its first tile, and the tile each steps to: two for a straight step (the first row for north or south, the first column for east or west) and three of the four for a diagonal one (all but the tile whose step lands inside the old footprint: (0,1) going north-east, (1,1) south-east, (1,0) south-west, (1,1) north-west). Going south, east or south-east that is not the leading edge, which is how the original is written, and so how it is ported. OpenApoc had no such rule for large units: of the same-level steps a large unit could take, 5 to 20% (903 to 4845 on each of 6 maps) broke it. `test_battle_stairs` now counts them for a large unit too, and finds none.
  - Fixed: a diagonal step on one level needs the floors of all four tiles it cuts across to be the same height (TACP.EXE 0x4b770; for walking units, large ones by footprint pairs as above). OpenApoc had no such rule: 10 to 50% of its diagonal steps crossed uneven floors (1822 of 16455 on the slums map), cutting corners over kerbs and the edges of stairs. Reachable tiles from the start change on 2 of 23 maps, by 2 tiles each.
  - Climbing to the next level (0x4c210): the original needs the floor height of the tile left to be 26/40 or more, no solid ground above that tile on the upper level, and a floor, a low feature (20 or less, passable) or a full-height feature below at the tile entered. OpenApoc's threshold is 27/40; only 2 tiles in the 13 maps counted are 26 high, so it was left. Descending a level (0x4c300) needs a feature taller than 25 in a tile with no floor.
  - Other units: the original's step check (0x4b0e0, via 0x4b140 and its first test 0xb4770) looks only at the floor, walls and head room (the head room test 0x4f970 is 32 high, 72 for a large unit, over the floors above), never at other units. So the original's path search ignores them, and where it deals with a unit in the way wasn't traced (the test takes units off the map, as before). OpenApoc's search treats units in the way as obstacles unless told to ignore them.
  - Not checked: the saves attached to the issues (they need downloading from GitHub).
- **Crashes:** about 9 reported, reviewed December 2026.
  - Already fixed: #1320, #779, #746, #693, #1343, #1689 and #1712 (see the commit history).
  - #782 (a dead agent's body falling into a hole made by an explosion): doesn't reproduce. `tests/test_battle_hole.cpp` blows holes in level 0 on 21 maps and drops items, live units and bodies into them: none left the map. It did show that a falling map part could skip floors, and leave the map, when one update was 72 ticks or more (the game's own steps stay under about 36). A part now falls one level at a time. A unit falling 9 levels in one 288-tick update still leaves the map; that wasn't dealt with.
  - #589, #987, #588, #1106, #1307: don't reproduce (December 2026). The saves attached to #987 (2021) and #1307 (2023) can't be loaded: upstream's April 2026 moves of city tile types, buildings, Ufopaedia entries and equipment sets into single tables ("will break all saves") left their city tiles without types, and loading crashes in `City::initCity`. The logs on #589 and #588 (a 2019 build) end with no error. So each was played out afresh:
    - #987 (the game closing when a turn ends in a Battleship with Psimorphs): `test_battle_ai` with `SOAK=tb UFO_TYPE=VEHICLETYPE_ALIEN_BATTLESHIP`, 5 seeds of 15 turn-based rounds each, 30 aliens with Psimorphs making psi attacks: no crash.
    - #1307 and #1106 (loading a save made with shots in flight in the alien dimension): `tests/test_projectile_save.cpp` saves mid-fight there, and with the firing UFOs destroyed or the craft moved to the other city while their shots fly, then loads each and runs a minute: no crash. #1106's reporter fixed their save by emptying the alien city's projectiles; shots referring to vehicles that no longer exist have been dropped on loading since #1013.
    - #589 (turning an agent during a raid while others move): `test_battle_ai` with `RAID_ORDERS=ORG_MARSEC` or `ORG_MEGAPOL`, a 3-minute real-time raid with hostile guards, a turn order every half second and a move order every 1.5 seconds, 2 seeds each: no crash.
    - #588 (clicking through agents on the equipment screen after a raid on Megapol): `tests/test_aequip_after_raid.cpp` plays a minute of raid, ends it, sends the craft off with its agents aboard (living or dead) and clicks through all 10 soldiers 4 times on the equipment screen in a hidden window: no crash.
  - Fixed #1736 (not a crash): the battle didn't end when the last enemies were all under X-COM's mind control.
    - In the original, starting a mind control, its end, and a Brainsucker's takeover all go through one side change (TACP.EXE 0x6c2c0). It sets the unit's organisation (+0x20) and controller (+0x24) to the controller's, then works out the battle's outcome again at once (0x23190, read back at 0x6c710). A victory or defeat it finds ends the battle (0xe4c20 = 3 or 2).
    - **Who counts** (0x23190): every unit that is conscious (health above 0 and above stun), except battle types 1, 5 and 21: the Multiworm egg, the Chrysalis and the base turret. The Queenspawn (12) counts, so a live Queenspawn keeps a battle going.
      - A unit of X-COM's organisation keeps the battle going for X-COM. So does a unit of an organisation hostile to X-COM, either way round (0x21b30), for the enemy. That includes civilians if they are hostile.
      - Victory needs one of X-COM's units up and no hostile. Defeat needs a hostile up and none of X-COM's units. Any other mix leaves the battle running, including no one up on either side, until someone gets up.
    - **The base defence's exception** (0x23150, called for each hostile unit at 0x2325e): in mission type 2, a unit of organisation 1 (the aliens) whose line-of-sight block has spawn type 1, the enemy's, doesn't count as hostile. The block is the one the unit stands in (unit word +0x2c0, an index into the 136-byte `.sls` records at 0x136148; the spawn type is byte 0x84). So the battle can be won while aliens are still in the blocks where they start, as long as none are elsewhere. `Battle::isOutcomeExempt` does this for a base defence, with the unit's block taken from its position.
      - Mission type 2 is a base defence: when it's set, 0x24390 turns the map's features 0xe6 to 0xed into base turrets (unit type 0x15) at the start, and 0xb2d90 removes them at the end. Type 1 is a raid on an alien building (below). Type 0 is everything else. An earlier version of this port took type 2 for the alien dimension.
    - **A raid on an alien building** (mission type 1, `Battle::isAlienBuildingObjective`) is only won once the building's objective is gone as well (0x232b2, 0x25590). Killing the aliens isn't enough.
      - Each alien building type (0 to 9, in the order incubator, spawning, food, megapod, sleeping, organic factory, farm, control, maintenance, gate; word 0x1ed2f0) has a list of up to 22 feature tile numbers (table at 0x281fa8, 0x58 bytes a row). The objective is gone when no feature of those types is left on the map (0x25590 scans the map's 4th byte per cell; 0x258f0 counts the pieces down as they're destroyed).
      - The Spawning Chamber has no tiles (0x259b0): its objective is gone when no Queenspawn (unit type 12) or Multiworm egg (type 1) has health above stun.
      - The outcome: with a unit of X-COM's up and no hostile, it's a win only if the objective is gone, and otherwise the battle goes on (0x232b2). With none of X-COM's up and a hostile up, it's a defeat, unless the objective is gone, which makes it a win (0x23303). With units up on both sides it goes on, as before.
      - Destroying a map part of the objective (0x62b17) works the outcome out at once; a win or defeat ends the battle (0xe4c20 = 3 or 2).
      - The Dimension Gate's four corner tiles (76, 77, 78, 138) also take a run of diagonal tiles with them when one is destroyed (0x257c0 and 0x256d0, with an explosion effect for each). The run is on the same level, starting at the cell next to the corner and going on while the tile matches: tile 179 in the step (+1, +1) for 76 and (−1, −1) for 138, tile 178 in the step (−1, +1) for 77 and (+1, −1) for 78 (the earlier note took them for tiles stacked above and below). `BattleMapPartType::collapseType` and its step, set by the extractor, and `BattleMapPart::die` do this.
      - OpenApoc had the tile lists from its extractor, with the Megapod's, Organic Factory's, Maintenance Factory's and Dimension Gate's wider than the original's; they're now the original's. Its Multiworm egg wasn't an objective unit. Both need the data extractor re-run (`common_gamestate`). `Battle::getOutcome` and `checkIfBuildingDisabled` do the rest.
      - At a victory in such a raid with enemies still up (none of X-COM's up), the original also scores the conscious ones as kills (0x2345c): each hostile unit with health above stun, but the Chrysalis and the Multiworm egg, adds its score to the combat rating. `Battle::finishBattle` does this, and leaves such an alien out of the live-alien score so that it isn't counted twice.
    - **The countdown** (0x11cd0, run each frame from 0x10f53 while the end flag 0xe4c20 is set): it starts once no shots (0x12241c) or explosions (0x127d90) are left and a command queue (0x1b8e40) is empty. It then counts 50 frames, the original's ticks at normal speed (about 1.4 s), and waits for those things to be gone again. Then it works out the outcome once more. If the battle is no longer decided, it clears the flag and play goes on (0x11d6f). Otherwise the battle ends.
    - **While the end is pending**, a control that runs out isn't given back (0x880a0 skips it while 0xe4c20 is set).
    - **At the end** (0x88210, called from 0xb20b4): every unit under control is knocked out (stun = health + 1, 0x88247) and given back to its own side. Then the outcome is worked out again (0xb20ca). So an alien X-COM controls is captured alive, and an agent the aliens control comes home knocked out instead of being lost.
    - **OpenApoc before:** a controlled unit went to its controller as in the original. But the end of a battle was only checked on deaths, units being knocked out or getting up, and retreats, never on a side change. The rest differed too:
      - who counted was decided by movement states, which left out immobile units such as the Queenspawn but kept the turrets;
      - civilians never counted;
      - no one up on X-COM's side was always a defeat;
      - the battle ended 4 seconds after being decided, with no wait for shots or explosions and no final check;
      - at the end, an alien under X-COM's control was captured, and an agent under the aliens' control was lost, with its score taken as a casualty.
    - **Now:**
      - `BattleUnit::changeOwner` checks for the end of a battle.
      - `stopAttackPsi` keeps a control while the end is pending.
      - `Battle::getOutcome` follows 0x23190 (`AgentType::countsForBattleOutcome` for the types).
      - `Battle::updateMissionEnd` runs the countdown (`Battle::TICKS_END_MISSION`, 50 × 4 ticks) and the final check.
      - `finishBattle` knocks out and hands back controlled units, then decides the outcome again.
    - `test_battle_ai`'s "mind control" scenario controls the last alien of a UFO battle and checks each step:
      - the player wins at once;
      - the alien stays under control when the control ends;
      - the battle ends 200 ticks later;
      - an alien hostile again when the countdown runs out calls the end off;
      - a control that ends before the battle is decided gives the alien back.
    - Not ported or not checked:
      - The queue the countdown also waits for (0x1b8e40 = where the next message goes, 0x1b8e44 = the one being shown) is the on-screen message list: 60 entries of 0x4c bytes at 0x1b7bb0, filled by 0x37400 (56 callers) and shown one at a time by 0x36de0, faster when there's a backlog (up to 5 a step). The countdown starts once at most the last message is still up. OpenApoc waits only for projectiles and explosions, and shows its messages on its own timing.
      - With none of X-COM's units left on the map (all dead or gone), OpenApoc still calls it a defeat, since nobody can get up.
      - **Knocked-out agents** (0x1577c in 0x156a0, which saves each unit back to its agent): unless the outcome flag is 1, a win, a unit of X-COM's whose stun is at least its health is saved with no health. So a defeat or a retreat costs every agent left lying; only a win brings them home. OpenApoc brought them home. `finishBattle` now kills them, without adding to the casualty penalty, as the score is worked out before the save.
      - The final check after the countdown keeps the outcome it finds; the original's end screen uses the flag set when the battle was first decided.

### Base, research, equipment (~22)
- Fixed: alien containment capacity is enforced (#369). As in the original, when specimens arrive and containment is over capacity, the game pauses and the player must destroy specimens before carrying on (`CityView`, `AlienContainmentScreen`). #1203, showing which aliens are researched on that screen, is a request for something the original doesn't have.
- Not a difference: armour isn't repaired after a mission (#717), and the original doesn't repair it either.
  - UFO2P.EXE keeps every agent's items in one persistent 750-item list (0x2390f8, 48 bytes each), and item armour (+0xe) carries over between missions.
  - Armour is only set, to the type's full value, when an item is taken out of base stores (0xadb6a, 0xae218, 0xae36a).
  - So damaged armour is renewed only by putting it back in stores and taking it out again, which is what OpenApoc does.
- Fixed: unresearched alien items show as "Alien Artifact", including vehicle ammo (#735, commit 77bd9429). They can't be fitted to vehicles (#1059, fixed upstream in c2c6a6d9). #1442, hiding them, is a request for something the original doesn't have.
- Equipment sort order (#740): the agent and vehicle equipment screens now list base stores in the original's item table order (each weapon followed by its ammo, then armour, then alien items), instead of alphabetically by id. The extractor keeps each type's table position (`listOrder`). The original's own list loop wasn't traced. Table order is the natural order for its stores, which are arrays indexed by item type.
- Ammo and clip restocking (#519, #738, #767, #637): mostly not a difference.
  - The original keeps base stores of ammo as a pool of rounds, as OpenApoc does. Its equipment-layout code (UFO2P.EXE 0x83f8e–0x8405c) adds a weapon's loaded rounds back to the stores when it unloads it. It loads at most a full clip, `min(full clip, rounds in stores)`, and takes that from the stores.
  - A clip taken from stores is full (0xae19c copies the ammo type's full round count).
  - Agents keep their items, partly used clips included, in the persistent item list between missions. OpenApoc also leaves partly used clips as they are after a battle, and refills only weapons that recharge.
  - OpenApoc already shows a partial clip as one extra clip in the base list (#738).
  - Fixed: an equipment template applied with no clips of the right kind in stores gave a weapon that counted as loaded with 0 rounds. It now comes out unloaded.
  - The "millions of clips" reports (#767, #637) are from 2019 saves. No path that takes rounds from stores without checking how many there are was found in the current code.
- Fixed: several crashes when transferring, hiring or firing staff (#505, #605, #748, #1300).
  - Staff orders themselves were sound: the hire/fire and transfer screens take staff off their lab before they leave, and firing takes them out of their lab, building, craft and the city view's selection. A staff member fired at one base and hired at another in the hire screen is a transfer (#748), and the old lab doesn't get them back when they arrive.
  - The cause was `Base::destroyFacility`. It cleared the facility's lab reference and then erased the lab by that now-empty id, so a dismantled lab stayed in the game with its staff list, while those staff had already been told they had no lab. The base screen lets you dismantle a lab that has staff but no project. When any of those staff were later fired, transferred or killed, nothing took them off the old lab, which then held an agent that no longer existed: "Agent_N not found" on loading or opening a staff screen, and a crash when the game state was destroyed. A new game hit it too: when the starting base's random layout has to be retried, its half-built labs were left behind the same way.
  - Now the lab is erased by its real id. Loading an older save drops labs that are in no facility, missing staff from every lab, and an agent's link to a lab that is gone (`GameState::initState`).
  - `test_staff_orders` runs the screens' orders on a new game (transfers out of labs, firing staff in a lab, in a craft and selected in the city view, a hire into a second base), runs the city for four days, dismantles a staffed lab and fires one of its staff, then saves a state with an orphan lab and missing staff and loads it. After each step it checks every reference to an agent.

### UI, audio, other (~24)
- Fixed: Victory and Defeat screens are missing.
  - OpenApoc already showed the original's end messages: the titles "X-COM IS DEFEATED" and "THE ALIENS ARE DEFEATED", the three end texts (bankruptcy, all bases lost, victory) and the final score (UFO2P.EXE strings at file offset 0x153f62).
  - The original's launcher on the CD then plays a movie from its table of three (`smk/intro1.smk`, `smk/lose1.smk`, `smk/wingame2.smk`), chosen by how the game ended. OpenApoc went straight to the main menu; it now plays `lose1.smk` after a defeat and `wingame2.smk` after a victory, then goes to the main menu.
  - Not checked in the running game: that the two movies play (the intro movie loads the same way).
- Checked, nothing left to port: "full graphs and statistics are missing".
  - The original's strings (UFO2P.EXE) show only one graph screen, the "Alien infiltration graph", and it now matches the original (see above).
  - The SCORE and FINANCE screens are tables in the original, and OpenApoc has both (`game/ui/city/scorescreen.cpp`).
  - The relative stat bar graphs in the agent lists (strength, agility, psi and so on) are also in OpenApoc.
  - Not checked against the running original: the numbers on the score and finance screens line for line.
- Fixed: mission briefing text is missing (#549).
  - The original's briefing screen (TACP.EXE 0xb2b20) picks its text and picture by the mission type it's given (0x1ed348). The texts are a list of 23 strings (pointer at 0x292db4) and the pictures a table at 0xb2040:
    - 0: search a building for aliens;
    - 1: raid an organisation's building;
    - 2, 3: aliens attack a base (3 is the last base);
    - 5–14: the alien buildings (incubator, spawning, food, megapod, sleeping, organic factory, farm, control, maintenance, dimension gate);
    - 20: a crashed UFO;
    - 21, 22: hostile troops attack a base (22 is the last base);
    - 4 and 15–18 are unused, and 19 is a raid "tactical scenario".
  - OpenApoc showed placeholder text. It now reads the texts from the player's own `tacp.exe` (file offset 0x2e0523 in the Steam version) and shows the original's text and picture for each mission. If the executable is a different version, the text is left empty.
  - The title follows the original's list at 0x2927b2: "BASE ATTACK" for the four base attacks, otherwise "MISSION BRIEFING".
- Fixed: the original's dynamic action music is missing (#618).
  - **The pieces.** The battle music is whole pieces from the CD's `/MUSIC/GROUP_1` to `GROUP_4` folders (names at TACP.EXE 0x2a81a8, 0x280 bytes a group). The original reads them from the `music` file by CD sector (table 0x2a8ba8, 16 a group; the file starts at sector 25, so the byte offset is `(sector − 25) × 2048`), 48 KB at a time, four blocks queued (0x2ac98c). Group 2 (DARKWIND … UNSETTLE) is OpenApoc's `tactical` playlist and group 3 (ACTION … HORROR2) its `action` playlist, every piece at the same offset and in the same order. So it isn't a streaming engine over segments of one piece, as noted here before; the pieces just play one after another.
  - **The mood** (0x24030, run every battle tick from 0x117b8): 3 (action) while the player can see a unit that is alive, conscious (health above stun), not the player's and hostile to the player either way round (0x21b30, relation at or below the hostile threshold), otherwise 2 (tension). It starts at 0.
  - **Choosing a piece** (0xafdf0, called from the battle loop and the music streamer): mood 2 plays group 2 and mood 3 group 3. A roll of 0 to n (0x23130 is inclusive; n at 0x2a8de8 per mood: 9 and 7) indexes the mood's row of 45 at 0x2a8dec: tension `1, 4, 0, 3, 2, 1, 5, 6, 7, 8` (so UNSETTLE never plays and EVILNEAR comes up twice as often), action `0 … 7`. Within the same mood it rolls again, up to 100 times, while it gets the last piece. Mood 1 is raised to 2 (and to 4, group 4, only when a flag that nothing sets is on), so groups 1 and 4 are never heard in battle.
  - **Changing mood:** a higher mood takes over at once. A lower one waits until the current piece has read more than 50 blocks (0x2a8eb4, reset when a piece starts and already 4 after the first reads: 47 blocks, about 26 s). When a piece ends, the next is picked for the mood at that moment. A change fades out at mood × 2000 a step (of 32767) and fades the new piece in at the same rate (0xb1400, 0xb12e0).
  - **Action music switch** (options screen, 0xe4b75): when it's off, mood 3 counts as 2. Turning it on or off starts a new piece at once.
  - OpenApoc played the tactical playlist shuffled for the whole battle. `BattleMusic` (game/state/battle/battlemusic.cpp) now does the above through a new picker mode of the jukebox, using OpenApoc's existing Action music option. `test_battle_music` checks the playlists against the original's sector table, the piece tables, the switching rules and the mood in a real UFO battle.
  - **The fade** steps once per 48 KB block read (0xb12e0 is called from the block reader at 0xb01b8), about 0.56 s. A mood change sets a step of mood × 2000 (0xafee7; negative to fade in, 0xb0116). Into action (3) the music is silent after 6 steps (3.3 s), into tension (2) after 9 (5 s), and the new piece comes up at the same rate. `BattleMusic` now does the same with the music volume, and puts the player's volume back afterwards (and if the battle ends mid-fade). Turning the Action music option on or off still cuts straight to a new piece. `test_battle_music` checks the steps.
- Fixed: vehicle numbering differs (#1404). X-COM's vehicles are numbered on their own, apart from other organisations' (checked by `testVehicleNumbering`).
- Fixed: not all of the original agent names are generated (#751). See "Agent names" in section 4.
- (D) Saves are XML in a zip, not the original format.

### Considered faithful / done
- Economy, wages and funding.
- Diplomacy, treaties, bribes, raids and storming.
- Hatching of eggs and Chrysalises.
- Vehicle repair and agent training.
- Transfers.
- Psionics and morale.
- Research and manufacturing.
- Ufopaedia.
- The 10-agent start.

## 3. Suggested order of work

1. **Vanilla preset:** a single toggle, or new defaults, that turns off every deviation in section 1. This is low risk and makes all later side-by-side checks meaningful.
2. **Timing fix (#997):** done. Game rules already count 144 ticks a second (the original's 36, × 4); the game's speed no longer depends on the frame rate. See "Game speed" in section 4.
3. **Battlescape AI** to match the original: the largest gameplay difference.
4. **Alien campaign events:** portal movement, takeover, final assault, UFO growth.
5. **Organisation simulation:** vehicle trading, illegal flyers, long-term relations.
6. **UI and audio:** done (graphs checked: the infiltration graph was the only one).

The way to verify each item is to run the original in DOSBox (`dosbox.exe` in the install) beside OpenApoc and compare the same scenario.

## 4. Rules read from the original executable

The original's 32-bit programs (`UFOEXE/UFO2P.EXE` for the city, `TACEXE/TACP.EXE` for battles) are DOS/4GW LE images. The scripts in `tools/re/` (kept out of git) unpack them so a disassembler can read them at the original addresses:

- `le_flatten.py` unpacks the image and applies its fixups.
- `find_functions.py` lists likely function starts.
- `le_to_pe.py` wraps the result as a PE file that Ghidra or objdump can open.

Text is stored in blocks and looked up by block and index; in UFO2P the lookup is at 0x63800, with its block table at 0xf3794.

Addresses below are in UFO2P.EXE.

### Game speed (UFO2P.EXE 0x11127, TACP.EXE 0x11909)

- **Frames:** both programs end each frame by waiting for the BIOS clock (int 1Ah) to tick, so they draw one frame per clock tick, 1193182 / 65536 ≈ 18.2 a second. Neither reprograms the timer chip. TACP skips the wait at some points of turn-based play.
- **Game time a frame:** each frame moves the game clock on by the speed setting, counted in 36ths of a second.
  - City (0xd4d58): the speed buttons (0x50920 to 0x50ab1) set 0 (paused), 1, 2, 4 or 6. The fast-forward uses 600. The UFO launch countdown (0x6d3f0), counted in 36ths of a second, loses the setting each frame. The update routines (0x7fa60, 0x80030, 0x32dd0) run setting / 2 times a frame, so at speed 1 every other frame.
  - Battle (0xe6c24): 1, 2 or 4, set from the speed buttons' data (0x3e9fd). The frame routine (0x116cd) adds it to the tick count.
  - So speed 2 is real time (1.01×), speed 1 half, speed 4 double and speed 6 three times.
- **Before:** OpenApoc added a fixed 1, 2, 4 or 6 of its ticks (a 144th of a second each) every frame, at the TargetFPS option's rate (60 by default). Normal speed ran at 0.83× real time, and the game ran faster or slower with the frame rate.
- **Now:** `FramePacer` gives each frame `speed × 4 × 1193182 / 65536 / TargetFPS` ticks and carries the leftover fraction of a tick, so every speed runs as in the original at any frame rate. At 60 frames a second, speed 1 is 1 or 2 ticks a frame.
- **Checked against the running original** (DOSBox-X, city clock against the wall clock, allowing for the debugger's screenshots, which stop the machine for about 5 seconds each): the city buttons ran at 0.55, 1.05 and 3.1 times real time for settings 1, 2 and 6, the same with the emulator's cycles at `max` or at the Steam release's `auto limit 100000`. So the table above holds, and OpenApoc's speeds match. The fifth button is the fast-forward (600), which jumps hours and stops at the next event.
- **Skipped, by decision:** these still add a fixed amount of game time each frame, so they change with TargetFPS. They are left as they are on purpose.
  - The city's fast-forward is OpenApoc's own: 5 game minutes a frame, until something happens. The original's (setting 600) is about 17 game seconds a frame.
  - The hidden computer turn in turn-based battles runs as fast as the computer can (see "End of a turn").

### Training and healing (0x6bec0, 0x6c020)

- **Earning points:** every 30 game minutes, each agent at their home base earns points, in two batches (two calls).
  - A wounded agent earns medical points. A healthy one earns points for the training they're assigned.
  - Each batch is worth `min(10, 10 × capacity / agents using it)`. Every facility type here holds 10.
  - Only healthy agents at home count as trainees, and only wounded agents at home count as patients.
- **At midnight:**
  - With 160 combat points or more, the agent makes one roll for each combat stat, and the points go back to 0. Psi points work the same way. Combat and psi points are kept separately.
  - Healing adds `medical points / 48` HP, and the medical points go back to 0.
  - So agents train once a day, unless their facility is more than five times over capacity. Healing is 20 HP a day at capacity.
- **Combat rolls:** each stat goes up by one if `rand(0..99) >= stat`.
  - Accuracy is stored as inaccuracy and goes down while above 4, so it caps at 96.
  - Stamina rolls 0–199 against a half-point scale.
- **Psi rolls:** a stat goes up if `rand(0..99) < 3 × initial − current`.
  - Attack and defence gain `energy / 20`; energy gains 1.
  - Caps: energy 100, attack 100, defence 99.
- **Androids** don't train.
- **2×2 facilities** are counted once.
  - The original bug: their other three grid cells are miscounted against the base ten places further on in the base list. OpenApoc doesn't copy it.

### Starting staff (0x79b40 onwards)

- The starting line-up is created in pairs, all as type 0 (human soldier), followed by the scientists (types 1–3).
- OpenApoc already does this: only those types are marked available at the game start.

### Daily recruits (0x7a5d0, called from the daily routine at 0x4aaf0)

- **Leaving:** for each role (soldier, biochemist, physicist, engineer), up to `rand(0..applicants/3 + 1)` applicants leave the pool.
- **Arriving:** for each role, `min(rand(0..3), limit − (staff + applicants))` new humans arrive.
  - The limits are at 0x784a0: 100 soldiers and 50 of each scientist.
- **Hybrids and androids:** each day brings `rand(0..1)` hybrid soldiers if the Mutant Alliance's relation to X-COM is 0 or more. Androids work the same way with S.E.L.F.
  - Organisation relations are a 28×28 matrix of signed bytes at 0x16ec28.
- **Relations** never change how many recruits arrive.
- **OpenApoc now matches** the daily averages, the relation rule, the departures (longest waiting first) and the staff limits. It still offers recruits through each organisation's buildings, with the daily average shared between them.

### Vehicle repair (0x6ca40, hourly)

- For each base, the game counts its finished repair bays (0x6cac0) and its damaged vehicles (0x6cb10).
- Each damaged vehicle then gains `clamp(12 × bays / damaged vehicles, 1, 12)` constitution (0x6cb90). It reports "Vehicle Repaired" when one is full.
- There's no shared pool and no redistribution: a vehicle never gets more than 12 an hour, and every damaged vehicle gets at least 1.
- OpenApoc now matches. Before, it shared 12 points per bay between the vehicles, so a lone vehicle could get 24 or more, and the last vehicles in line could get nothing.

### Agent names (0x63a10, called from 0x63990)

- There are 6 nationalities: British, American, Russian, Japanese, German and French. Each has 20 surnames (12-byte slots at 0xe7362) and 20 first names (11-byte slots at 0xe7902). First names 0–14 are male and 15–19 female.
- A name takes the surname from a random nationality. With 30/101 odds the first name comes from another random nationality.
- Gender 2 (androids) can take any of the 20 first names.
- A name already in use by a living agent is drawn again. Dead agents and departed applicants stay in OpenApoc's agent list, so they are skipped here; otherwise same-nationality names run out and the mix drifts.
- OpenApoc now loads these 240 names (`tools/re/names_to_xml.py` writes `agent_generator.xml`) and uses the same rule. Before, it had 7 first names per gender and 7 surnames.

### Morale from wounds and deaths (TACP.EXE 0xb1e50)

- **Bravery** in battle is the agent's bravery in tens (unit byte +0x73, 0–10), and morale runs 0–100. Units with bravery 0 are left out of both rules.
- **Wounds** (0xb1f83, after each hit): the unit loses `(damage × 50 / maximum health) × (15 − bravery) / 10` morale.
  - OpenApoc divided by a further 10, so wounds cost a tenth of the original's morale.
- **A death:** each side weighs its living units by rank + 4. The weight W is the victim's side, counting the victim.
  - **Every living unit on the victim's side loses morale:** `(12 − L) × ((15 − bravery) × ((victim rank + 4) × 100 / W) / 10) / 10`.
  - L is the highest rank still alive in that unit's squad (0xb1de0).
  - **Every unit on a side hostile to the victim gains** `min((victim rank + 4) × 15 / W, victim rank + 4)`.
- **OpenApoc** used a penalty table by the victim's rank, scaled by bravery and the leadership bonus. It also gave the killer and its squad bonuses from the leadership bonus, and took 20 from a team-killer. None of this is in the original, and it now follows the original.

### Reaction fire in turn-based play (TACP.EXE 0xbce6f)

- **Reaction value:** a unit's value is `reactions × TU left / maximum TU` (unit bytes +0x6d, +0x5a, +0x59).
- **Who reacts:** each conscious unit hostile to the unit acting reacts if its own value is strictly greater, as in OpenApoc's `giveInterruptChanceToUnit`.
  - It also has to see the actor; the visibility rules are at 0xbcf2c.
  - Battle types 5 and 12, the Chrysalis and Queenspawn, never react. They carry no weapons, so OpenApoc's units of these types can't react either.
  - 0xbd3e0 picks what the reacting unit does from its orders and state.
- **What a reaction is** (0xbcf6e–0xbd046): a reaction isn't a turn. For each unit that qualifies, in turn, the original:
  - checks it can act (0xbd170) and is willing to (0xbd270);
  - picks one action from its orders and state (0xbd3e0);
  - carries that action out at once (0xbdb20, with the "reacting" flags 0x2b004c and 0x27efc4 set).
  - While it does, a unit with more than 20 stamina runs in mode 2 (+0x21e), with stamina shown as 255. Both are restored afterwards.
  - The loop stops as soon as the actor is dead (+0x64 = 0).
  - Player units react the same way, with no control handed to the player and no TU budget.
- **OpenApoc** gives the reacting unit's side control of it, with a TU limit of `max TU × actor's value / reactions` (`Agent::getTULimit`). That limit is the TU level at which the unit would stop qualifying, so it matches the original's condition, but the original allows one automatic action, not a limited turn.
  - **Now:** a reacting unit's interrupt ends as soon as it fires, so a reaction is one shot, as in the original. It used to fire again and again until its TU limit ran out.
  - **Not changed:** a reaction that isn't a shot (turning or moving) still runs until the TU limit. The reacting unit's side can still give it orders while it reacts.
- **Who qualifies, in detail** (0xbcdc0, the loop over units; 0xbd270 for the willingness): a unit of a side hostile to the actor (0x21b30, the unit's side first) with health above stun, not of side 0x1b, whose reaction value is above the actor's, that can act (0xbd170), and
  - whose side sees the actor (its per-side flag at +0x25e of the actor), or is the one unit the caller named (0xbcf3e; the caller passes −2 to name none and skip the check);
  - is willing (0xbd270): the actor's eyes within 1200 of its eyes (0x1f1f0), a sight line (0x73780, from the unit's eyes to the actor's, both four fifths of the height up) that reaches, and then the view cone (0x63100): 1 if the actor is in it, else 2 unless the unit already faces the actor's direction (0x4f190 against +0xee), which gives 0;
  - a 2 only counts if the unit's side sees the actor, and not for the Chrysalis and Queenspawn (types 5 and 12).
  - **A 1 fires or does what its setting says** (0xbd3e0), **a 2 turns it to face the actor** if it has more than 4 TU, whatever its setting.
- **The turn reaction in OpenApoc:** it only handed out reactions to units that had the actor in their own seen list, which is the cone and the line, so a unit with a clear line but facing away did nothing. `Battle::giveInterruptChanceToUnits` now also turns such a unit (hostile, of a side that sees the actor, with the reaction value, not busy (standing in for 0xbd170, which isn't decoded), more than 4 TU, within 1200 and with a sight line, not already facing) with a turn mission, with no interrupt and no firing. Checked by `test_battle_ai`'s turn checks.

### Time units each turn (TACP.EXE 0xb9920)

- **Maximum TU:** `(2 × base × (S − W) + S + W) / (2 × (S + W))`, with S = 16 × strength² and W = carried weight².
  - This is OpenApoc's encumbered speed formula (`Agent::updateSpeed`), which sets the TU for each turn.
  - Units with limbs lose 10 more while their legs have a fatal wound (unit byte +0x52).
  - The result is never below 10. OpenApoc's floor was 8, and it had no leg-wound penalty.
  - The leg wounds and the floor now apply when each turn starts (`BattleUnit::beginTurn`).
- **A new battle** (0xb6e50, called with 0 for a new battle and 1 for a loaded one) gives every unit a quarter of its maximum TU and starts the turn count. Each side then gets its full TU when its own turn begins (0xb7216). So during the first side's first turn, everyone else reacts with a quarter of their TU and a quarter of their reaction value.
  - **Before:** OpenApoc gave every unit its full TU at the start.
  - **Now:** `Battle::initBattle` sets each unit to a quarter of its TU before the first turn begins.
- **Stamina** in turn-based play is only recovered when the unit's own turn begins (0xb71af), before its TU are restored.
  - It recovers `max(1, max stamina / 64) × ⌊⌊TU left × 400 / max TU⌋ / 36⌋` points: up to 11 times the rate if it spent no TU, none if it spent nearly all.
  - The original's stamina points (unit bytes +0x68 maximum, +0x69 current) are OpenApoc's internal stamina / 10, as the extractor's `× 10` shows. The rate is 1 below a maximum of 128, 2 below 192 and 3 above.
  - The per-second recovery (0x65a10) only lowers stamina that is above its maximum.
  - **Before:** OpenApoc recovered 2, 4 or 6 points a turn depending on the unit's stamina, halved or lost when few TU were left.
  - **Now:** `BattleUnit::updateRegen` uses the original's formula.
- **Stamina in real time** (0x65287, once a second for each unit) already matched: a unit standing still recovers `max(1, max stamina / 64)` points, one moving prone spends 1 and a running one spends 3. The spent points also count towards stamina experience (unit word +0x6a), as OpenApoc's `staminaSpent` does.
  - A unit that fired while moving (flag +0x104, set by 0x5c7fe when it launches a projectile) spends 1 more point that second. OpenApoc didn't do this and now does (`BattleUnit::firedSinceRegen`).

### Where units start a battle (TACP.EXE 0xa4cd0 block, 0xa3b60 tile, 0xa3fd0 and 0xa51d0 sides)

- **Spawn blocks:** units start in the map's line-of-sight blocks (the 136-byte `.sls` records, loaded at 0x136148). Byte 0x84 is the spawn type, 0x85 the spawn priority, 0x86 "large units" and 0x87 "walkers"; 0x5c is the number of neighbouring blocks, listed from 0x14.
- **Choosing a block** (0xa4cd0): a roll from 0 to the total priority, then the blocks are walked from last to first, each eligible one taking its priority off the roll, until it runs out. A block is eligible when it has the right type, a non-zero priority, room for a large or walking unit if needed, and (for X-COM) a floor inside the map's entrance levels. A trial placement must fit. This is OpenApoc's priority-weighted pick.
- **The squad stays together:** after the leader, the rest of the squad (same organisation, same squad number) goes into the same block, then into its neighbouring blocks (0xa4857 onwards). OpenApoc keeps the squad in the same block.
- **Choosing a tile** (0xa3b60, 0xa3a10): a random tile in the block (`random(n)` at 0x1f080 is 0..n inclusive), then a scan of every level of the block, column by column from that tile to the block's far corner, for the first tile the unit can start on.
  - A tile will do when it is off the map's outer ring, the unit can stand there (a flyer may also start in open air), and the unit's box doesn't overlap any other unit.
  - Every tile that won't do counts as a failure. The count is checked only after a whole scan: at 25 the unit doesn't fit the block. A scan that starts when the count is exactly 24 starts from the block's corner. So the 25 is failed tiles, not tries.
  - **Before:** OpenApoc spread out in rings from a random tile on the block's bottom level, and only checked the tiles units of the same block had taken.
  - **Now:** `placeInBlock` in `Battle::initialUnitSpawn` scans as the original does, over every level of the block, against every unit already placed.
- **Facing** (0xa4e70, 0x4f190): X-COM's units face the map's centre; everyone else faces away from it. The direction is one of 8, with the splits at a slope of 2. OpenApoc turned every unit toward the centre in 4 directions. `Battle::originalDirection` now gives the original's direction. A unit that can't face that way still gets a random allowed facing.
- **Sides are taken per organisation** (0xa3fd0, 0xa51d0, 0xa42a0):
  - Unit word +0x20 is the organisation and +0x26 the squad, so the side tables are keyed by organisation. In a single-player battle X-COM is the only organisation that takes a side, so **all X-COM squads share one side**.
  - X-COM's side: from a random slot, the first side the map allows, searching north, south, east, west (table 0x2a17c0 = 1, 4, 2, 8).
  - An X-COM block counts when it lies within 6 tiles of that edge. Away from the corners only when there is more than one such organisation (`[0x335350] > 1`), so never in single player.
  - **Handing over** (0xa40b0, from 0xa4666–0xa46fb): when no block on the side fits, the side moves on to the next free side after it, allowed or not, until one has room.
  - **Enemies and civilians keep away** (0xa51d0, categories 1 and 2): a block that reaches the map's entrance levels must be more than M tiles from X-COM's edge, with M = 6 + max(6, half the map's smaller side) when there is one X-COM organisation. Enemies therefore start roughly in the far 40% of the map. From the third placement pass this is dropped.
  - **Before:** OpenApoc had first let every squad use any edge block. The previous port of this section gave each squad its own side, which was a misreading.
  - **Now:** `Battle::initialUnitSpawn` places X-COM first, on one side for all its squads (`pickSquadSide`, `handOverSquadSide`, blocks filtered by `getSpawnBlockSides` with the corner limit off). Other forces' blocks are filtered by the edge margin, falling back to any block when none is clear. Base defence is unchanged.
- **Neighbouring blocks** (0xa4857, 0xa50c0): a squad member that doesn't fit the leader's block tries the block's neighbours (up to 12 entries of 6 bytes from +0x14: block index, walker link, flyer link; count at +0x5c). A neighbour must be valid, have neighbours of its own, take large units or walkers if needed, and hold no unit of another organisation (0xa50c0). The first that fits becomes the block for the rest of the squad.
  - **Before:** OpenApoc's extractor dropped the neighbour list from the `.sls` records, so a squad member that didn't fit picked another block by priority.
  - **Now:** the extractor keeps the list (`LineOfSightBlock::neighbours`). Indices are rebased on the blocks already loaded when the map is built, as UFO2P.EXE 0xb1ef6 does. A squad member that doesn't fit tries the neighbours as the original does.
  - **Also from the data:** a block with no neighbours is never a spawn block (0xa4ba0, 0xa4cd0), and a block none of whose neighbours a walker can reach takes no walkers (0xa4310). All 55,948 records in the original's 478 sector files are valid, and every neighbour index is in range.
- **Passes** (0xa43b0): X-COM, enemies, then civilians, each from the last unit slot to the first, up to 4 passes while any unit is unplaced.
  - In pass 0, large enemies go first.
  - From pass 2 the enemy edge margin is dropped. From pass 3 a block only has to hold no unit of another organisation, rather than no unit at all.
  - When a category has no block at all, the search moves on to the next category's blocks (X-COM → enemy → civilian → X-COM).
  - Units still unplaced after 4 passes are removed. If none of the player's units fit, the battle ends.
  - **Before:** OpenApoc placed everyone in one go, didn't check who already stood in a block, and when its block lists ran out it put the remaining units on the first open tiles of the map, scanning from its corner.
  - **Now:** `Battle::initialUnitSpawn` runs up to 4 passes, each from the full block lists. In pass 0 the enemies' large units go first. A squad's block must hold no unit, and from pass 3 no unit of another organisation. From pass 2 the enemy edge margin is dropped. Units with no block left wait for the next pass. After the last one they are taken out of the battle (marked as retreated and out of their squads). If none of X-COM's units fit, the battle ends at once as a loss.
- **Spawning Chamber** (0xa4e20): in the aliens' Spawning Chamber the Queenspawn goes only to priority-4 civilian blocks and eggs only to priority-1 ones, with fit and occupancy ignored. The Queenspawn may start on any tile of the block; only other units are checked. The Chrysalis faces 0 or 6 (0xa4e70).
  - In the original's data (`40SPAWN/40SEC01.SLS`) block 217 is the priority-4 civilian block and blocks 219 and 220 are the priority-1 ones, on the chamber's middle level.
  - **Before:** OpenApoc's extractor gave the Queenspawn and eggs fixed spots in that sector, and set those blocks' priority to 0 so civilians wouldn't start there.
  - **Now:** the extractor keeps the blocks as the original has them. In a battle at a building whose function is the Spawning Chamber, the aliens' Queenspawn and eggs go into those blocks before the passes. One that doesn't fit is left out.
- **Not ported:**
  - The category cycle. OpenApoc moves on to other categories' blocks through its own lists (`spawnInverse`, `spawnOther`, `low_priority`).
  - The Chrysalis facing. A unit that can't face the original's way gets a random allowed facing, as before.
  - OpenApoc still starts loners and civilians one to a block.

### Brainsucker leap (TACP.EXE 0x6b910 decision, 0x81dc0 launch, 0x83f00 and 0x84890 latch)

- **Deciding** (0x6b910): the AI looks at one Brainsucker per tick, round-robin, and in turn-based play only on its side's turn. It leaps at the first unit, in unit-slot order, that:
  - stands on one of the 8 tiles around it, at most 2 levels above (any depth below);
  - is a seen, conscious, hostile unit of a kind it can take, not already taken over and with no Brainsucker on its head.
  - There's no facing requirement and no walking check; the arc solver decides whether the leap is possible.
- **Aim and lead** (0x6bb5c–0x6bc6c): it aims at the middle of the target's tile, at the top of its head. If the target is stepping between tiles, the target's step velocity (z included) is added to the launch velocity, so the lead lasts the whole flight.
  - **Before:** OpenApoc aimed at the target's eyes plus its velocity over a fixed 0.8 seconds, ignoring z (#153).
  - **Now:** `BattleUnit::useBrainsucker` aims at the tile's middle and the top of the head, and adds the target's velocity over the leap's real flight time.
- **Cost** (0xbada0): in turn-based play a leap costs a fifth of the Brainsucker's time units (at least 1). Real time costs nothing. OpenApoc charged a walking step; it now charges a fifth.
- **Latching** (0x83f00, 0x84890, 0x631e0): the leap meets the first unit whose body the Brainsucker reaches, from any direction. It latches on if it meets a standing unit's head (the top fifth of its height), or a kneeling or prone unit anywhere but the legs (below two fifths for kneeling). The unit must still have no Brainsucker on its head and be one it can take.
  - **A miss:** the Brainsucker stops, drops past that unit and lands, unharmed.
  - **Before:** OpenApoc needed the Brainsucker to come from above and be below the target's eyes, and stunned it when the target couldn't be taken.
  - **Now:** `BattleUnit::updateFallingIntoUnit` uses the original's zones, and a miss drops the Brainsucker unharmed.
- **Who it leaps at, now:** `BattleUnit::findBrainsuckerTarget` follows the rule above, for both AIs and for the leap itself.
  - **Before:** three checks that didn't agree. The AI looked one level up or down only. The leap picked its own target, whoever the AI had chosen, without asking whether it was an enemy.
  - OpenApoc's AI still runs to the closest unit it can take; the leap goes to the first one in reach.
- **The curve** (0x81dc0): for each tile along the line it rules out the jump heights that would meet a wall, a floor, a feature or a unit (with 5 voxels to spare), and takes the lowest one left that needs a launch speed under 50.
  - Run in the emulator on open ground, for targets from 4 levels down to 3 up: speed never rules a leap out. A straight leap passes 7 voxels over the head of a target on its level or above, at the edge of the target's tile, and comes down on it. One across a corner passes 7 to 12 over it there.
  - **Now:** `BattleUnit::calculateLeap` makes the same curve and raises it until nothing is in the way. OpenApoc's units pass through walls in the air, so this check is what keeps a leap from going through one.
  - **Before:** its own curve, with no look at what was in the way but the step between the two tiles.
  - Simplified: OpenApoc's fall is its own, so the flight's shape is the original's but not its time. Obstacles are found with OpenApoc's collision search, raising the curve 16 voxels at a time.
- `tests/test_battle_ai.cpp` (scenario 11) checks the 8 tiles, the refusals, the curve and the landing.
  - Looked at in the running game (`tests/test_play_view.cpp`, which plays the game in a hidden window and saves screenshots), and corrected:
    - **It fell past the head of a unit on stairs or raised ground.** Such a head is in the level above the unit's own tile, and only the tile with its feet was looked at.
    - **It landed on a floor just above the target,** or on the edge of its own. The curve now has to clear every floor on its way down.
    - **It aims at 29** at a unit 30 to 40 tall that is straight beside it, as the original does (0x6bb5c on), not at the top of the head. Under a ceiling one level up that is what leaves room: the original's solver, run with such a ceiling, takes a 32-high target and refuses a 35-high one.
    - Like the original, only the height at the edges of the tiles counts, so the top of the curve may brush a ceiling.
    - **Its victim sees it.** The original has the victim spot it as it latches on (0x84a55 calls the spotting routine 0x727a0). In OpenApoc it vanished from the screen once on the head, unless somebody else saw it.
    - Checked on every kind of place on two UFO maps: each leap it chose landed, from 3 levels down to 2 up, and none went up 3.
    - **It fell off a head that is in the level above the unit's tile,** as there is no floor there, and stood up and crouched by turns. It now counts as attached from the moment it lands.
    - **A leap brushing the top of the map** looked for a tile above it, which stops the game with an error box. The test now fails on any logged error.
  - A leaping Brainsucker blinked out for part of its flight when only its victim was near. See "How long a sighting lasts".

### How long a sighting lasts

- **Original:** each unit has a count for every side that knows of it (+0x25e + the side). Seeing it sets the count to 36 (0x727a0), and 0x72210 counts it down, once a frame.
  - **Speed:** a frame moves time on by 1, 2 or 4 of the 36 ticks a second, and takes ½, 1 or 2 off the count, so a sighting lasts 72 ticks, 2 seconds, at every speed.
  - **From when:** a unit looks around once a second, in the tick of its number (0x65208). A unit lost between two looks is so known for 1 to 2 seconds more.
  - **Turn-based play:** in X-Com's turn only the sightings of X-Com's own units run out, and those of all others are held. In the aliens' turn those of X-Com's units are held and the others run out. In the turns of others all run out.
  - **Check:** 0x72210 itself, run in an emulator for the three speeds and nine pairs of unit and acting side, gave these numbers.
- **OpenApoc** dropped a unit the moment nobody saw it, so units at the edge of sight flickered, and the computer's units lost their targets at once. In turn-based play the aliens kept what they saw in X-Com's turn until their own, and lost it at once in their own.
- **Now:** `Battle::updateSightings` follows the original. Units still see at once, and don't wait for their look. The unit's own list (`BattleUnit::visibleUnits`) still drops a unit at once; only the side's keeps it. Tested in `test_battle_ai` ("sightings").
- **Not ported:** bouncing off walls in flight.
- Found while testing it, and older than it: a battle could hang when a throw or a launcher's shot had an arc that left the map. `TileMap::checkThrowTrajectory` followed it forever, as nothing is hit out there. It now ends at the edge.

### End of a turn (TACP.EXE 0xb97f3, 0xbcc40)

- **Original:** when a turn is to end it runs at full speed (0xbcd00) until 0xbcc40 says that all is quiet: no shot, explosion or thrown item is left and no unit is busy. There is no fixed wait.
- **OpenApoc** waited for 2 seconds without any action, counted from the last move, shot or spotted enemy, and waited again after every interruption. The count went up once an update and not once a tick, so the wait grew with the game's speed: 288 frames for a turn in view at any speed. Most of a computer turn was that wait.
- **Now:** the counts are in ticks. `Battle::isQuiet` is the original's check, and `Battle::isActionOver` ends a turn or an interruption 1¼ seconds after the last action if all is quiet (¼ second for the player's own turn). The computer's units need that long, as they think again after up to a second. If it isn't quiet, or a panicking unit is acting, the 2 seconds still hold.
- A hidden turn now runs for 30 ms of every frame instead of 16 ticks. Map parts that neither animate nor fall are no longer visited every tick (`BattleMapPart::needsUpdate`).

- **Measured in the battle screen** (`tests/test_play_view.cpp`, `VIEW=turns`, a hidden window at 60 frames a second): a hidden alien turn took 3 to 3.8 seconds and takes 0.2 to 1.5 now. The player's own turn took 4.8 seconds to end and takes a quarter of one.
- The main loop makes up for 3 late frames at most. It made up for all of them, so after a hidden turn, or any longer stop, the game rushed through what came next.
- Found while measuring it: dropped items could hang in the air for good, falling in place, which kept every turn from being quiet. They came to lie on units, on furniture that is solid above its stated height, or on something that sticks out of the tile below. They now land on the map (`BattleItem::update`).
- Found while testing it, and older than it: a kneeling unit off the middle of its tile tried to walk there on its knees, which put up an error box each time and left it stuck. It now stands up first. Tested in `test_battle_ai` ("sightings").

### Civilians are unarmed (UFO2P.EXE 0xaec44, 0xaf33c)

Read from the code, not watched in the original. The city program equips guards with 0xb5430 (weapons by the organisation's tech level) or 0xadbf0; the two blocks that create civilians call neither, and the unit creation itself (0xae410) gives nothing. So civilians never shoot. OpenApoc also gives them no equipment (`Agent` creation skips the civilian organisation): no difference.

### Guards attack a raiding squad (watched in both, December 2026)

A real-time raid on General Metro's car factory with four agents left standing still. In the original (DOSBox-X, shots counted at the gunfire routine 0x9e960) six guards came to the squad's floor; all four still up after the first exchange kept firing, 40 shots to X-COM's 62, and two agents went down. In OpenApoc, four runs: the guards came to the squad and fired too, and put agents down in three of them. Not compared: how fast they arrive or how accurately they shoot. One OpenApoc sniper stopped firing with X-COM still in view, out of ammunition. The original's guards can run out too: they reload only from their own clips, two to four of them, from the same table OpenApoc reads (UFO2P.EXE 0x13acfc).

### Guards' weapons (UFO2P.EXE 0xb5430)

Read from the code. A guard's weapons come from row `tech + week - 1` (0-11) of the human equipment table at 0x13acfc, where `tech` is the organisation's byte +6, and **3 rows higher if the aliens have taken the organisation over** (byte +0x11, set at 0x6feb7 and 0x7add2, cleared at 0x7ae56). OpenApoc reads the same table and raises `tech_level` each week. Fixed: it had no bonus for `takenOver` (`Organisation::getEquipmentLevel`, checked in `test_original_rules`). Not watched in a battle in either game.

### How many guards and civilians (UFO2P.EXE 0xaf7a0, 0xaf8f0, 0xaf130)

Read from the code. The number of guards is `average × (75 + rand(0..50)) / 100`, rounded down, at most 20, for an owner hostile to X-COM or the reverse, and always in a raid on people. OpenApoc rolled evenly between the rounded ends, so an owner with an average of 4 sent 5 guards a third of the time instead of about 1 in 50. Fixed in `Organisation::getGuardCount`.

**Civilians** (0xaf130, `Building::getCivilianCount`), in a battle against aliens in a human building only:
- The number is a share of the units already in the battle (X-COM's, aliens and guards), at most 20 and 60 units in all: 0, 15, 30, 45, 60, 75, 90, 100, 120 or 150 per cent (0x130730).
- The share goes up with the hour (12: 6 points, 9 to 15: 3, 6 to 18: 1) and the building's size (a point each over 250, 500, 750, 1000, 1500 and 2000 of the value of its parts when intact, word +0xc: the same sum over the map gives it for 67 of the 68 buildings of CITYMAP1.BLD), times a percentage for the kind of building (0xaf064: 125 for schools, offices, malls and slums, 25 for most factories and plants, 0 for the Temple of Sirius).
- Who they are goes by the building's investment value (+0xcc): 8 and up upper class, 4 to 7 the ordinary civilians, below that lower class. No Androids.

**Alien Greys** (0xaebea, `Building::getGreyCount`): only the Food Chamber has them, a quarter of the units in the battle plus up to half as many.

**Before:** OpenApoc rolled around 10 for both, whatever the building, with any kind of civilian, and put Greys in every alien building with civilian spots.

### Units the battle creates, by difficulty (TACP.EXE 0x1fb07, 0x1fef6)

Units the battle creates itself (aliens, other organisations' units and civilians) have their stats raised by the difficulty `d`, 0–4 (UFO2P.EXE 0xe0c9c, passed to TACP.EXE). X-COM's agents are not changed.

| Stat | Change |
|---|---|
| Health, reactions, stamina | `× (100 + 4d) / 100` |
| Dispersion (100 − accuracy) | `× (100 − 4d) / 100` |
| Psi energy | `× (100 + 2d) / 100`, at most 100 |
| Psi attack | `× (100 + d) / 100`, at most 100 |
| Psi defence | `(value + 2d) × (100 + d) / 100`, at most 100 |
| Natural armour | `× (100 + 16d) / 100` (0x1fef6) |
| Bravery, strength | unchanged |

- **Before:** OpenApoc didn't scale battle units by difficulty at all.
- **Now:** `Agent::applyBattleDifficulty` scales the stats, and `Battle::placeUnit` calls it for every unit not owned by the player. The armour bonus is stored as negative natural-armour wear (`BattleUnit::naturalArmorWear`), so damage wears the bonus off first.

### Entropy enzyme (TACP.EXE 0x222a0)

A unit hit by an Entropy Pod (payload 27, power 18) gains that power as enzyme intensity I (unit byte +0x25a, at most 255; 0x5da3c). A shield takes some of it first. The unit also keeps the attacker (+0x25c). Every 6 ticks while I > 0 (0xb7001; in turn-based play 400 ticks run after each round, so about 66 times a round):
- **Smoke:** smoke gathers on the unit's tile: density + `rand(0..10)` + 2I, at most 63 (0x225e0).
- **Damage D = I** goes, in order, to:
  1. **Worn armour.** A unit that wears armour items (kind 0) has one random piece lose D armour. A unit with natural armour loses `max(1, D / (pieces left + 1))` from each part in turn. Only what a destroyed piece couldn't absorb goes on.
  2. **Carried items**, except items made by the aliens (manufacturer 1, the aliens' built-in weapons; the agent equipment table at 0x2b2852, +0xa). Each item loses `size × max(1, D / total size)` armour (size is width × height, +8 and +9), and destroyed items are removed. The damage stops there.
  3. **The body**, only if there were no items. Every body part (5, or 6 for kind 2) takes an Entropy Pod hit (payload 27), which deals `power/2 + rand(0..power)` (0x5f130). These hits don't add intensity.
- **Intensity** then falls by 1.
- **Before:** OpenApoc added twice the hit's power to the intensity and applied the enzyme at once. Every 4 ticks it then took I/2 armour off one random carried item, ignoring worn armour and the body.
- **Now:** `BattleUnit::applyEnzymeEffect` follows the original.
  - Worn armour items aren't counted again among carried items. It isn't certain whether the original's item list includes them.
  - A unit without limbs takes its sixth hit on the body.
  - The body hits are credited to the unit that fired the enzyme (`BattleUnit::enzymeAttacker`).

### Psi attacks (TACP.EXE 0x87c60)

- **Costs:** the action table at 0x1c6f20 holds the initiation and upkeep costs. They are 8/3 for probe, 32/4 for control, 16/5 for stun and 10/3 for panic. The attacker needs at least the initiation cost in psi energy (unit byte +0x75).
- **Chance:**
  - `attack = psi attack × 40 / cost`, with the attacker's psi attack at unit byte +0x88 and the target's psi defence at +0x89.
  - `chance = 100 × attack × (100 − defence) / (100 × defence + attack × (100 − defence))`.
  - A probe has at least 20%.
- **OpenApoc** (`getPsiAttackChance`, from Wong's Guide) is the same.

### Psi attacks by the computer (TACP.EXE 0x91c90, 0x91ed0)

- **When it runs:** the frame routine (0x116b0) calls 0x91c90 once a frame while the game isn't paused (0xe6c24, the ticks a frame), in real time, and in turn-based play only while the acting controller is the computer's (0x1185f; see "Who 0xe6d64 is"). Each call takes the next unit after the one it took last (0x293aa4), going round the 60 unit slots once, that is alive, up (stun below health), has +0x7c clear (taken here to mean it's still in the battle) and is of the computer's controller.
- **The Mind Bender:** a Mind Bender (general type 2, subtype 6; 0x88830) in the right hand, else the left. A unit holding none does nothing. If that hand's item isn't readied (+0x2b0, +0x2b4), the routine queues the command that readies it (17), as the player's click on the hand does.
- **The choice** (0x91ed0), for a unit with psi energy (+0x75) above 0:
  - The actions tried are control, stun and panic (the list at 0x891e4), shuffled each time. Never a probe.
  - The targets are every unit that is alive, up and has +0x7c clear, of an organisation the unit's is hostile to (0x21b30) and that its organisation sees (+0x25e). Units of its own organisation score 0.
  - **Score**, with E the psi energy: 1000 × max(0, E − initiation cost) / E × chance / 100, where the chance (0x87c60, called here with its flag set, 0x9222f) needs the energy and the AI's eye-to-eye line (0x68570, see "The AI's eye-to-eye line") between the units at 4/5 of their heights, with no range or view cone and without asking whether the target is seen (the player's own psi, 0x41906, 0x8768e and 0x888f8, doesn't set the flag and asks for sight: `getPsiChanceForEquipment`'s `eyeLine`); or 1000 for the attack the unit is already making on that target. Then × max(0, E − upkeep cost) / E. The costs are in "Psi attacks" above.
  - Then a factor for the action. It reads two tables (0x1cae18, 0x1cf120) of 44 ammo types × 26 armour kinds × 15 values of the unit's +0x22, for the ammo in the target's hands as its side last saw them (+0x3be, +0x3da per organisation, set by the sight routine 0x72873) and each armour slot (5, or 6 for agent type byte 0x45 = 2; 0x9be20). Both tables are set to 50 when the battle program starts (0x14cc7) and then read from `TACDATA/WEAPEXP.DAT` (0x9d1d0). They are what the AI has learned: a hit moves its entry to (9 × old + 4 × result) / 10 (0x95a40), and the file is written back later (0x9d140). The file on the CD holds 50 in all but 63 of the 17160 entries of each table. OpenApoc takes 50 everywhere and doesn't learn, so with k the weapons seen in the target's hands:
    - control: × 4T / (T + 400), T = 50k × (the target's slots + the attacker's slots);
    - stun: × 2S / (S + 200), S = 50k × the attacker's slots;
    - panic: × 100 / (S + 200).
    - So an unarmed target can only be panicked, and the more it's armed the more it's worth controlling or stunning.
  - The best score above 0 wins; the first of equal scores is kept. If it is the attack the unit is already making, nothing happens.
- **The attack:** 0x88410 ends every attack the unit is making, then 0x87ff0 queues the psi attack command (21) with the action, target and hand, the same command the player's psi screen queues.
- **OpenApoc** had its own choice in `UnitAIVanilla`: for every enemy its side saw, control, panic and stun, by chance times a weight (64, 8 and 16), weighed against its weapon and grenade attacks. It only started an attack while it wasn't making one.
- **Now:** `UnitAIPsi` (game/state/battle/ai/unitaipsi.cpp) does the above, run by `Battle::update` for the next of the computer's units once every one of the original's ticks, and `UnitAIVanilla` no longer picks psi attacks. The simplifications:
  - It runs once a tick, the original's frame at the normal speed. The place in the round isn't saved with the game.
  - OpenApoc has no readied state for a Mind Bender, so there's no command 17.
  - The weapons counted are those in the target's hands now, not as its side last saw them. A weapon counts with a loaded clip or its own payload, as in 0x9bca0.
  - This note used to say that a controlled unit keeps its organisation in the original. It doesn't: the original also gives it to the controller's organisation (0x6c2c0, see #1736 under Battlescape crashes).
- **Units of its own side** (0x92159, 0x922bf):
  - Every unit of the attacker's current organisation but itself is a target, with no check for hostility or sight. Enemies are judged by their current organisation too, so an alien X-COM controls is an enemy to the aliens.
  - The choice also makes a table of each unit's original side (0x3097b0): every unit's organisation, then the saved organisation (+0xe of the attack record) for each unit under control (0x9204c).
  - On a unit of its own side, an action scores only if it is control, the unit is the one the attacker is controlling now, and the table says it came from another side. That one is scored as an enemy would be (from 1000, the attack it is making). Every other action on its own side gives 0.
  - The rest goes through a jump table for actions 1 to 4 (0x91ea4). It can't be reached: the list of actions (0x891e4) holds only 6, 8 and 9 (control, stun, panic), and the routine copies that list itself, whoever calls it. Action 1 of that table and action 7 of the other one (0x92523) are the only readers of the side table and of the count of units under control from its own side (+0x2c); those are dead too.
  - The choice has a second caller (0x8ab19), in a routine that values items by their type. That caller isn't read.
  - **Now:** `UnitAIPsi::candidate` takes every unit of its own side, and `UnitAIPsi::score` gives them 0 except for keeping control of a unit taken from another side. The original side is the agent's own organisation (`agent->owner`), which OpenApoc gives back when control ends.
  - So a unit's current target counts only when it is still on the unit's side (under its control) or seen. Before, `UnitAIPsi` counted that target unseen as well, and scored stun and panic on a unit it controlled.
  - Psimorphs and Micronoid Aggregates have a built-in Mind Bender, so they're the aliens this drives.
- `test_battle_ai`'s "psi" scenario checks the factors, that an alien given a Mind Bender makes no attack on the player's turn, picks control on an armed agent its side sees, makes it at once in real time and keeps it up rather than starting another.

### Recovery each second (TACP.EXE 0x65a10)

- **Timing:** game time runs at 36 ticks a second. Each living unit recovers once every 36 ticks: in real time from 0x65729, and while time advances in turn-based play from 0xb6ffc.
- **Each recovery:**
  - stun goes down by 1;
  - psi energy goes up by 1, to its maximum;
  - temporarily boosted values (unit bytes +0x89, +0x69, +0x6d) go down by 1 towards their normal value;
  - a shield gains 1 point, to its maximum.
- **OpenApoc** recovers stun and psi energy by 1 a second the same way.
  - Its disruptor shield gained 1 point every 4 seconds in real time. It now gains 1 a second, as in the original (`AEquipment::updateInner`).
  - In turn-based play it gains 12 a turn. The original's 400-tick round gives 11 or 12.
- **Mind shield** (0x65bab, each second): a unit holding a mind shield (general item type 5) in either hand has its psi defence set to its base + 30, at most 200. Two shields don't add up. Without one, a raised psi defence falls back by 1 a second (0x65b35).
  - **Before:** OpenApoc added 20 for each mind shield the player had switched on, anywhere in the inventory, and removed it at once.
  - **Now:** holding it is enough, and the bonus wears off a point a second (`Agent::updatePsiDefence`, `BattleUnit::updateRegen`).

### Panic and berserk (TACP.EXE 0xb1460)

- **When it runs:** each unit is checked every 100 ticks in real time (0x65609, on the same staggered cycle as bleeding), and at the start of its side's turn in turn-based play (0xbfa95). OpenApoc checked every 144 ticks in real time and now uses 100 (`LOWMORALE_CHECK_INTERVAL`).
- **A calm unit** with morale of 30 or less panics if `rand(0..30) ≥ morale`. Then `rand(0..9) − morale` picks the state (unit byte +0x7c):
  - 6 or more: frozen (message 9).
  - 3 to 5: berserk (message 10), or frozen if neither hand holds a usable weapon.
  - Less than 3: one of two panic states (message 11).
  - Some unit types freeze where others would panic: battle types 1, 5, 12 and 21 (0xb1548).
    - The battle type is the last word (+0x68) of the agent type record, which OpenApoc's extractor reads as `image`. Those four are the Multiworm egg, Chrysalis, Queenspawn and X-COM base turret.
    - TACP.EXE has its own copy of the type table (0x2b0054). Its entry 5, the Corporate Boss in UFO2P.EXE's table, holds the base turret (500 health, battle type 21). An earlier version of this port froze Corporate Bosses by mistake.
    - OpenApoc now freezes these types instead (`AgentType::freezesInsteadOfPanicking`).
- **A panicking unit** gains 5 morale at each check. Once morale is over 30 it calms down (message 12) and gains 20 more (0xb1c70).
- **OpenApoc** checked at the same cadence but panicked with chance `100 − 2 × morale` %, up to morale 50, with a random state. It added 15 morale on panicking and every turn after, and calmed down at 50. It now follows the original.

### Behaviour setting in reactions (TACP.EXE 0xbd3e0, 0xbd540, 0xbd6b0)

- **The field:** unit +0x222 is the agent's behaviour setting: 0 evasive, 1 normal, 2 aggressive. It's the same numbering as the explosive check (0x613d0).
- **When it runs:** 0xbd3e0 has one caller, the turn-based reaction loop at 0xbcdc0 (see "Reaction fire in turn-based play"). It runs only in turn-based play: three of the four calls to 0xbcdc0 (0x613be, 0x84c06, 0x85292) are behind the turn-based flag 0x27a0ea. It decides what a unit that qualifies to react does, aimed at the unit that acted.
- **The fire mode:** unit +0x226 is the fire mode, not a target: the accuracy code (0x63dda) treats 1 as aimed and 3 as auto, and 2 is what new units get. 0 means the unit doesn't fire.
- **Willing to react** (0xbd270): 0 if the actor is out of range (distance 1200 or more), out of sight or behind cover; 1 if the line is clear and the reacting unit faces it; 2 if it would have to turn first.
- **Firing at the actor** (0xbd6b0): the unit tries its right-hand weapon, then its left. The shot's TU (the weapon's fire delay × base TU / 400; × 2 for modes 0 and 2, × 4 for mode 3, with at least 1) must be no more than its TU, and the explosive check (0x613d0) must pass. Then friendly fire must be acceptable for the setting:
  - evasive: no friend in the line of fire;
  - normal: no friend, or a score of 0 or more;
  - aggressive: a score of −100 or more.
  - The target must also be within the weapon's range (0x61520) and in line (0x5b6e0).
- **Running for cover** (0xbd540): it runs the spot search first (0x67110, 0x673a0; see "Evasive and aggressive in real time"). It can go if that finds a spot (+0x2a4 isn't −1) other than where it stands, and the path there (0xbbf50) costs more than 0 and no more than its TU. Never for unit types 1, 5, 12 and 21. (These notes used to call this carrying on with an unfinished move, which was wrong.)
- **The choice** (0xbd3e0):
  - a unit that would have to turn (0xbd270 gave 2) turns to face the actor if it has more than 4 TU (result 3), whatever its setting;
  - the Popper (type 9) and the Brainsucker (type 2) have their own reactions, whichever way they face, and do nothing else, not even turn:
    - a Popper blows up (0x6cae0) if its blast where it stands scores above 0 (0xc1470);
    - a Brainsucker leaps (0x6b910) if the unit it reacts to is on one of the 8 tiles round it, at most 2 levels up, of a kind it can take and with no Brainsucker on it (0xc14d0);
  - evasive runs for cover if it can, and otherwise does nothing: **it never fires**;
  - normal fires (if its fire mode isn't 0 and 0xbd6b0 passes) unless there is cover it can reach but it can't afford both the shot and the run, in which case it runs. If it can't fire, it runs for cover when it can;
  - aggressive fires if its fire mode isn't 0 and 0xbd6b0 passes, and never runs for cover.
- **OpenApoc** made every reacting unit fire at an enemy it could hit, whatever its setting (`UnitAIDefault`, which decides reactions for both sides).
  - **Now:** in turn-based play, an evasive unit reacting on the other side's turn doesn't fire. It only turns to face the enemy, as in the original. The player can still order it to fire during the interruption. Real-time play is unchanged.
  - **Already matched:** a cease-fire unit doesn't fire, and no setting fires through its own side's units, which is the evasive rule. The normal and aggressive settings' looser limits are now ported too: see "Firing with friends in the line" below.
  - **Running for cover is ported too** (`UnitAIBehavior::reactionCover`, called from `UnitAIDefault`): in a turn-based reaction to a unit it sees, an evasive unit runs to its spot when it has the TU, and a normal one does when it can't fire or can't afford the shot and the run. It's one action: the unit doesn't think again once it's there. The path is charged at the pace the player set. The original puts a unit with over 20 stamina in its running mode for a reaction; whether that makes the TU cheaper wasn't checked. Brainsuckers and Poppers have their own reactions (next point). Checked by the turn-based scenario of `test_battle_ai`.
  - **The Popper's and the Brainsucker's reactions are ported** (`UnitAIDefault`), with the `own reactions` scenario of `test_battle_ai`.
    - **The Popper's score** (0x7d910, `UnitAIVanilla::popperScore`): for each living unit of its side or that its side sees, other than itself, the blast's power there x minus the relation between the sides (-100 to 100). The blast is taken as falling off with the distance, as in the grenade check, where the original traces it through the map.
    - **On its own turn and in real time** (0x6c910): for each enemy its side sees within two tiles (distance squared at most 4, levels counted), it blows up with a chance of (score / (score + 1000)) ^ 8 every 2 ticks. OpenApoc blew it up at once within two tiles, whoever stood by. Now `popperChance`.
    - **A bug this showed:** a unit's reaction was dropped when its AI wasn't due to think yet and it saw nobody itself. A reaction no longer waits for that.
  - Checked in a real battle by `tests/test_ready_weapon.cpp`: during the other side's turn, an armed X-COM agent in sight of an alien fires at it when aggressive or normal, and holds its fire when evasive.

### Firing with friends in the line (TACP.EXE 0x635e0, 0x60f0e)

Before a unit fires at another unit, the original counts who else the shot would catch: every other live unit of its side or seen by its side, the target included, that is nearer than twice the target's distance, close enough to the line for its width, height and the shooter's accuracy, and reached by the eye line. Each takes the shooter organisation's attitude to it away from a score starting at 0, so catching hostiles raises it and friends (attitude above 50) lower it. Then:

- evasive fires only if no friend would be caught;
- normal fires if no friend would be, or the score is 0 or more;
- aggressive fires if the score is above -100.

OpenApoc held fire whenever the first unit in the line was anyone not hostile. **Now** it uses the original's rule (`game/state/battle/shotline.h`, matching the original on 3000 cases run in an emulator, `test_shot_line`), so normal and aggressive units, X-COM's included, can hit friends and civilians. Berserk units don't check, and a brainsucker's host isn't counted. Not watched in a battle.

**A unit whose gun is empty** and has no clips counts as unarmed in the original's behaviour routines (0x614c0 wants a loaded weapon in a hand), and no AI routine picks up or swaps to another. OpenApoc's port already does the same: normal units stop popping out, evasive ones go to their spot and aggressive ones still go after their target.

### Sight (TACP.EXE 0x72530 units, 0x74050 the map, 0x73780 the line)
- **Distances** are in the original's own units: 24 a tile across and 40 a level up. 0x1f1f0 measures them: with a and b the distances across and c up, d = 2 max(a, b) + min(a, b), and the distance is max(d, 2c) + min(d, 2c) / 2.
- **Who sees whom** (0x72530, for each unit in turn): every other side's unit with health left, if
  - the distance from the unit's eyes to the target's eyes is under 1200. The eyes are four fifths of the unit's height up (0x7256c: height × 4 / 5);
  - the target is within the view cone (0x63100): on a compass of 16 points (0x4ae20, which splits each eighth at slopes of 1/4, 2/3, 3/2 and 4), the direction to it is within 3 points of the facing. That's about 76 degrees to either side. Height doesn't matter (0x4afa0's vertical check always passes);
  - and the sight line reaches it (0x73780). The line walks the map's voxels and stops at the first set voxel of the ground, the two walls or the scenery of a tile. It costs 2 a step (3 diagonally, 2 more a step up), plus 8 a point of smoke and 4 a point of alien or stun gas for each tile it enters. It fails once the cost reaches 1200. Exactly how it walks is below, under "The sight line's walk".
- **Special cases:**
  - A target carrying an active cloaking field (0x75fa0: a held item of kind 2, number 26) starts the line's cost at 600, so it's seen at half the range.
  - The Psimorph (unit kind 11, 0x739e0) sees to 1800.
  - The Spitter (unit kind 8, 0x726c3) sees units within 32 of 0x1f1f0's distance in whole tiles (16 tiles straight ahead) without a clear line, as long as they're in range and in its cone.
  - The unit kind is the agent type table's last word (0x2b00bc, 0x1fa6b). TACP's copy gives 8 for type 41 (the Spitter) and 11 for type 44 (the Psimorph).
- **The map** (0x74050): each block of the map not seen yet whose levels are within one of the unit's, or which holds the level its turn-by-turn counter is on, is looked at in its middle (x × 24 + 12, y × 24 + 12, z × 40 + 15) with the same range and cone, and a sight line (0x75460).
- **Before:** OpenApoc saw 20 tiles in a circle, in a 90-degree cone (45 degrees either side), and aimed at the middle of the target's body. Smoke blocked by density / 8 tiles, stun gas by density / 16, alien gas not at all.
- **Now:**
  - `BattleUnit::isWithinVision` uses the original's distance, range and 16-point cone.
  - Units aim at the target's eyes (`getSightTarget`), except large units, which keep OpenApoc's aim at their middle.
  - A unit's sight line to another unit is the original's own walk (below), costing 2 a step with smoke and gas added by the original's amounts. The map looks use the same walk (see "The map looks" below).
  - The Psimorph sees half as far again, a cloaked target is seen at half the range, and the Spitter sees nearby units without a line.
  - Checked by `testSightRules` and the sight scenario of `test_battle_ai`: an agent sees an alien 22 tiles straight ahead and one 59 degrees off its facing, and not once turned away.
- **The sight line's walk** (0x73780; args: x, y, z of the start and x, y, z of the end in voxels, 24 across and 40 up, then the target and viewing units): `walkSightLine` (`game/state/tilemap/sightline.h`) is a port. It was run against the original's code in an emulator over 600 lines through a made-up world with random solid voxels, smoke, gas and fire (`tools/re/sightline_golden.py`, `tests/test_sight_line.cpp`), and agrees on whether each line reaches, the cost it ends at, and the tile it's stopped in.
  - **The line** is two Bresenham lines (0x1ed10, 0x1ef90). The horizontal one has its long axis x or y (x when equal), and steps straight along it, or diagonally on both axes when its error runs out. Over it is a second line that makes up the height: with H the horizontal length and D the height difference, the long one is D when D ≥ H, and then the height changes every step and the horizontal line steps only when the error runs out; otherwise the horizontal line steps every step and the height changes when the error runs out.
  - **The cost** starts at 0, or at 600 for a target with a cloaking field, and adds 2 for a step along the long axis, 3 for a diagonal step, and 2 for a change of height. The line fails when it reaches 1200 (1800 for a Psimorph), checked before each step.
  - **It looks at every second step** (odd steps counting from the first), not every voxel, at the voxel it's on. It stops at the first one set in the ground, the two walls or the scenery of the tile it's in (layer (z mod 40) / 2 of each part's voxel map, bit (x mod 24, y mod 24)).
  - **Smoke** is added when a looked-at voxel is in a tile other than the last looked-at one: the tile's byte holds the kind in its top two bits and a 6-bit density: 0 smoke (8 a point), 1 alien gas and 3 stun gas (4 a point). Kind 2, fire, runs the same code without setting the amount (0x73e4b reads a local, [esp+0x54], that only the other kinds set), so a tile on fire adds whatever the line added for smoke or gas last. Before any, the original adds whatever was on the stack, taken as nothing. So fire has no cost of its own, but repeats the last one. A byte of 0 adds nothing and leaves the last amount as it was.
  - **Reaching the end** means standing on the end voxel after a step. If that voxel is itself set (and looked at), the line still counts as reaching it; blocked earlier, it's a miss.
  - **Edges:** a line that goes below the ground fails. Tiles outside the map have no voxels, and add no smoke. A line starting off the map by less than a tile at x or y below 0 reads stale pointers and rows before a bitmap in the original; that isn't followed.
  - **Used for** a unit seeing a unit (0x72743, `BattleUnit::calculateVisionToUnit`), psi (0x87eb5, in `getPsiChanceForEquipment`: a target already seen is in reach, otherwise its eyes must be within 1200 and in the view cone, and the line must reach), aborting the mission (0x129e7 and 0x12cf5, see "Aborting the mission" below) and turning to a unit with a line (0xbd357). The AI's own eye-to-eye line (0x68570) is a different routine (next), and the map looks use another walk (0x75460), not ported.
  - **Scale:** the walk is in the original's voxels, 40 up a tile. OpenApoc's battle voxel maps are 20 up, one per layer of the original's 2, so `TileMap::findSightLine` halves the height when it looks at a voxel.
  - **Psi after the change:** it used to need only a line from the muzzle to the target, at any distance and in any direction. A unit that has ducked behind low cover, so its eyes are below the cover, now can't use psi on what it doesn't already see.
  - **Smoke in OpenApoc** is stored per tile as the cost in the original's units (`Tile::sightHazardCost`, set by `BattleHazard::updateTileVisionBlock`), capped at 63 points.
- **The map looks** (0x74050 for each unit, 0x75460 for each block): `BattleUnit::calculateVisionToTerrain`.
  - **Which blocks:** the blocks the unit's side hasn't seen. The original takes those whose levels are within one of the unit's, or the level a counter has got to (0x292f24, moved on once a pass, so it comes to every level). OpenApoc refreshes a unit's sight when it moves or turns, not all the time, so it looks at every level.
  - **Where it looks:** at the tile the map data gives for the block (24 across a tile, 15 of 40 up; the six bytes at +0xe of the 0x88-byte block record, which the extractor had left as unknown02, are the tile's x, y and z, `LineOfSightBlock::centre`; it's inside its block in every block of the UFO battle `test_battle_ai` loads). It must be within the sight range of 1200 from the eyes (a Psimorph's longer range doesn't count here) and in the view cone, as for a unit.
  - **The line** is the sight line's walk (0x73780), with a limit of 1200 and no cloaking field. It carries on past the first block: each tile it enters that is in a block other than the one the unit's eyes are in shows that block (0x75c19), whether or not the line gets to the one aimed at. A line stopped by the ground or a wall doesn't show the tile it hit, one stopped by scenery shows the tile it was in before it. So a wall in the way keeps what is behind it unseen, while a block is shown by a line that only crosses it.
  - **Before:** OpenApoc aimed at the middle of the block's box, or a corner of it if that was out of the cone, and when five or more blocks were unseen shot a fan of 81 rays across the cone instead, with its own collision walk and a length that scaled smoke.
- **Turning to gunfire** (0x9e960, called by 0x5c640 as a shot sounds): `BattleUnit::alertToGunfire`, the rule in `game/state/battle/gunfire.h`. A unit of another side within 10 tiles (distance squared under 100, in tiles) that hasn't spotted the shooter, that the player commands, that stands still and isn't a Spitter turns to face the shooter if there is an eye-to-eye line from half the shooter's height to four fifths of its own. The facing is one of 8 (0x4f190). The turn is free. `test_gunfire` compares the rule, the line's end heights and the facing with the original's code over 1500 cases and 625 directions. OpenApoc alerted only the unit aimed at.
  - The flag +0x46c, which the original also requires to be clear, isn't identified and is left out. Not tried in a running battle.
- **Two old bugs found while testing this**, both fixed:
  - A unit asked to kneel to let another pass, without the TU for it, took the request's 0, 0 as a direction to go. That gave an error box and could send it down a floor. It now stays.
  - A path's shortcut kept the jump of the step it skipped. If it led to the unit's own column, the jump had no direction and the unit's position was lost, which crashed the game. The shortcut now uses its own step, and a jump on the spot goes straight to its goal.
- **Known enemies: where a side last saw or heard one** (fields on the enemy, one of each per side: the time at +0x2c2, −1 for never, the line of sight block at +0x332 and the speed at +0x386): `Battle::knownEnemies`, `game/state/battle/enemymemory.h`.
  - **Who writes it:** the sight of the unit (0x72818), a shot (0x9e960, with speed 0) and a footstep (0x9ec00, called by the step sounds at 0x6d5d0, with the unit's speed). A shot or step is heard under the conditions above, without the last three (commanded, still, eye line), if the listener is in the same line of sight block as the unit or one linked to it. The block noted is the unit's. `test_gunfire` compares who hears what with the original's code over the same 1500 cases, for shots and steps.
  - **How long it lasts** (0x9b485 to 0x9b4b8): until age in ticks × max(3, speed) / 10 reaches 250, so 23 seconds for a unit that stood or fired, 7 at speed 10. The speed is the unit's top speed when it runs and half of it when it walks.
  - **What it's for:** the squad planner (0x93c70). It groups the known enemies of a side that lie near each other (0x9cac0), seen, remembered or heard alike, scores eleven tactics for a squad and takes the best 4 times in 5, otherwise one at random weighted by score. Tactics 2 to 7 send the squad at a group, 1 moves it to a random one of the blocks within 50 tiles that have the lowest value in a table per side (0x293ab8, not identified; perhaps how recently each was searched), 8 to one of the least dangerous blocks, 11 gathers the squad in the block at its middle; 9 and 10 weren't followed.
  - **The scores are a trained model**, read from `TACDATA/BRAIN.DAT` or, on the CD, `BRAIN0.DAT`: 25 records of 0x56dc bytes, one a tactic (1–11 for squads, 101–112 for units). For each of 6 outcomes, 9 to 25 inputs are put in one of 10 steps of their range, and score exp(−½ hᵀWh) (0x9f330). Run over 8000 made-up situations with a known group and inputs in the ranges it was trained on, the model picks one of the tactics 2 to 7 in 94 to 95 of 100. The inputs were drawn at random, not taken from real battles.
  - **Now:** `TacticalAIVanilla::getPatrolMovement` sends a squad to the nearest known enemy's block 95 times in 100, and otherwise to a random block, as it always did before. Civilians don't take part. The same block isn't ordered again for 250 original ticks, so a squad that can't get there does something else. The `known enemies` scenario of `test_battle_ai` checks this.
  - **Not ported:** the model itself; grouping (the nearest enemy stands in for the nearest group); and the weapon noted with a sighting.
  - **Blasts** (0x9ee90, called by 0x587aa from the list of explosives at 0x1c6f70, about 10 ticks before the damage): who hears one is decided as for a shot, but from where it goes off, and **the one who caused it is noted in that block**, wherever they are. The sighting is dated back by (power - 1) / depletion + 1 times 80 / 3 ticks, so that they may be as far away as the blast reaches. The player's units standing near turn to it. Explosive and incendiary payloads are always heard; the other kinds only from a timer long enough for the noise, so not on impact. An earlier version of these notes took this for a shot in flight. Now `BattleUnit::makeBlastNoise`, called when the explosion starts; `test_gunfire` compares it with the original's code over 1500 cases.
  - **Pace and behaviour of a squad's order** (0x9809f, 0x97202, 0x98a93, all through 0x9c600): the careful tactics 2, 4 and 6 set normal behaviour and walk; the bold 3, 5 and 7 set aggressive and run; 1 walks and 8 runs, both normal. Now the same, except that X-COM's own agents under alien control keep their behaviour setting. The order also sets the fire mode to 3 less the behaviour (0x9c717), so normal squads fire snap shots and aggressive ones aimed shots, and tells the unit not to kneel (always 0); both match now. OpenApoc's aliens always ran and always fired snap shots. The last argument of 0x9c600 is the formation, below.
  - **Formations of a squad** (0x9c600, events 0x18 to 0x1a): tactics 2, 3 and 8 surround the place (0xa2500): the first unit takes it, and the others, the nearest to the first one choosing first, a tile on the side they come from (0x4f190), 1 diagonally, 2 straight, 2 diagonally or 4 straight away. Tactics 4 and 5 go in single file (0xa1ae0): the unit with the shortest way leads and each other one goes after the one ahead of it, step by step (0x401c0), and stops when that one has stopped and is less than 6 away (0x1f1f0). If the one ahead dies it goes on to where that one was. Tactics 6, 7 and 1 spread over the same tiles in the order the units come (0xa1f60). Now the same, in `game/state/battle/formation.h`, `Battle::squadMove` and `BattleUnitMission::keepFollowing`. `test_formation` compares the tiles with the original's code over 800 cases, and `test_battle_ai` scenario 16 walks a squad in each formation. Which tactic is taken comes from the trained model over 3000 made-up situations: careful squads surround 60, file 8 and spread 32 times in 100, bold ones 23, 26 and 51.
  - **Different in the formations:** in turn-based mode a follower stops when the unit ahead runs out of time units, instead of going on after it next turn. The original also makes the units of a squad that spreads out take different ways there (0xa2460), which isn't ported. The player's own group orders keep OpenApoc's formation.
- **Bodies of the dead** (0x72ae0, run for each unit right after the sight pass, on the same cadence): `BattleUnit::calculateVisionToBodies`. Every unit of another side with no health left (+0x64 is 0; the sight pass 0x72530 takes the ones with health) that the side hasn't spotted yet is tested from the eyes: within 1200, in the view cone and with the eye-to-eye line (next) to the body's eyes. Smoke and cloaking don't count, so a body can be spotted through smoke that hides a live unit. When it passes the body counts as spotted (+0x25e[side] = 250, where the sight pass sets 36), and the side shows the block of the map the body lies in (0x74260). OpenApoc has no spotted state for bodies, so only the block is ported. Checked in the sight scenario of `test_battle_ai`; not compared against the emulator.
- **The AI's eye-to-eye line** (0x68570; x, y, z of the start in voxels, then of the end; 22 callers, four of them ported: picking a target, facing a threat, the computer's psi choice and the sight of dead bodies): `walkTileLine` (`game/state/tilemap/tileline.h`), `TileMap::hasTileLine`, `BattleUnit::hasEyeLineToUnit` (from the eyes to the target's eyes). It was run against the original's code in an emulator over 1500 lines through a made-up 60 × 50 × 3 world (`tools/re/tileline_golden.py`, `tests/test_tile_line.cpp`) and agrees on every one.
  - **It walks tiles, not voxels.** The same pair of Bresenham lines (0x1ed10, 0x1ef90) as the sight line, over the tiles of the two ends, with the cost counted the same way (2 a step, 3 across a diagonal, 2 for a change of level) and ending at 100, so about 50 tiles. The ends' heights are clamped to the top of the map. Two ends in one tile are clear.
  - **What stops it** is worked out each time the line enters a new tile. The line's height there is the start's height plus the end's difference shared out by the steps taken so far (the tile steps from the start in all three axes against the same steps over the whole line), and it's stopped when that height modulo 40 is at most the height (+0x51) of what is in the way:
    - on a step along one level (0x68bd0, by the eight directions): the wall on the edge crossed, and the feature in the tile entered. A "right" wall is on a tile's north edge and a "left" wall on its west edge, so a step north or south looks at the right wall of the tile it goes from or into, east or west at the left wall. A diagonal step looks at the walls round both corners, the first that is not nothing deciding (0x68bd0);
    - on a change of level, the height uses the tile level the line has reached by then. A floor stops it too: the floor of the tile entered going up, of the tile left going down. A floor is a ground part with the floor flag (+0x47) that isn't a gravlift (+0x48). A change of level with no step sideways checks the floor alone;
    - at the start, the feature in the tile it's in (0x68570's first check).
  - **Which parts count** (0x68f50): a wall or feature whose movement cost (+0x4f) is 255, or a wall that is a closed door (+0x44 and +0x45). Any other part, such as an open door or a window, has no height. This is not the rule `partHeight` in `unitaibehavior.cpp` uses (cover, 0x69070), which takes the height of any live part.
  - **Before:** these two callers used `BattleUnit::hasLineToPosition` with line of sight, a voxel line from the muzzle that any LOS voxel stopped, with no range limit. Now a part with no movement cost of 255 (a window, say) never stops it, and nothing stops it by a voxel's shape.
- **Kept:**
  - Unconscious units stay unseen; the original only skips dead ones.
  - Units that can't move or turn keep OpenApoc's all-round sight.
  - OpenApoc still looks at the map by its own method, not the original's block-by-block pass with its level counter.
  - The sight line walk hasn't been tried in a running battle.

### The map of danger (TACP.EXE 0x9b140, routes 0x9d250)

- **What it is:** a number per line of sight block and side, added up again about once a second.
  - Each enemy the side knows of shares 800 over the blocks it can have reached since it was noticed: age × speed (at least 3) / 10, against 8 for a step to the next tile. The blocks next to those and in line with them (0x9b9e0) get the same share. A way that the kind of unit can't take costs 0 there, which looks like an oversight; it is kept.
  - Each of the side's own units that holds a loaded weapon takes 50 off its block and the ones in line.
- **Routes:** a step between blocks costs (danger / 8 + 1) times as much when the block it leaves is dangerous. A route that costs 250 or more isn't found.
- **Who uses it:** squads with tactics 1, 2, 4, 6, 8 and 11. Tactics 3, 5 and 7 go straight at the enemy.
- **OpenApoc now:** aliens and guards that go after a known enemy keep clear of danger 37 times in 100 (the share of tactics 2, 4 and 6 in the original's trained model, over 3000 made-up situations). Otherwise they go to one of the safest blocks, or to a random one as before, and always keep clear. `game/state/battle/dangermap.h` holds the rules.
- **Checked:** `test_danger_map` compares 1354 blocks and 750 routes on 30 made-up maps with what the original's own code gives in an emulator; all are equal. `test_battle_ai` scenario 15 checks it on a real map.
- **Differences:** blocks that others of the squad are heading through don't cost more; when no safe route is found the unit takes the shortest path.

### Aborting the mission (TACP.EXE 0x127f0, from 0x1108c and 0xb9d15)

- **Who is left behind:** for each unit of the side with health left, 0x127f0 works out whether it is lost. It is if any of these holds:
  - it is knocked out (stun at least its health);
  - it is alert (0x69750: it has a conscious unit in its seen list, a target (+0x258), or a conscious hostile unit that its side sees has it in that unit's own seen list (0x66c40), or one of its hit count, hold or step-out states (+0x286, +0x2a6, +0x2a8) is set);
  - a conscious unit hostile to it (either way round, 0x21b30) has it in its seen list;
  - or a sight line (0x73780) from its eyes to such a unit's eyes reaches.
- **The abort:** the count of lost units is shown, and on a yes each lost unit is killed with no killer (0x60080, called with -1 for the killer; the routine that handles a unit's death, read from its tile and score handling, not seen running). The others leave: the unit's slot is freed (its id is moved to +2 and the id word set to -1), and the outcome is worked out again (0x23190), ending the battle when it is decided.
- **OpenApoc before:** a unit was lost when the nearest enemy that saw it was less than three times as far as the nearest exit. There is no exit in the original's rule at all, and a unit knocked out or alert, or one an enemy has a line to without having seen it yet, was not lost. `Battle::isLostOnAbort` follows the original now, with `UnitAIBehavior::isAlert` for 0x69750 (the AI's own target, hit, hold and step-out state stand in for +0x258, +0x286, +0x2a6 and +0x2a8). Checked by the "abort" checks of `test_battle_ai`.

### Ducking behind cover (TACP.EXE 0x65d70, 0x6a730, 0x69070)

- **The routine:** 0x65d70 is the per-unit battle AI. It has one caller (0x65062), which runs it for a unit when the unit's index mod 18 matches the tick count mod 18: once every 18 ticks, half a second at 36 ticks a second. Some settings of 0xe6c24 add more slots.
- **Its branches:** it first checks whether the unit is alert (0x69750): it sees a conscious enemy, has a target (+0x258), or one of its countdowns or states (+0x286, +0x2a6, +0x2a8) is set. Then it branches on the behaviour setting (+0x222). Units are created with setting 1, normal (0x15384, 0x1f609, 0x1ff5a, 0x6c488), and only the agent screens change it, so aliens are always normal.
  - Evasive (0): run to the unit's spot (+0x2a0) unless its target is close compared with the spot (0x691b0, 0x66fd0), and run when it moves (see the next section).
  - Normal (1): duck and pop (0x6a730); in real time only, sidestep to a tile with a line of fire (0x69c30); step back into the last peek tile (0x6cdd0); return to the spot.
  - Aggressive (2): pursue and attack the target (0x66e10, 0x6ad60).
- **Wanted body state:** the original keeps the body state the AI wants (+0x228: 0 standing, 1 kneeling, 2 prone) apart from the player's stance modes (+0x224 movement, 0 being prone; +0x22a kneel). When the unit isn't alert, or the modes change, it resets +0x228 from the modes. Being sent somewhere clears the duck state (0x66e10).
- **Heights:** unit +0xd0 is the full height, from the agent type; +0xce is the current one. Kneeling sets it to 18/32 of the full height (0x4d2d0) and prone to 6/32 (0x4d270).
- **Cover height** (0x69070): from the unit's tile towards the tile it faces (in the map, checked first). Facing straight along an axis, it's the height (+0x51 of the part's entry) of the wall on that edge; it's also the height of the feature in the faced tile, whichever is higher.
- **Duck and pop** (0x6a730), for a unit at its spot with kneeling allowed (+0x2b7) and its countdown (+0x2a6) running; the duck state is +0x2a9:
  - **0, waiting:** a normal unit with a live target and a usable weapon in either hand (0x614c0), whose fire mode (+0x226) isn't 0, works out its ducked height: prone (6/32) if it can lie here (0x4d090) and its modes are prone or kneeling, else kneeling (18/32). If the cover is higher than 4/5 of that, it tries a line of fire (0x5b6e0) at 4/5 of the target's current height, first standing, then kneeling. It wants kneeling if that has a line, else standing if that has one, and goes to state 1.
  - **1, up:** it ducks (state 2) when the target is gone or there's no line from where it is, when it has no usable weapon, or when it isn't normal any more. It lies down if the cover is lower than its kneeling height and it may (as above), else it kneels.
  - **2, ducked:** back to 0 on the next pass.
  - While the unit is up or ducked, the routine refreshes the countdown to 4 − behaviour (3 for normal), so the unit stays alert for three passes after it's done.
- **OpenApoc** had no behaviour AI at all: `UnitAIBehavior` was an empty stub. Units only changed stance when the vanilla AI picked kneeling or prone at random, and a unit behind cover stayed in the stance its modes gave.
- **Now:** `UnitAIBehavior` runs the duck and pop above in real time, every half second for each unit, for every unit on normal behaviour that can kneel and stand. The AI's stance is kept apart from the modes as `BattleUnit::aiStance`, which the idle code uses in place of the modes. A move order or a change of modes drops it, as does three passes without an enemy in sight. The target is picked by the original's scores (see "Picking a target"). Fire mode 0 is taken to be OpenApoc's cease-fire setting. A hand-run test, `tests/test_battle_ai.cpp`, finds cover in a real UFO battle, on a tile the spot search picks, and checks that an agent pops up, ducks and stands down.
- **Turn-based play:** the per-tick loop runs 0x65d70 there too, on the same half-second cycle while game time passes. 0x64f9e lets it through only for a unit whose organisation (+0x20) and controller (+0x24) are the acting ones (0x27a0ec, 0x27a0eb), and only when the acting controller is the computer's (0xe6d64), or the game was started with the TRAIN switch (0xe6d66, set from the command line at 0x1046e).
  - **Who 0xe6d64 is:** the round loop (0xb6e50) gives each human player `i` a turn with controller `i` and that player's organisation (the list at 0x1b9050), then every other organisation a turn with controller 0xe6d64 (0xb6f4f). At a turn's start (0xb7117) the screen switches to the acting side (0xe6d62, 0xe6d60) only when the controller isn't 0xe6d64. A new unit gets its human owner's controller, or 0xe6d64 (0x24695). 0x91c90 goes round the units of controller 0xe6d64 and queues their psi attacks (0x88830, 0x91ed0, 0x87ff0). A network setup sets 0xe6d64 to 99, none (0x6efb0). So 0xe6d64 is the computer's controller.
  - So in turn-based play the computer's units duck, fall back, hold their spots and pick targets with this routine on their own turn, and the player's units never run it there. No other turn-based AI was found: the only code that sets a unit's attack target (+0x290) is the command handler 0x3dd80, whose attack command (10) is queued only by the player's input handlers (0x3d540, 0xa8c90), and the only other callers of the move routines are the player's commands, reactions and panic.
  - An earlier version of this port had the test the wrong way round, running the routine for the player's units on their turn and never for the computer's. In turn-based play every unit's spot search covers the widest square, 9 (0x6719a), and the sidestep is skipped (0x66251). The spot search itself is scheduled for every unit in both modes (0x6586a).
  - **Now:** `UnitAIBehavior::think` runs in turn-based play for units of `Battle::currentActiveOrganisation` when that isn't `Battle::currentPlayer`, with the 9-tile search and no sidestep. The TRAIN switch isn't ported. OpenApoc's own computer AI (`UnitAIVanilla`) still runs alongside it, as in real time. `test_battle_ai`'s "turn-based" scenario checks that the routine stays off for an X-COM agent on both sides' turns, and has an alien fall back to its spot on the aliens' turn in a UFO battle.
- **Facing the threat** (0x668c0): 0x65d70 calls it at 0x65ea3, under the same turn-based test, for a unit that is alert, isn't moving or acting, and isn't following an order (+0x28a = 0). It turns the unit (0x4f0e0) to face the first of:
  1. its ordered target (+0x290), alive, if it's in the unit's own seen list (+0x27a, with freshness at +0x280), or its side sees it and 0x68570 finds a line from 4/5 of the unit's height to 4/5 of the target's;
  2. its AI target (+0x258), if alive;
  3. whoever hit it (+0x288), while the hit count (+0x286) is set. Each hit raises the count (0x5db24). Every 40 ticks the count is cleared, and if the unit has no target and no +0x289 yet, the attacker is copied there;
  4. the freshest of the enemies in its own seen list (0x66ba0; 0x72d70 sets a sighting to 36, 0x72ea0 lets it fade, and it's dropped at 18 or less);
  5. the enemy its side sees whose own seen list has this unit freshest (0x66c40);
  6. +0x289, if alive. The sight routine (0x72a6d) also sets it, to a unit that saw this unit and that its side sees.
- **OpenApoc** only turned a unit to a hit, in its default AI, with a cooldown; an idle alert unit didn't turn to anything else.
- **Now:** `UnitAIBehavior::faceThreat` runs after the behaviour branches when they chose no movement, for a unit with no missions, not firing, not moving or falling, and past `aiObeyUntil`. It picks the place in the order above (`threatPlace`) and turns the unit there, unless it already faces it or has a single facing. The simplifications:
  - OpenApoc keeps no per-unit sighting freshness, so "freshest" is "nearest" in steps 4 and 5, and "in its seen list" is `BattleUnit::visibleEnemies`.
  - A hit only gives a place (the projectile's position just before it struck, from `notifyHit`), not the attacker, so steps 3 and 6 face where the shot came from. The 40 ticks are counted from the routine's first pass after the hit, so a hit taken on the other side's turn is still faced on the unit's own turn. The routine keeps hits even while it isn't running for the unit. Step 6 now faces the remembered threat unit when it's up (see "Picking a target" for how it's set, including by sight); a hit with no firer still gives only a place, forgotten when the unit stops being alert.
  - A hit the unit hasn't turned to yet keeps it alert, which the original's hit count (+0x286) also does in 0x69750.
  - The original skips unit type 5 here; it isn't known which that is, so it isn't skipped.
  - `test_battle_ai`'s "facing" scenario, with only the ported routine on the agent, checks that an agent hit from behind turns round, that an enemy its side sees that sees it is the place to face, and that it doesn't turn while following an order.
- **Small turns** (0x6de40, 0x6df30, 0x6deb0): 0x65d70 calls these right after 0x668c0 for a unit that wasn't turning before it (+0xee, the facing, equal to +0xf2, the goal facing 0x4f0e0 sets). If the new goal is one step of eight from the facing and no facing is queued (+0xf0 = 8), the turn is called off (the goal is put back to the facing, and in turn-based play the TU is given back at +0x5a) when:
  - the unit lies prone (+0x21c = 2; a prone unit takes up two tiles), or
  - its target (+0x258) is up and takes up two tiles on an axis (+0xc0 or +0xc2 = 2: a large unit, or a prone one, 0x4dac4–0x4dc60), unless the enemy it was ordered to attack (+0x290) is another one, up and seen by its side.
  - **Now:** `UnitAIBehavior::faceThreat` doesn't start such a turn. `test_battle_ai`'s "hazards" scenario checks that an agent turns one step to a standing alien, but not to a prone one, nor while it lies prone itself.
- **Where:** 0x65d70 calls the duck and pop only for a unit that isn't stepping out (+0x2a8 = 0) and is either up or ducked already (+0x2a9) or at its spot (+0x2a0) with the hold (+0x2a6) running (0x66192, 0x661ba); at the spot 0x66d30 tops the hold up first whenever the unit has a target. OpenApoc used to do it wherever the unit idled. It now has the same gate, so a unit only pops up from the tile the spot search picked. The other branches are in the next two sections.

### Evasive and aggressive in real time (TACP.EXE 0x65d70, 0x673a0, 0x691b0, 0x66e10)

- **Following orders** (+0x28a): when the player orders a unit that is alert to move (0xa1e83) or to attack (0x3dfdb, 0xa1f19), +0x28a is set to (behaviour + 1) × 40 + 20: 60 ticks for evasive, 100 for normal, 140 for aggressive (20 more while it's moving to a cover spot). It counts down by one a tick (0x6566b; every other tick, or two a tick, at other settings of 0xe6c24). While it's running, the unit doesn't fall back or duck, and a normal unit keeps after an attack target.
- **Where the player sent the unit:** a move order copies the order's goal (+0x214) to +0xd2/+0xd4; a new unit gets its starting tile there (0x1f55f).
- **The AI's speed:** the original runs a unit with its own movement mode (+0x21e = 2) while the player's (+0x224) stays as set. It goes back to the player's when the unit isn't alert or is given an order.
- **The spot search** (0x67110 then 0x673a0, for one unit every other tick, so each of the 60 unit slots every 120 ticks): it fills in each unit's spot (+0x2a0), or none (+0x2a4 = −1).
  - **The square searched**, on the unit's level, centred on it: d is half the distance (0x1f1f0) to the unit's target, or 20 without one; if that's 20 or more, half the distance to the nearest enemy its side sees. The width is 3 for d up to 5, 5 up to 9, 7 up to 14, else 9. A normal unit in real time only searches 3; in turn-based play it's always 9.
  - **Distances** are in half tiles: 2 × the longer of dx and dy plus the shorter (0x1f100). With height, the longer of that and 2 × dz plus half the shorter (0x1f1f0).
  - **A tile is a candidate** if it isn't blocked (0x4b4f0), the unit can get there by always stepping to the neighbour nearest it (0x217e0), it has a wall on one of its edges or on the next tiles' facing edges, or a feature taller than 5 next to it (0x67930), it isn't another unit's spot or goal (0x67ab0), and its fire or smoke is under 2 (0x49e10).
  - **The score:** the enemies that count are those the unit's side sees, or its target (0x21b30, 0x67760), that face the unit to within 3 of 16 compass points (0x63100), and are within 44 half tiles of it. For each one the line from the enemy to the tile is walked (0x214e0). The cover is the first wall or feature taller than 7 the line meets at or next to the tile. If something 39 or taller hides the tile before that, that enemy doesn't count. The lowest cover over the enemies, c, starts at 39, and a tile left open to one of them (c = 0) scores nothing. Cover taller than the unit counts as 39. The score is 2c + 5 × (20 − distance from the unit) + 2 × (the last enemy's distance ÷ 3) + 2 × (30 − 2 × distance from where the player sent it), × 1.3 for the spot it is holding. The best score above 0 wins.
- **Falling back** (0x691b0): yes unless the unit has a live target and its distance from it − 2 × its distance from the spot − 2 × behaviour is under 10; never while it's following an order or lying down. Then 0x66fd0 sets the hold countdown (+0x2a6) to 4 (evasive) or 3 (normal) and sends the unit to the spot at a run. For an evasive unit the spot also becomes its goal, so it stays there.
- **Evasive** (0): it falls back when that test passes. With no usable weapon it goes back to its spot whenever it's idle elsewhere. It runs whenever it moves in a fight without a spot, and with a spot when it has no weapon or target.
- **Aggressive** (2): on the move it runs if it has no usable weapon or no target, and otherwise keeps the player's pace. Idle with an attack order (+0x212 = 2), it stays put while it can shoot the target (in sight, a line of fire and in range of a weapon in hand, 0x6ad60). Otherwise it goes after it (0x401c0), unless the target is standing still less than 6 half tiles away. The goal follows the target while the unit's side sees it.
- **An attack order** (right-clicking an enemy in real time) sets +0x212 = 2 and the target, and sends the unit towards it at once whatever its setting (0x3dfb2 calls 0x401c0).
- **OpenApoc** had none of this. An attack order only set the unit's focus, so a unit that couldn't shoot its target stood still; units ran only if the player set running.
- **Now** (`UnitAIBehavior`, every half second for each unit in real time, and for the computer's units on their turn in turn-based play):
  - The spot search and its score as above, every 120 ticks of the original, stored as `BattleUnit::aiSpot`. Simplifications: walls along the walked line are taken from OpenApoc's map parts (a diagonal step goes round the lower corner); any fire or smoke rules a tile out; the "faces the unit" test is only on the compass, not the slope; the reachability walk stays on the unit's level.
  - Evasive units fall back to the spot at a run by the test above, and run when they move in a fight as above.
  - Aggressive units go after their focus while they can't shoot it, and stop once they can.
  - An attack order sends a unit of any setting towards the target, but only if it can't shoot it from where it is. A normal unit keeps after it while it's following the order.
  - The AI's running is `BattleUnit::aiRunning`, which the movement code adds to the player's mode without changing it. The player's orders (`BattleView::orderMove`, `orderFocus`) start the order countdown, reset the AI's running and stance, and record where the unit was sent.
  - The AI's target is its focus when its side sees it (the original's +0x258 needn't be in the unit's own sight), else the nearest enemy it sees.
  - `tests/test_battle_ai.cpp` checks these in a real UFO battle: an evasive agent faced by an alien 9 tiles off runs to its spot; an aggressive agent ordered to attack an alien it can't shoot runs up to it, then stays where it is once it can shoot; the player's movement mode is left alone; an order holds off the evasive AI for 60 ticks.

### Normal units: spot and sidestep (TACP.EXE 0x65d70, 0x66d30, 0x69c30)

- **The spot:** a normal unit uses the same spot search, but in real time only over the 3 × 3 tiles round it. Idle and not following an order, with its hold countdown (+0x2a6) at 0, it goes to the spot at a run by the same test as an evasive unit (0x691b0 with behaviour 1), and the countdown is set to 3. Unlike an evasive unit, its goal stays where the player sent it.
- **Holding it:** at the spot, the countdown is topped up to 3 every pass while it has a target or is up or ducked (and also while it's ducked or stepping out anywhere). Otherwise it counts down (0x66d30). Once it's out and nothing else keeps the unit alert, the unit isn't alert any more, and 0x65d70 sends it back to its goal (0x66e10).
- **The sidestep** (0x69c30, real time only, state +0x2a8):
  - **0:** a normal unit at its spot with the countdown running, not following an order, on a tile next to cover (0x67930), with a live target, a usable weapon whose range (0x2b1f04, measured from where the unit is, 0x61520) reaches it, its fire mode not 0, and no line of fire from where it stands. It tries the 8 tiles round it, straight ones first (compass 0, 2, 4, 6, then 1, 3, 5, 7 from 0x1b2468; 0 is north). It takes the first it can step into (0x4b0e0, 0x4c060) that has a line of fire at the target (0x5b6e0), walks there (+0x21e = 1) and goes to state 1. The tile is kept at +0x17a.
  - **1:** while it's moving, it stops as soon as it has a line of fire (unless following an order). Idle, it goes back at a run to its spot (state 2) when the target is gone, there's no line from where it is (after trying another target, 0x67b60), it has no usable weapon, it's no longer normal, or it's following an order.
  - **2:** once it's stopped, back to 0.
- **Stepping back** (0x6cdd0): the sidestep keeps the tile it stepped out to at +0x2aa. 0x6cdd0 runs right after 0x66e10 has sent a normal unit back towards its goal, in two places: when its hold at its spot runs out away from the goal (0x66d30), and when it's idle away from its spot with the hold running and no sidestep or duck under way (0x65d70). If that tile is within one tile of the unit on each axis (0x6d1c0) and it can step into it (0x4b0e0, 0x4c060), the unit walks there instead, the tile it's on becomes its spot (+0x2a0), and the sidestep state becomes 3. While it's moving the routine does nothing else; once it's there the state goes back to 0. A unit nothing keeps alert then goes on to its goal, so when calm the step is a short detour; a unit kept alert (by its hold or an enemy) stays there, with the cover it just left as its spot to fall back to.
- **OpenApoc:** `UnitAIBehavior::thinkNormal` does all of the above. The step back is `UnitAIBehavior::restep`, with the sidestep state `PeekState::Restepping`. It isn't taken into the tile the unit is already on, which the original's test allows. A unit away from its spot with the hold running waits the hold out as before, rather than heading for its goal at once, unless it steps back. As a stand-in for resuming the move to the goal, a unit the AI moved remembers it (`BattleUnit::aiDisplaced`) and walks back to where the player sent it (`orderedPosition`, the move order's own destination) once it calms down. A player's order clears that. The duck-and-pop runs first each pass, as in the original, and the move to the spot waits for the hold countdown, so it doesn't cut a duck short.
- `tests/test_battle_ai.cpp` checks it in a real UFO battle: an agent at its spot with no line of fire at an alien 5 tiles off steps to the next tile, fires from there, and runs back to its spot once the alien is gone. Sent somewhere else by the player, it then steps back into the tile it fired from once its hold runs out, with the tile it left as its spot.
- **The unit's height:** both lines of fire, from the spot when choosing a tile (0x6a5fb) and from the tile once there (0x69f48), start at 4/5 of the unit's current height (+0xce). OpenApoc changes stance over several frames, and lowers a unit back into its kneeling or prone stance when it arrives. Two loops came from that, found by the soak run below:
  - the sidestep was chosen while the unit was still kneeling down, so the standing line picked a tile from which the kneeling unit had none. It arrived, knelt, lost the line and ran back, again and again. A unit now doesn't choose a sidestep, or judge its line at the tile, while its stance is still changing;
  - standing up to walk gave it a line from the spot itself, so "stop as soon as there's a line" stopped it before it left. It knelt again, lost the line and stepped out again. It now stops only once it has left the spot.
  - `test_battle_ai`'s sidestep scenario checks that the agent doesn't step out while it's changing stance, and does once it has its stance.
- The original also sends a unit back from the tile when it's been hit (+0x286, 0x6a043) or is escaping a hazard (+0x28b, below), and +0x28b also stops a sidestep starting (0x69ddc). OpenApoc now does both, with its hit (`hitSet`, cleared 40 ticks after the routine first sees it) for +0x286.
- **Escaping fire and gas** (0x69420, the first thing 0x65d70 does for a unit):
  - **The hazard** (0x49e10) is read from the gas map for the kinds that harm the unit (0x49ec0: its body's damage modifier takes damage from the kind, and so does a piece of its armour, if it wears any): smoke counts its density / 12, alien and stun gas density / 3, and fire half its strength from the curve at 0x293050.
  - **Starting** (0x69580): a unit that isn't moving (+0xf8 and +0x102 clear) on a tile where that is above 2 picks one of the route nodes linked to its own (table at 0x136148, +0x2c0 the unit's node, +0x5c the number of links), starting at a random one and taking the first whose place is clear of every kind that harms it (else the first it could walk to). That place becomes where it was sent (+0xd2), +0x28b is set, and unless it's stepping out it runs there (+0x21e = 2), ending its hold, sidestep and duck.
  - **On the way** (0x69492): once the place it's moving to (+0x214) is clear, +0x28b is cleared. If it isn't, and the unit is standing where it was sent in a hazard above 2, it picks again. The other branch (0x47a10) wasn't read.
  - **OpenApoc** had nothing like it: units stood in fire and gas until their own AI moved them for some other reason.
  - **Now:** `UnitAIBehavior::escapeHazard` does the above at the start of each pass (`hazardLevel`, `findEscapeTile`, `escaping` for +0x28b). OpenApoc keeps no route nodes, so the nearest ring of tiles round the unit, up to 6 tiles out on its level, that has free tiles clear of every harmful hazard and reachable by heading straight for them stands in for the linked nodes, and one of them is picked at random. OpenApoc's fire doesn't follow the original's strength curve, so it always counts as above 2, as the curve does for all but a fire's first and last moments. A player's move order ends an escape. `test_battle_ai`'s "hazards" scenario sets fire under an agent and checks that it runs to a clear tile, stays there, and that the escape ends.
- **Soak run:** `test_battle_ai` with `SOAK=rt` or `SOAK=tb` plays a whole UFO battle with every unit on the map and only the AI in charge. It reports units that turn, change stance or step back and forth within 2 seconds, rounds fired by each side, and computer turns that don't end within 5 game minutes. Other settings: `SOAK_SECONDS` (game seconds, or rounds in turn-based play), `SOAK_BEHAVIOR` (the agents' behaviour setting), `SOAK_SEED`, `UFO_TYPE`, `SOAK_TRACE` (a unit id to trace) and `SOAK_NO_BEHAVIOR` (OpenApoc's own AI alone, for comparison).
  - Findings, assault ship, December 2026: after the two fixes above, agents fire 100 to 230 rounds in 90 to 120 seconds of real time; the agent stance changes left come in pairs with steps (standing up to walk, kneeling on arrival). Alien turns end in 47 to 163 game seconds. Runs with the same seed differ, so these are ranges, not exact counts.
  - **Few alien shots.** With or without the ported routine, the aliens fire few rounds (about 5 to 30 in 90 seconds of real time). The rounds are counted from the ammunition of the weapon in hand, as a brainsucker launcher throws its brainsucker as an item rather than a projectile. Most of it is the loadout: on this ship the anthropods and skeletoids carry a brainsucker launcher holding one pod and 0 to 2 spare pods, so 1 to 3 shots each, and the poppers are suicide bombers. The spitters are the only gunners. Three things in OpenApoc's own alien AI (`UnitAIVanilla`) were also found and fixed:
    - **A stance change it decided on was never made.** `AIMovement::inProgress` counted a stance change as under way while the unit's modes still differed from the ones asked for, which is before the change. `BattleUnit::executeAIMovement` returns early for a movement under way, so it never set the modes. A unit under fire chose "go prone" or "kneel" before attacking, got the same answer on every think, and never attacked: in some turn-based battles a skeletoid did this about 1,400 times in seven rounds while it saw 4 or 5 agents. It now counts as under way once the modes are set and the body is still getting into the stance. `test_battle_ai`'s "facing" scenario checks that a decision to go prone, and one to kneel, set the modes.
    - A weapon's score was its damage after armour, which is 0 for a brainsucker pod against armour. Firing at an enemy in reach then scored no better than nothing, and the unit would run off to get in range of a softer one or retreat. The damage counts as at least 1 now.
    - A unit running to get in range of a target kept going for a whole turn's worth of time (the decision's timer) even when it could attack an enemy it saw on the way. Running units can't aim. It now decides again when it sees an enemy it could attack from where it is.
    - In six real-time battles each, the last two changes made no difference that could be measured (20 pods fired against 19). They're kept as fixes to scoring and timing that can't hurt.
  - One soak run in about thirty didn't finish: the test process ran on for over half an hour of processor time. The same settings finished in 19 seconds when run again, so it hasn't been tracked down.

### Picking a target (TACP.EXE 0x67b60)

- **When:** for every unit after its sight is worked out (0x6cfa0 calls 0x72530, then 0x67b60), and again by the sidestep when the unit has no line of fire at its target from where it has stepped to (0x69c30). The target is kept at +0x258.
- **Candidates:** every other unit that is alive and conscious, hostile to the unit's side (0x21b30), seen by the unit's side (+0x25e), and within 150 half tiles of the unit (0x1f100). It must also be in the unit's own sight list (0x66bf0) or have a clear sight line from the unit's eyes to its eyes (0x68570). The eyes are 4/5 of the unit's current height up.
  - An alien unit (organisation 1) passes over a unit with a Brainsucker on its head (+0x2e, 0x67d06).
  - With a weapon whose payload explodes (below) of item type 45, the Entropy launcher in the extractor's numbering, only an alien unit picks a candidate, and only one whose battle unit type (+0x0) is 0, 14–20, 22–24 or 27, unless its +0x96 is 2 (0x6bee0). A unit that isn't alien picks no candidate with it (0x67d2a). Four other routines use the same filter (0x848d8, 0x8f448, 0x93432, 0xc14e5).
    - **The battle unit types** are the city agent type's last word (UFO2P.EXE table 0xf3ed0, 0x6a bytes a type, +0x68: the extractor's `AgentTypeData::image`), which the city game copies into `scenario/unit.dat` (0xad70e). TACP names their sprites from the table at 0x2a38f0, which agrees. By city agent type: X-COM Agent 0; X-COM scientists 27; gang leader 23, corporate boss 21, cult leader 17, politician 19, chief of police 15, corporate hood 20, police 14, gangster 22, cultist 16, building security 24, Android 25, Alien Grey 26; the 18 kinds of civilian 28–45; the aliens 1–13 in the city's order (Multiworm egg 1 … Micronoid 13). No city type has 18.
    - **+0x96** comes from the agent's +0xb3 (`unit.dat` +0x50, 0xad843). Agent creation (0x793a0) sets it to 2 for the Android type and to a random 0 or 1 (the gender) for the others. X-COM's androids keep the 2 (the hourly training skips them, 0x6c07b), so the filter passes over androids of any owner. Checked in the running original: X-COM's starting agents have 0 or 1.
    - **Now:** `UnitAIBehavior::pickTarget` skips every candidate with the Entropy launcher unless the unit is alien and the candidate is one `UnitAIBehavior::entropyTarget` takes: X-COM's human and hybrid agents and its scientists, police and their chief, cultists and their leader, politicians, corporate hoods, gangsters and their leader, and building security. `test_original_rules` checks the list. The other four callers belong to parts OpenApoc doesn't have.
- **The score:** d is the longest of the three distances between the eyes, in the original's units (24 a tile across, 40 a level up). The score is (2000 − d)² / 1000, then, rounded down after each step:
  - × 1.2 if the candidate's target is this unit;
  - × 1.3 for the last unit to hit this one (+0x288), × 1.2 for its remembered threat (+0x289);
    - +0x288 is set on every hit by a shot, to the projectile's firer, or none (0x5db55). Nothing clears it during the battle.
    - +0x289 is set when the hit count is reset every 40 ticks, to +0x288, if the unit has no target and no threat yet (0x65103). The sight routine also sets it whenever an enemy sees the unit and the unit's side sees that enemy (0x72a6d). It's cleared every 720 ticks (0x6518c).
  - × 1.3 for the current target, × 1.75 for the one the unit was ordered to attack (+0x21a);
  - × 0.05 when the weapon in hand fires something that explodes and firing at the candidate is unsafe for the unit's side. The hand is the right one if its weapon can be used, else the left (0x67bb3). The flag is the weapon table's blast word (0x2b1f18, +0x24 of the entry at 0x2b1ef4), and 0x613d0 is the same check the original makes before using an explosive (described under #340, "the AI throws explosives at its own units", in section 2), here at the candidate's tile;
  - × 1.75 for a candidate that is the target of one of the unit's group tasks, only for the computer's units (+0xe6d64). A unit has two task slots (+0x41a/+0x432, set by command 30 from 0x95780) and is the target of up to 20 tasks (+0x436, command 31 from 0x95800). The tasks come from the computer side's group AI (0x8e5b5–0xa1a56 call those routines; 0x95630 ends a task), which OpenApoc doesn't have, so this factor isn't ported.
  - The best score wins. The enemy the unit was ordered to attack scores 4042 at 20 tiles away, more than any other enemy can on distance alone (4000 right next to the unit).
- **Keeping the target:** with no candidate, the current target, if it's still up, is kept when the unit is stepping out, up or ducked and has a usable weapon. It's also kept when the unit holds its spot (+0x2a6 set, on the spot) and the target is in sight of its side within 25 half tiles, among other cases tied to the unidentified fields above.
- **Changing target** with a weapon of a certain type resets that hand's aiming time from the unit's accuracy (`(100 − accuracy) / 3`, halved or doubled by the fire mode), and the routine also sets the unit's auto-fire state (+0x479). Neither is ported.
- **Before:** OpenApoc's behaviour AI took the unit's focus if its side saw it, else the closest enemy the unit saw.
- **Now:** `UnitAIBehavior::pickTarget` does the above, with the score in `targetScore`. The last unit to hit this one is `UnitAIBehavior::hitBy`, set at the hit from the projectile's firer, and the remembered threat `threatUnit`: copied from `hitBy` at the 40-tick reset, set once a pass (rather than at each sighting) to the nearest enemy its side sees that sees it, and cleared every 720 ticks. An idle unit faces `threatUnit` as the last step of "Facing the threat", or where an unaimed hit came from. The weapon factor uses `UnitAIVanilla::blastUnsafe`, the explosives check, with OpenApoc's explosive damage types standing in for the blast word. The Entropy launcher filter is in too (see above). Left out: the group task factor, and the aiming and auto-fire changes. The sight line is OpenApoc's line of sight from the muzzle. The unit's focus counts as the target it was ordered to attack. A unit's attack order still sends it after its focus whatever its target, as before.
- **A difference from before** that shows in play: a unit behind full cover doesn't pick an enemy it can't see, even if its side sees it, unless it already had it as its target (the keep rules above).
- Checked by `testTargetScore` and the sidestep scenario of `test_battle_ai`, where the agent keeps the alien it had as its target while it holds its spot without a line to it, steps out, and fires.

### Firing accuracy (TACP.EXE 0x63c90)

- **The shot's dispersion** is the square root of the sum of the squares of these terms, in hundredths:
  - **The shooter's own dispersion** (unit byte +0x8e), multiplied by:
    - 1.4 if both hands are full and either item is bigger than 4 squares (0x63fb0);
    - 0.8 standing still, 0.95 moving slowly, 1.25 moving fast;
    - 0.8 kneeling, 0.6 prone, 1.15 flying;
    - 2 on auto, ½ on aimed.
  - **The ammunition's dispersion** (payload +6) / 2.
  - **Health lost** as a percentage of maximum health.
  - **Fatal wounds:** 150 for each one in the arm holding the weapon, or 100 for each one in total for units without limbs.
  - **200 if berserk.**
  - **2000 / (distance + 3)** if the target holds an active cloaking field (0x75fa0).
  - **1000 if a Brainsucker is on the shooter's head** (unit byte +0x2e, set when it latches on at 0x849fc).
- **OpenApoc's formula** (`AEquipment::getAccuracy`, with the cloak term in `Battle::accuracyAlgorithmBattle`) already matched most of this, with three differences:
  - The health term divided by current health instead of maximum health.
  - The 1.4 penalty needed the weapon itself to be big.
  - There was no Brainsucker term.
  - All three now follow the original.

### Armour and wounds (TACP.EXE 0x5f3b1–0x5f669, damage to a unit)

- **Shields** (0x5f2a9) come first. The shield's modifier for the damage type scales the hit.
  - If the shield has more points than that, it absorbs the hit.
  - Otherwise the shield is destroyed and the whole scaled hit goes on to the armour and the unit. The original sets the shield to 0 before subtracting it, so nothing is taken off.
  - **OpenApoc** stopped every hit at the shield, even one that broke it. It now lets the hit through when the shield breaks.
- **Armour kind:** byte +0x45 of the agent type record (`unknown8` in the extractor, now `armorKind`) says how the type is armoured.
  - 0: it wears armour items (X-COM agents, civilians).
  - 1: it has natural armour and limbs (several organisations' units, Anthropods, Skeletoids, Spitters, Megaspawn, Psimorphs).
  - 2: it has natural armour and no limbs (worms, eggs, Brainsuckers, Chrysalises, Poppers, the Queenspawn).
- **Worn armour:**
  - The hit is scaled by the armour's damage modifier.
  - The armour loses `3 × damage / armour value` points, and is destroyed if that is at least its value.
  - The armour value is taken off the damage, leaving 0 if the armour is at least as strong.
  - What goes through is scaled again by the unit's own damage modifier.
- **Natural armour** works the same way, scaled once by the unit's modifier, and also wears down. It's kept per unit and restored after the battle.
- **OpenApoc** took the armour value off without the second scaling. It wore worn armour down by `damage / 10 + 1`, and only when the hit went through. Natural armour never wore down. It now follows the original; worn and natural armour still ignore wear from smoke, fire and stun, as before.
- **Damage roll** (0x5f130): `power / 2 + rand(0..power)`, the same as OpenApoc's 50–150%.
- **Stun weapons** (damage type 5, 0x5fea0) take a path of their own.
  - A shield reduces the hit, after its modifier, by its points without losing any.
  - Worn armour reduces it, after the armour's modifier, by the armour type's full value, whatever wear it has.
  - Natural armour reduces it, after the unit's modifier, by its current value.
  - Nothing wears down. Every path then scales the remainder by the unit's own modifier, so natural armour's units are scaled twice.
  - Stun builds up to at most 255, so units with more health than that can't be knocked out.
  - **OpenApoc** ran stun hits through the normal shield and armour code: a shield absorbed the hit and lost points. Stun was capped at the weapon's power plus the unit's health. Stun now follows the original.
- **Explosions** (0x7d5de):
  - A unit in the blast takes the tile's blast value as explosive damage, on a random body part: one of five, or one of six for limbless units.
  - If the blast is over 8 and the unit survives, it also takes a stun hit of blast / 8 through the stun path (0x7d656).
  - **OpenApoc** took an eighth of the damage after armour and dealt it as stun instead of health. It now deals the full damage and adds the separate stun hit. Body parts are still chosen by the direction of the blast.
- **How far an explosion spreads** (queued at 0x58a50, spread by 0x7c600):
  - The explosion's kind is the payload's damage type (payload byte +0x20). 0 smoke, 1 alien gas, 2 incendiary, 3 stun gas, 4 high explosive, 5 stun and 6 psionic each have their own case in the jump table at 0x7c99c.
  - **Depletion floor:** if `10 × depletion < power`, depletion becomes `power / 10 + 1`. So no explosion reaches past ten tiles, whatever its payload says.
  - **Spread:** the original works in a 21 × 21 × 13 box around the blast. It casts a straight 3D line to every cell.
  - **Loss per step** (0x7c020, table at 0x293178): `depletion × factor / 16`, rounded down. The factor is 16 straight, 22 diagonal, 26 up or down, 30 up or down and straight, and 34 up or down and diagonal. Map parts in the way take off their own blocking value as well (0x79c40–0x79c70).
  - **Where it ends:** a cell is hit while any power is left. High explosive (0x7d156) damages every map part, unit and item in a cell with power above 0.
  - **Gas** (smoke 0x7ca96, stun gas 0x7cbc1, alien gas 0x7ccf1): a cell only fills with gas if the power there is over 24. Its density is that power, capped at 63.
  - **Before:**
    - OpenApoc used no floor.
    - It charged 1.5 × depletion for a diagonal or vertical step.
    - It only entered a tile with at least twice the depletion left, so every blast fell one tile short.
    - Gas filled every tile reached, at full power.
  - **Now:**
    - `BattleExplosion` applies the floor and the original's step factors.
    - It goes on while power is above 0.
    - A gas cloud fills only the tiles where the spreading power is over 24.
  - A blast of power 100 with a slow fade now reaches 9 tiles straight and 6 diagonally.
  - **Smoke from high explosive** (0x7d156 to 0x7d3ed):
    - For each map part in a cell, the original calls 0x62b80. That scales the power by the damage type's modifier for the part (`power × modifier / 100`, table at 0x2b1bb8). If the result reaches the part's constitution, and the part isn't indestructible (255), it breaks the part and returns 1.
    - Only then does the cell get smoke: 15 more density for each broken part, up to 63.
    - **Before:** OpenApoc filled every tile a blast touched with smoke, at the blast's power. So an HE round left a cloud as big as a smoke grenade's (#1216).
    - **Now:** smoke appears only where the blast breaks map parts, 15 for each, up to 63, added to smoke already there.
  - **Not changed:**
    - OpenApoc still spreads tile by tile instead of along lines from the centre. On open ground that costs the same as the original's lines.
    - Walls still block twice their blocking value; the original's blocking functions weren't checked.
    - Gas density keeps OpenApoc's own scale.
- **Gas map** (helpers at 0x79fe0–0x7a0a0, grid at 0x1d3738): the original keeps one byte per cell for all gas.
  - The top two bits are the kind: 0 smoke, 1 alien gas, 2 fire, 3 stun gas. For gas the low six bits are the density, 0 to 63.
    - Fire's low bits are instead an age (0x7a6b0 adds 1 each pass). Its strength is a 28-entry curve at 0x293050 that rises from 5 to 75 and falls back to 0, when the fire goes out. A fire cell burns map parts whose burn threshold its age has reached (0x627c0).
    - Earlier notes here called kind 2 alien gas. The sight costs, path costs and the unit routine below all show kind 2 is fire.
  - A cell holds one kind of gas at a time, and reading it as another kind gives 0. So high explosive's smoke replaces another gas in a cell where it breaks something.
  - **Spreading** (0x7a140): each step, a cell with gas picks one random direction from east, south, west, north and up (table at 0x2930a4; gas never sinks).
    - The neighbour must be in the map and hold no gas or the same kind.
    - The walls or floor between must block less than the cell's density (0x79cf0, 0x79c80).
    - The two cells then both get `(cell + neighbour) / 2`, rounded down. There is no other decay: gas thins only by that rounding and by spreading out.
    - A cell is redrawn when its density crosses an eighth.
  - **Timing** (0x7aad0, every tick): the routine works through `map rows / 72` rows a tick (0x79e37), so every cell takes one step every 72 ticks, 2 seconds.
  - **Before:**
    - OpenApoc's gas was a set of hazard objects that lived a random time from the hazard type (12–24 updates for smoke) at full strength.
    - Each update had a 10% chance to copy itself into a neighbour.
    - Smoke blocked vision by its remaining lifetime.
  - **Now:**
    - Gas from explosions and grenades (smoke, alien gas, stun gas, and high explosive's smoke) is density gas (`BattleHazard::densityGas`): its power is the original's 0–63 density.
    - Every hazard update (2 seconds, the original's 72 ticks) it takes the original's spreading step, and it disappears at 0.
    - Its sprite follows its density, thick gas showing as young.
  - **Sight** (0x750b4, 0x75aab): a line of sight adds 2 per step (3 diagonally) and ends at 1200. Each cell it crosses adds 8 per point of smoke and 4 per point of alien or stun gas; fire adds nothing.
    - That makes about 60 per tile over OpenApoc's 20-tile view, so a cell of smoke costs about density / 7.5 tiles of sight.
    - Smoke blocks vision by density / 6 tiles, and alien and stun gas by density / 12 (see "Sight" below for the scale). Before, stun gas and alien gas didn't block at all.
  - **Effect on units** (0x7b090): in real time every unit is checked once a second (every 36 ticks, 0x7ab69). It takes a dose from the gas in its tile, through the normal shield and armour rules:
    - smoke: stun of `density / 16 + 1`. If that would take stun to 255, half of it is done as damage instead;
    - alien gas: damage of `density + 16`;
    - stun gas: stun of `density + 32`;
    - alien and stun gas skip a dose that would take stun to 255;
    - fire: damage of `(curve + 19) / 20`, 1 to 4, and it sets the unit burning.
    - Being in gas also burns out a burning unit faster: its burning counter (+0x82) drops by 8 in smoke and 4 in alien or stun gas.
    - The body part is random for each dose, except that smoke is on the head of a unit with kind-0 armour (0x7b25d, 0x7b342). Burning is on a random part too (0x7afce). An earlier version of these notes had all gas on the head for kind 0. `applyGasToUnit` now follows this.
  - **OpenApoc before** hit a unit with the gas's full density as a normal, rolled hit every other update (4 seconds). Now density gas gives the original's doses, two per 2-second update, as exact amounts (`DamageSource::Gas`).
  - **Not changed:**
    - Fire cells, and smoke rising from fire, keep OpenApoc's model (see "Burning units" below for what has changed).
  - **Turn-based** (0xbae4e, 0xb95c2–0xb9709): there is no clock, so a unit takes its doses as it spends time units. An action costing T of its M time units gives `(T × 400 / M) / 16` doses, rounded down with no carry-over. At the end of its side's turn a unit takes the same for its unused TU. A whole turn is 25 doses, as many as 25 seconds of real time. Each dose is a burning step and a gas dose (0x7b090). They stop once the unit is down, and then the action fails (0xbae90).
    - **OpenApoc before** dosed units in gas only when the gas's owner ended its turn, 8 doses, and burned units 4 steps a turn.
    - **Now:** `BattleUnit::applyGasDoses` runs from `spendTU`, `spendRemainingTU` and the end of the side's turn. Gas hazards no longer dose units in turn-based play, and burning only ticks with time in real time.
- **Burning units** (unit byte +0x82):
  - **Catching fire:** an incendiary blast stronger than 24 in a unit's tile sets it burning at that strength and deals `(strength + 19) / 20` at once (0x7d0c5–0x7d0f4). Standing in a fire cell deals `(curve + 19) / 20` a second, and if that hurts the unit it burns at the curve's value when that's more than it already has (0x7b1a3–0x7b21b).
  - **Burning** (0x7b0e7): once a second a burning unit takes `(strength + 19) / 20` damage through shields and armour, and the strength drops by 4. A blast of 100 burns for 25 seconds, from 5 damage a second down to 1. Smoke takes another 8 a second off it, alien and stun gas 4.
  - **OpenApoc before:**
    - a burning unit took 5–10 damage a second for 5 turns (20 seconds), scaled by its fire modifier;
    - an incendiary hit dealt 0 or 5–10;
    - any incendiary hit that did damage set it alight.
  - **Now:** burning follows the original's strength (`BattleUnit::burningStrength`, which also sizes the flames sprite), and incendiary hits deal `(strength + 19) / 20` and set the unit alight above 24. Gas smothers burning units.
  - **Not changed:** OpenApoc's fire cells don't follow the original's curve. A unit hurt by one catches fire at OpenApoc's 40% chance, at strength 75, the curve's peak. Fire cells still do OpenApoc's 1–12 damage. A burning unit in the original also lights its own tile (0x7a3a0), which isn't done.
- **Body parts:** the original numbers them 0 legs, 1 body, 2 left arm, 3 right arm, 4 head. These are OpenApoc's own `AGENT_ARMOR_BODY_PART_*` values for armour items, and smoke hits part 4 on a kind-0 unit.
  - The agent type's natural armour is stored in that order (0x1fefe copies it slot by slot into the battle unit).
  - OpenApoc's extractor read it as head, body, right arm, left arm, legs, which swapped the legs and head and the two arms. It now reads it in the right order.
- **The part a shot hits** (0x631e0, `BattleUnit::determineBodyPartHit`): from where on the unit the hit is, not the way the shot was going.
  - Standing, below half its height is the legs and above four fifths the head. Kneeling, two fifths and three quarters. Between them, the side it is on decides: the front or back is the body, its right the right arm, its left the left arm.
  - Lying down: from behind the legs, from a side the body, from the front the head one time in three and otherwise either arm.
  - Kinds 2 and up have a slot for each side, one for the top and one for underneath.
  - **Before:** OpenApoc took the top quarter as the head and the bottom quarter as the legs, for every stance and kind.
  - **Checked** against the original's code on 4000 random hits (`tools/re/hitside_golden.py`, `test_hit_side`). Heights are whole voxels, rounded down.
  - For kinds 2 and up a hit on the top or bottom layer counts as that slot only if the next voxel out along both axes is solid (0x6342d); at the rim it is the side (`TileObject::isHitInsideRim`).
- **Falls** (0x85692): a fall of up to a level (40, plus 1) does nothing. Beyond it a unit takes `max(1, (fallen - 40) / 2)`, not rolled, on the body. Brainsuckers land unharmed (0x85656). OpenApoc had no fall damage.
- **Falling scenery on a unit** (0x845ff): `speed × 4 × size × rand(80..120) / 100`, on the body, or the head of a prone unit. The speed is `sqrt(0.242 × fallen)`, at least 1. OpenApoc did a flat 50.
- **Hits to a leg or an arm** (0x5f5f7, parts 0, 2 and 3): for kinds 0 and 1, the damage is capped at a third of the unit's maximum health. OpenApoc had no cap and now does.
- **Fatal wounds** (0x5f5a8):
  - A hit over an eighth of the unit's maximum health causes a wound if `rand(0..100) < 100 × damage / maximum health`.
  - The roll uses the damage before the leg and arm cap.
  - Wounds are counted per body part (unit bytes +0x52 to +0x56), at most 5 each.
  - OpenApoc used the same rule with `rand(0..99)`, and now uses 0..100.
- **Bleeding** (0x22210): every 100 ticks, a unit loses 1 HP for each fatal wound it has, and dies if that's all its health.
  - In real time, units take turns on that cycle (0x6583c).
  - In turn-based play, the original runs 400 ticks of game time after each round (0xb6f80), so a wounded unit bleeds 4 times a turn.
  - **Before:** OpenApoc bled once every 4 seconds (144 of the original's ticks) and once a turn in turn-based play.
  - **Now:** every 100 ticks, and 4 times a turn (`TICKS_PER_WOUND_EFFECT`, `TICKS_OF_WOUNDS_PER_TURN`).
- **Medikit in real time** (0xa3828):
  - Each hand holding a medikit treats a body part. Every 150 ticks it closes one wound there and heals 5 HP, up to the unit's maximum health.
  - The timer is separate from bleeding.
  - **Before:** OpenApoc healed on the bleeding cycle, with 6 HP to cancel that tick's bleeding, and the turn-based medikit could heal past maximum health.
  - **Now:** it has its own 150-tick timer and heals 5 HP up to the maximum.
- **Medikit in turn-based play** (0x40068): costs `max TU × 150 / 400` (37.5%), as in OpenApoc, and closes one wound. It heals no health. OpenApoc also healed 5 HP, with no cap, and now doesn't.
  - **Two medikits:** each hand has its own target body part and timer (unit bytes +0x480 to +0x486), so with a medikit in each hand the original treats two body parts at once in real time. OpenApoc treated one. Now, ordering a second body part while one is being treated, with a medikit in each hand, treats both, each on its own 150-tick timer. With one medikit, the new order replaces the old one, as before.

### Improvement after a battle (TACP.EXE 0xb2510)

Each surviving X-COM unit improves when the battle ends, before promotions:

| Stat | Original | OpenApoc before |
|---|---|---|
| Accuracy | Dispersion above 4 falls by `hits / 4` %, with hits capped at 40 (unit word +0x8c) | Same |
| Stamina | Rises by stamina spent (+0x6a) / maximum stamina, to at most 200 | Same |
| Speed | Half the stamina gain (at most 5) goes to unit byte +0x5a, the current TU. The base TU is +0x58, and only that is saved back to the agent (0x156a0), so speed never improves | The full stamina gain, at most 5 |
| Reactions | Rises by reaction hits (+0x6e) / reactions, at most 5, to at most 100 | Same |
| Health | Rises by kill score (+0x42) / 15, at most 2, to at most 100 | Same |
| Bravery | Rises by 10 if kill score / (bravery / 10) is over 5. A unit with no bravery never gains any | Rose by 10 if `kill score × 2 > bravery`, and always from 0 |

OpenApoc now matches the original's speed and bravery rules (`BattleUnit::processExperience`).

### Promotions (TACP.EXE 0xb26f0)

- **Order:** going from the best combat rating down to 5, units with that rating are promoted if their rank allows, at most 7 a battle. The debriefing screen shows 7 rows.
- **Rookie:** needs a rating of at least 9.
- **Squaddie:** `squaddies / (squad leaders + 1) + rookies > 4`.
- **Squad leader:** `squad leaders / (sergeants + 1) > 3`.
- **Sergeant:** `sergeants / (captains + 1) > 2`.
- **Captain:** `captains / (colonels + 1) > 2`.
- **Colonel:** only if there's no commander and more than one colonel.
- **Counts:** they come from the whole roster (TACP lowers them when a soldier dies). Each promotion adds one to the new rank's count but leaves the old rank's alone.
- **Extra effect:** a promotion also adds 2 to unit field 0x44, which is the unit's score (0x109f14 is unit base 0x109ed0 + 0x44). The agent keeps it in field 0x38, which starts at the type's score (10 for every X-COM type). So a soldier is worth `10 + 2 × promotions` when killed, lost or left behind, and losing a commander costs far more than losing a rookie. OpenApoc used the flat type score; it now adds 2 per rank above rookie.
- **OpenApoc now matches.** Before, it allowed 5 promotions with no minimum rating, used `(rookies + squaddies) / (squad leaders + 1) > 4` and `> 2` for squad leaders, and never updated the counts.

### Research (0xab720, hourly)

- Each hour, every agent assigned to a lab and at its base adds their skill to the topic's progress.
- The topic completes when progress reaches its skill-hours cost (topic table at 0xdd7f0).
- There's no over-capacity penalty. OpenApoc already matches this.

### End of the game (0x60bd0, 0x60c50, 0x60c80)

- **Victory** (0x60c50, called at 0xb4ae0) comes from winning the raid on the alien building whose function is 9. In `ALBUILD.BLD` that is building 9, the only one with function 9, and OpenApoc already marks exactly that building as the victory one.
- **The ending can be completed** (`test_campaign_end`, run by hand): recovering two kinds of UFO lets X-COM research and build the Bio-Transport; a visit to the alien dimension opens its research; then each of the ten alien buildings is researched, raided and its objective destroyed in turn, and the tenth wins the game. The test takes the defenders off the map, so it says nothing about how hard the fights are, or about labs, money or the flight there.
- **Alien reinforcements (TACP.EXE 0x24640, UFO2P.EXE 0xb50a0).** Only on alien dimension raids.
  - The intervals match: 40, 35, 12, 30, 20, 10, 18, 20, 10 and 5 seconds for the ten buildings in order.
  - The original brings **one** unit each time. It goes to one pad (a square of ground parts 208 to 211, all intact), on the first of its four tiles that's free. It's an Anthropod, Skeletoid, Spitter or Popper, of a kind that has already been in this battle. A battle holds 60 units, and only a dead alien's place is reused.
  - In turn-based mode the timer moves 400 of its ticks (about 11 seconds) each round.
  - **Fixed:** OpenApoc brought four at once on any spawn tile, never a Popper, up to 36 living aliens, and moved the timer 4 seconds a turn.
  - Still different: the original looks for a pad from a random point on the map, so its choice isn't quite even between pads.
- **Defeat by debt:** at the end of the weekly finances (0x94f5d), X-COM loses if its balance is below −5000. The message reads "Due to bad debts…".
- **Defeat by losing every base:** when a base is destroyed (0xb3e44), X-COM loses if it has no base left.
- **End screens:** the titles are "THE ALIENS ARE DEFEATED" and "X-COM IS DEFEATED". Both screens add "Final Score> " and the total score.
- **OpenApoc now matches** the debt defeat, the titles and the final score. Before, it had no bankruptcy defeat and showed no score.

### Weekly funding (0x946b0, from 0x94cd3)

- **Payment:** X-COM is paid the income set the week before, at the start of the weekly routine.
- **Rating bands:** the Senate then sets next week's income from this week's rating (the sum of the week's score entries). The most extreme band passed counts:

  | Rating | Change to income |
  | --- | --- |
  | above 12800 | +1/4 |
  | above 6400 | +1/5 |
  | above 3200 | +1/8 |
  | above 1600 | +1/12 |
  | above 800 | +1/16 |
  | above 400 | +1/20 |
  | below 0 | −1/15 |
  | below −400 | −1/10 |
  | below −800 | −1/5 |
  | below −1600 | −1/4 |

- **Cap:** the new income is at most half the government's balance. It is 0 if that half, or the new income, is 0 or less.
- **Who pays:** the government pays the new income at once.
- **Funding stops for good** if the government's relation to X-COM is below −50 (total hostility) or the total score is below −2400. The report for that week still shows, with the Senate's reason.
- **OpenApoc now matches.** Before:
  - it kept the last matching band, which with its table order was always the mildest (a rating of −2000 cut funding by 1/15 instead of 1/4, and 10000 raised it by 1/20 instead of 1/5);
  - it capped the payment rather than the new income;
  - it never showed the report of the week funding stopped.

### Alien infiltration and takeover (0x6fd20 hourly, 0x6fe10 every 5 minutes)

- **Infiltration, each hour:** for each organisation, sum over its buildings of (aliens of each type × that type's infiltration speed) × building function speed × organisation speed.
  - Divide that sum by `42 − difficulty` (difficulty 0–4, the global at 0xe0c9c) and add it.
  - Take off 1 on odd hours.
  - Keep it between 0 and 200. An organisation already taken over stays at 200.
- **Takeover:** every 5 minutes the game checks one slot of 2 to 61. Only 2 to 26 are organisations, so each one is checked every 300 minutes.
  - It is taken over if `rand(0..100) < infiltration − 100`, so not at all at 100 or less.
  - It then turns −100 with X-COM and +100 with the aliens, and +90 with every other organisation already taken over.
- **OpenApoc now matches.** Before:
  - it divided by 41 and also subtracted the difficulty every hour;
  - it checked every 125 minutes with a chance of infiltration/200, so 50% at 100.

### Spotting aliens in buildings (0x6f9b0, every 5 minutes)

- **Timing:** 5 buildings are checked every 5 minutes, so each building is checked once every (number of buildings) minutes. The city maps have 68, 78, 84, 96 and 109 buildings, one map per difficulty. A building where aliens were just spotted is skipped for 360 minutes.
- **Alien type:** one of the alien types present is picked to be the one spotted. Each type is as likely as the others: `rand(0..100) < 100 / types so far`.
- **Detection value:** the sum of (aliens × the type's detection weight), × (building function weight − 2 × difficulty) / 100.
- **Halving:**
  - halved once if the owner is allied with the aliens (relation ≥ 75), or else hostile to X-COM (relation ≤ −50);
  - halved again if the owner has been taken over.
- **Spotted** if `rand(0..100) < value − 10`.
- **First day:** in week 1, on weekday 1 before 16:00, the value is multiplied by 100. OpenApoc instead forces the first detection.
- **OpenApoc now matches** the type pick, the single halving, the roll range and the periods. Before:
  - a type of n aliens was a candidate only with odds `100 / (n + 1)`, so one alien gave 50%;
  - an owner that was both allied with the aliens and hostile to X-COM was halved twice;
  - the periods were rounded to 70, 80, 85, 95 and 110 minutes.

### Alien fleet growth (0x6edd0, weekly)

- **Weekly growth:** each week, for the 10 UFO types, the number available goes up by `growth[min(week − 1, 15)][type]`. The table is at 0xf3980, 16 rows of 10.
- **Cap:** each type is capped by its maximum at 0xf396c: 15 probes, 15 scouts, 6 each of the middle six types, 4 battleships and 2 motherships.
- **Type order:** probe, scout, transporter, fast attack ship, destroyer, assault ship, bomber, escort, battleship, mothership.
- **Launching a UFO mission** (0x6d14b) needs enough of each type and subtracts them.
- **OpenApoc's `ufo_growth_lists.xml` matches the table row for row** (`UFO_GROWTH_n` is row n − 1, and `UFO_GROWTH_DEFAULT` is row 15) and the caps. Not changed.
- **The first week, not a difference:** the game reset (0x14a30, which ends in 0x6cdd0) zeroes the counts and sets the week counter (0xe0e7c) to 1. The new-game routine (0xba360, from the new-game menu at 0xba2cc and 0xba32b) then sets the clock to Tuesday 7 March 2084 at 12:00, sets the week counter to 1 again and runs the growth once (0xba4a7). That growth uses row 0, so a new game starts with 9 probes and 9 scouts.
  - **Later weeks:** the week rolls over when the day-of-week counter (0xd4d64, 1 at the start) wraps from 6 to 0, which is on Mondays. Both weekly paths add 1 to the week counter before growing (0x11c14 → 0x4ab24, 0x4acc9 → 0x4ace7). So Monday 13 March uses row 1, and week 16 onwards uses row 15.
  - **OpenApoc does the same:** `GameState::startGame` runs `updateEndOfWeek` at midday on 7 March 2084 with `getWeek()` = 1 (`UFO_GROWTH_1`, row 0), and each Monday after that uses `UFO_GROWTH_<week>`, with `UFO_GROWTH_DEFAULT` from week 16. Its first UFO launch also comes 10 to 12 hours in, as the original's timer (0x6cf95: 36000 seconds plus `random(7200)`).
  - 0xba4c0, the other caller of the growth, is a debug screen that runs it for weeks 1 to 16 and shows the counts.

### City combat (0x59b70 weapons, 0x59e20 firing at a craft, 0x5bda0 accuracy)

- **Each update** (0x59b70), a craft goes through its 3 weapon slots. A slot fires if it has ammunition (or needs none), its counter (+0x120) is 0 and it isn't damaged. A point defence weapon fires only at its missile (0x5b2c0). Others fire at the craft's building target or its craft target; with both, it's 50/50 (`random(100) < 50`, 0 to 100 inclusive). Weapon 14 never fires at buildings.
- **Firing at a craft** (0x59e20):
  - Distance is the largest of the x, y and z gaps, from the middle of each craft's height. The weapon fires only when that is under its range.
  - It aims where the target will be after distance / projectile speed: along its road path for a ground vehicle, along its facing and climb for a flyer.
  - Line of fire (0x538b0): if blocked, the slot waits 3 updates.
  - Firing arc (0x5b900, also used for buildings, missiles and the path at 0x5afcc): the alien side ignores arcs. For others, the angle from the craft's facing in 16ths of a turn must be within arc 1, and the climb class (4 is level) within arc 2. If not, the slot waits 5 updates. This applies to guided weapons too.
  - After a shot the slot waits `delay / 2 + random(delay)` updates (0x5a321) and uses one round. The target remembers who shot at it.
  - The counter drops once per city update (0x57790), 2/36 of a second; see "Game speed".
- **Spread** (0x5bda0), the weapon's inaccuracy (weapon table +6):
  - × 75% if the craft is stopped, × 85% below 3/5 of its top speed, × 115% above 2/3 of it.
  - × 7 if the target is cloaked.
  - Targeting modules (0x5bcb0): each general item with an accuracy value counts `100 − value` (10% to 50%). The best counts in full, the second half, the third a third, and so on, each rounded down. The game stores 100 minus the total, and the vehicle screen shows the total as Accuracy (0x7665b).
  - Then, if that stored value isn't 0, the spread × (100 − stored) / 100, which is × Accuracy %. **This is backwards:** a craft with no module never misses, and more modules mean more spread. UFOpaedia's note that craft with many stacked modules "fire wild shots" at a cloaked Escort fits this.
- **Scatter** (0x5bed0): the aim point moves by a Gaussian amount, distance × spread / 1000, across the line of fire, a third of it vertically. OpenApoc's `City::accuracyAlgorithmCity` already did this.
- **Before:**
  - OpenApoc's spread was the inaccuracy minus the module total, with its own cloak rule and no speed factors.
  - Modules stacked by halves (1, 1/2, 1/4).
  - The reload was always the full delay.
  - A guided weapon outside its arc fired straight ahead.
  - Every failed check tried again the next tick.
- **Now:**
  - `Vehicle::getShotSpread` applies the speed factors and the cloak.
  - Modules stack by 1/N and cap at 100%. By default, they scale the spread by (100 − Accuracy)%, so they help as the Ufopaedia says. The option `TargetingModulesNarrowSpread` (City tab, on by default, off in vanilla mode) switches to the original's backwards rule.
  - The reload is randomised as above.
  - No weapon fires outside its arc.
  - At a craft, a slot waits 5 updates after an arc failure and 3 after a blocked line.
- **Choosing a craft target** (0x58930):
  - An X-COM craft with an attack order keeps its target while it is alive and hostile, or always in the standard or aggressive mode.
  - Otherwise, a craft whose attack mode auto-acquires (profile table 0x12d8be, byte 0; 0x94 bytes a mode) looks at every hostile craft (relation ≤ −50, 0x92270) within `2 × range` by 0x5cdc0's distance, `2 × max + min` of the tile gaps. Ranges: evasive 5 (never fires, no search), defensive 8, standard 15 (the default for new craft, 0x5d7d8), aggressive 40; UFOs use mode 6, 15.
  - Each candidate scores minus its distance (the largest gap, 32 units a tile across, 16 a level), plus 200 if it is targeting this craft, plus 10 × (damage − this craft's missile jamming) for each of its weapons. The highest wins.
  - A mode that doesn't auto-acquire only hits back at the craft that last shot it (+0x134), within range.
  - **Other checks on a candidate** (0x58ab0–0x58b7a): it isn't in a building (+0x10a) and is in the loaded city; its health (+0x12e) is at least its type's crash health (0x128618 in the vehicle table: 15, 35, 150, 150, 200, 200, 100, 80, 300, 350 for the ten UFO types, 0 for the rest), so a crashing UFO is never picked; a crashed craft (crash countdown +0x271, set to 50 + random(75) at 0x39e96) only by an owner hostile to X-COM. OpenApoc's `crash_health` is the same value, and its `crashed` exclusion comes to the same for UFOs; its other craft don't crash.
  - **Taxis carrying agents** (0x5c880): an owner that isn't hostile to X-COM doesn't pick a craft of organisation 9 (Transtellar) carrying an X-COM agent (an agent record at 0x144918 with +0x7d = 3, in a vehicle, and +0x7e this one). **Now:** `findBestTarget` passes over such a craft (Transtellar is the organisation with `providesTransportationServices`). `test_original_rules` checks it with a police hovercar and an air taxi.
- **Pursuit** (0x58eb0): a craft with a target flies after it when its attack mode's entry says so (0x12d905) and the mode's table lists the target's type (0x12d906, by vehicle type), unless the craft isn't X-COM's and the target is unarmed (0x602a0). It flies to a point within 2 tiles of the target (0x5922a).
  - **The tables** (checked in the running original with the DOSBox-X debugger, read when 0x590ac runs: they match the exe file). Each mode's profile is 0x94 bytes from 0x12d8be. The chase byte (+0x47) is set only for mode 6, the UFOs'. The type bytes (+0x48, 34 vehicle types) list every type for modes 2, 3 and 6 and none for the others, so in practice only UFOs chase on their own. X-COM craft chase only when ordered (+0xcf = 1, or the group order at 0xd4e28 = 9).
  - **Order of checks:** a damaged craft heading home (+0x16a) and one following the craft it escorts (+0x16c, 0x591d3) do that instead of chasing. The target is picked again every update, so a chase ends when the pick changes or goes, and the craft carries on with what it was doing.
  - **Now:** `Vehicle::updateUfoChase`. A flying UFO whose pick (`fireTarget`) is armed (`Vehicle::isArmed`: a weapon, or the Overspawn) gets an AttackVehicle mission on it, in front of patrolling, going to a place or building, attacking a building or leaving through a portal. The mission is cancelled when the pick changes or isn't armed. UFOs re-pick every update even while chasing. OpenApoc's own Patrol rule (attack the closest enemy in firing range) no longer applies to UFOs. Ground craft and the other modes don't chase their picks; they fire and turn to face them, as before. `test_original_rules` checks it.
  - **Where it flies** (0x59287): to the target's column. Over it already, to a random spot up to 2 tiles off each way. It stays at its own cruising level, or the nearest one with room for it (0x3c370: looking down from it, then up), and doesn't go to the target's. After a ground vehicle it goes one level over it.
    - Nothing in the routine stops it at a distance. What keeps it off is the steering round enemies (below) and its speed.
    - **Before:** OpenApoc stopped at a part of the firing range that depended on the attack mode, turned to the target with a made-up chance of 33%, and sidestepped at random.
    - **Now:** `Vehicle::getChaseGoal`, for every flying craft with an AttackVehicle mission. `test_city_dimension_gate` checks the goals.
    - The effect, in the test's one-minute dogfight with a UFO (mean gap in tiles, before and now): defensive 7.3 and 5.7, standard 5.9 and 5.0, aggressive 4.7 and 4.0. A defensive craft goes back and forth: it turns away, no weapon bears on the target, so it turns in again (0x3de60), and each about-turn slows it to 4 by the turning table. Both rules are the original's, but the result hasn't been compared in the running games.
    - Simplified: a UFO keeps the level of its last goal in the original; here it goes to its cruising level.
  - **Following a craft** (0x5922a): a new spot all the time, up to 2 tiles from the leader each way and a level up or down. OpenApoc used 4 tiles, and hovered once there unless an enemy was near.
- **Steering round enemies** (0x38e10, called before each step is planned at 0x3d5b4 and 0x4016a): `steerFromThreats` in `vehicle.cpp`.
  - The original has no dodging of shots. A craft with armed enemies about makes for one of 8 points round it, 4 or 5 tiles off, instead of its goal, and picks again after each step.
  - **Who counts:** hostile armed craft within `2 × keep + 4` by 0x5cdc0's distance (`2 × max + min`), where keep is the mode's distance (12, 8, 4; UFOs 5). One that has arrived and has no order (+0x107) counts only if this craft was fired on. An evasive craft minds only its own target, within keep + 2 (22).
  - **The score of a point:** the distance of each of those from it, minus its distance from the goal, minus 2 for each eighth of a turn needed. For the craft under attack, distance beyond `2 × keep + 4` counts for nothing more, and each step short of it costs 4.
  - **Not** for a craft below its crash health, an X-COM craft without an order to attack, or (UFOs aside) one with a target that none of its loaded weapons bears on: that one goes straight on, which turns it round (0x3de60).
  - **Before:** OpenApoc looked at shots coming in and dodged them with a made-up chance of 10, 50, 80 or 100% by attack mode. That is gone.
  - Simplified: a point whose first step is blocked is passed over, where the original's path search decides; the step climbs or sinks towards the goal's level. Not compared side by side in the running games.
  - A UFO that lost over a tenth of its health since its last update also counts enemies out to 30 by the same distance.
  - **Checked** against the original's code on 3000 random skies (`tools/re/steer_golden.py`, `test_steer`; the rule is in `game/state/city/steer.h`).
- **Damage to a craft** (0x57a80, side from 0x5ba00):
  - The damage is rolled from half to one and a half times the weapon's.
  - **Shield:** a hit it can hold is taken off it. One that breaks it does its full damage to the craft, as the shield is set to 0 before it is subtracted (0x57b0f). OpenApoc took the shield's last points off first.
  - **Side:** by where on the craft the hit is, not the way the shot was going. The top and bottom voxel layers are the top and the bottom. Checked on 2000 random hits (`test_hit_side`). At the rim, they count as the side (0x5baf9), as for units.
  - **Armour values:** the six in the vehicle table are front, rear, right, left, top, bottom. OpenApoc's extractor read them as rear, top, right, left, bottom, front, so a ground tank's thick front (17) was on its rear. Fixed in `tools/extractors/common/vehicle.h`; the `common_gamestate` extraction must be re-run.
  - **Crash:** below the crash health, not at it.
- **Teleporting out of trouble** (0x58890, 0x3c620): a craft with a working teleporter that lost over 15% of the health it has left since its last update, and isn't crashing, jumps by itself. It gets up to 10 tries at a clear tile within 25 tiles across, on levels 1 to 9, and carries on with its orders from there. This goes for every owner. OpenApoc never did it; now `Vehicle::jumpAway`.
- **Aim-ahead** (0x59e20): `t = distance / projectile speed` updates, rounded down. A flyer's aim point moves on by its facing step (table 0xd7580) × t × speed / 4 across and its climb × t × speed / 8 up; a ground vehicle's along the road segment it is on. With t = 0 there's no lead.
- **Now:**
  - `Vehicle::findBestTarget` picks the target this way, for craft with no attack order. Each update the craft fires every ready slot (`attackTargetWithAll`), not only the first.
  - At a craft, range is the largest gap (`Vehicle::weaponDistance`), and a weapon fires only under its range. `Vehicle::leadTarget` moves the aim point by the target's current velocity over the original's t updates. Before, OpenApoc used the straight-line distance and solved for the exact intercept.
  - An X-COM craft in the evasive or defensive mode stops firing at an ordered target that isn't hostile and picks its own (`Vehicle::keepsOrderedTarget`).
  - The firing arc is checked against the led point, as in the original, and a blocked line of fire no longer falls back to aiming at the target itself.
- **Firing at a building** (0x5a5a0, once per weapon slot):
  - The aim tile: from a random column of the building (x and y each up to one short of its far edge) onwards, scanning x then y, the lowest part on levels 1 to 9. With none, the highest part anywhere, scanning from the building's corner. The shot aims at that tile.
  - Range is the largest gap, as at a craft, with no lead. A line of fire whose hit point is outside the building's bounds waits 2 updates; an arc failure waits 5. Spread and reload are as at a craft, never cloaked.
  - **Before:** OpenApoc fired one weapon at the building part nearest a point 4 tiles ahead of the craft, with the straight-line range, and any scenery in the way blocked the shot, even the building's own.
  - **Now:** `Vehicle::buildingAimTile` and `Vehicle::attackBuilding` follow the original for every ready slot. `test_point_defence`'s building case: a Hawk with a Lancer fires 19 shots in 20 seconds, all aimed at the building, which loses a part.
- **Firing at a missile** (0x5b2c0): the same as at a craft. Largest-gap range, lead by distance / speed updates along its movement, a blocked line waits 3 updates and an arc failure waits 5. So the original does check the arc when firing; it only skips it when choosing the missile. OpenApoc now does the same, except that it still skips missiles outside the arc when choosing.
- **Not changed:**
  - A missile is led along its velocity; the original works out its next path step.
  - The lead uses the target's velocity, which for a ground vehicle points along its current path, rather than the road segment table.
  - When the ordered target is out of range, OpenApoc's craft still fire at others meanwhile, and other organisations' craft keep their orders.
  - Not checked in the running game.

### UFO launches and the mass attack (0x6d3f0 timer, 0x6d000 choice, 0x709d0 mass attack)

- **Timer:** while X-COM are in the city, a countdown runs to the next UFO mission. At a new game it is 10 hours plus up to 2 (0x6cfb6); after each launch it is 24 hours, plus up to 2820 minutes, plus up to 3600 seconds, so 24 to 72 hours (0x6d439). OpenApoc's first launch matched; the later delay was 24 to 96 hours and now follows the original.
- **Choice:** the week's row of the table at 0xf3ac0 gives a mission kind: infiltration (missions 0–19), subversion (20–29), attack (30–39) or overspawn (40–44). The first mission from the kind's start that the alien fleet can man is launched. The 45 missions are at 0xdc758, 42 bytes each; OpenApoc's `ufo_incursions.xml` holds the same list, with priority n for mission n − 1.
- **Mass attack trigger:** winning a battle at the Control Chamber (alien building function 7) sets a flag (battle result handling at 0xb4095). The next launch then counts up to 20 UFOs, taking one of each type in turn from the scout to the mothership, as far as the fleet has them; probes never go. With fewer than 10 the flag is cleared and a normal mission goes instead. Otherwise the UFOs go one after another, each with a building attack mission (byte 2 at 0x6daa0, against no set target).
- **Now in OpenApoc:** `GameState::alienMassAttack` is set in the RaidAliens result, and `GameState::invasion` sends the UFOs from `pickMassAttack` on attack missions. They all arrive at once rather than one per update.
- **Overspawn (now ported):** an overspawn UFO (mission kind 5 at 0x6daa0) flies to open ground found by a spiral search from a random point (0x70f00; 0x711a0 accepts a tile with no building on it). When it lands (0x3b217), 0x70d50 creates a new vehicle of type 33 there, the Overspawn, and gives it a building attack mission (kind 4, target from 0x70ad0). The UFO then leaves.
  - **Its data.** UFO2P.EXE's vehicle table (0x189C8C, 126 bytes an entry) has a 34th entry, number 33, that OpenApoc's extractor didn't read (`NUM_VEHICLES` is 33): owner aliens, movement type 2 (no other vehicle uses it), 1×1×3 tiles, top speed 4, constitution 1800, armour 17 all round, weight 24000, aggressiveness 800, score 400, no equipment, loftemps 120 for a body 44 voxels high, a 168×144 image with its anchor at (88, 104), and a blank name.
  - **Its graphics.** `UFODATA/OVER-A` (body), `OVER-B` (lower body) and `OVER-S` (shadow) hold the parts; `OVER-.UF` lists 188 frames of three parts each, drawn shadow, lower body, body. `OVER-.AD` picks one of the 28 animations in `OVER-.UA` for each of 6 states and 8 facings (0 north, clockwise). States 1 to 5 have only the four straight facings; state 0 has all eight (8 frames each). The loader is 0x41110.
  - **How it's drawn** (0x411d0, called for it from the city's object drawing at 0x31e0a): the state is +0xf6 and the frame +0xf4. State 0 with the craft moving (speed +0x6e not 0) becomes 3, walking (10 frames); a diagonal facing (+0x68 odd) always becomes 0, so a diagonal walk or bite shows the standing animation; state 3 facing south on frame 0 draws frame 1, because the south walk's first frame shows it lying down. A frame past the animation's last draws the last. The shadow (`OVER-S`, a different PCK format) is drawn first, then the parts in the frame's draw order, each at its `.UF` offset from the screen point (x − y − 88, (x + y) / 2 − 104 − z), with x, y and z the craft's position in voxels (0x30fc3), its feet: 0x70d50 puts it at tile × 32 + 16 across and level × 16 up. State 1, 2 and 4 aren't used in the city.
  - **Its frames** (0x3102d): walking, the frame is the step's progress (+0x64, 0 to 0x180 a tile step, which 0x41ce0 also uses to follow the ground's height) / 39, a 10-frame cycle a tile. Eating, 0x39ab0 moves the frame on by half the speed setting each frame (every other frame at speed 1), one frame every 2 ticks, and at frame 6 checks again with 0x41580: still blocked, it takes a bite (only if it was already eating, state 5) and goes back to frame 0 of state 5; clear, state 0 frame 0. So the first bite comes after a whole 6-frame cycle, and a bite every 12 ticks.
  - **Turning:** at each tile step the Overspawn's wanted facing (+0x6a) is set to its step direction (0x3a75c; other craft set +0x68 straight away). While +0x68 differs, the update does nothing but turn it an eighth of a turn (0x41c00, the shorter way; right round, clockwise from a higher number) at half the speed setting, one turn a frame at speed 2 and above (0x39a07).
  - **Movement** (type 2, in the vehicle update at 0x39ab0 and 0x3a6e0): it walks in a straight line to a random spot by a building that is intact and not the aliens' own (0x70ad0, 0x3b7c0). After each step, and after each 6-frame eating cycle while it is held up (above), 0x41580 checks the tiles its body fills between its old and new position, below level 10. Solid scenery there stops it. While stopped it destroys one such tile at a time, which counts as an attack on the building's owner and leaves an explosion (doodad type 3), then checks again. With nothing left in the way it walks on.
  - **Targeting:** in the vehicle firing routine (0x59b70) any armed craft may fire at an Overspawn, whatever its owner's relations.
  - **Now in OpenApoc:**
    - The extractor reads entry 33 into `VEHICLETYPE_OVERSPAWN` (`extract_overspawn.cpp`), an all-terrain vehicle with the new `eatsScenery` flag. A new `overspawn_sprites` extractor step draws each walking and eating frame's body and lower body into `data/overspawn/overspawn.raw` (64 frames of 168×144, palette indices), so the frames keep the city's day and night palettes. The vehicle type's `walk_sprites` and `eat_sprites` point into it.
    - An Overspawn incursion sends its motherships on the infiltration mission with a new `overspawn` flag. Over its building (never one of the aliens'), the mothership drops the Overspawn on the nearest open ground, searching outwards from below it, and its mission ends, so it flies home.
    - `OverspawnMover` walks it at street level (its body fills levels 2 to 4) at its top speed, towards a random tile of a random building that isn't the aliens'. When solid scenery (not walk-into or walk-onto) fills its tile or the one it is stepping into, it stops to eat: after each 6-frame cycle, 12 of the original's ticks, it destroys one tile, lowest first, while one is left in its way. Earlier the port read the original's timer as 6 ticks rather than 6 eating frames, so it ate twice as fast. Each one lowers the owner's relation with the aliens as a destroyed tile does, raises the building's under-attack response, and counts as city damage. The tile's destruction makes the explosion. On reaching its spot it picks another building. It is never given missions, and the automatic "go home" for alien craft leaves it alone.
    - `findClosestEnemy` takes an Overspawn as a target for any craft not owned by its owner.
    - `test_overspawn` checks the type and frames, the drop, the walk, eating into a building with its effects, the targeting, a two-hour run of the whole city (in one run it lasted 23 game minutes before the city's craft killed it), and that it can be killed.
  - **Not ported or not checked:**
    - Its look, checked against the draw routine above (December 2026). The anchor was already right: OpenApoc's position is the middle of its 3-level body, 24 pixels above the feet, and its image offset is (88, 104 − 24). The facings were right for the four straight ones (columns 0, 2, 4 and 6 are N, E, S, W; the standing frames turn clockwise through all eight). Wrong before, and now as the original:
      - it ate with state 4, which the city never shows; the original eats with state 5;
      - it faced only 4 ways. `getOverspawnImage` now picks one of 8; the extractor gives the diagonal facings state 0's frames, for walking and (the first 6) eating;
      - its walk ran a frame every 3 ticks; the frame is now how far it is through the tile (along the longer axis, as a diagonal step is one tile each way), 10 frames a tile;
      - its eating frames ran every 3 ticks and its bites every 6; now a frame every 2 ticks and a bite after every 6 frames;
      - it turned at once; `OverspawnMover` now turns it on the spot an eighth of a turn every 2 ticks, without moving, before it walks off.
      - `test_overspawn` checks the frames, the first bite a whole cycle after it stops, the turn through north-west to west, and the walking frame against the distance walked.
    - Not ported: the original walks tile by tile in 8 directions (so a slanting line zigzags between straight and diagonal steps, turning at each), where OpenApoc's walks a straight line at any angle and faces the nearest of 8 ways. The turn rate at speeds 4 and 6 (one turn a frame, so slower in game time than at speed 2). Standing still facing south on frame 0 it would show the lying-down frame (state 0 isn't corrected as the walk is); OpenApoc shows the first walking frame whenever it stands. Its shadow isn't drawn. Not watched in the running original, which needs an Overspawn incursion.
    - Corrected: it doesn't put aliens into buildings. 0x59e20, called at 0x59da4, is the routine that fires a weapon slot at a target vehicle (it measures from the shooter to the vehicle in +0x158). The type 33 check there lets a craft fire at the Overspawn even when its attitude table (0x12d8e3) wouldn't let it fire at that owner, which is the targeting rule already ported. Other checks: 0x3b0fd picks its mover, 0x4fb5c its map icon, 0x501d1 and 0x5d2ad its mouse-over text, 0x602cc counts it as armed (nothing to port, see below), 0x57d5b its autopsy (below). The UI checks at 0xa63f5–0xa8d2b weren't read.
    - Fixed: the Overspawn Autopsy. When a vehicle is destroyed and it's the Overspawn, 0x57d5b sets byte 0xde404. That is the "available" flag (+0) of research topic 34 in the research state table at 0xde2b0 (10 bytes a topic; +8 is checked as done). Topic 34 is "Overspawn Autopsy" with the dead Overspawn (alien item 29) as its prerequisite; topic 35, with the same name, needs a live one (alien item 14). The research list's check (0xab502) accepts a topic whose available flag is set without looking at its prerequisites, the same way a recovered UFO unlocks its "UFO type" topic (0xacbf6, 0xb427f). So the original makes the dead Overspawn's autopsy researchable as soon as the Overspawn dies, whoever kills it, with nothing to bring home.
    - OpenApoc's autopsy needed `AEQUIPMENTTYPE_OVERSPAWN_DEAD` in base stores, which can never arrive. It now depends on a hidden `RESEARCH_UNLOCK_OVERSPAWN_AUTOPSY` topic, which `Vehicle::die` completes when the Overspawn is destroyed, as recovered UFOs do with their unlock topics. The live Overspawn's autopsy (`_1`) still needs a live one, which can't be captured in the original either.
- **The fleet in a mass attack:** the original doesn't take mass-attack UFOs off the fleet counts. A normal mission subtracts its UFOs from the counts at 0x143d40 when it is chosen (0x6d1aa). A mass attack instead fills its own list (0x1a44a4) in 0x709d0, which only reads those counts, and the launch (0x6d4b9) takes each UFO off that list and adds it to the city's count (0x143a6c). UFOs that fly home are added to the fleet counts like any other (0x6e4f7), so a mass attack leaves the fleet bigger than before.
  - **Before:** OpenApoc's UFOs are real vehicles, and the mass attack sent the alien city's own, so they left the alien dimension.
  - **Now:** `GameState::invasion` keeps the alien city's UFOs and sends new ones of the types `pickMassAttack` chose, placed as the weekly growth places them. Those that fly home join the fleet, as in the original. `test_original_rules` launches a mass attack and checks that the alien city keeps every UFO and the human city gets the attackers.
- **The Overspawn counts as armed** (0x602cc in 0x602a0, which counts a craft's weapons). Its three callers, and why nothing needs porting:
  - 0x50b26 (through 0x602e0): fast forward (speed 600) isn't allowed while there's fighting in the city. 0x602e0 counts armed craft outside buildings, so the Overspawn stops fast forward. OpenApoc's own rule (`GameState::canTurbo`) refuses fast forward while any hostile craft with aggressiveness is in the city, which the Overspawn is (800), so the result is the same. The two rules aren't otherwise the same, which wasn't looked into.
  - 0x58d06: only craft parked in a building, sent out to defend it (OpenApoc's `canDefend` in `Building`). The Overspawn is never in one.
  - 0x59134: the pursuit routine (0x58eb0, see "City combat"); a craft not owned by X-COM doesn't fly after an unarmed target, and the Overspawn counts as armed, so it is chased. OpenApoc's UFOs now chase only armed picks too (`Vehicle::isArmed` counts the Overspawn), and `findBestTarget` takes the Overspawn as a target for every craft not owned by its owner.

### Alien life cycle in buildings (0x6f3c0, hourly)

- **Scope:** the routine covers every building in the human city.
- **Hourly chance:** for each alien type there, each alien changes with odds `rand(0..100) < chance`:

  | Alien | Chance | Becomes |
  | --- | --- | --- |
  | multiworm egg | 20 | a multiworm |
  | brainsucker | 20 | used up, adding infiltration to the owner (× org speed × building function speed) |
  | multiworm | 12 | 4 hyperworms |
  | hyperworm | 12 | a chrysalis |
  | chrysalis | 12 | one roll for all of them: 20% brainsuckers, 40% anthropods, 20% spitters, 20% poppers |
  | anthropod, skeletoid, spitter, popper, megaspawn, psimorph | 2 | dies off |
  | queenspawn, micronoid | 0 | stays |

- **Eggs:** after that, each queenspawn lays one multiworm egg.
- **Weights:** the detection weights (0xe0cd0) and infiltration speeds (0xf3d78) per type match OpenApoc's data.
- **OpenApoc matched all of this except the queenspawn's eggs, which it now lays.**

### Alien movement between buildings (0x6f800 → 0x6f830, hourly, after growth)

- **Movers:** for each building, one `rand(0..30)` is rolled. Each alien type then moves `count × (type's move % + roll) / 100` aliens.
- **Minimum:** nothing moves if that totals fewer than 3.
- **Destination** (0x6f600): one of the first 15 buildings that aren't destroyed and whose centre is less than 15 tiles away on both axes.
- **Chance:** the group moves with chance `3 × movers + 15`. That gets +20 if this building's owner has been taken over or is allied with the aliens (relation ≥ 75).
- **OpenApoc now matches.** Before:
  - it rolled the 0–30 per type;
  - it moved a single alien;
  - it measured a diamond of Manhattan distance 15, including destroyed buildings;
  - it gave the +20 when the *destination's* owner was friendly or allied;
  - it moved each building's aliens before their growth.

### Organisation vehicle purchases (0x967e0, hourly)

- **When:** the hour counter (0xd4d68) reaches the call at 0x11c24 every hour, which runs 0x4aab0 and so the purchases. A new game runs them twice (0xba3da).
- **Budget:** every organisation from 2 to 26 spends a share of its balance on vehicles. The share is its own percentage (0x127804) plus 2 for each organisation (bar the aliens and itself, X-COM included) it is at relation ≤ −50 with.
  - Megapol 55, the Cult of Sirius 30, Marsec 10, Psyke, Diablo and Osiron 60, S.E.L.F. and the Mutant Alliance 20, and 2–6 for most others.
- **Purchases:** it makes 50 random picks, `random(19)`, which is 0 to 19 inclusive, so all 20 entries of a shopping list (0x127874).
  - Most organisations: 7 Phoenix Hovercars, 3 Hoverbikes, 5 Valkyries, 5 Hawks.
  - Megapol: 6 Police Hovercars, 5 Police Cars, 3 Griffons, 3 Valkyries, 3 Hawks.
  - It buys a vehicle if the price fits in the remaining budget and its stock of that type is under the type's limit (0x127914): 15 Police Hovercars, 15 Police Cars, 7 Phoenix, 4 Hoverbikes, 4 Valkyries, 2 Hawks, 1 Griffon. Unspent money goes back.
  - The stock (0x170ec0, 0x44 bytes an organisation) is what is at home: a launch takes one off (0x5c616, 0x92f85) and a craft coming home puts it back (0x5f583). Craft out in the city don't count toward the limit.
  - Nothing ever sells vehicles.
- **Strength:** the organisation's strength (field +0x12) is then the sum, over its vehicles in the city and its stock, of each type's strength value (0x12862a).
- **OpenApoc now matches.** Before, its extractor read the budget table as a "vehicle park" class and gave each organisation a made-up fleet (up to 24 Phoenix Hovercars and 15 Hawks for the gangs), topped up every day for free. Now combat vehicles are bought each hour from the organisation's own money, at economy prices. Service vehicles (construction, rescue, civilian cars) and Transtellar's taxis and liners are still topped up daily. Organisation strength isn't modelled. Earlier the port read 19 entries of the list (missing a Hawk) and counted craft out in the city toward the limit; both now follow the original.

### Organisation missions and illegal flyers (0x92550 scheduling, 0x92970 running)

- **Scheduling** (0x92550, at the end of the daily routine 0x6bd34):
  - Every organisation from 2 to 26 looks at each organisation it is hostile to (relation ≤ −50, 0x1277e4). The aliens are never a target; X-COM can be.
  - A mission is set up when the long-term minus current relation (at least 1) beats a roll of 0 to the timer (0x1277a4). The timer then resets to `80 − 2 × difficulty`, and drops by 1 on every miss. OpenApoc already did this.
  - There are only 10 mission slots for the whole city (0x13e280, 8 bytes each, found by 0x92340). With all 10 pending, nothing new is set up and the timer drops.
  - The mission runs after `rand(240) + 10` mission ticks (OpenApoc's 50–1250 minutes).
- **Which mission:** a table with a row for the attacker's strength against the target's, and ten columns.
  - The row is 0 if the attacker is weaker, 1 if it is up to twice as strong, and 2 if stronger. Megapol never uses row 2. Strength is building workforce × average guards².
  - The column (0x636d0, called with 9 and 3) is the sum of three rolls of 0–9, less `(4 − difficulty) × 9 / 4`, rerolled until it is 0–9. On the easiest difficulty it averages 4.5. On the hardest it is the sum itself, so it leans hard to the right of the table, where the more hostile missions are.
  - Militarized organisations (Megapol, Psyke, Diablo, Osiron, and any taken over) use 0x1277a8; the rest use 0x1277c6. Codes: 1 attack, 2 raid, 3 storm, 6 illegal flyers, 8 incite, 9 treaty.
    - Militarized: row 0 `9 8 9 8 9 8 1 2 6 2`, row 1 `9 8 1 6 9 1 1 2 2 3`, row 2 `8 9 1 6 2 2 2 3 6 6`.
    - Others: row 0 `9 9 9 9 8 8 9 8 9 2`, row 1 `9 9 8 9 8 9 8 8 8 2`, row 2 `9 8 9 9 9 8 8 1 1 2`.
  - Every roll gives a mission; there is no "nothing" entry. Only militarized organisations send illegal flyers.
- **Running** (0x92970, a switch at 0x929d3):
  - Attack (1) is skipped against an X-COM building. Otherwise the target's relation to the attacker drops by 5 and the attacker's to the target rises by 2.
  - Illegal flyers (6, 0x92ef5): two passes. Each sends one craft of the first type, in the vehicle table's order, that is a flyer with a strength value above 0 and that the attacker has more than one of. That is the police hovercar, Phoenix, hoverbike, Valkyrie and Hawk. So at most 2 craft. "An illegal flyer has been detected" is shown unless the second pass sent a police hovercar.
  - Incite (8, 0x930cd): the target's relation to the organisation the attacker likes least (the aliens if none is lower) drops by 25, if the target likes the attacker more than it. No message.
  - Treaty (9, 0x93158, not between X-COM or the aliens): "Treaty signed", then 0x5f830 moves the target's relation by `−50 −` the attacker's relation to it, and if the attacker's own relation is still −50 or less it becomes −45. OpenApoc sets both to −50, which is close; 0x5f830's exact effect wasn't traced.
- **OpenApoc before** (#1714): made-up chance tables where most rolls did nothing, no cap on pending missions, and an illegal flyer mission sent up to 5 craft (one per building's worth of vehicles), so the city filled with illegal flyers later in the game.
- **Now:** the original's tables, column roll, 10-mission cap, 2-craft illegal flyers, the hovercar message rule, Incite, and no attacks on X-COM buildings.
- **Not changed:** the original spawns the illegal craft from its vehicle stock at a random building of the attacker; OpenApoc sends a craft already parked in one. The original's strength when the attacker has no building in the city (0x92651) isn't used. "An illegal road vehicle has been detected" (message 20) is never shown by this code.

### Bribe requests (0x97170, one organisation per hour)

- **Condition:** an organisation that isn't the aliens, hasn't been taken over, has fallen more than 15 towards X-COM since the last snapshot and is now below 25 asks for a bribe if `rand(0..100) > 10 × (difficulty + 1)`.
- **OpenApoc checks the same condition** for every organisation once a day. The original checks one organisation an hour. Left as it is.
- **The price** (0x97218): `max(−relation / 2, 1) × (difficulty + 1) × clamp(|balance|, 1000, 400000) / 10 / 100 + rand(0..2000 × difficulty + 4000) + 1000 × difficulty + 1000`, using the organisation's relation to X-COM and its own balance. A debt counts like a balance.
- **Paying** (0x97689) is allowed when X-COM has at least the price. The organisation's relation to X-COM goes to 0 if it was negative, and otherwise rises by 25 (no cap is needed, since it was below 25). Nothing else changes: not X-COM's relation to it, and not the long-term relation, which was re-based when the screen opened. Then the organisation's pending missions against X-COM are cancelled (0x970f0: codes 1–7 whose target building X-COM owns, and codes 8–10 aimed at X-COM).
- **OpenApoc before:** a negative relation went to 0, but any other went to `max(relation + 25, 100)`, so at least 100: any payment from a slightly positive relation made a full ally. It also set the long-term relation, raised X-COM's relation to match, required more money than the price, and cancelled no missions. Its price used `balance / 1000` clamped to 1–400, so an organisation in debt asked the minimum. All of this now matches the original.

### Cash settlement (0x977f0, the "Offer Cash Settlement" screen)

- **The improvement** (0x97859): starting from the organisation's relation to X-COM, the smallest multiple of 5 that reaches the next band (0x940e0). Nothing when allied. For example, 20 needs 5, 0 needs 25, −50 needs 5 and −100 needs 55.
- **The price** (0x9789b): `improvement × (difficulty + 1) × clamp(|balance|, 1000, 400000) / 10 / 100 + 3000 × difficulty + 5000`.
- **No bribe** (0x97917) if the organisation has been taken over, or its relation to the aliens is 75 or more (0x922b0). The improvement is then 0 and the price is one more than X-COM has.
- **Paying** (0x97d83): the organisation's relation rises by the improvement, at most to 100. X-COM's relation to it is raised to the same if it was lower. The money moves, and its missions against X-COM are cancelled as above. The long-term relation was already re-based when the screen showed it (0x97b1a).
- **OpenApoc before:** it moved the relation exactly to the next band's edge (so 20 went to 25, but −100 went only to −50, staying hostile), priced the bribe on that distance with at least 1 and `balance / 1000`, and cancelled no missions. All of this now matches the original. The screen already refused taken-over organisations and the aliens' allies with the original's texts; the bribe rule itself now refuses them too.

### Score categories (0xe0c5c, 8 pairs of week and total)

- **Categories:** the original keeps 8 score categories. The 8th, "Alien Buildings Destroyed", was missing from OpenApoc.
- **Values:** winning a raid on an alien building adds a value for its function to that category (0xb402b, table at 0x1304d8):

  | Building | Score |
  | --- | --- |
  | incubator | 400 |
  | spawning chamber | 400 |
  | food chamber | 300 |
  | megapod chamber | 500 |
  | sleeping chamber | 300 |
  | organic factory | 250 |
  | alien farm | 250 |
  | control chamber | 350 |
  | maintenance factory | 300 |
  | dimension gate generator | 500 |

- **Which totals use it:**
  - the score screen's total and the Senate's weekly rating sum all 8;
  - the "Final Score> " on the end screens (0x60cd2) sums only the first 7.
- **OpenApoc now has the category.** It is on the score screen and is counted in the same places.

### Battle score (TACP.EXE 0x23200–0x2370b)

- **The debriefing rows:** combat rating, casualty penalty, leadership bonus, alien corpses, live aliens captured, equipment captured, equipment lost, total.
- **Leadership bonus:** `(100 + 3 × casualty penalty) × (the positive combat ratings) / 100`. It is 0 when `30 × casualty penalty < −1000`, that is when the penalty is below −33.
- **OpenApoc** used the same formula without the cutoff, so heavy losses turned the bonus negative. It now stops at 0 like the original.
- **Kills** (0x601d9): the game keeps a score for each pair of sides, killer and victim. A kill adds the victim's unit score to the pair if the killer's side is hostile to the victim's (relation at or below the hostile threshold, 0x21b30), and subtracts it otherwise.
  - The combat rating is the sum of X-COM's row (0x23312), so killing civilians, allies or X-COM's own units lowers it by their score. The leadership bonus's base counts only the row's positive entries (0x2333a).
  - **OpenApoc** gave nothing for non-hostile kills except a flat −10 for each X-COM unit X-COM killed. It now takes the victim's score off the combat rating and leaves it out of the leadership bonus. This is issue #410.
- **Hostiles left at a victory** (0x2336e): unconscious hostile units that aren't aliens add their score to the combat rating, as if killed. OpenApoc scored nothing for them and now does.
- **Equipment** (0x235f0): only the items still in the battle at the end are scored.
  - A foreign item a player unit holds, or one lying on the ground after a victory, counts as captured.
  - A player item lying on the ground after a defeat, or held by a conscious enemy, counts as lost. A full retreat counts as a defeat: no conscious player unit is left while hostiles remain.
  - Items destroyed during the fight cost nothing. OpenApoc charged them as lost when explosions, fire or falling off the map destroyed them, and no longer does.
- **Live aliens at a victory** (0x23540): each alien left alive (unconscious, or one of the immobile kinds) adds its unit score to one of two rows.
  - The row is "live aliens captured" when a flag from the city program is set (UFO2P.EXE 0xb0f0d, read by TACP.EXE at 0x1ed350), and the combat rating otherwise.
  - The city program sets the flag when a craft at the mission building carries alien containment, or for its mission kind 2 (0xb0f24), the one with a vehicle and no building: a UFO (0xb0ee5 takes the vehicle from 0x1304cc). This is the city program's own numbering (0x244024, set at 0xb0cf8 to 0xb0d29; the meanings are read from what each type's code uses, not seen in a running game: 1 a building, 2 a UFO, 3 a base, 4 probably a raid on a human building); the battle's (0x1ed2cc: 0 other, 1 alien building, 2 base) is a different one.
    - 0x72f80 sums a craft's bio-module capacity. The craft are the vehicle records at 0x160fd8, 630 bytes each; 0xb33a0 and 0xb3400 walk the craft parked at the building.
    - A base's own containment facility does not count.
  - An earlier version took the city program's type 2 for the alien dimension. The battle's own type 2 is a base defence, the only type that skips the usual victory loot handling (0x22a52); the city program's type 2 is a UFO. OpenApoc now sets the flag for a UFO.
  - **OpenApoc** scored live aliens only when there was storage, and scored nothing otherwise. Storage was the mission craft's bio storage or a defended base's containment.
  - It now follows the original: the alien always scores, and the flag picks the row. The flag counts any X-COM craft parked at the mission building, and not the base's own containment.
  - The score is the alien's own (`getScore()`), which equals the live-specimen item's score for every alien.

### Weekly market (0x96a20 stock, 0x96b80 prices, from the weekly finances)

- **Record:** each item has the week it goes on sale (0 for items X-COM makes), base price, minimum and maximum stock, current price and current stock (22 bytes).
- **Restock:** an item on sale gets `rand(0..average + current)` stock, kept between its minimum and maximum. The average is (minimum + maximum) / 2.
- **Selling off:** an item with no minimum stock (what X-COM sells to the market) loses 1/8 of its stock every week. It loses 1/5 more on a roll above 40, and 1/3 more on a roll above 70; both apply above 70.
- **Prices of other items:** they rise by `min(average − stock, 3)`% when stock is below the average and fall by `min(stock − average, 3)`% when above. There's no random part, and it also applies before the item goes on sale.
- **Prices of X-COM-made items** only ever fall:
  - 3–5% when the market holds at least half the maximum stock;
  - 5–10% at the maximum;
  - 10–15% at twice the maximum.
- **Limits:** every price stays between half and twice its base price.
- **OpenApoc followed a fan guide.** Its prices drifted 0–3% at random. X-COM items fell on the week's sales, kept 66% or 80% of their stock on some rolls, and could never rise above the base price. It now follows the code above.

### Weekly overheads (finance screen 0x99050)

- **Wages:** every X-COM agent costs `200 × (wage grade + 1)` a week. The grade is set at hire from the agent type table (bytes +0x2e and +0x2f of the 106-byte record, which OpenApoc's extractor leaves as `unknown5`).
  - X-COM agents, androids and hybrids have grade 2 and cost 600.
  - The three kinds of scientist have grade 3 and cost 800.
  - The X-COM types have no random part. Other organisations' people get a random +0–1.
  - Nothing in the city program changes the grade afterwards. A battle promotion adds 2 to a different unit field (0x44, from agent field 0x38), which isn't identified yet.
  - So OpenApoc's flat 600 and 800 match. Dead agents are now skipped explicitly.
- **Base maintenance:** the weekly cost of each facility type (table at 0xdc010, +8), summed over finished facilities only. A facility still being built (its build days above 0) costs nothing. OpenApoc charged unfinished facilities too, on the weekly bill and on the finance screen; it no longer does.
