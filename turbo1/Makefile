CC ?= gcc
CFLAGS ?= -O3 -march=native -std=gnu11 -Wall -Wextra -static -U_FORTIFY_SOURCE
SRC := $(wildcard src/*.c)
HDR := $(wildcard src/*.h)

build/hz: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

clean:
	rm -rf build

.PHONY: clean
