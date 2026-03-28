# lamp/Makefile — cross-compile rmkit lamp for ARM reMarkable 2
# Output: _build/lamp
#
# Requires in WSL:
#   pip install okp>=0.0.50
#   sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf

CROSS_TC  ?= arm-linux-gnueabihf
CXX       := $(CROSS_TC)-g++
STRIP     := $(CROSS_TC)-strip
HOST      ?= 10.11.99.1

EXE       := lamp
FILES     := main.cpy
STB_SRC   := ../vendor/stb/stb.cpp
STB_OBJ   := $(abspath _build/stb.arm.o)
RMKIT_DEF := RMKIT_IMPLEMENTATION

# okp flags: -ig = include guard, -ns = no stdlib, -ni = no includes,
#             -for = for-loop support, -d = intermediate C++ output dir
# NOTE: cpp output dir is placed at src/ level (../.lamp_cpp/) so that
#       #include "../rmkit/..." resolves to src/rmkit/ correctly.
OKP_FLAGS := -ig $(RMKIT_DEF) -ns -ni -for -d ../.lamp_cpp/ -o _build/$(EXE) $(FILES)

CPP_FLAGS := -ldl -pthread -lpthread \
             -fdata-sections -ffunction-sections -Wl,--gc-sections \
             -O2

.PHONY: all compile stb clean install

all: compile

_build:
	mkdir -p _build

../.lamp_cpp:
	mkdir -p ../.lamp_cpp

$(STB_OBJ): $(STB_SRC) | _build
	$(CXX) -c $(STB_SRC) -o $(STB_OBJ) -fPIC -Os

compile: $(STB_OBJ) ../.lamp_cpp | _build
	CXX=$(CXX) okp $(OKP_FLAGS) $(STB_OBJ) -- -D"REMARKABLE=1" -D$(RMKIT_DEF) $(CPP_FLAGS)
	$(STRIP) _build/$(EXE)
	@echo "Built: _build/$(EXE)"
	@file _build/$(EXE)

clean:
	rm -rf _build/ ../.lamp_cpp/

install: compile
	ssh root@$(HOST) mkdir -p /opt/bin
	scp -C _build/$(EXE) root@$(HOST):/opt/bin/$(EXE)
	@echo "Installed to $(HOST):/opt/bin/$(EXE)"
