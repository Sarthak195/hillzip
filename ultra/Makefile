CC ?= gcc
CFLAGS ?= -O3 -march=native -std=gnu11 -Wall -Wextra
# no fused multiply-add contraction: the encoder's floating-point choices must give the same bytes on every
# architecture (aarch64 gcc fuses a*b+c by default, baseline x86-64 cannot; ultra's DNA files differed by 1 to 2 bytes)
override CFLAGS += -ffp-contract=off
SRC := $(wildcard src/*.c)
HDR := $(wildcard src/*.h)

build/hz: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

clean:
	rm -rf build

.PHONY: clean
