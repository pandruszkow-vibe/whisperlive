#!/usr/bin/env bash
# Regenerate espeak-ng test WAVs similar to test-data/wav/*. The original sentences were not saved;
# these are reconstructed from the transcripts. Prefer the shipped WAVs for comparability.
# Output: <out>/{pl,en,de}_{raw,sp,test}.wav, s15.wav, s3.wav
set -euo pipefail
OUT=${1:-./wav}; mkdir -p "$OUT"
declare -A T=(
  [pl]="Dzień dobry, nazywam się Piotr i mieszkam w Edynburgu. Pogoda jest dzisiaj bardzo ładna."
  [en]="Good morning, my name is Peter and I live in Edinburgh. The weather is very nice today."
  [de]="Guten Tag, mein Name ist Peter und ich wohne in Edinburgh. Das Wetter ist heute sehr schön."
)
for l in pl en de; do
  espeak-ng -v "$l" -s 150 -w "$OUT/${l}_raw.wav" "${T[$l]}"
  sox "$OUT/${l}_raw.wav" -r 16000 -c 1 -b 16 "$OUT/${l}_sp.wav"
  # sentence, 2.5 s silence, sentence, 1 s silence, sentence  (exercises silence commit + paragraph break)
  sox -n -r 16000 -c 1 -b 16 /tmp/sil25.wav trim 0 2.5
  sox -n -r 16000 -c 1 -b 16 /tmp/sil10.wav trim 0 1.0
  sox "$OUT/${l}_sp.wav" /tmp/sil25.wav "$OUT/${l}_sp.wav" /tmp/sil10.wav "$OUT/${l}_sp.wav" "$OUT/${l}_test.wav"
done
sox -n -r 16000 -c 1 -b 16 "$OUT/s15.wav" trim 0 1.5
sox -n -r 16000 -c 1 -b 16 "$OUT/s3.wav" trim 0 3
soxi "$OUT"/*.wav | grep -E "Input File|Duration"
