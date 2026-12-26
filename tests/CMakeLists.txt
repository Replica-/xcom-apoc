PROJECT (OpenApoc_Tests CXX C)

set (TEST_LIST test_rect test_voxel test_tilemap test_rng test_images
		test_unicode test_colour test_backtrace test_strings
		test_gravlift_lineoffire test_zero_cost_map_part test_squad_assignment
		test_sight_line test_tile_line test_road_traffic test_gunfire test_danger_map test_formation test_shot_line test_hit_side test_steer)

foreach(TEST ${TEST_LIST})
		add_executable(${TEST} ${TEST}.cpp)
		# Just add all libs?
		target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
				OpenApoc_GameState)
		target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
		add_test(NAME ${TEST} COMMAND ${TEST}
				--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)
endforeach()

# test_serialize requires args so needs to be slightly separate
set(TEST test_serialize)
add_executable(${TEST} ${TEST}.cpp)
# Just add all libs?
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST}_difficulty0 COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_lab_assignment requires args (same as test_serialize)
set(TEST test_lab_assignment)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_staff_orders requires args (same as test_serialize): the hire/fire and transfer
# screens' staff orders, then the city for some days, checking every agent reference
set(TEST test_staff_orders)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_gravlift_lof and test_gravlift_ai_battle are manual investigation
# harnesses that boot a real battle in one of the base game's grav-lift tilesets
# to exercise the real voxel/AI code paths, which needs the fully extracted
# tileset/map/gamestate data CI's minimal cd.iso does not provide. They are
# deliberately not add_test()-ed; build and run them by hand (see the header
# comment in each .cpp for arguments).
set(TEST test_gravlift_lof)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

set(TEST test_gravlift_ai_battle)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Readying a weapon with a right click (#1395) in a real battle; needs the full game data,
# so it is run by hand like the harnesses above.
set(TEST test_ready_weapon)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Move routes against an exhaustive search (#1327, #1023) in real battles; needs the full game
# data, so it is run by hand.
set(TEST test_battle_paths)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# The stairs bugs (#1352, #1465, #502): dumps a battle's staircases and the moves around them;
# needs the full game data, so it is run by hand.
set(TEST test_battle_stairs)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Holes in the bottom floor (#782): blows up level 0 ground and drops items into the holes; needs
# the full game data, so it is run by hand.
set(TEST test_battle_hole)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# UFO doors (#1351) in real UFO battles; needs the full game data, so it is run by hand.
set(TEST test_ufo_doors)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Defence arrays shooting down missiles (#1088) in the city; needs the full game data.
set(TEST test_point_defence)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Manual diagnostic harness for issue #647, run by hand against its
# attached savegame; deliberately not add_test'd.

# Standalone harness, run by hand against a savegame; deliberately not add_test'd.
set(TEST test_mission_end_recheck)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# Standalone harness for crashed vehicle recovery throughput. Not wired to
# add_test: it is a manually-run before/after comparison, not a regression gate.
set(TEST test_crashed_vehicle_recovery)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# Standalone harness for stuck city vehicles and people, run by hand on a save.
set(TEST test_stuck_vehicles)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# Standalone harness: renders the city view in a hidden window and saves screenshots of traffic.
set(TEST test_traffic_view)
add_executable(${TEST} ${TEST}.cpp)
if(MINGW)
	find_package(SDL2 CONFIG REQUIRED)
	target_link_libraries(${TEST} SDL2::SDL2main SDL2::SDL2)
endif()
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_Forms
		OpenApoc_GameState OpenApoc_GameUI)

# Standalone harness: plays the skirmish screen, a Brainsucker's leap or a dogfight in a hidden
# window and saves screenshots.
set(TEST test_play_view)
add_executable(${TEST} ${TEST}.cpp)
if(MINGW)
	find_package(SDL2 CONFIG REQUIRED)
	target_link_libraries(${TEST} SDL2::SDL2main SDL2::SDL2)
endif()
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_Forms
		OpenApoc_GameState OpenApoc_GameUI)

# test_city_dimension_gate requires args (same as test_serialize)
set(TEST test_city_dimension_gate)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_org_relations requires args (same as test_serialize)
set(TEST test_org_relations)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_original_rules requires args (same as test_serialize): checks rules changed to match
# the original game (training, vehicle numbering)
set(TEST test_original_rules)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_base_defense_abort requires args (same as test_serialize); it also links
# OpenApoc_GameUI/OpenApoc_Forms to construct CityView headlessly and prove it survives
# a null current_base.
set(TEST test_base_defense_abort)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState OpenApoc_GameUI OpenApoc_Forms)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_more_options builds the More Options screen headlessly (no window, no audio) and checks
# its tabs, row sizes and UI scale buttons.
set(TEST test_more_options)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState OpenApoc_GameUI OpenApoc_Forms)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_battle_music checks the battle music against the original's tables and rules
set(TEST test_battle_music)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
# The playlists come from the base mod's data, found through the mod path
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data
		--Game.ModPath=${CMAKE_SOURCE_DIR}/data/mods)

# test_overspawn checks the Overspawn headlessly (no window, no audio)
set(TEST test_overspawn)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_aequip_after_raid clicks through agents on the equipment screen after a raid (#588); it
# needs a window (OPENAPOC_HIDDEN_WINDOW=1), so it is run by hand
set(TEST test_aequip_after_raid)
add_executable(${TEST} ${TEST}.cpp)
if(MINGW)
	find_package(SDL2 CONFIG REQUIRED)
	target_link_libraries(${TEST} SDL2::SDL2main SDL2::SDL2)
endif()
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_Forms
		OpenApoc_GameState OpenApoc_GameUI)

# test_box_select drags selection boxes over a battle; it needs a window, so it is run by hand
set(TEST test_box_select)
add_executable(${TEST} ${TEST}.cpp)
if(MINGW)
	find_package(SDL2 CONFIG REQUIRED)
	target_link_libraries(${TEST} SDL2::SDL2main SDL2::SDL2)
endif()
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_Forms
		OpenApoc_GameState OpenApoc_GameUI)

# test_projectile_save saves and loads with shots in flight in the alien dimension (#1307, #1106)
set(TEST test_projectile_save)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate ${CMAKE_BINARY_DIR}
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# The end of the game: each alien building in turn to the victory; needs the full game data, so
# it is run by hand.
set(TEST test_campaign_end)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# The original's battle AI (duck and pop from cover) in a real battle; needs the full game data,
# so it is run by hand.
set(TEST test_battle_ai)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)
