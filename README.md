# OpenApocalypse [![Tweet](https://img.shields.io/twitter/url/http/shields.io.svg?style=social)](https://twitter.com/intent/tweet?text=Are%20you%20a%20fan%20of%20X-Com%20Apocalypse?%20OpenApoc%20is%20a%20clone%20of%20this%20great%20game%20-%20contribute!%20https://github.com/OpenApoc/OpenApoc&hashtags=games,openapoc,xcom)

## This fork: closer to the original game

This fork makes OpenApoc play more like the original X-COM: Apocalypse. Rules are read from the original programs, `UFO2P.EXE` for the city and `TACP.EXE` for battles, and then implemented to match.

Every rule, with the address it was read from and what OpenApoc did before, is written up in [docs/original-comparison.md](docs/original-comparison.md), section 4. A headless test, `tests/test_original_rules.cpp`, checks the rules that can be tested outside a battle. Several others (`test_formation`, `test_danger_map`, `test_gunfire`, `test_sight_line` and more) compare rules with results recorded from the original's own code. `test_more_options`, `test_battle_music`, `test_overspawn` and `test_staff_orders` (the crashes after hiring, firing or transferring staff) also run with `ctest`. `test_battle_ai`, `test_battle_paths`, `test_battle_stairs`, `test_ready_weapon`, `test_ufo_doors` and `test_point_defence` need the full game data and are run by hand.

**Status (December 2026):** no more work is planned on this fork. The endgame can be won: `test_campaign_end` goes from the first visit to the alien dimension, through a raid on each alien building, to the victory. No whole campaign has been played through by hand. To play this version you have to build it (see [Building](#building), and clone `https://github.com/Replica-/xcom-apoc.git`). The downloads linked further down are upstream OpenApoc's, without these changes.

Known differences from the original that are left:
* the computer picks its squads' tactics in the proportions the original's trained model gives on made-up situations, not by running the model itself;
* the computer doesn't learn from its hits which weapons work best;
* squads go for the nearest enemy they know of, not the nearest group of them;
* the members of a squad that spreads out don't take different routes, and in turn-based play a unit following another in single file stops when the one ahead runs out of time units;
* Brainsuckers don't bounce off walls in flight.

The smaller ones are listed rule by rule in the comparison document.

**Vanilla mode.** A switch in More Options turns off OpenApoc's own changes to the rules.

**Game speed:** the city and battle speeds run as fast as the original's, whatever the frame rate. The second speed is real time. Before, the game ran slower than the original and changed speed with the TargetFPS option (#997).

**City and campaign:**
* **Agent training and healing:** training uses the original's points system, spent once a day. Healing happens at midnight.
* **Recruits and names:** daily recruits arrive at the original's rates. Agent names come from the original's 240 names by nationality.
* **Weekly funding:**
  * the Senate's rating bands and income limits;
  * the government's own funds capping your income;
  * bankruptcy below −$5000;
  * the termination report.
* **Weekly overheads and the weekly market:** wages by grade, and no upkeep for unfinished facilities. Market restocking, sell-offs and price changes follow the original.
* **Alien infiltration:**
  * organisations are taken over at the original's chance and pace;
  * aliens grow in buildings and lay Queenspawn eggs;
  * aliens move between neighbouring buildings;
  * alien buildings are spotted on the original's timers;
  * a landing UFO adds at most 100 aliens of each type to a building;
  * a crashed UFO left to self-destruct sends its aliens into the nearest building (#433);
  * the infiltration graph shows the original's 56 days as curves, at the original's scale (#1211, #1537).
* **Relations:** the relation bands match the original (−50 is hostile, −25 unfriendly). The bribe screen and Ufopaedia name the long-term relation, and say "formerly" when the current one has moved away from it (#1457).
* **Bribes and cash settlements:** paying an organisation that asks for a bribe raises its relation by 25, or to 0 from below it, instead of making it a full ally. A cash settlement moves the relation into the next band in the original's steps of 5, so a very hostile organisation can be bought out of hostility. Prices follow the original's formula by difficulty and the organisation's own balance (an organisation in debt no longer asks the minimum), and either payment cancels its pending missions against X-COM.
* **Organisation vehicles:** organisations buy their combat vehicles every hour with their own money, at the original's budget shares and limits, instead of getting made-up fleets for free.
* **Organisation missions and illegal flyers:** attacks, raids, treaties and illegal flyers come from the original's mission tables, which lean more hostile on harder difficulties. At most 10 are pending in the city, and an illegal flyer mission sends at most 2 craft, so the city no longer fills with illegal flyers later in the game (#1714).
* **UFO launches:** after the first one, UFO missions come every 24 to 72 hours, as in the original, instead of every 24 to 96. Destroying the alien Control Chamber brings the original's counterattack: the next launch sends up to 20 UFOs of every type but the probe to attack the city, if the aliens have at least 10 (#263). As in the original, those UFOs don't leave the alien fleet, and the ones that fly home add to it. Destroying the Control Chamber is also what stops the alien fleet growing, as in the original; upstream had picked the Organic Factory.
* **UFOs chase:** as in the original, a UFO flies after the craft it picks to fire at, as long as that craft is armed, then goes back to what it was doing. Unarmed traffic is left alone. Other craft fire at what they pick without chasing it, unless ordered to.
* **Craft targets:** a craft with no attack order picks its target by the original's scores: the nearest hostile craft within reach of its attack mode, with craft already targeting it and better-armed ones first. A crashing UFO is never picked, and organisations that aren't hostile to X-COM leave taxis carrying X-COM agents alone. Each update a craft fires every weapon that's ready, not only the first. An evasive or defensive X-COM craft stops firing at an ordered target that isn't hostile.
* **Firing at buildings:** every ready weapon fires at the tile of the building the original picks, and the building's own walls no longer block the shot.
* **Dimension gates:** the gates start where the original puts them and move each time a new UFO wave is due, not weekly, by up to 2 × week + 15 tiles, as in the original. A craft going through a gate comes out of the linked gate at the start of the next day, as in the original, then heads home or, in the alien dimension, to the first alien building that is open to it. Craft whose target is destroyed go home when no UFO is left (#477, #753, #761).
* **The Overspawn:** Overspawn missions now drop the original's giant creature instead of just attacking. An Alien Mothership flies over a building and leaves the Overspawn on open ground beside it. It then walks from building to building, eating through any walls in its way; each tile it eats counts as an attack on the building's owner and as damage to the city. Every armed craft in the city fires at it, whatever its owner thinks of the aliens. Once it's destroyed, by anyone, the Overspawn Autopsy can be researched straight away, as in the original; there's no body to bring home. It's drawn as the original's draw routine does: it faces 8 ways and turns on the spot an eighth of a turn at a time, goes through a 10-frame walk for each tile it walks, and eats with the original's animation, taking a bite every 12 game ticks (a third of a second). It needs the data extracted again, which the build does.
* **Defence arrays:** a Laser or Plasma Defence Array now shoots down incoming missiles even when the craft carries other weapons too. Before, it only worked if it was the last weapon fitted (#1088). As in the original, it goes for the nearest missile aimed at your own or an allied craft, whoever fired it, and leaves missiles aimed at others alone. It never fires at craft. The original aims only half as far ahead of a crossing missile as it should; the PointDefenceFullLead option (on by default, off in vanilla mode) aims where the missile will be.
* **Road traffic:** cars drive in the right-hand lane, queue behind each other and give way at junctions, as in the original, instead of driving down the middle of the road through each other (#785). They follow the original's curves round corners, read from your `ufo2p.exe`, and slow down for turns. They drive at the original's pace, 2.25 times faster than before, speed up and slow down by their engine's power for their weight, and a car that stops starts off again from standing. A car held up for long on a straight road turns round and finds another way, as in the original. Cars are drawn in their lane rather than a few pixels low on the kerb or footpath, and a crashed Alien Battleship or Mothership rests on the ground instead of half a level into it.
* **Flying pace:** craft and UFOs fly at the original's pace, 2.25 times faster than before across the map. A diagonal step takes half as long again as a straight one, and a climb or descent of a level as long as a straight step, as in the original. Craft speed up and slow down by their engine's power for their weight. As in the original, they cruise at two thirds of full speed, go flat out when chased or retreating, close in on a craft they're attacking and then match its speed at their attack mode's distance, and vary their speed for a couple of seconds after being shot at. A craft turns as in the original: it faces its new way at once, banks round through the original's turn pictures over the first part of the step, and slows on a sharp turn by its weight.
* **Craft under threat:** craft and UFOs circle and back away from armed enemies to keep their attack mode's distance, as in the original, instead of dodging shots by a made-up chance.
* **Civilians:** how many are about goes by the building, its size, the hour and the units in the battle, and rich and poor buildings have their own kinds of people, as in the original. Alien Greys are only in the Food Chamber.
* **Craft armour:** each side of a craft has the original's armour (front, rear and so on were mixed up), and a shot counts against the side it lands on. A shot that breaks a shield does its full damage.
* **Craft teleporters:** a craft with a teleporter jumps away by itself after a hard hit, as in the original.
* **Groups of craft:** with several craft selected in the city view, the others keep to the speed of the first one selected, as the original's group control does, so a group stays together.
* **Dimension gates:** a craft coming through a gate waits while another craft is where it would come out, as in the original.
* **Stuck vehicles:** craft no longer try to land on a pad with part of a building just above it, which left passenger taxis hovering at the Recyclotorium for ever and hired staff waiting there for a ride (#1704). Road vehicles can find their way on the Superhuman city's lower highway, a loop with no ramps, and one that falls onto it crashes and is recovered instead of being stranded there (#1750). Saves are repaired when loaded.
* **Blasts on limbless aliens:** Multiworms, Hyperworms, Brainsuckers and other aliens without limbs have the original's sixth armour slot, which a blast hits one time in six. Re-run the data extractor to get its values.
* **Craft accuracy:** shots spread as in the original: less when the craft is stopped or slow, more at full speed, and seven times as much at a cloaked craft. Targeting modules stack as in the original (the second counts half, the third a third). Weapons reload in a random time around their delay, and guided weapons no longer fire outside their arc. The original's modules widen the spread instead of narrowing it, which looks like a bug; the `TargetingModulesNarrowSpread` option makes them narrow it, and vanilla mode turns it off for the original's rule (#152). Craft pick their target as the original does (the nearest threat, favouring craft attacking them and heavily armed ones, within a range set by their attack mode) and fire every ready weapon at once. Weapon range and aiming ahead of a moving craft follow the original too. Craft attacking a building aim at random parts of it, and defence arrays aim at missiles, the original's way.
* **Organisation purchases:** organisations pick from the whole of their shopping list, and only craft at home count toward a type's limit, as in the original. The original never sells vehicles.
* **Damaged craft:** an X-COM craft with no target heads home when a hit takes it below its attack mode's share of its constitution (75% evasive, 50% defensive, 25% standard, 15% aggressive), with the original's "returning to base as damaged" message.
* **Score:**
  * the "Alien Buildings Destroyed" category;
  * the final score on the end screens;
  * each promotion makes an agent worth 2 more points.
* **Mission briefings:** the briefing screen shows the original's text and picture for each kind of mission, read from your own copy of the game (#549).
* **End of the game:** after the final message, the original's defeat or victory movie plays.
* **Alien takeover:** when the aliens take over an organisation, the original's ALIEN TAKEOVER screen is shown, with its picture, the date, the organisation and the original's text, instead of a one-line notice.
* **Equipment screens:** base stores are listed in the original's order, each weapon followed by its ammo, instead of alphabetically.
* **Alien containment:** when new specimens put containment over capacity, the game pauses until you destroy some, as in the original (#369).
* **Unresearched alien items** show as "Alien Artifact", vehicle ammo included (#735).
* **Vehicle numbers:** X-COM's vehicles are numbered per type, separately from other organisations' (#1404).
* **City damage:** damage done by other organisations is no longer blamed on X-COM (#776).
* **Rebuilding:** buildings are rebuilt as in the original: each time the city starts (on loading a game and after every battle), each organisation restores up to its own rebuilding rate of tiles in its buildings, paying 1000 × each tile's value. X-COM's buildings are rebuilt free. The nightly repair with construction vehicles is gone (#1141).
* **Raids** are sized by the number of vehicles, not of vehicle types (#999).
* **Lost bases:** a message box says when an X-COM base is destroyed (#1198).
* **Equipment templates:** applying one with no suitable clips in stores gives an unloaded weapon, not one that claims to be loaded with 0 rounds.
* **Staff:** scientists and engineers can only be put to work in labs at their own base (#1308). Dismantling a lab with staff in it no longer leaves the lab behind, which gave "Agent not found" errors and crashes once those staff were fired, transferred or killed (#505, #605, #1300). Saves with the problem are cleaned up when they load.
* **Fixes:** many city crashes and wrong behaviours, from issues on the OpenApoc tracker.

**Battles:**
* **Mission score:**
  * killing civilians, allies or your own units lowers the combat rating (#410);
  * live aliens always score;
  * the leadership bonus stops at 0;
  * destroyed equipment isn't counted as lost.
* **Damage:**
  * armour wears down by the original's formula, including aliens' natural armour;
  * a hit that breaks a shield goes through, and shields recharge a point a second in real time;
  * the part a shot hits depends on where on the unit it lands, and on whether the unit is standing, kneeling or lying down;
  * falling more than a level hurts, and falling scenery does the original's damage;
  * hits to a leg or an arm are capped at a third of the unit's health;
  * natural armour is read in the original's body-part order, which had the legs and head swapped;
  * fatal wound chances follow the original;
  * wounded units bleed at the original's rate, 4 times a turn in turn-based play, and medikits heal on their own timer, never past maximum health. In turn-based play a medikit closes a wound but heals no health, as in the original. With a medikit in each hand, two body parts are treated at once.
* **Number of guards:** rolled as in the original, so organisations with few guards rarely send more than their average.
* **Mind shield:** holding one adds 30 psi defence, as in the original, and the bonus wears off slowly once it's put away.
* **Entropy enzyme:** it eats armour first, then carried items (not the aliens' own weapons), then the body, at the original's rate.
* **Entropy launcher:** as in the original, only aliens fire it, and only at living people: X-COM's human and hybrid agents and scientists, police, cultists, politicians, corporate hoods, gangsters and building security. Never at androids or other aliens.
* **Psi attacks by the computer:** aliens with a Mind Bender (Psimorphs and Micronoid Aggregates) choose control, stun or panic, and whom, by the original's scores: the more weapons a target holds, the more it's worth controlling or stunning, and an unarmed one is only worth panicking. They never probe, keep up an attack rather than start another, and in turn-based play attack only on their own turn.
* **Stun and explosions:** stun weapons follow their own rules, and stun builds up to at most 255. Explosions add a separate stun hit.
* **Blast size:** explosions spread as far as in the original. They lose at least a tenth of their power each tile, and diagonal and vertical steps cost what they did in the original. Blasts no longer stop a tile short. Gas only fills tiles where the blast is strong enough. High explosive leaves smoke only where it breaks walls and objects, not a cloud over the whole blast.
* **Sight:** units see as in the original: 25 tiles straight ahead (about 17 diagonally) instead of 20 in a circle, and about 76 degrees either side of where they face instead of 45. A unit counts as seen when the line reaches its eyes, not the middle of its body. A Psimorph sees half as far again, a unit with a cloaking field is seen at half the range, and a Spitter sees units within 16 tiles without a clear line. Smoke blocks sight at the original's rate, and alien gas and stun gas at half that (#356). A line of sight between units is walked as in the original, voxel by voxel, and the same line decides whether a Mind Bender reaches its target, so a unit crouched behind low cover can't use psi on what it doesn't see. In a base defence, aliens still standing in the blocks where the enemy starts no longer keep the battle going.
* **Alien buildings:** a raid on one is won only once its objective is destroyed as well as its aliens killed, with the original's list of objective parts for each building (Spawning Chamber: its Queenspawn and eggs), and the battle ends the moment the last of it goes. Re-run the data extractor to get the new lists.
* **Knocked-out agents:** unless the battle is won, an agent left unconscious at its end is lost, as in the original.
* **Gas:** smoke, alien gas and stun gas spread as in the original. Each tile holds a density of up to 63, shares it with a random neighbour every 2 seconds, and thins as it spreads, instead of lasting a fixed time. Units in gas take the original's dose every second: a little stun from smoke, damage from alien gas, heavy stun from stun gas. In turn-based play the doses come as a unit spends its time units, 25 for a whole turn, as in the original. Stun gas and alien gas also hide units, at half smoke's strength.
* **Burning:** a unit set alight burns at the blast's strength, taking a little less damage each second until it goes out, instead of 5–10 damage a second for 20 seconds. Smoke and gas help put it out.
* **Battle map size:** a building's map is the size the original picks for the number of units in the battle, from its own table, instead of nearly always the smallest that fits. Bigger fights get bigger maps (#1572). Alien buildings use the original's extra filler rooms (the 59ALIEN1 and 60ALIEN2 sectors), which OpenApoc never loaded, so they're the original's 3×3 size. Rooms are laid out as the original does: the required ones largest first, then the rest picked at random by their use counts.
* **Readying a weapon:** with a weapon selected, a right click turns the agent to the spot and raises the weapon without firing, as in the original. It stays raised until the agent moves (#1395).
* **Where units start:** X-COM enters from one side of the map, within 6 tiles of that edge, and moves on to the next side if there's no room, as in the original. Enemies and civilians start well away from that edge, roughly in the far 40% of the map. A squad member who doesn't fit the squad's block goes into a neighbouring one, as in the original. Each unit takes the first free tile found scanning from a random spot in its block to the block's far corner, on any level of the block, and X-COM face the map's centre while everyone else faces away from it, in 8 directions. Units are placed in up to 4 passes, as in the original: a unit that still has no room is left out of the battle instead of being put anywhere on the map, and the battle ends if none of X-COM's units fit. In the aliens' Spawning Chamber the Queenspawn and eggs start in the blocks the original's map marks for them.
* **Battle music:** the music follows the fighting, as in the original (#618). While none of your units can see an enemy, it plays the tense pieces; once one is in sight it switches straight to the action pieces, and it only calms down again after a piece has played for about 26 seconds. Pieces are picked from the original's tables and never repeat back to back. The Action music switch on the in-game Options screen turns the action pieces off. A change of mood fades the music out and the new piece in at the original's rate: about 3 seconds out into action music, 5 into tension.
* **UFO doors:** the Bomber's and Escort's doors now open and close as a unit walks through, like the other UFOs' doors. Their map data didn't say which picture the door opens into (#1351).
* **Base turrets:** they fire a Megapol plasma gun or a disruptor gun with the original's stats, and have its accuracy and armour, instead of much stronger made-up weapons.
* **Starting weapons:** they come loaded, the autocannon with AP rounds, as in the original.
* **Brainsuckers:** a Brainsucker leaping at a moving target leads it over the whole flight, aiming at the top of its head, as in the original (#153). It latches on when it meets a standing unit's head or a kneeling or prone unit's body, from any direction. A miss no longer stuns it: it drops and lands. In turn-based play a leap costs a fifth of its time units.
* **Explosive rounds:** an HE round, rocket or other explosive that hits a unit deals it a direct hit as well as its blast, centred on the unit, as in the original. Before, only the blast went off, so HE did about half the original's damage and a Multiworm took twice as many hits (#1216). A blast now deals its full strength where a unit stands, with no random roll, to a random body part, as in the original.
* **Ufopaedia armour pages:** they show the set's total weight and each piece's protection, as the original does, instead of nothing (#428).
* **Firing accuracy:** the health, both-hands and Brainsucker penalties follow the original.
* **Ducking behind cover:** in real time, and in turn-based play for the computer's units on their turn, a unit on the normal behaviour setting that holds its spot behind cover (the tile the original's search picks) and sees an enemy pops up to fire, kneeling if that's enough to get a line of fire and standing if not. When it has nothing left to shoot it ducks back down, kneeling, or lying down behind low cover if its stance is set to prone or kneeling. About a second and a half after the enemy is gone it goes back to the stance you set. This is the original's "normal" behaviour, which aliens use too. In real time, when it can't fire from its spot it steps out to the next tile that can. Once it has held its spot for a while after the fight, it steps back into that tile before going on where you sent it.
* **Picking a target:** units choose whom to fight by the original's scores, favouring the nearest enemy, the one they're already fighting, one that's targeting them, and above all the one you ordered them to attack. A unit behind cover doesn't take on an enemy it can't see, even if the rest of the squad can. As in the original, an alien with an Entropy launcher fires it only at X-COM's agents and scientists, police, cultists, politicians, corporate hoods, gangsters and security, never at androids, Greys, civilians or the corporate boss.
* **Facing the threat:** an alert unit with nothing to do turns to face the enemy it was ordered to attack, its target, where it was just shot from, the nearest enemy it sees, or the nearest enemy its side sees that can see it, in that order, as in the original. This applies in real time, and in turn-based play for the computer's units on their turn. As in the original, it doesn't make a turn of one eighth while lying down, or towards a target that is lying down or large.
* **Getting out of fire and gas:** a unit standing still in fire, or in gas thick enough to harm it, runs to a nearby clear tile and stays there, as in the original. A unit that has stepped out of cover to fire goes back when it's hit.
* **Evasive and aggressive agents:** the behaviour setting now does what it did in the original, in real time. In turn-based play, as in the original, only the computer's units use it, on their own turn; your agents do what you tell them.
  * An evasive agent facing an enemy falls back, at a run, to the best spot near it to fight from, picked by the original's own search. That's a tile next to cover that hides it from the enemies facing it, not far from where you sent it. It runs whenever it moves in a fight, without changing the movement mode you set.
  * An aggressive agent you've ordered to attack an enemy (right-click) goes after it until it can shoot, then stops and fires.
  * Any agent ordered to attack an enemy it can't shoot from where it stands now moves towards it; before, it just stood there.
  * After you give an order in a fight, the agent follows it for a moment before its setting takes over again: 1.7 seconds when evasive, 2.8 normal, 3.9 aggressive.
  * A normal agent in a fight moves to the best spot next to it and holds it while it has an enemy. If it has no line of fire from there, it steps out to the next tile that has one, fires, and runs back when there's nothing left to shoot. Once the fight is over it walks back to where you sent it.
* **Morale:**
  * wounds and deaths change morale as in the original;
  * units panic at morale 30 or less;
  * the panic, freeze or berserk state depends on how low morale is;
  * Multiworm eggs, Chrysalises, Queenspawn and base turrets freeze instead of panicking.
* **Difficulty:** aliens and other units the battle creates get more health, reactions, stamina, accuracy, psi and natural armour on harder difficulties, as in the original.
* **Time units:**
  * a fatal leg wound costs 10 TU each turn, and a unit never has fewer than 10;
  * a new turn-based battle starts every unit with a quarter of its TU, so the side that doesn't move first reacts weakly on the first turn;
  * stamina comes back at the start of each turn by the original's formula, much faster than before, and less for the TU spent.
* **After a battle:** bravery improves by the original's rule. Speed doesn't improve, because the original loses that gain.
* **Promotions:** at most 7 a battle, best combat rating first and none below 5, with the original's ratio of each rank to the one above. A rookie needs a rating of 9 or more.
* **Firing at a seen target:** a unit ordered to attack a unit it can see fires even over low cover, and the shot hits the cover, as in the original (#357). It still won't shoot through its own side's units.
* **Targets half behind a wall:** a unit can be targeted when any part of its body can be shot at, not only its middle. Before, a Multiworm lying across a doorway or with its tail through a wall, or an enemy under the low end of a staircase, couldn't be targeted at all (#1403, #1448, #1353). The shot then flies at the part that can be hit. This is a fix, not from the original.
* **AI grenades:** before throwing an explosive, the AI checks what the blast would do at the target and holds back if it would hit its own side, as the original does by stance (#340).
* **Reaction fire:** in turn-based play a reacting unit fires once and hands the turn back, as in the original, instead of firing until a TU limit runs out. This also stops Hyperworms biting endlessly (#1324).
* **Evasive units in reactions:** in turn-based play a unit set to evasive doesn't return fire when it reacts on the other side's turn; it turns to face the enemy instead, as in the original. Normal and aggressive units still fire.
* **Enemies that wouldn't shoot:** a computer unit under fire that decided to kneel or go prone never actually changed stance, and kept deciding the same thing instead of attacking. In turn-based play this could leave aliens watching your agents for several turns without firing. Fixed: the stance change is made and the unit goes on to attack. Aliens also no longer rate a weapon useless against armour (such as a brainsucker launcher) and run past an agent they could hit.
* **What enemies attack with:** in the original, the computer's units only use the weapons and grenades in their hands, never anything from their packs, and they never use medikits. OpenApoc's AI picks from the whole pack. That's now an option, "Enemy AI uses weapons and grenades from its whole inventory", on the Battlescape tab of More Options: on by default, off in vanilla mode.
* **Matching rules:** who gets to react, recovery each second and psi attack chances were checked against the original and already matched.
* **Move orders:** a unit no longer stops short of a tile that has a long way round, or takes a far longer route than it needs (#1327, #1023). The route is now searched over the whole map, and the TU preview uses the same search. This is a fix, not from the original.
* **Stairs:** a unit can no longer step off the top of a staircase on to the ground under the upper flight or landing, or back up (#1352, #1465, #502). Steps within a level follow the original's rule: a rise of more than 21/40 is refused, and so is a drop of more than that where the head would hit a floor above.
* **Steps:** a diagonal step needs the floors of all four tiles it cuts across to be level, so units no longer cut corners over kerbs and the edges of stairs. Large units check each pair of tiles of their footprint, flying units keep to the same step rules within a level (and go up or down a level for a bigger step), and a walker stepping off a gravlift can't drop more than 21/40, all as in the original.
* **Fixes:** several battle crashes, units getting stuck, a destroyed turret's gun turning up in base stores, and falling map parts skipping floors and leaving the map (#782).
* **What enemies hear and remember:** a side remembers where it last saw or heard each enemy, from shots, footsteps and blasts, for as long as the original does (about 23 seconds for one that stood still or fired). Alien squads usually go to the nearest one.
* **Turning to gunfire:** your units that stand still turn to face an enemy who fires within 10 tiles, if they have a line to them.
* **Squad tactics:** alien and guard squads are careful or bold. Careful ones walk and fire snap shots, bold ones run and fire aimed shots.
* **Squad formations:** squads surround a place, go there in single file or spread out around it, as in the original. Orders you give to a group keep OpenApoc's formation.
* **Map of danger:** each side rates how dangerous every part of the map is. Squads with nobody to go after keep clear of danger, and so do some of those going after an enemy.
* **Poppers and Brainsuckers:** near an enemy, a Popper blows up by chance, the sooner the more harm it would do. In turn-based reactions a Popper can blow up and a Brainsucker can leap.
* **Firing with friends in the line:** a unit decides whether to fire past its own side by the original's rule.
* **Alien reinforcements** arrive one at a time on a pad, with the original's timing and unit limit.
* **Guards** carry better weapons as their organisation's technology allows, and the computer's units reload whatever your auto-reload option says.
* **Aborting a mission:** agents who are knocked out, in a fight, or in an enemy's sight are left behind, as in the original. How far they are from an exit no longer matters.
* **Dimension Gate:** destroying a corner of the gate brings down the diagonal pieces next to it.
* **Shorter computer turns:** in turn-based play the computer's hidden turns run as fast as your computer can, and a turn ends sooner after the last action. Several causes of turns that never ended are fixed.
* **How a battle ends:** as in the original (#1736):
  * Taking control of the last enemy wins the battle, and the controlled unit stays yours to the end.
  * A live Queenspawn keeps the fight going, while eggs, Chrysalises and base turrets don't count.
  * A decided battle ends about 1.4 seconds after the last shot and explosion are over, instead of 4 seconds. It goes on if an enemy is back on its feet by then.
  * At the end, every unit under mind control is knocked out and returns to its own side. So a controlled alien is captured alive, and an agent the aliens controlled comes home knocked out instead of being lost.

**Controls and window** (conveniences, not from the original):
* **Selecting units with a box:** in real-time battles, hold the left button and drag to select up to six of your units. They are marked as the box reaches them, and Ctrl adds to the selection.
* **Zoom:** the mouse wheel zooms the city map in and out around the mouse, from half size to three times. In battle the wheel changes which floors are shown, and Ctrl and the wheel zoom (the wheel alone zooms if the "vertical scroll" option is off).
* **Alt+Enter** switches between a window and full screen. **Alt+F4** quits.
* **No console window:** on Windows the game starts without the black console window. The log is still written to the log file.
* **UI scale:** the game's screens are drawn 20% larger by default. Change it under More Options > General (50% to 300%, 100% is the original size); it takes effect after a restart. It is `Framework.Screen.UIScale` in the settings file.
* **More Options in tabs:** the screen is wider and split into Battlescape, Cityscape, Interface, Tweaks and General tabs, with one long list per tab. The number options on the Tweaks tab (tile repair, repair cost) now show their arrows and names; before, they were cut off.


> OpenApoc is an open-source re-implementation of the original [X-COM: Apocalypse](https://www.ufopaedia.org/index.php/Apocalypse), that requires the original files to run, licensed under the GPL3 and written in C++ / SDL2. It was originally founded by PmProg in July 2014, and has since grown a significant [community](https://www.ufopaedia.org/index.php/Credits_(OpenApoc)).

[![Windows Build Status](https://img.shields.io/appveyor/build/OpenApoc/openapoc?branch=master&label=AppVeyor%20Windows&logo=appveyor&logoColor=ffffff&labelColor=282828)](https://ci.appveyor.com/project/openapoc/openapoc/branch/master)
[![Openapoc issues](https://img.shields.io/github/issues-raw/OpenApoc/OpenApoc?color=1182c3&logo=GitHub&labelColor=282828)](https://github.com/openapoc/openapoc/issues)
[![Translate OpenApoc](https://img.shields.io/badge/Translate-Openapoc-blue.svg)](https://www.transifex.com/x-com-apocalypse/apocalypse/)
[![OpenApoc GPL3 license](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://github.com/OpenApoc/OpenApoc/blob/master/LICENSE)
[![Openapoc Discord](https://img.shields.io/discord/142798944970211328?label=Discord&logo=discord&logoColor=ffffff&labelColor=7289DA&color=2c2f33)](https://discord.gg/f8Rayre)

<p align="center"><img src="https://i.imgur.com/XxudxVj.jpg"/></p>

## Table of Contents

* [This fork: closer to the original game](#this-fork-closer-to-the-original-game)
* [Copyright](#copyright)
* [Key Features](#key-features)
* [What's left to finish?](#whats-left)
* [Contribute and FAQ](#contribute-and-faq)
* [Building](#building)
  * [Building on Windows](#building-on-windows)
  * [Building on Linux](#building-on-linux)
  * [Building on macOS](#building-on-macos)  
* [OpenApoc Coding Style](#openapoc-coding-style)
* [How to setup OpenApoc](#how-to-setup-openapoc)
* [Contact us](#contact-us)


## Copyright
All rights for the original game and its resources belong to their respective owners.
We do not encourage and do not support any form of illegal usage of the original game.
We strongly advise to purchase the original game on STEAM or another platform of your choosing.
Pirated disc images and archives are not supported and will cause issues such as crashes and map problems with OpenApoc.

## Key Features

* [![Julian Gollop](https://img.shields.io/reddit/user-karma/combined/JulianGollop?style=social)](https://www.reddit.com/user/JulianGollop/) "Yes, I am aware of the openApoc project and I very much do support it." — [Julian Gollop, Reddit AMA (2017)](https://www.reddit.com/r/PhoenixPoint/comments/60tn6x/i_am_the_designer_of_xcom_and_phoenix_point_ask/)
* Full modding capability - You can add or change almost anything!
* Options for modding that allow opportunity to make OpenApoc:
  * More balanced
  * More diverse
  * More immersive
* Human-Readable Savegame editing - It's all XML in a ZIP archvive so you can edit/tweak in progress games to your liking!
* Support for modern screen resolutions and display scaling at a silky smooth 60fps
* Added a 'More Options' menu that allows players to select dozens of new optional improvements and enhancements
* Added a full debug system ([Hot Keys](https://github.com/OpenApoc/OpenApoc/blob/master/README_HOTKEYS.md), etc.)
* Port the game to any platform you like (Windows, Linux, Etc.)
* Added a Skirmish Mode for quick fights and custom battles (Experimental)
* The new engine has ample opportunities for expansion and refinements including:
  * High FPS
  * Smooth sound playback with none of the pop/clicks/stutters of the original game
* The potential to add cut and missing features from the Original Game - some of these are already included even at current Alpha state or with the handful of mods already available!

## What's left?

1. [TO HAVE A TRULY PLAYABLE ALPHA STATE](https://github.com/OpenApoc/OpenApoc/issues/263)
2. [TO REACH A BETA STATE (All core Original Game features implemented)](https://github.com/OpenApoc/OpenApoc/issues/264)
3. [TO REACH OPENAPOC RELEASE 1.0 (Final polishing and testing to match or exceed Original Game state)](https://github.com/OpenApoc/OpenApoc/issues/265)
4. [Modding Functions, Extra Features, Enhancements and Quality of Life Updates](https://github.com/OpenApoc/OpenApoc/issues/941)


## Contribute and FAQ

Please use [Discord](https://discord.gg/f8Rayre) for contributing and FAQ.
> You can support the project by testing, translating, modding, drawing, modeling, concepting etc.


## Building

OpenApocalypse is built leveraging a number of libraries - to provide needed functionality (and save us the time of implementing it badly ourselves). 
Note: The following libraries will be fetched and built with vcpkg in a later step, ensuring you get the correct version.

* [SDL2](https://www.libsdl.org)
* [Boost](https://boost.org) - We specifially use the 'locale' library, used for localisation, 'algorithm' for some small stuff in string handling, 'program-options' for settings management, 'date-time' for some formatting, and parts of 'UUID' and 'CRC' for their hash functions and some temporary filename stuff.
* [Qt](https://www.qt.io/) - needed for the launcher, can be disabled with 'BUILD_LAUNCHER'.
* [Libunwind](https://nongnu.org/libunwind/download.html) - debug backtracing on linux - not needed on windows.
* [LibVorbis](https://xiph.org/vorbis/) - Ogg vorbis music decoder library.

The following libraries are also used, but are shipped as submodules in the repository and directly included in the build, so you don't need to install these dependencies to build or use OpenApoc.

* [GLM](https://glm.g-truc.net) - Math library.
* [libsmacker](https://sourceforge.net/projects/libsmacker/) - Decoder for .smk video files.
* [lodepng](https://github.com/lvandeve/lodepng) - Reading/writing PNG image files.
* [miniz](https://github.com/richgel999/miniz) - Zlib-comptible compression library.
* [physfs](https://icculus.org/physfs/) - Library for reading data from .iso files or directory trees (Note: We use a patched version, available on [GitHub](https://github.com/JonnyH/physfs-hg-import/tree/fix-iso) - required to read the .iso files we use).
* [pugixml](https://pugixml.org) - XML library used for reading/writing the game data files.
* [fmtlib](https://github.com/fmtlib/fmt) - A c++ string formatting library - proposed for c++20 standard.
* [magic_enum](https://github.com/Neargye/magic_enum) - Header-only C++17 library provides static reflection for enums, work with any enum type without any macro or boilerplate code.


### Building on Windows

* Install [Visual Studio](https://visualstudio.microsoft.com/vs/) (2017 or later) with "Desktop Development with C++" workload.
* Install a Git client eg. [Github Desktop](https://desktop.github.com/).
* Checkout OpenApoc from GitHub.
* If you are using the GitHub Desktop client, the submodules should already be setup at first checkout. If not, or if the submodules have been updated, run the following commands in the 'git shell' from the root of the OpenApoc repository. This should reset the submodule checkouts to the latest versions (NOTE: This will overwrite any changes to code in the dependencies/ directory).

```cmd
git submodule update --init --recursive
```

* All the other dependencies (Boost, SDL2, Qt) need to be supplied separately. Install [Vcpkg](https://github.com/Microsoft/vcpkg) and integrate with Visual Studio. If you'd rather install them manually, run the following command:

  * For x64 builds:

```cmd
vcpkg --triplet x64-windows install sdl2 boost-locale boost-program-options boost-uuid boost-crc qt-base6-dev libvorbis
```

  * For x86 builds:

```cmd
vcpkg --triplet x86-windows install sdl2 boost-locale boost-program-options boost-uuid boost-crc qt-base6-dev libvorbis
```

  * For list of all supported by Vcpkg architectures: `vcpkg help triplet`

* Copy the original XCom:Apocalypse .iso file into the "data/" directory. This could also be a directory containing all the extracted files from the CD, and it should be named the same (IE the directory should be data/cd.iso/). This is used during the build to extract some data tables.
* Open the OpenApoc directory in Visual Studio (if you don't have an Open Folder option, generate a project with [CMake](https://cmake.org/)).
* Set your configuration to x64-Release or x86-Release (must match your Vcpkg dependencies). Release is recommended as Debug is very slow.

* Visual Studio should automatically detect and configure CMake appropriately. If you didn't integrate Vcpkg, you will need to manually add it to your CMake Settings file:
  * Visual Studio 2017:

```json
"variables": [
    {
        "name": "CMAKE_TOOLCHAIN_FILE",
        "value": "<path to vcpkg>\\scripts\\buildsystems\\vcpkg.cmake"
    }
]
```
  * Visual Studio 2019: Build > CMake Settings > Toolchain file > `<path to vcpkg>\\scripts\\buildsystems\\vcpkg.cmake`

* Build OpenApoc. This will take a while on the first build, especially if Vcpkg hasn't installed all the dependencies yet. If you get errors, clear your cache from the Project/CMake menu and try again.
* When running OpenApoc from the Visual Studio UI, the working directory is set to the root of the project, so the data folder should already be in the right place. If you want to run outside of Visual Studio, you need to copy the whole 'data' folder (including the cd.iso file) into the folder openapoc.exe resides in.


### Building on Linux

(Tested on Ubuntu 22.04 and 24.04)

depending on your Linux-distro:

* On Ubuntu, install the following packages:

```sh
sudo apt-get install libsdl2-dev cmake build-essential git libunwind8-dev libboost-locale-dev libboost-program-options-dev qt6-base-dev libvorbis-dev
```

* On Mageia, install the following packages as root:

```sh
urpmi "cmake(sdl2)" libstdc++-static-devel boost-devel boost unwind-devel task-c++-devel cmake git qt6-devel libvorbis-devel
```

* On Fedora or other RedHat distro, install the folowing packages as root:

```sh
yum groupinstall "Development Tools" "Development Libraries"
yum install git SDL2-devel cmake libunwind-devel qt6-qtbase-devel libvorbis-devel
```



* Checkout OpenApoc from GitHub (this will create a new folder names 'OpenApoc') :
```sh
git clone https://github.com/OpenApoc/OpenApoc.git
```

* Fetch the dependencies from git with the following terminal command (run from the just-created OpenApoc folder).

```sh
git submodule update --init --recursive
```

* Put the original disc image in the 'data' directory under the repository root, or point the build at it directly with `-DCD_PATH=/path/to/image`. The build extracts some data tables from the image, so an installed game directory on its own is not enough. A Steam `cd.iso` works as-is (on Linux, install it with Steam Play enabled). A GOG install ships `XCOM.cue` plus `XCOM.BIN` rather than an ISO; either rename `XCOM.cue` to `cd.iso` and copy `XCOM.BIN` next to it, or leave the names alone and configure with `-DCD_PATH=/path/to/XCOM.cue` (point at the cue sheet, not the directory that contains it). The image must include the audio tracks: the runtime opens `music` from it, and an image without them starts with sound disabled.

```sh
cp /path/to/cd.iso data/

# or, from a GOG BIN/CUE pair:
cp /path/to/XCOM.cue data/cd.iso
cp /path/to/XCOM.BIN data/
```

* Create a subdirectory ('build' in this example) in the OpenApoc checkout directory, and from that use cmake to configure OpenApoc.

```sh
cd /path/to/OpenApoc
mkdir build
cd build
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ..
```

* This cmake command will fail if we're missing a dependency, or your system is for some other reason unable to build - if you have any issues please contact us (see above for links).
* Build the project with the following command.

```sh
make -j4
```

* This should create a directory 'bin' under the build directory, with the 'OpenApoc' executable file. OpenApoc by default expects the data folder to be in the current working directory, so running the executable from the root of the git checkout should work.

```sh
./build/bin/OpenApoc
```


### Building on macOS

(Tested on macOS Sequoia 15.6 (24G84))

* On macOS, install the [Homebrew](https://brew.sh):

```sh
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
```

* Checkout OpenApoc from GitHub:

```sh
git clone https://github.com/OpenApoc/OpenApoc.git
```

* Fetch the dependencies from git with the following terminal command (run from the just-created OpenApoc folder):

```sh
cd /path/to/OpenApoc
git submodule update --init --recursive
```

* Use the homebrew install the following dependencies:

```sh
brew install cmake boost pkg-config sdl2 qt@6 libvorbis
```

* Add the Qt install to path.

* If using zsh (MacOS default since Catalina 10.15):
```sh
echo 'export PATH="/opt/homebrew/opt/qt@6/bin:$PATH"' >> ~/.zprofile
```
* Or if using bash:
```sh
echo 'export PATH="/opt/homebrew/opt/qt@6/bin:$PATH"' >> ~/.bashrc
```

* Put the original disc image in the 'data' directory under the repository root, or point the build at it directly with `-DCD_PATH=/path/to/image`. The build extracts some data tables from the image, so an installed game directory on its own is not enough. A Steam `cd.iso` works as-is. A GOG install ships `XCOM.cue` plus `XCOM.BIN` rather than an ISO; either rename `XCOM.cue` to `cd.iso` and copy `XCOM.BIN` next to it, or leave the names alone and configure with `-DCD_PATH=/path/to/XCOM.cue` (point at the cue sheet, not the directory that contains it). The image must include the audio tracks: the runtime opens `music` from it, and an image without them starts with sound disabled.

```sh
cp /path/to/cd.iso data/

# or, from a GOG BIN/CUE pair:
cp /path/to/XCOM.cue data/cd.iso
cp /path/to/XCOM.BIN data/
```

* Create a subdirectory ('build' in this example) in the OpenApoc checkout directory, and from that use cmake to configure OpenApoc.

```sh
cd /path/to/OpenApoc
mkdir build
cd build
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ..
```

* This cmake command will fail if we're missing a dependency, or your system is for some other reason unable to build - if you have any issues please contact us (see above for links).
* Build the project with the following command:

```sh
make -j4
```

* This should create a directory 'bin' under the build directory, with the 'OpenApoc' executable file. OpenApoc by default expects the data folder to be in the current working directory, so running the executable from the root of the git checkout should work.

```sh
cd ..
open ./build/bin/OpenApoc.app
```


## OpenApoc Coding Style

https://www.ufopaedia.org/index.php/Coding_Style_(OpenApoc)
>This document specifies the guidelines for writing and formatting the c++ code that forms the core of OpenApoc.


## How to setup OpenApoc

OPENGL 2.0 SUPPORTIVE VIDEO CARDS ARE REQUIRED

WINDOWS USERS: You will require the LATEST Visual C++ Redistributable obtained from windows update to run OpenApoc
https://docs.microsoft.com/en-US/cpp/windows/latest-supported-vc-redist?view=msvc-170

Simple steps to play OpenApoc on Windows right now
(Keep in mind that it is ALPHA - this means bugs, crashes and not all features implemented, use our bug-tracker at https://github.com/OpenApoc/OpenApoc/issues to report bugs and navigate known ones)

1) Download the OpenApoc core files from https://github.com/OpenApoc/OpenApoc/releases
- For experimental builds visit  https://ci.appveyor.com/project/OpenApoc/openapoc/history
- If you see a green bar next to the latest build then you can download it, click a build that is green, or use "Show More" to list all builds
- Click ARTIFACTS (Currently only Windows x64)
- Download the option that ends with a ".exe" (and without "debug" in it)
- Run the downloaded exe installer, this will guide you through the installation
- Use "portable install" if you want saves and settings to remain in the install directory

2) Acquire the original X-Com Apocalypse CD-ROM and create an ISO Image of that, or use Steam's "cd.iso" or GOGs "xcom.cue"/"xcom.bin"
- If you have already specified the "cd.iso" location in the installer, you don't need to do this step
- You need have all files in the disc ISO file including MUSIC so only legit ISOs will work and not torrents that often lack the music
- If the disc image is in .iso format, rename it to "cd.iso"
- We also support the GOG .cue / .bin files!

3) Put cd.iso (image or folder) into the "data" folder under the specified OpenApoc install folder
- If you have already specified the "cd.iso" location in the installer, you don't need to do this step
- To use GOG .cue/.bin you rename the XCOM.cue file to "cd.iso", put that in the OpenApoc data folder, then put the XCOM.BIN, without renaming it, into the data folder too

4) Run and enjoy!

Linux and macOS users: After compiling (see [Building on Linux](#building-on-linux) or [Building on macOS](#building-on-macos) above), copy `cd.iso` into the `data/` directory and run the executable from the repository root.


## Contact us

* We have a [Discord](https://discord.gg/f8Rayre) — MOST ACTIVE PLACE FOR ALL THINGS OPENAPOC!
* We have a [Youtube](https://www.youtube.com/c/OpenApoc) channel.

## Unofficial and Community Contacts

* We have a [Facebook](https://www.facebook.com/openapoc) page.
* We have a [Reddit](https://reddit.com/r/openapoc) page.
* All VK Presence is currently unofficial
