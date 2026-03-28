CC     = arm-linux-gnueabihf-gcc
STRIP  = arm-linux-gnueabihf-strip
CFLAGS = -march=armv7-a -mfpu=neon -mfloat-abi=hard -O2 -Wall -Wextra \
         -Wno-unused-parameter -std=c99 -D_GNU_SOURCE

TARGET = genie_rm2
SRC    = genie.c

.PHONY: all debug clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $^ -o $@ -lm
	$(STRIP) $@
	@echo "[genie] built → $@ ($$(du -h $@ | cut -f1))"

debug: $(SRC)
	$(CC) $(CFLAGS) -g -O0 $^ -o genie_rm2_debug -lm
	@echo "[genie] debug build → genie_rm2_debug"

clean:
	rm -f $(TARGET) genie_rm2_debug
