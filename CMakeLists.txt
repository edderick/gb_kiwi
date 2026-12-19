cmake_minimum_required(VERSION 3.8)
project(GB_Kiwi)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${GB_Kiwi_SOURCE_DIR}/cmake")
set(BIN_DIR ${GB_Kiwi_SOURCE_DIR}/bin)

if (${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU" OR ${CMAKE_CXX_COMPILER_ID} STREQUAL "Clang")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -pedantic")
	set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS} -g")
	set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS} -O2")
elseif (${CMAKE_CXX_COMPILER_ID} STREQUAL "MSVC")
	if (CMAKE_CXX_FLAGS MATCHES "/W[0-4]")
		string(REGEX REPLACE "/W[0-4]" "/W4" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
	else()
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4")
	endif()
endif()

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)

set(GBA_SOURCES Gba.cpp GbaCpu.cpp GbaVideo.cpp GbaBios.cpp)

add_executable(GB_Kiwi
    gb.m.cpp
    Controls.cpp
    GbcPalette.cpp
    ${GBA_SOURCES}
    cpu.cpp 
    Apu.cpp
    Memory.cpp 
    Bootstrap.cpp 
    Cart.cpp
    Mbc3Clock.cpp
    Graphics.cpp)

target_link_libraries(GB_Kiwi ${SDL2_LIBRARY} Threads::Threads)
target_include_directories(GB_Kiwi PRIVATE ${SDL2_INCLUDE_DIR})
install(TARGETS GB_Kiwi RUNTIME DESTINATION ${BIN_DIR})

option(BUILD_TESTING "Build the CPU unit tests" OFF)
if (BUILD_TESTING)
	find_package(GTest CONFIG REQUIRED)
	enable_testing()
	string(REPEAT "0" 32768 TEST_ROM_CONTENT)
	set(TEST_ROM_PATH "${CMAKE_CURRENT_BINARY_DIR}/cpu-test-rom.bin")
	file(GENERATE OUTPUT "${TEST_ROM_PATH}" CONTENT "${TEST_ROM_CONTENT}")

	add_executable(GB_Kiwi_tests
		test/cpu.t.cpp
		test/lcd.t.cpp
		test/cgb.t.cpp
		test/gba.t.cpp
		test/audio.t.cpp
		test/timing.t.cpp
		Controls.cpp
		GbcPalette.cpp
		${GBA_SOURCES}
		test/cartridge.t.cpp
		Graphics.cpp
		cpu.cpp
		Apu.cpp
		Memory.cpp
		Bootstrap.cpp
		Cart.cpp
		Mbc3Clock.cpp)
	target_compile_definitions(GB_Kiwi_tests PRIVATE
		TEST_ROM_PATH="${TEST_ROM_PATH}"
		RED_ROM_PATH="${CMAKE_CURRENT_SOURCE_DIR}/res/Pokemon Red.gb"
		TTT_ROM_PATH="${CMAKE_CURRENT_SOURCE_DIR}/res/ttt.gb")
	target_include_directories(GB_Kiwi_tests PRIVATE ${SDL2_INCLUDE_DIR})
	target_link_libraries(GB_Kiwi_tests PRIVATE GTest::gmock_main ${SDL2_LIBRARY})
	set(CGB_ACID2_ROM "" CACHE FILEPATH "Optional path to cgb-acid2 v1.1")
	if (CGB_ACID2_ROM)
		target_compile_definitions(GB_Kiwi_tests PRIVATE CGB_ACID2_ROM="${CGB_ACID2_ROM}")
	endif()
	add_test(NAME cpu COMMAND GB_Kiwi_tests)
endif()
