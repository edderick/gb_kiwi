test_build_dir := ../build/tests

ifeq ($(shell uname -s),Darwin)
ifneq ($(shell /usr/bin/arch -arm64 /usr/bin/true 2>/dev/null && echo yes),)
test_build_dir := ../build/tests-arm64
test_cmake_args := -DCMAKE_OSX_ARCHITECTURES=arm64
ifneq ($(wildcard /opt/homebrew/bin/cmake),)
export PATH := /opt/homebrew/bin:$(PATH)
endif
endif
endif

.PHONY: test
test:
	cmake -S .. -B $(test_build_dir) -DBUILD_TESTING=ON $(test_cmake_args)
	cmake --build $(test_build_dir) --target GB_Kiwi_tests
	cd $(test_build_dir) && ctest --output-on-failure
