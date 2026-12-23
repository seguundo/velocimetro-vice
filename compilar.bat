@echo off
cd /d "%~dp0"
zig c++ -target x86_64-windows-gnu -shared -std=c++17 -O2 -s -fms-extensions -Wall src\velocimetro.cpp -luser32 -lgdi32 -o VelocimetroVice.asi
pause
