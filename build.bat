@echo off
rem build.bat - build folder-size-tagger.exe (MinGW-w64 gcc + windres)
rem NOTE: keep this file pure ASCII + CRLF
setlocal
cd /d "%~dp0"

rem prefer Strawberry windres 2.42 (newer, more reliable manifest embedding)
set WINDRES=C:\Strawberry\c\bin\windres.exe
if not exist "%WINDRES%" set WINDRES=windres

if not exist build mkdir build

"%WINDRES%" res\app.rc -I res -O coff -o build\app_res.o
if errorlevel 1 goto :err

gcc -municode -mwindows -O2 -Wall -Wextra -static -o build\folder-size-tagger.exe src\main.c src\gui.c src\views.c src\actions.c src\worker.c src\cli.c src\path.c src\scan.c src\format.c src\rename.c src\journal.c src\config.c src\item.c build\app_res.o -lole32 -lshell32 -lcomctl32 -luser32 -lgdi32
if errorlevel 1 goto :err

echo Build OK: build\folder-size-tagger.exe
exit /b 0

:err
echo Build FAILED.
exit /b 1
