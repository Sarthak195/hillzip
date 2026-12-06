# paca d never checks the stored original-data CRC32C, so wrong output exits 0

The frame header stores the CRC32C of the original data at bytes 16..19, but `paca_decompress` never compares it with the decoded output, and after decoding `paca d` compares only lengths. Any encoder or filter bug that keeps the length therefore produces wrong output with exit status 0. {{bcj}} is a real case. The README describes the bitstream as "CRC32C-verified" (see Documentation below). In practice the verified CRCs cover the header and the compressed bytes, not the original data.

## Environment

Tested on Linux aarch64 only: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, gcc 13.3.0, clang 18.1.3. Fresh clone of this repository at d49c133aa4135e4f18faa2f7c0c2eee39333343d (paca v4), built with `make CC=clang` (the default gcc build does not complete on this platform, see {{gcc}}). Built and run as an unprivileged user. macOS, x86-64 and Windows were not tested.

## Steps to reproduce

Needs git, make, clang, curl, zstd, python3, and a download of about 48 MB. The input is 64 KiB of `c++.exe` from a public MSYS2 package. It exposes the filter bug from {{bcj}}, which is used here only as a source of wrong output. After {{bcj}} is fixed, (a) will no longer produce wrong output; (b) still reproduces and does not depend on it.

```sh
git clone -q https://github.com/runablehq/paca && git -C paca checkout -q d49c133
(cd paca && make -j4 CC=clang >build.log 2>&1 || { echo build failed; tail build.log; }); P=$PWD/paca/codec/paca

cat > crc.py <<'PY'
import sys, struct
T = []
for i in range(256):
    c = i
    for _ in range(8):
        c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
    T.append(c)
def crc32c(b):
    c = 0xFFFFFFFF
    for x in b:
        c = T[(c ^ x) & 0xFF] ^ (c >> 8)
    return c ^ 0xFFFFFFFF
mode, stream = sys.argv[1], sys.argv[2]
s = bytearray(open(stream, 'rb').read())
le = lambda o: struct.unpack_from('<I', s, o)[0]
if mode == 'show':
    for name in sys.argv[3:]:
        d = open(name, 'rb').read()
        print(f"  {stream}: magic={bytes(s[:4])} version={s[4]} header_crc_ok={le(28) == crc32c(s[:28])} "
              f"orig_crc_field={le(16):08x} crc32c({name})={crc32c(d):08x} equal={le(16) == crc32c(d)}")
elif mode == 'tamper':  # flip every bit of the stored original CRC, then re-sign the header so it still parses
    struct.pack_into('<I', s, 16, le(16) ^ 0xFFFFFFFF)
    struct.pack_into('<I', s, 28, crc32c(s[:28]))
    open(sys.argv[3], 'wb').write(s)
    print(f"  {sys.argv[3]}: orig_crc_field now {le(16):08x}, header CRC re-signed")
PY

# (a) wrong output, stored CRC is right, paca d exits 0
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst
curl -sSfLO "$URL" && zstd -dcq "${URL##*/}" | tar -x mingw64/bin/c++.exe
tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k
sha256sum w64k   # expect bd5e510014af05fba79ee069c3599a769f912c58c29929d5090b1666903a09ed
"$P" -9 c < w64k > b9.p; "$P" d < b9.p > b9.o; echo "  -9 d_exit=$?"
python3 crc.py show b9.p w64k b9.o

# (b) tampered stored CRC on a stream that round-trips: paca d still exits 0
cp paca/README.md r.txt
"$P" -9 c < r.txt > r9.p; python3 crc.py tamper r9.p r9.t
"$P" d < r9.t > r9.o; echo "  -9 tampered stream: paca d exit $?, output identical to input: $(cmp -s r.txt r9.o && echo yes || echo no)"

# (c) magic of a -1 stream
echo "  -1 frame magic: $("$P" -1 c < r.txt | head -c 4)"
```

## Expected

`paca d` (and `paca_decompress`) should fail with a non-zero exit status when the CRC32C of the decoded data differs from the value stored at bytes 16..19. A stream whose stored field is wrong but whose data decodes correctly should arguably also be reported as corrupt.

## Actual

The output below is for -9, trimmed from a run of the same commands over levels -6, -8, -9 and -10.

```
  -9 d_exit=0
  b9.p: magic=b'PACA' version=3 header_crc_ok=True orig_crc_field=b1a7e23d crc32c(w64k)=b1a7e23d equal=True
  b9.p: magic=b'PACA' version=3 header_crc_ok=True orig_crc_field=b1a7e23d crc32c(b9.o)=7d40d57d equal=False
  r9.t: orig_crc_field now 55c30d4e, header CRC re-signed
  -9 tampered stream: paca d exit 0, output identical to input: yes
  -1 frame magic: PTB5
```

(a) The stored field equals the CRC32C of the input and differs from the CRC32C of the output, yet `paca d` exits 0. The same happened at -6 and -8. At -10 this input round-trips, so both values are b1a7e23d.

(b) With the field changed and the header CRC re-signed, `paca d` exits 0 and writes the correct data. The same happened at -6, -8 and -10. So the field is not compared with the output, including on the -10 (Ultra) stream. Only a non-empty input was tampered.

## Cause

- `paca_decompress` ends with `(void)hdr.orig_crc32;`: [codec/paca_codec.c#L1860](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1860).
- The Ultra branch returns after a length check only: [codec/paca_codec.c#L1635](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1635). `codec/paca_ultra_bwt.c` and `codec/paca_ultra_lz.c` contain no CRC code.
- The field is parsed ([L353](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L353)) and stored ([L399](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L399)). The only other use is [L369](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L369), which requires it to be 0 for an empty stream. It is never compared with decoded output.
- After decoding, `paca d` checks `dec_len == PACA_ERROR || dec_len != orig_len` only: [codec/paca_cli.c#L198-L202](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L198-L202). Its message mentions "CRC mismatch", but the CRC checks that exist cover the header and compressed bytes ([L340](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L340), [L362](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L362), [L390](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L390)), so this path never detects an original-data CRC mismatch. For v3 and Ultra streams those checks already fail in `paca_decompressed_size` and print "invalid or corrupted PACA stream" ([L187](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_cli.c#L187)). Only the PTB5 check reaches the "CRC mismatch" message.
- `-1` writes a PTB5 frame (magic shown in (c) above). From reading the source, its CRC covers the 16-byte header and the payload only ([codec/paca_turbo.c#L89-L93](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_turbo.c#L89-L93), checked at [L952](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_turbo.c#L952)), so that level appears to have no original-data CRC. I did not tamper a `-1` stream.

## Documentation

- [README.md#L41](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/README.md#L41): "Every level produces a framed, CRC32C-verified PACA bitstream decoded automatically by `paca d` / `paca_decompress(...)`:"
- [README.md#L96](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/README.md#L96): "auto-detects any level, CRC32C verified"
- [codec/PACA_V1_REPORT.md#L125](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/PACA_V1_REPORT.md#L125): "... `orig_crc32` remains stored in the frame header for offline audit tools."
- The Python binding describes `decompress` the same way: "Decompress and CRC32C-verify a PACA frame" ([bindings/python/paca/__init__.py#L230](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/bindings/python/paca/__init__.py#L230)).

The report line is consistent with the code: the header and compressed-payload CRCs are verified, and `orig_crc32` is only stored. I found no tool in the repository that audits the field.

## Suggested fix

Compute CRC32C over the decoded output (for example with the existing `paca_crc32c_parallel`) at the end of `paca_decompress` and return `PACA_ERROR` on mismatch, on every path (v3 and Ultra). This would also make the existing "CRC mismatch" message in `paca d` accurate. For `-1`, either add an original-data CRC to the next Turbo frame version or document that PTB5 verifies only the compressed bytes. An opt-out flag for speed and a decode-and-verify mode (for example `paca t file.paca`) are optional ideas.

In the current source every v3 and Ultra frame writer stores the CRC32C of the input; the `-1` PTB5 writer does not ([paca_codec.c L481, L813, L1409](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L481)). In every run here the stored value matched the original whenever the output was correct (README.md at -6 to -10, w64k at -10). So I expect that enabling the check would not reject streams that currently decode correctly, but I did not test a patched decoder. Streams that were encoded and decoded wrongly, as in {{bcj}}, would be reported as errors, which is the intent. Large multi-block inputs were not checked for this.
