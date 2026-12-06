# make test-c exits 0 and prints PASS even when the round trip fails

`make test-c` runs its commands as a single shell line joined with `;`, so a failing `cmp -s` does not stop the target. The last command is `echo "    PASS (C CLI round-trip)"`, so the target prints PASS and exits 0 whenever `cmp` fails (reproduced below), including when `codec/paca` produces wrong output. The banner says "Round-trip & corruption smoke test", but no corruption case is run. Reported in case it is useful.

## Environment

- Linux aarch64: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS
- paca v4, commit d49c133aa4135e4f18faa2f7c0c2eee39333343d
- The repro needs no build, so the compiler does not matter
- Not tested: macOS, x86-64, Windows

## Steps to reproduce

The block replaces `codec/paca` with a short `sh` stand-in. It ignores its input and writes "garbage" to its last argument. It stands for a codec that is badly broken. It needs no build, only `git`, `make` and a POSIX shell with coreutils.

The run on the VM used a `git worktree` of a clone at that commit, with the same stand-in file. The block below uses a plain clone and checkout of the same commit instead.

```sh
git clone -q https://github.com/runablehq/paca && cd paca
git checkout -q d49c133aa4135e4f18faa2f7c0c2eee39333343d
printf '#!/bin/sh\n# stand-in for a broken codec: writes the same garbage for c and d\nfor last; do :; done\necho garbage > "$last"\n' > codec/paca
chmod +x codec/paca
make test-c; echo "make test-c exit $?"
```

## Expected

`make test-c` fails (non-zero exit) when the decoded file differs from the input.

## Actual

```
==> [C CLI] Round-trip & corruption smoke test
    PASS (C CLI round-trip)
make test-c exit 0
```

## Cause

The recipe is [Makefile lines 87-95](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L87-L95). Each command is separated by `;` inside one shell invocation:

- [Line 93](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L93) runs `cmp -s "$$tmp/in.bin" "$$tmp/dec.bin"`. Its exit status is discarded.
- [Line 94](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L94) runs `rm -rf "$$tmp"`.
- [Line 95](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L95) runs the `echo`, which succeeds, so the whole recipe succeeds.

Reading the recipe, the same should apply to the two `./codec/paca` calls on lines 91 and 92: if either fails, the recipe still continues to the PASS line. I only ran the case where both calls exit 0 and `cmp` fails.

Nothing in the recipe corrupts a stream, so the "corruption" part of the banner is not covered. `test-c` is also the first target of `make test` ([line 85](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L85)), so from the Makefile `make test` should inherit the same behaviour for the C CLI. I did not run `make test`.

## Suggested fix

1. Stop on the first failing command (`set -e`) and clean up with a `trap`. Report a `cmp` mismatch explicitly.
2. Add a real corruption case: change one byte of `out.paca` and expect `paca d` to exit non-zero. `paca_cli.c` prints an error and returns 1 when the stream is invalid ([lines 185-189](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L185-L189)) or decompression fails ([lines 198-202](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L198-L202)). I did not run `paca d` on a corrupted `-3` stream, so I have not verified that a one-byte change reaches either path.

An untested outline of the first part (the existing `printf` payload line stays as it is, shown here as `...`):

```make
test-c:
	@echo "==> [C CLI] Round-trip & corruption smoke test"
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	printf "..." > "$$tmp/in.bin"; \
	./codec/paca -3 c "$$tmp/in.bin" "$$tmp/out.paca"; \
	./codec/paca d "$$tmp/out.paca" "$$tmp/dec.bin"; \
	cmp -s "$$tmp/in.bin" "$$tmp/dec.bin" || { echo "    FAIL (C CLI round-trip)"; exit 1; }; \
	echo "    PASS (C CLI round-trip)"
```

The corruption step could follow the same pattern. A short shell or Python helper script may be easier to read than a long Make recipe.

## Notes

- I only checked `test-c`. I did not check whether other `Makefile` targets or scripts use the same `;` pattern.
- I did not verify that flipping the last byte makes `paca d` exit non-zero at `-3`. Item 2 assumes it does, as the error messages in [`paca_cli.c` line 187](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L187) and [line 200](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L200) suggest. Please adjust the corruption step if a different byte or level is a better choice.
- A related report: the original-data CRC32C in the header is never checked by `paca d`: {{crc}}.
