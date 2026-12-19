GB_Kiwi
=======

A Game Boy and Game Boy Color emulator written in C++ with experimental Game Boy Advance support.

How to Build
------------

Use CMake 3.8 or newer and a C++17 compiler with filesystem support.
Run these commands from the repository root:

```
mkdir -p build && cd build
cmake -G "Unix Makefiles" ../
make 
make install 
cd ..
```

This will create the binary file bin/GB_Kiwi

Running
-------

From the installed binary directory, run `./GB_Kiwi ../res/Tetris.gb` or
`./GB_Kiwi "/path/to/game.gbc"`. For Game Boy and Game Boy Color cartridges, the header selects the hardware
mode automatically. Use the .gba extension for Game Boy Advance games.

* Monochrome games use the original Game Boy (DMG) and load
  `../res/DMG_ROM.bin` relative to the working directory.
* Dual-mode and Color-only games use native Game Boy Color (CGB) mode.
  They start at cartridge entry with simulated post-boot registers. No
  external CGB boot ROM is required. The game controls its own colours,
  and the display shows **GBC COLOUR** in place of the palette picker.

Native Game Boy Color mode includes banked video and work RAM, eight background and
eight object palettes, tile attributes, sprite priority, both VRAM DMA
modes, and CPU speed switching. LCD mode lengths are still fixed, so
games that rely on exact pixel timing may have visual issues. Link
partners, infrared communication and physical cartridge rumble are
not emulated.

Game Boy Advance
----------------

Run `./GB_Kiwi "/path/to/game.gba"`. For real-time playback, configure
CMake with `-DCMAKE_BUILD_TYPE=Release`. The emulator starts at the ROM
entry point and implements common BIOS calls internally. No BIOS file
is required.

Use the arrow keys to move, Z and X for A and B, Space for Select,
Enter for Start, and A and S for the L and R shoulder buttons.
The 240 × 160 display uses the same scale, volume and speed controls
as the Game Boy display. SRAM, Flash and EEPROM data use a raw
`.sav` file beside the ROM. Give cartridges distinct filenames to
avoid sharing a save between games with the same name.

The Advance core runs ARM and Thumb code and includes bitmap and tile
modes, sprites, affine transforms, windows, blending, DMA, timers,
interrupts and sound. Testing covers original homebrew programs.
CPU and DMA timing, raster effects and audio are approximate. BIOS
services are incomplete, and link play and special cartridge hardware
such as real-time clocks are unsupported. Commercial games may stall
or render incorrectly.

Display and sound controls
--------------------------

Click the minus and plus buttons below the game or use the number keys
to adjust settings while playing. Settings reset when you restart.

| Setting | Decrease / increase | Range | Default |
| --- | --- | --- | --- |
| Display scale | − / + (including keypad), or 1 / 2 | 1× to 6× | 2× |
| Volume | 3 / 4 | 0% to 100% in 10% steps | 100% |
| Clock speed | 5 / 6 | 50% to 200% in 25% steps | 100% |

The **=** key also increases the scale without holding Shift.

For monochrome games, click a colour swatch below the controls or press **P** to cycle through
Grey, Green, Amber, Blue, Rose, Land and GBC. Select Grey to restore
monochrome. Each swatch previews the background and both sprite palettes.

**GBC** uses the Game Boy Color's automatic palettes for monochrome games.
The emulator checks the licensee and title bytes and uses the hardware
fallback colours for unrecognised games. Pokémon Red starts with red scenery
and green and red sprites. The colours use direct RGB conversion without
simulating a physical LCD.

**Land** is the startup theme for Super Mario Land. It gives Mario a red
cap and blue overalls. Press **P** once from Land to see the original GBC
palette instead. Other monochrome games start in the GBC theme.

Palette references include [Pan Docs](https://eldred.fr/pandocs/Power_Up_Sequence.html)
and [SameBoy's CGB bootstrap tables](https://github.com/LIJI32/SameBoy/blob/master/BootROMs/cgb_boot.asm)
([licence](SameBoy-LICENSE.txt)).

Scaling preserves the native 160 × 144 image. Clock speed changes game
speed and audio pitch together. Cartridge real-time clocks keep wall time.

At 100% speed the emulator targets 4,194,304 display clocks per second,
about 59.73 frames per second with the LCD enabled. A CGB game can double
its CPU rate without speeding up the display or changing audio pitch.
The emulator checks input about every 16,384 display clocks or sooner
and sleeps when ahead of schedule.
Delays over 100 ms reset the schedule to avoid fast-forwarding after a pause.

The bundled Tic-Tac-Toe can lose its cursor if a sprite write falls outside
the LCD blanking interval. For this specific ROM revision, the emulator
patches the four sprite writes in memory to wait for a fresh blanking
interval. The file on disk stays unchanged. To run the original code for
comparison, use `./GB_Kiwi --original ../res/ttt.gb`.

Cartridges and saves
--------------------

The emulator supports MBC1, standard MBC3 and MBC5 cartridges. From the installed
binary directory, run `./GB_Kiwi "../res/Pokemon Red.gb"`. Enter is Start,
Z is A, X is B, and the arrow keys move the cursor.

Use the game's own save command. Changed battery RAM is written beside the
ROM every five seconds and when you close the window. For example,
`Pokemon Red.gb` uses a 32 KiB raw `Pokemon Red.sav`. A save with the wrong
size stops loading so it won't be overwritten. Keep the ROM directory writable.

MBC3 cartridges with a real-time clock also use a separate `.rtc` file.
Keep it with the save when moving the game. A running clock counts time
while the emulator is closed.

Dependencies
------------

This project depends on SDL2. 

Testing
-------

Install GoogleTest with GoogleMock and its CMake package configuration
(`brew install googletest` on macOS or `sudo apt install libgmock-dev` on
Debian and Ubuntu). The tests use C++17 and require CMake 3.15 or newer.

From the repository root, run:

```sh
make -C test test
```

To use CMake and CTest directly, run:

```sh
cmake -S . -B build/tests -DBUILD_TESTING=ON
cmake --build build/tests --target GB_Kiwi_tests
cd build/tests
ctest --output-on-failure
```

If GoogleTest is installed in a custom location, pass
`-DCMAKE_PREFIX_PATH=/path/to/install` to the CMake configure command.

On Apple Silicon, `make -C test test` selects arm64 and uses `build/tests-arm64`.
Install arm64 versions of SDL2 and GoogleTest. If you use CMake directly, run
the following commands with those libraries installed.

```sh
cmake -S . -B build/tests-arm64 -DBUILD_TESTING=ON -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build/tests-arm64 --target GB_Kiwi_tests
cd build/tests-arm64
ctest --output-on-failure
```

### Optional Game Boy Color reference test

Download [cgb-acid2 v1.1](https://github.com/mattcurrie/cgb-acid2/releases/tag/v1.1)
and pass its absolute path to CMake. The test compares a checksum of all
160 × 144 rendered RGB pixels against the reference image after 30 frames.

```sh
cmake -S . -B build/tests -DBUILD_TESTING=ON -DCGB_ACID2_ROM=/path/to/cgb-acid2.gbc
cmake --build build/tests --target GB_Kiwi_tests
build/tests/GB_Kiwi_tests '--gtest_filter=CgbReference.*'
```

Set `-DCGB_ACID2_ROM=` to disable the optional test again.
