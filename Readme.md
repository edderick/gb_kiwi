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
