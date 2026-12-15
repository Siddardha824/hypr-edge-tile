CXX      ?= g++
PKG_CONF ?= pkg-config
CXXFLAGS ?= -O2 -Wall
INCLUDES := $(shell $(PKG_CONF) --cflags hyprland)

all: edge-tile.so

edge-tile.so: src/main.cpp
	$(CXX) -shared -fPIC -std=c++23 $(CXXFLAGS) $(INCLUDES) $< -o $@

clean:
	rm -f edge-tile.so

.PHONY: all clean
