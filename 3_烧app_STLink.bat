@echo off
chcp 65001>nul
title 烧 app (ST-Link / ICP) —— 平时不需要
echo ============================================================
echo  直接用 ST-Link 把 app 写到 0x08004000 起
echo.
echo  !! 注意 !! 烧完板子看起来"没变化"，因为 BOOT0=0 时 CPU 固定
echo     从 0x08000000 取第一条指令（bootloader 的复位向量）——
echo     app 必须由 bootloader 跳过去才能跑。
echo     想要看到效果，先烧 bootloader（1 号文件），再用 2 号文件升 app。
echo ============================================================
echo.
pause
"D:\keil5\UV4\UV4.exe" -f "%~dp0app\Project.uvprojx" -j0 -o "%~dp0app\flash.log"
echo.
type "%~dp0app\flash.log"
echo.
echo 判据：Verify OK；随后用 map 里的 Exec base 确认写到了 0x08004000
pause
