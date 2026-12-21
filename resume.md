# Where things stand (2026-12-19)

Notes for picking the work up again in a new session. Background is in `docs/original-comparison.md` (the rules read from the original, issue by issue) and the README's list of changes.

## Done this session

- **6831e3b4: end the battle when the last enemy is mind-controlled (#1736).** In the original, a mind control starting, a control ending and a Brainsucker's takeover all go through one side change (TACP.EXE 0x6c2c0). That routine works out the outcome again at once. `BattleUnit::changeOwner` now checks for the end of the battle. `stopAttackPsi` keeps the control while the end is pending (0x880a0).
- **7a533c20: decide and end battles by the original's rules.**
  - `Battle::getOutcome` follows 0x23190. Every conscious unit counts except the Multiworm egg, the Chrysalis and the base turret (`AgentType::countsForBattleOutcome`). Units hostile in either direction count for the enemy, civilians included. With no one up on either side, the battle goes on. OpenApoc's own rule is kept: no player unit left on the map means a defeat.
  - `Battle::updateMissionEnd` runs the countdown (0x11cd0). It waits for no projectiles or explosions, then counts `Battle::TICKS_END_MISSION` (50 × 4 ticks), then checks again and calls the end off if the battle is no longer decided.
  - `finishBattle` follows 0x88210. Every controlled unit is knocked out (stun = health + 1) and given back to its own side, then the outcome is decided again (0xb20ca).
- Both commits are local only: **not pushed**. Neither was tried in the running game.

## Tests

- `test_battle_ai` scenario 10, "mind control", covers all of the above.
- All 23 ctest tests pass, and so do all UFO scenarios and `test_aequip_after_raid`.
- How to run `test_battle_ai`: put `D:/development/msys64/ucrt64/bin` on PATH, set `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, and pass `<data>/mods/base/data/submods/org.openapoc.base/difficulty0 <data>/mods/base/base_gamestate --Framework.CD=<data>/cd.iso --Framework.Data=<data>`, where `<data>` is `D:/development/xcom-apoc/data`.
  - `SCENARIO=n` starts at scenario n.
  - `UFO_TYPE=VEHICLETYPE_ALIEN_ASSAULT_SHIP` limits it to one UFO.
  - `BUILDING_TRIES=1` shortens the last section, but then "found a building to test it in" fails. That's expected, not a regression.
- `test_aequip_after_raid` needs `OPENAPOC_HIDDEN_WINDOW=1` instead of the dummy video driver.
- The TACP disassembly was regenerated into the session scratchpad. It is gone in a new session; rebuild it with `python -I tools/re/le_flatten.py D:\development\dosbox-x\c\XCOM3\TACEXE\TACP4.EXE tacp.bin`, then `objdump -D -b binary -mi386 -Mintel --adjust-vma=0x10000 tacp.bin` (msys64/usr/bin).

- **The computer's psi choice for units of its own side (0x922bf), ported (uncommitted).** Of its own side, it scores only keeping control of a unit taken from another side; everything else there gives 0. Actions 1 to 4 (0x91ea4) can't be reached. `UnitAIPsi::candidate` and `score` follow this; it's in the doc, and there's a new check in the psi scenario.

- **The base defence's exception in the outcome (0x23150), ported.** In the battle's mission type 2 (a base defence; an earlier commit wrongly took it for the alien dimension) an alien in a line-of-sight block with spawn type 1 (the enemy's; byte 0x84 of the `.sls` record, which the original's flag at 0x1361cc is) doesn't count as hostile. `Battle::isOutcomeExempt`; tested in `test_battle_ai` ("base defence").
- **Alien building objective, knocked-out agents (uncommitted).** See the doc: `isAlienBuildingObjective`, `getOutcome`, `finishBattle`; tests are the "alien buildings" section of `test_battle_ai`. The extractor's tile lists changed, so `OpenApoc_DataExtractor --Extractor.extract=common_gamestate` must be re-run (it was, into `data/mods/base/base_gamestate`, which is git-ignored).
- The city program's "captured live aliens" flag is now set for a UFO (its mission kind 2), not the alien dimension.
- **The sight line walk (0x73780), ported (uncommitted).** `walkSightLine` in `game/state/tilemap/sightline.h`, `TileMap::findSightLine`, used by `BattleUnit::calculateVisionToUnit` and the psi chance (`hasSightLineToUnit`). Tile smoke is now also stored as the original's cost (`Tile::sightHazardCost`). Verified against the original's code run in Unicorn: `tools/re/sightline_golden.py` writes `tests/sightline_golden.inc` (600 lines, all agree), `test_sight_line` checks them (now in ctest). Not tried in a running battle. Psi now needs sight (a unit ducked behind cover can't use it), so `test_battle_ai`'s mind control scenario stands the agent up first.
- Run the generator with `python tools/re/sightline_golden.py <flat TACP image> tests/sightline_golden.inc` (the image from `le_flatten.py`).

## Other loose ends (written up in the doc)

- The countdown also waits on the on-screen message list (0x1b8e40 / 0x1b8e44, identified, not ported: OpenApoc's messages have their own timing).
- Alien building raids (battle mission type 1, `Battle::isAlienBuildingObjective`): the objective rule (0x25590) is ported, with the original's tile lists, and so are the Dimension Gate's diagonal collapse (0x257c0, `collapseType` on the map part type) and the scoring of enemies left standing at such a win (0x2345c). The map part types come from the `battle_map_tilesets` extraction (not `common_gamestate`): re-run `OpenApoc_DataExtractor --Extractor.extract=battle_map_tilesets` after changing them. The test's gate section needs it (`finish == 4` in `runAlienBuilding`).
- **Abort mission (0x127f0, with the sight-line calls at 0x129e7 and 0x12cf5), ported:** `Battle::isLostOnAbort`, `UnitAIBehavior::isAlert` (0x69750). It replaced OpenApoc's exit-distance rule; see "Aborting the mission" in the doc. Not tried in a running game.
- **The AI's eye-to-eye line (0x68570 → 0x68bd0, 0x68f50), ported:** `walkTileLine` (`game/state/tilemap/tileline.h`), `TileMap::hasTileLine`, `BattleUnit::hasEyeLineToUnit`; used by target picking and facing a threat. Checked against the original over 1500 lines (`tools/re/tileline_golden.py <flat TACP image> tests/tileline_golden.inc`, `test_tile_line`). Of its 22 callers four exist in the port: target picking, facing a threat, the computer's psi choice (0x87d1f in 0x87c60, `getPsiChanceForEquipment(..., eyeLine)`) and the sight of dead bodies (0x72c77 in 0x72ae0, `BattleUnit::calculateVisionToBodies`; it only looks at units with no health, so I first misread it as a spotting rule for live ones). The others sit in routines not ported yet: 0x635e0, 0x744e0 (0x74790, read, not ported: for each unit it marks the ground objects (750 entries of 0x30 bytes at 0xea2be: +2 kind, +3 holder 0xff when lying, +4/+5/+6 tile, +8 height, +0x12 + side the seen flag) and the thrown or flying ones (148 of 0x1e bytes at 0x1c9810, type 4, voxel position, +0x1a shown flag) as seen by the side: same tile as the unit, or within 1200, in the view cone and the eye line to the middle of the tile 2 voxels above the object. OpenApoc has no per-object seen flag: items are drawn by tile visibility, so a port is a rendering change), 0x89230, 0x8b0f9, 0x8bc5a, 0x8be71, 0x8f08f, 0x9b0e0, 0x9e960 (not read; 0x89230 is equipment setup). Not tried in a running game.
- **The map looks (0x74050, 0x75460), ported:** `BattleUnit::calculateVisionToTerrain` aims at the block centre the map data holds (`LineOfSightBlock::centre`, newly extracted: re-run `OpenApoc_DataExtractor --Extractor.extract=battle_map_sectors`) with the sight line, and shows every block the line crosses. Not tried in a running game. (The last caller of 0x73780, 0xbd357, is done: commit 9f16808e.)
- Earlier candidates still open:
  - checking in a live battle the movement flags that large and flying units pass, and the Hyperworm's single reaction bite (#1324), using `battle.state` in `D:\development\dosbox-x\tools`;
  - the old stuck-vehicle reports (#562, #789, #968, #989).
