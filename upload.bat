@echo off
chcp 65001>nul
rem 一键升级：编译好的 app.bin 通过串口灌进板子
rem 用法：双击，或在 cmd 里  upload.bat [COM口] [bin文件]
set PY=py
%PY% -c "import serial" 2>nul || set PY=C:\Users\zhou\AppData\Local\Programs\Python\Python314\python.exe
"%PY%" "%~dp0host_uploader.py" %*
echo.
pause
