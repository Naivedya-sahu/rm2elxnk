CC     = arm-linux-gnueabihf-gcc
STRIP  = arm-linux-gnueabihf-strip
CFLAGS = -march=armv7-a -mfpu=neon -mfloat-abi=hard -O2 -Wall -Wextra \
         -Wno-unused-parameter -std=c99 -D_GNU_SOURCE

TARGET = lamp_rm2
SRC    = lamp.c

.PHONY: all debug clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $^ -o $@ -lm
	$(STRIP) $@
	@echo "[lamp] built → $@ ($$(du -h $@ | cut -f1))"

# Unstripped build for strace/debugging on device
debug: $(SRC)
	$(CC) $(CFLAGS) -g -O0 -DDEBUG $^ -o lamp_rm2_debug -lm
	@echo "[lamp] debug build → lamp_rm2_debug"

clean:
	rm -f $(TARGET) lamp_rm2_debug
