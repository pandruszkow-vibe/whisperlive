@echo off
rem WhisperLive thread-count / power benchmark. Double-click to run.
rem Put next to this file: WhisperLive-vulkan.exe, kazanie30.wav and one or more
rem models (ggml-medium*.bin, ggml-large*.bin). Results: bench-*.txt in this folder.
rem
rem Per model: GPU+flash-attn with 7 (default), 4 and 2 threads; GPU without
rem flash-attn (default threads); then one CPU-only run on the first medium model.
rem The exe is a GUI-subsystem program, so "start /wait" is needed to wait for it.
rem --bench-no-msgbox stops the "finished" message box from blocking the script.
setlocal
cd /d "%~dp0"
set EXE=WhisperLive-vulkan.exe
set WAV=kazanie30.wav
if not exist "%EXE%" (echo Missing %EXE% & pause & exit /b 1)
if not exist "%WAV%" (echo Missing %WAV% & pause & exit /b 1)
echo WhisperLive benchmark series
echo.
echo Estimated duration: 5-10 minutes per GPU run, so roughly 20-40 minutes per
echo model (4 GPU runs), plus a CPU-only run that can take as long again.
echo.
echo Close other programs first (Claude, browsers, Radeon Software) and keep the
echo laptop on mains power. Do not use the PC while this runs.
echo.
pause
set FOUND=
for %%M in (ggml-medium*.bin ggml-large*.bin) do (
  set FOUND=1
  echo === %%M : GPU, flash attention ON, 7 threads
  start /wait "" "%EXE%" --bench "%WAV%" --model "%%M" --threads 7 --out "bench-%%~nM-gpu-fa-t7.txt" --bench-no-msgbox
  echo === %%M : GPU, flash attention ON, 4 threads
  start /wait "" "%EXE%" --bench "%WAV%" --model "%%M" --threads 4 --out "bench-%%~nM-gpu-fa-t4.txt" --bench-no-msgbox
  echo === %%M : GPU, flash attention ON, 2 threads
  start /wait "" "%EXE%" --bench "%WAV%" --model "%%M" --threads 2 --out "bench-%%~nM-gpu-fa-t2.txt" --bench-no-msgbox
  echo === %%M : GPU, flash attention OFF, default threads
  start /wait "" "%EXE%" --bench "%WAV%" --model "%%M" --no-flash-attn --out "bench-%%~nM-gpu-nofa.txt" --bench-no-msgbox
)
if not defined FOUND (echo No ggml-medium*.bin or ggml-large*.bin here & pause & exit /b 1)
rem CPU-only reference: first medium model only (the loop exits after one pass).
for %%M in (ggml-medium*.bin) do (
  echo === %%M : CPU only, default threads
  start /wait "" "%EXE%" --bench "%WAV%" --model "%%M" --cpu --out "bench-%%~nM-cpu.txt" --bench-no-msgbox
  goto done
)
:done
echo.
echo Done. Results: bench-*.txt in %CD%
pause
