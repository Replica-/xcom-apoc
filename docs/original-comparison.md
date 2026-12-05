# OpenApoc vs original X-COM: Apocalypse (1997, DOS)

- **Reference install:** `E:\SteamLibrary\steamapps\common\XCom Apocalypse`. This is the Steam re-release (the DOS game running in DOSBox 0.72). Game files are in `XCOMA\`.
- **Fork:** `Replica-/xcom-apoc` at `6bd98d7`. It is identical to upstream OpenApoc master.
- **Sources:** the upstream open issues (269 as of 2026-12-04), roadmap issues #263, #264 and #265, and `framework/options.cpp`. Numbers like #263 below are upstream OpenApoc issue numbers.

## 1. Deliberate deviations that are ON by default (quickest wins)

OpenApoc's "More Options" (`OpenApoc.NewFeature`) turns these non-original behaviours on by default. Turning them off with a "Vanilla" preset would remove most of them without new code.

| Option | Default | Original behaviour |
|---|---|---|
| InstantExplosionDamage | on | Damage spreads with the explosion |
| NoInstantThrows | on | Throws happen instantly |
| GravliftLineOfFire | on | Grav-lift floors block line of fire |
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

Some defaults of 5 and 10% in `OpenApoc.Mod` (MaxTileRepair, SceneryRepairCostFactor) are tuned values that are not taken from the original game. They need checking against it.

## 2. Gaps and behaviour differences, by area

Counts are approximate. The types are:
- **M**: missing feature.
- **D**: behaves differently from the original.
- **B/C**: bug or crash.

### Cityscape (~33)
- **Alien campaign:**
  - (M) No Alien Takeover screen.
  - (M) Portal placement and weekly portal movement are missing (#264, #429).
  - (M) The final "Apocalypse" assault, the bombing raid after X-COM first enters the Alien Dimension, and Overspawn deployment are missing (#263).
  - (D) UFOs keep growing after their alien building is destroyed (#1717).
  - (M) The "mushroom" preview of next week's UFOs is missing.
  - (M) Aliens from a crashed UFO don't infiltrate the city (#433).
  - (D) Aliens jump straight to their target building with no travel time (#697).
  - (D) Too many illegal flyers in the mid and late game (#1714).
- **Organisations:**
  - (M) They don't buy or sell vehicles, manage budgets, send illegal flyers based on relations, or retreat damaged craft (#264, #1000, #1053).
  - (M) The long-term relation value is missing (#1457).
  - (D) Damage done by other organisations is blamed on X-COM (#776).
  - (D) The infiltration graph is not the original's curved graph (#1211, #1537).
  - (D) Raid limits differ (#999).
  - (M) Buildings aren't rebuilt (#1141).
- **Vehicles:**
  - (M) Ground traffic has no lanes, overtaking or collisions (#785).
  - (D) Vehicle firing and target leading differ (#152, #153).
  - (M) Defence array lasers and plasma don't work (#1088).
  - (D) Vehicles behave differently returning home and routing through the Alien Dimension (#477, #761, #753).
  - (D) ATVs can't go off-road (#1728).
  - (B/C) Many stuck-vehicle bugs and crashes.

### Battlescape (~38)
- **AI (largest gap):**
  - (M) No cover use, no evasive/normal/aggressive stances, no wound penalties, no self-heal, no flanking, no smoke use (#264, #265).
  - (D) The AI throws explosives at its own units (#340).
  - (B) Hyperworms get unlimited reaction attacks (#1324).
- **Line of sight:** (D) line of sight doesn't work as in the original (#356). There are also several bugs where targets can't be shot through doorways, under stairs or around grav-lifts.
- **Mechanics:**
  - Fixed: agents trained far too fast (#613). Training now follows the original executable (see section 4).
  - (B) HE rounds and their blast sizes are wrong (#1336, #685).
  - (D) Base turret weapons differ (#750, #1561).
  - (D) Megapol autocannon and armour stats differ (#1216, #428).
  - (D) Right-click targeting doesn't fire immediately (#357, #1395).
- **Maps:**
  - (M) Not all of the original maps are generated (#630, #1572).
  - (D) Units spawn in blocked spots or too close together.
  - (D) UFO doors don't open and close automatically (#1351).
- **Scoring:** fixed: civilians killed by X-COM now lower the combat rating, as in the original (#410; see section 4, "Battle score"). Civilians killed by others still cost nothing, as in the original.
- **Pathfinding:** about 12 bugs.
- **Crashes:** about 9.

### Base, research, equipment (~22)
- (D) Alien containment capacity isn't enforced (#369, #1203).
- (D) Armour isn't repaired after a mission (#717).
- (D) Unresearched alien weapons show their real names and can be fitted to vehicles (#735, #1059, #1442).
- (D) Equipment sort order differs (#740).
- (D) Ammo and clip restocking differs (#519, #738, #767, #637).
- (B/C) Several crashes when transferring, hiring or firing staff.

### UI, audio, other (~24)
- (M) Victory and Defeat screens are missing.
- (M) Full graphs and statistics are missing.
- (M) Mission briefing text is missing (#549).
- (M) The original's dynamic action music is missing (#618).
- (D) Vehicle numbering differs (#1404).
- (D) Not all of the original agent names are generated (#751).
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
2. **Timing fix (#997):** unify ticks and frames per second. Many stat-based calculations (training, TU, regeneration) depend on this, so fix it before tuning anything else.
3. **Battlescape AI** to match the original: the largest gameplay difference.
4. **Alien campaign events:** portal movement, takeover, final assault, UFO growth.
5. **Organisation simulation:** vehicle trading, illegal flyers, long-term relations.
6. **UI and audio:** end screens, graphs, briefing text, dynamic music.

The way to verify each item is to run the original in DOSBox (`dosbox.exe` in the install) beside OpenApoc and compare the same scenario.

## 4. Rules read from the original executable

The original's 32-bit programs (`UFOEXE/UFO2P.EXE` for the city, `TACEXE/TACP.EXE` for battles) are DOS/4GW LE images. The scripts in `tools/re/` (kept out of git) unpack them so a disassembler can read them at the original addresses:

- `le_flatten.py` unpacks the image and applies its fixups.
- `find_functions.py` lists likely function starts.
- `le_to_pe.py` wraps the result as a PE file that Ghidra or objdump can open.

Text is stored in blocks and looked up by block and index; in UFO2P the lookup is at 0x63800, with its block table at 0xf3794.

Addresses below are in UFO2P.EXE.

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
  - Unit types 5 and 12 never react.
  - 0xbd3e0 picks what the reacting unit does from its orders and state.
- **No TU limit** on the reaction was found. OpenApoc limits the reacting unit to `max TU × actor's value / reactions` (`Agent::getTULimit`); that limit isn't confirmed from the original.

### Psi attacks (TACP.EXE 0x87c60)

- **Costs:** the action table at 0x1c6f20 holds the initiation and upkeep costs. They are 8/3 for probe, 32/4 for control, 16/5 for stun and 10/3 for panic. The attacker needs at least the initiation cost in psi energy (unit byte +0x75).
- **Chance:**
  - `attack = psi attack × 40 / cost`, with the attacker's psi attack at unit byte +0x88 and the target's psi defence at +0x89.
  - `chance = 100 × attack × (100 − defence) / (100 × defence + attack × (100 − defence))`.
  - A probe has at least 20%.
- **OpenApoc** (`getPsiAttackChance`, from Wong's Guide) is the same.

### Recovery each second (TACP.EXE 0x65a10)

- **Timing:** game time runs at 36 ticks a second. Each living unit recovers once every 36 ticks: in real time from 0x65729, and while time advances in turn-based play from 0xb6ffc.
- **Each recovery:**
  - stun goes down by 1;
  - psi energy goes up by 1, to its maximum;
  - temporarily boosted values (unit bytes +0x89, +0x69, +0x6d) go down by 1 towards their normal value;
  - a shield gains 1 point, to its maximum.
- **OpenApoc** recovers stun and psi energy by 1 a second the same way. Shields recharge from the item's own recharge value.

### Panic and berserk (TACP.EXE 0xb1460)

- **When it runs:** each unit is checked on a fixed cycle in real time (0x65609), and at the start of its side's turn in turn-based play (0xbfa95).
- **A calm unit** with morale of 30 or less panics if `rand(0..30) ≥ morale`. Then `rand(0..9) − morale` picks the state (unit byte +0x7c):
  - 6 or more: frozen (message 9).
  - 3 to 5: berserk (message 10), or frozen if neither hand holds a usable weapon.
  - Less than 3: one of two panic states (message 11).
  - Some unit types can't panic and freeze instead (types 1, 5, 12, 21). OpenApoc doesn't do this part.
- **A panicking unit** gains 5 morale at each check. Once morale is over 30 it calms down (message 12) and gains 20 more (0xb1c70).
- **OpenApoc** checked at the same cadence but panicked with chance `100 − 2 × morale` %, up to morale 50, with a random state. It added 15 morale on panicking and every turn after, and calmed down at 50. It now follows the original.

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
- **Hits to the head or an arm** (0x5f5f7): for kinds 0 and 1, the damage is capped at a third of the unit's maximum health. OpenApoc had no cap and now does.
- **Fatal wounds** (0x5f5a8): a hit over an eighth of the unit's maximum health causes a wound if `rand(0..100) < 100 × damage / maximum health`. The roll uses the damage before the head and arm cap. The body part must not be immune.
  - OpenApoc used the same rule with `rand(0..99)`, and now uses 0..100.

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
- **Not settled:** at a new game the original zeroes the counts and sets the week counter to 1 (0x6cfe7), and the weekly routine increments it before growing. So the first growth there uses row 1. OpenApoc grows row 0 (9 probes, 9 scouts) at the start instead. Whether start-up data fills the counts in the original hasn't been checked, so this is left as it is.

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

### Organisation vehicle purchases (0x967e0, hourly) — not ported

- **Budget:** each hour, every organisation spends a share of its balance on vehicles. The share is its own percentage (table at 0x127804) plus 2 for each organisation at relation ≤ −50 with it.
- **Purchases:** it makes 50 random picks from a 20-entry shopping list (0x127874; organisation 3 has its own list). It buys a vehicle if the price (0x12c516) fits in the remaining budget and its stock of that type (0x170ec0, 34 types per organisation) is under the type's maximum (0x127914). Unspent money goes back.
- **Strength:** the organisation's strength (field +0x12) is then the sum, over its vehicles in the city and its stock, of each type's strength value (0x12862a).
- **OpenApoc** instead tops each organisation's fixed vehicle park up to its target every day, without checking funds. Moving to the original's budget-and-stock model is a larger change and hasn't been made.

### Bribe requests (0x97170, one organisation per hour)

- **Condition:** an organisation that isn't the aliens, hasn't been taken over, has fallen more than 15 towards X-COM since the last snapshot and is now below 25 asks for a bribe if `rand(0..100) > 10 × (difficulty + 1)`.
- **OpenApoc checks the same condition** for every organisation once a day. The original checks one organisation an hour. Left as it is.

### Score categories (0xe0c5c, 8 pairs of week and total)

- **Categories:** the original keeps 8 score categories. The 8th, "Alien Buildings Destroyed", is missing from OpenApoc.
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
  - The city program sets the flag when a craft at the mission building carries alien containment, or for mission type 2.
    - 0x72f80 sums a craft's bio-module capacity. The craft are the vehicle records at 0x160fd8, 630 bytes each; 0xb33a0 and 0xb3400 walk the craft parked at the building.
    - A base's own containment facility does not count.
  - Mission type 2 is taken to be the alien dimension: it is the only type that skips the usual victory loot handling (0x22a52). This is the least certain part.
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
