S=/home/claude/whisperlive/tools/wine_smoke_test.sh; W=/home/claude/wl/WhisperLive.exe; M=/home/claude/models
cd /home/claude/smoke
$S $W $M/ggml-tiny.bin wav/pl_test.wav pl 0 45 out/pl_pl 5 >out/pl_pl.log 2>&1
$S $W $M/ggml-tiny.bin wav/pl_test.wav auto 1 45 out/pl_tr 5 >out/pl_tr.log 2>&1
$S $W $M/ggml-tiny.bin wav/de_test.wav auto 0 44 out/de_auto 5 >out/de_auto.log 2>&1
$S $W $M/ggml-tiny.en.bin wav/en_test.wav en 0 43 out/en_en 5 >out/en_en.log 2>&1
touch out/DONE
