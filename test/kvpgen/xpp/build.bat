@echo off
rem build.bat - builds the test of the Xbase++ classes of this folder, which
rem kvpack gen -xpp writes from ..\api.kvp, against ot4xb, and runs it. The
rem parents of the classes live in ot4xb, so this is what tells when the two
rem projects do not fit. Everything it makes goes to the folder test.out, which
rem git ignores.
rem
rem It needs go and the tools and the runtime of Xbase++ in the PATH, and ot4xb
rem 1.8.2.0 or higher: ot4xb.ch in INCLUDE, ot4xb.lib in LIB, ot4xb.dll in the
rem PATH.
rem
rem Exit code 0 when every check passed.
setlocal
cd /d "%~dp0"
if exist test.out rmdir /s /q test.out
mkdir test.out || exit /b 1

go build -o test.out\kvpack.exe ..\..\..\cmd\kvpack || exit /b 1
test.out\kvpack.exe gen -xpp test.out -genansimethods test_every.kvp || exit /b 1
copy /y *.prg test.out >nul || exit /b 1
copy /y test_xpp.xpj test.out >nul || exit /b 1

cd test.out
pbuild test_xpp.xpj /a || exit /b 1
if not exist test_xpp.exe exit /b 1
.\test_xpp.exe || exit /b 1

rem the messages it wrote, read by the Go code
for %%f in (empty nulls full) do (
   .\kvpack.exe validate ..\test_every.kvp %%f.bin >%%f.txt || exit /b 1
)
echo the Go code reads them too: empty.bin nulls.bin full.bin
