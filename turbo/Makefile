CC ?= gcc
# static link when the toolchain can: no dynamic loader at start-up (the process starts once per file)
STATIC := $(shell echo 'int main(void){return 0;}' | $(CC) -static -x c - -o /dev/null 2>/dev/null && echo -static)
CFLAGS ?= -O3 -march=native -std=gnu11 -Wall -Wextra $(STATIC)
SRC := $(wildcard src/*.c)
HDR := $(wildcard src/*.h)

build/hz: $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

clean:
	rm -rf build

.PHONY: clean
