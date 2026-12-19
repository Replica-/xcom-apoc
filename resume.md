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

- **The alien dimension's exception in the outcome (0x23150), ported (uncommitted).** In mission type 2 an alien in a line-of-sight block with spawn type 1 (the enemy's; byte 0x84 of the `.sls` record, which the original's flag at 0x1361cc is) doesn't count as hostile. `Battle::isOutcomeExempt`; the test is the last section of `test_battle_ai` ("the alien dimension").
- **The sight line walk (0x73780), ported (uncommitted).** `walkSightLine` in `game/state/tilemap/sightline.h`, `TileMap::findSightLine`, used by `BattleUnit::calculateVisionToUnit` and the psi chance (`hasSightLineToUnit`). Tile smoke is now also stored as the original's cost (`Tile::sightHazardCost`). Verified against the original's code run in Unicorn: `tools/re/sightline_golden.py` writes `tests/sightline_golden.inc` (600 lines, all agree), `test_sight_line` checks them (now in ctest). Not tried in a running battle. Psi now needs sight (a unit ducked behind cover can't use it), so `test_battle_ai`'s mind control scenario stands the agent up first.
- Run the generator with `python tools/re/sightline_golden.py <flat TACP image> tests/sightline_golden.inc` (the image from `le_flatten.py`).

## Other loose ends (written up in the doc)

- The countdown also waits on a command queue (0x1b8e40) that isn't identified.
- The 0x1ed2f4 / 0x25590 special case in the outcome isn't ported (what mission kind it is isn't known).
- The AI's eye-to-eye line (0x68570 → 0x68f50), the map looks (0x75460) and the other callers of 0x73780 (0x129e7, 0x12cf5, 0xbd357) weren't ported or looked at.
- It isn't known what the original does with knocked-out agents after a defeat; OpenApoc brings them home.
- Earlier candidates still open:
  - checking in a live battle the movement flags that large and flying units pass, and the Hyperworm's single reaction bite (#1324), using `battle.state` in `D:\development\dosbox-x\tools`;
  - the old stuck-vehicle reports (#562, #789, #968, #989).
