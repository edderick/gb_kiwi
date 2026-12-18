.PHONY: test
test:
	cmake -S .. -B ../build/tests -DBUILD_TESTING=ON
	cmake --build ../build/tests --target GB_Kiwi_tests
	cd ../build/tests && ctest --output-on-failure
