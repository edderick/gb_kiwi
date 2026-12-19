GB_Kiwi
=======

A Nintendo Gameboy Emulator, written in C++.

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
supply another ROM path. The boot ROM is loaded from `../res/DMG_ROM.bin`
relative to the working directory.

Click the minus and plus buttons below the game or use the number keys
to adjust settings while playing. Settings reset when you restart.

| Setting | Decrease / increase | Range | Default |
| --- | --- | --- | --- |
| Display scale | − / + (including keypad), or 1 / 2 | 1× to 6× | 2× |
| Volume | 3 / 4 | 0% to 100% in 10% steps | 100% |
| Clock speed | 5 / 6 | 50% to 200% in 25% steps | 100% |

The **=** key also increases the scale without holding Shift.

Click a colour swatch below the controls or press **P** to cycle through
Grey, Green, Amber, Blue, Rose, Land and GBC. Select Grey to restore
monochrome. Each swatch previews the background and both sprite palettes.

**GBC** uses the Game Boy Color's automatic palettes for monochrome games.
The emulator checks the licensee and title bytes and uses the hardware
fallback colours for unrecognised games. Pokémon Red starts with red scenery
and green and red sprites. The colours use direct RGB conversion without
simulating a physical LCD. Native Game Boy Color games are still unsupported.

**Land** is the startup theme for Super Mario Land. It gives Mario a red
cap and blue overalls. Press **P** once from Land to see the original GBC
palette instead. Other games start in GBC.

Palette references include [Pan Docs](https://eldred.fr/pandocs/Power_Up_Sequence.html)
and [SameBoy's CGB bootstrap tables](https://github.com/LIJI32/SameBoy/blob/master/BootROMs/cgb_boot.asm)
([licence](SameBoy-LICENSE.txt)).

Scaling preserves the native 160 × 144 image. Clock speed changes game
speed and audio pitch together. Cartridge real-time clocks keep wall time.

At 100% speed the emulator uses a monotonic clock to target 4,194,304 CPU clocks per
second, about 59.73 frames per second with the LCD enabled. It checks input
at least every 16,384 emulated clocks and sleeps when ahead of schedule.
Delays over 100 ms reset the schedule to avoid fast-forwarding after a pause.

The bundled Tic-Tac-Toe can lose its cursor if a sprite write falls outside
the LCD blanking interval. For this specific ROM revision, the emulator
patches the four sprite writes in memory to wait for a fresh blanking
interval. The file on disk stays unchanged. To run the original code for
comparison, use `./GB_Kiwi --original ../res/ttt.gb`.

Cartridges and saves
--------------------

The emulator supports MBC1 and standard MBC3 cartridges. From the installed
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
