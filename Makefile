VERSION := 2.3.6
CXXFLAGS := -O2 -std=c++20 -Wall -Wextra -Wpedantic
QT = $(shell pkg-config --cflags --libs Qt6Widgets)
RCC = $(shell pkg-config --variable=libexecdir Qt6Core)/rcc

.PHONY: all test clean print-version
all: build/afa

print-version:
	@printf '%s\n' '$(VERSION)'

build:
	mkdir -p $@

build/resources.cpp: resources.qrc logo.png wine/afa-touch.bin build/afa-input.exe build/afa-input.exe.so Makefile | build
	$(RCC) -name afa -o $@ $<

build/afa: src/ui.cpp src/core.hpp src/volume.hpp src/binding_tips.hpp src/lifecycle.hpp src/prefix_patch.hpp build/resources.cpp Makefile | build
	$(CXX) $(CXXFLAGS) -DAFA_VERSION='"$(VERSION)"' -fPIC $< build/resources.cpp -o $@ $(QT)

build/afa-input.exe build/afa-input.exe.so &: src/input.cpp src/core.hpp src/wine_touch.hpp | build
	wineg++ -m64 -fuse-ld=bfd $(CXXFLAGS) $< -o build/afa-input.exe -luser32 -lgdi32 -limm32 -lntdll

build/check: tests/tests.cpp src/core.hpp | build
	$(CXX) $(CXXFLAGS) -Isrc $< -o $@

build/check-prefix: tests/prefix_patch.cpp src/prefix_patch.hpp src/lifecycle.hpp build/resources.cpp | build
	$(CXX) $(CXXFLAGS) -Isrc -fPIC $< build/resources.cpp -o $@ $(QT)

test: all build/check
	./build/check
	bash tests/lifecycle.sh

clean:
	$(RM) build/afa build/afa-input.exe build/afa-input.exe.so build/resources.cpp build/check build/check-prefix build/logo.png build/afa-touch.bin
