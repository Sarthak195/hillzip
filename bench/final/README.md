# The final run

Agent-written scripts for the one final measurement of `main` after round 3 (2026-12-05). `deploy-final.sh` (run from the laptop) ships `main`'s `max/` and `fast/` and these scripts to the three VMs and starts one chain per VM:

- `chain-hzb.sh`: the Wikipedia slice of the blind set, the decoder fuzz, then mozilla, dickens and x-ray.
- `chain-hzb2.sh`: the Linux slice, the x86-64 portability check (`../port-vm.sh`), then webster, osdb, mr and reymont.
- `chain-hzb3.sh`: the MinGW slice and Canterbury, the held-out sizes (`ho-sizes-root.sh`, as root, sizes only), then nci, samba, sao, ooffice and xml.

`final-run.sh` runs `../compare-multi-vm.sh` (all five codecs interleaved file by file, under the exclusive scoring lock) as the separate user that runs third-party code. `final-summary.py` turns its rows into the tables of that run, now in `results/README.md` ("Blind set, per file" and "Canterbury, scored the way brotli's authors scored it"). `fuzz-vm.sh` is `../fuzz-vm.sh` plus a positive control. `paca-mingw.sh` re-runs paca on the file where its round trip failed.

Two fixes were made during the run. Both are in these copies and in `prompts.md`:
- `deploy-final.sh` held its first ssh session open until the first chain finished, because of where the `&` stood. It was fixed and re-run for the other two VMs.
- `fuzz-vm.sh`'s positive control accepted only ASan's exit code 99. UBSan's object-size check catches the planted overflow first (exit 98), so the first fuzz run stopped before any case ran. The control now accepts either code, and the fuzz was re-run after `chain-hzb.sh`.

## Round 4 checks

After round 4 (aimed at paca -9), `deploy-r4.sh` ran `chain-r4-*.sh` on the three VMs: `r4-run.sh` puts the new fast, paca -9 and brotli -11 interleaved on Silesia and, a second time, on the blind set; the chains also fuzz the new fast decoder and check its x86-64 portability. `r4-summary.py` makes the tables in `results/r4/summary.md`.
