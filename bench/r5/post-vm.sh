#!/bin/bash
# Runs ON a bench VM: round 5's post-round checks of main's tracks (in ~/r5post/tree, shipped by post-run.sh).
# usage: bash post-vm.sh <job>...   jobs: fuzz-<track> (ASan+UBSan malformed-input check, N cases per seed, default 480)
#                                         port (x86-64 vs aarch64 determinism and cross-decode check of max, fast, ultra)
# The whole script holds the exclusive bench lock once, so a stats run waiting for the lock cannot slip in between jobs.
[ -z "${HZ_LOCKED:-}" ] && exec env HZ_LOCKED=1 flock /opt/hzbench bash "$0" "$@"
cd ~/r5post || exit 1
for j in "$@"; do
  case $j in
    fuzz-*)
      t=${j#fuzz-}; s=$t; ca=
      if [ "$t" = turbo1 ] && [ ! -d tree/turbo1 ] && [ -d tree/turbo ]; then s=turbo; ca=-1; fi   # round 9: turbo -1 = turbo level 1
      rm -rf "fz/$t" && mkdir -p fz && cp -r "tree/$s" "fz/$t"
      [ -d ~/fuzz-findings ] && mv ~/fuzz-findings ~/fuzz-findings.before-r5-$t-$(date +%s)
      HZ_CARGS=$ca bash fuzz-vm.sh ~/r5post/fz/$t "${N:-480}" > "fuzz-$t.txt" 2>&1
      ls ~/fuzz-findings 2> /dev/null > "fuzz-$t-findings.txt" ;;
    port)
      rm -rf pt && mkdir -p pt && cp -r tree/* pt/ && export TRACKS="$(echo $(ls tree))"
      [ -d tree/turbo ] && [ ! -d tree/turbo1 ] && TRACKS="$TRACKS turbo1"   # round 9: turbo -1 = turbo level 1
      head -c 1048576 /dev/urandom > pt/edge-rand && printf a > pt/edge-1 && : > pt/edge-empty
      bash port-vm.sh ~/r5post/pt /data/climb/xml /data/climb/dickens /data/climb/ooffice /data/climb/x-ray /data/climb/mr \
        /data/climb/sao /data/climb/reymont /data/climb/samba ~/r5post/pt/edge-rand ~/r5post/pt/edge-1 ~/r5post/pt/edge-empty ${PORT_EXTRA:-} \
        > port.txt 2> port.err ;;
    *) echo "unknown job $j" ;;
  esac
done
touch post.done
