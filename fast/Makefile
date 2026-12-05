CC ?= gcc
CFLAGS ?= -O2 -march=native -std=gnu11 -Wall -Wextra
SRC := $(wildcard src/*.c)
HDR := $(wildcard src/*.h)

build/hz: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

clean:
	rm -rf build

.PHONY: clean
