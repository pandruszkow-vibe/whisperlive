S=/home/claude/whisperlive/tools/wine_smoke_test.sh; W=/home/claude/wl/WhisperLive.exe; M=/home/claude/models
cd /home/claude/smoke; rm -rf out/de_auto out/pl_auto2 out/DONE2
$S $W $M/ggml-tiny.bin wav/de_test.wav auto 0 44 out/de_auto 5 >out/de_auto.log 2>&1
$S $W $M/ggml-tiny.bin wav/pl_test.wav auto 0 45 out/pl_auto2 5 >out/pl_auto2.log 2>&1
touch out/DONE2
