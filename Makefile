CXX      ?= g++
PKG_CONF ?= pkg-config
CXXFLAGS ?= -O2 -Wall
INCLUDES := $(shell $(PKG_CONF) --cflags hyprland)

SRCS := src/main.cpp src/layout.cpp

all: edge-tile.so

edge-tile.so: $(SRCS) src/config.hpp src/layout.hpp
	$(CXX) -shared -fPIC -std=c++23 $(CXXFLAGS) $(INCLUDES) $(SRCS) -o $@

install-gui:
	install -Dm755 gui/edge_tile_settings.py "$(HOME)/.local/bin/edge-tile-settings"

clean:
	rm -f edge-tile.so

.PHONY: all clean install-gui
