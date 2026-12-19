GB_Kiwi
=======

A Nintendo Gameboy Emulator, written in C++.

How to Build
------------

This project uses CMake to handle the build process. Use the following commands in a terminal:

```
mkdir build & cd build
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

The emulator uses a monotonic clock to target 4,194,304 CPU clocks per
second, about 59.73 frames per second with the LCD enabled. It checks input
at least every 16,384 emulated clocks and sleeps when ahead of schedule.
Delays over 100 ms reset the schedule to avoid fast-forwarding after a pause.

The bundled Tic-Tac-Toe can lose its cursor if a sprite write falls outside
the LCD blanking interval. For this specific ROM revision, the emulator
patches the four sprite writes in memory to wait for a fresh blanking
interval. The file on disk stays unchanged. To run the original code for
comparison, use `./GB_Kiwi --original ../res/ttt.gb`.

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
