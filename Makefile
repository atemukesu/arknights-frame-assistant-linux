VERSION := 2.3.5
CXXFLAGS := -O2 -std=c++20 -Wall -Wextra -Wpedantic
QT = $(shell pkg-config --cflags --libs Qt6Widgets)

.PHONY: all test clean print-version
all: build/afa build/afa-input.exe build/afa-input.exe.so build/logo.png build/afa-touch.bin

print-version:
	@printf '%s\n' '$(VERSION)'

build/afa-touch.bin: wine/afa-touch.bin | build
	cp $< $@

build:
	mkdir -p $@

build/logo.png: logo.png | build
	cp $< $@

build/afa: src/ui.cpp src/core.hpp src/volume.hpp src/binding_tips.hpp src/lifecycle.hpp src/prefix_patch.hpp Makefile | build
	$(CXX) $(CXXFLAGS) -DAFA_VERSION='"$(VERSION)"' -fPIC $< -o $@ $(QT)

build/afa-input.exe build/afa-input.exe.so &: src/input.cpp src/core.hpp src/wine_touch.hpp | build
	wineg++ -m64 -fuse-ld=bfd $(CXXFLAGS) $< -o build/afa-input.exe -luser32 -lgdi32 -limm32 -lntdll

build/check: tests/tests.cpp src/core.hpp | build
	$(CXX) $(CXXFLAGS) -Isrc $< -o $@

test: all build/check
	./build/check
	QT_QPA_PLATFORM=offscreen ./build/afa --self-test
	bash tests/lifecycle.sh

clean:
	$(RM) build/afa build/afa-input.exe build/afa-input.exe.so build/check build/logo.png build/afa-touch.bin
