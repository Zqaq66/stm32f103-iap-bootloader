@echo off
chcp 65001>nul
"D:\keil5\UV4\UV4.exe" -b "%~dp0Project.uvprojx" -j0 -o "%~dp0build.log"
type "%~dp0build.log"
