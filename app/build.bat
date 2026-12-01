@echo off
chcp 65001>nul
"D:\keil5\UV4\UV4.exe" -b "%~dp0Project.uvprojx" -j0 -o "%~dp0build.log"
type "%~dp0build.log"
rem ---- 编译成功后导出 bin（串口升级要的就是这个文件）----
"D:\keil5\ARM\ARMCC\Bin\fromelf.exe" --bin --output "%~dp0Objects\app.bin" "%~dp0Objects\app.axf"
if exist "%~dp0Objects\app.bin" echo [OK] app.bin 已生成