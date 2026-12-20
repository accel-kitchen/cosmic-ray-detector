#!/bin/bash
# Stacked V1 pair: waits for the running DMA 30 min run, then PEAK 30, scope-sync AND 20, DMA 120, PEAK 60; restores settings.
cd "$(dirname "$0")"
OUT=../data/2026-12-19/stacked
log() { echo "$(date '+%F %T') $*" >> $OUT/chain.log; }
while ! grep -q "residual\|matches within" ../data/2026-12-19/improve/pair_DMA_stacked_summary.txt 2>/dev/null; do sleep 20; done
sleep 20; log "DMA 30 done"
PAIR_TAG=_stacked python v1_dmapair_test.py PEAK 30 145 125 > ../data/2026-12-19/improve/pair_PEAK_stacked_summary.txt 2>&1; log "PEAK 30 done"
sleep 15; python v1_sync_test.py $OUT/sync 20 > $OUT/sync/run.txt 2>&1; log "sync AND 20 done"
sleep 15; PAIR_TAG=_stacked2 python v1_dmapair_test.py DMA 120 145 125 > ../data/2026-12-19/improve/pair_DMA_stacked2_summary.txt 2>&1; log "DMA 120 done"
sleep 15; PAIR_TAG=_stacked2 python v1_dmapair_test.py PEAK 60 145 125 > ../data/2026-12-19/improve/pair_PEAK_stacked2_summary.txt 2>&1; log "PEAK 60 done"
sleep 15; python v1_restore.py; log "restored; all done"
