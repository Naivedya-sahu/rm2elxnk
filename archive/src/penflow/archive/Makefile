# server/Makefile — cross-compile C input server(s) for ARM reMarkable 2
# Output: _build/<binary>
#
# Requires in WSL:
#   sudo apt install gcc-arm-linux-gnueabihf

CROSS_TC ?= arm-linux-gnueabihf
CC       := $(CROSS_TC)-gcc
STRIP    := $(CROSS_TC)-strip
HOST     ?= 10.11.99.1

CFLAGS   := -march=armv7-a -mfpu=neon -mfloat-abi=hard \
            -O2 -Wall -Wextra -std=c99 -D_GNU_SOURCE

# Available targets:
#   rm-input-handler        (Input_Handler_proto — best architecture)
#   combined-input-server   (RM2_Mouse combined stylus+touch)
#   optimized-stylus-server (RM2_Mouse stylus only)
#   optimized-touch-server  (RM2_Mouse touch only)

TARGETS := _build/rm-input-handler \
           _build/combined-input-server \
           _build/optimized-stylus-server \
           _build/optimized-touch-server \
           _build/rmServeWacomInput \
           _build/lamp-server

.PHONY: all clean install

all: _build $(TARGETS)

_build:
	mkdir -p _build

_build/rm-input-handler: rm-input-handler.c | _build
	$(CC) $(CFLAGS) $< -o $@ -lpthread
	$(STRIP) $@
	@echo "Built: $@"

_build/combined-input-server: combined-input-server.c | _build
	$(CC) $(CFLAGS) $< -o $@ -lpthread
	$(STRIP) $@
	@echo "Built: $@"

_build/optimized-stylus-server: optimized-stylus-server.c | _build
	$(CC) $(CFLAGS) $< -o $@
	$(STRIP) $@
	@echo "Built: $@"

_build/optimized-touch-server: optimized-touch-server.c | _build
	$(CC) $(CFLAGS) $< -o $@
	$(STRIP) $@
	@echo "Built: $@"

_build/rmServeWacomInput: rmServeWacomInput.c | _build
	$(CC) $(CFLAGS) $< -o $@
	$(STRIP) $@
	@echo "Built: $@"

_build/lamp-server: lamp-server.c | _build
	$(CC) $(CFLAGS) $< -o $@
	$(STRIP) $@
	@echo "Built: $@"

clean:
	rm -rf _build/

install: _build/rm-input-handler
	ssh root@$(HOST) mkdir -p /opt/bin
	scp _build/rm-input-handler root@$(HOST):/opt/bin/rm-input-handler
	@echo "Installed rm-input-handler to $(HOST):/opt/bin/"

install-server: _build/lamp-server
	ssh root@$(HOST) mkdir -p /opt/bin
	scp _build/lamp-server root@$(HOST):/opt/bin/lamp-server
	@echo "Installed lamp-server to $(HOST):/opt/bin/"
