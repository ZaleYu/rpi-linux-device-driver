.PHONY: all configure build test install clean kernel

BUILD_DIR ?= build

all: build
configure:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
build: configure
	cmake --build $(BUILD_DIR) --parallel
test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure
install: test
	sudo cmake --install $(BUILD_DIR)
kernel:
	$(MAKE) -C kernel
clean:
	rm -rf -- $(BUILD_DIR)
	$(MAKE) -C kernel clean
