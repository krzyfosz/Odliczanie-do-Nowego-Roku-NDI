#!/bin/sh
# Linux: apt install g++-mingw-w64-x86-64
set -e; cd "$(dirname "$0")"
# Processing.NDI.Lib.x64.dll z NDI SDK w tym folderze zostanie zaszyty w exe
D=; if [ -e Processing.NDI.Lib.x64.dll ]; then D=-DNDI_DLL; fi
x86_64-w64-mingw32-windres $D app.rc -O coff -o app.res
x86_64-w64-mingw32-g++ -std=c++17 -O2 -s -municode -mwindows -static main.cpp app.res -o "Odliczanie do Nowego Roku.exe" -lgdiplus -lcomctl32 -lcomdlg32 -lole32 -luuid -lshell32 -lgdi32 -lws2_32 -lwinhttp -ladvapi32 -lpsapi
rm app.res
