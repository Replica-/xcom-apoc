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
  - (D) Agents train far too fast because of a ticks-per-second mismatch (#613, #997).
  - (B) HE rounds and their blast sizes are wrong (#1336, #685).
  - (D) Base turret weapons differ (#750, #1561).
  - (D) Megapol autocannon and armour stats differ (#1216, #428).
  - (D) Right-click targeting doesn't fire immediately (#357, #1395).
- **Maps:**
  - (M) Not all of the original maps are generated (#630, #1572).
  - (D) Units spawn in blocked spots or too close together.
  - (D) UFO doors don't open and close automatically (#1351).
- **Scoring:** (M) civilian deaths don't affect the mission rating (#410).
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
