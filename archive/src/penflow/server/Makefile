# penflow/server/Makefile — cross-compile penflow-server for ARM reMarkable 2
#
# Requires in WSL:
#   sudo apt install gcc-arm-linux-gnueabihf

CROSS_TC ?= arm-linux-gnueabihf
CC       := $(CROSS_TC)-gcc
STRIP    := $(CROSS_TC)-strip
HOST     ?= 10.11.99.1

CFLAGS   := -march=armv7-a -mfpu=neon -mfloat-abi=hard \
            -O2 -Wall -Wextra -std=c99 -D_GNU_SOURCE

.PHONY: all clean install install-raw

all: _build/penflow-server _build/penflow-server-raw

_build:
	mkdir -p _build

_build/penflow-server: penflow-server.c | _build
	$(CC) $(CFLAGS) $< -o $@
	$(STRIP) $@
	@echo "Built: $@"

_build/penflow-server-raw: penflow-server.c | _build
	$(CC) $(CFLAGS) -DRAW_MODE $< -o $@
	$(STRIP) $@
	@echo "Built: $@ (raw mode)"

clean:
	rm -rf _build/

install: _build/penflow-server
	ssh root@$(HOST) mkdir -p /opt/bin
	scp _build/penflow-server root@$(HOST):/opt/bin/penflow-server
	@echo "Installed penflow-server to $(HOST):/opt/bin/"

install-raw: _build/penflow-server-raw
	ssh root@$(HOST) mkdir -p /opt/bin
	scp _build/penflow-server-raw root@$(HOST):/opt/bin/penflow-server-raw
	@echo "Installed penflow-server-raw to $(HOST):/opt/bin/"
