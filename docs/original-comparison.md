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
- **OpenApoc now matches the daily averages and the relation rule.** It still offers recruits through each organisation's buildings, with the daily average shared between them. Two things still differ:
  - Applicants leave with a 33% chance each day, rather than the original's `rand(0..pool/3 + 1)` per role.
  - The 100/50 staff limits aren't applied.
