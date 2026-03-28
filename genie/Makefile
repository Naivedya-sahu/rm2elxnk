# genie/Makefile — cross-compile rmkit genie for ARM reMarkable 2
# Output: _build/genie
#
# Requires in WSL:
#   pip install okp>=0.0.50
#   sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf

CROSS_TC  ?= arm-linux-gnueabihf
CXX       := $(CROSS_TC)-g++
STRIP     := $(CROSS_TC)-strip
HOST      ?= 10.11.99.1

EXE       := genie
# gesture_parser.cpy is #included as gesture_parser.h inside main.cpy —
# okp resolves the .cpy file automatically when it processes main.cpy
FILES     := main.cpy
STB_SRC   := ../vendor/stb/stb.cpp
STB_OBJ   := $(abspath _build/stb.arm.o)
RMKIT_DEF := RMKIT_IMPLEMENTATION

# NOTE: cpp output dir is placed at src/ level (../.genie_cpp/) so that
#       #include "../build/rmkit.h" resolves to src/build/rmkit.h correctly.
OKP_FLAGS := -ig $(RMKIT_DEF) -ns -ni -for -d ../.genie_cpp/ -o _build/$(EXE) $(FILES)

CPP_FLAGS := -ldl -pthread -lpthread \
             -fdata-sections -ffunction-sections -Wl,--gc-sections \
             -O2

.PHONY: all compile stb clean install install_config install_service

all: compile

_build:
	mkdir -p _build

../.genie_cpp:
	mkdir -p ../.genie_cpp

$(STB_OBJ): $(STB_SRC) | _build
	$(CXX) -c $(STB_SRC) -o $(STB_OBJ) -fPIC -Os

compile: $(STB_OBJ) ../.genie_cpp | _build
	CXX=$(CXX) okp $(OKP_FLAGS) $(STB_OBJ) -- -D"REMARKABLE=1" -D$(RMKIT_DEF) $(CPP_FLAGS)
	$(STRIP) _build/$(EXE)
	@echo "Built: _build/$(EXE)"
	@file _build/$(EXE)

clean:
	rm -rf _build/ ../.genie_cpp/

install: compile install_config install_service
	ssh root@$(HOST) mkdir -p /opt/bin
	scp -C _build/$(EXE) root@$(HOST):/opt/bin/$(EXE)
	@echo "Installed to $(HOST):/opt/bin/$(EXE)"

install_config:
	scp example.conf root@$(HOST):/opt/etc/genie.example.conf

install_service:
	scp genie.service root@$(HOST):/etc/systemd/system/
	ssh root@$(HOST) systemctl daemon-reload

start_service:
	ssh root@$(HOST) systemctl enable --now genie
