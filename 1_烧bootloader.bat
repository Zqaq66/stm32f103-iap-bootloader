@echo off
chcp 65001>nul
title 烧 bootloader (ST-Link / ICP)
echo ============================================================
echo  烧 bootloader 到 0x08000000 起的 16 KB
echo  注意：这是 Full Chip Erase（整片擦除），app 区会被一起擦掉
echo ============================================================
echo.
"D:\keil5\UV4\UV4.exe" -f "%~dp0bootloader\Project.uvprojx" -j0 -o "%~dp0bootloader\flash.log"
echo.
echo ---------- flash.log ----------
type "%~dp0bootloader\flash.log"
echo.
echo ------------------------------------------------------------
echo  成功判据：出现 Verify OK 与 Application running
echo  如果弹出 "Old ST-LINK firmware detected"，点 No
echo ------------------------------------------------------------
pause
