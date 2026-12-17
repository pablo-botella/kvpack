@echo off
rem build.bat - builds the test of the Harbour classes of this folder, which
rem kvpack gen -hb writes from ..\api.kvp, over capi\kvpclass.prg, and runs it.
rem Everything it makes goes to the folder test.out, which git ignores.
rem
rem It needs go, hbmk2 and its C compiler in the PATH.
rem
rem Exit code 0 when every check passed.
setlocal
cd /d "%~dp0"
if exist test.out rmdir /s /q test.out
mkdir test.out || exit /b 1

go build -o test.out\kvpack.exe ..\..\..\cmd\kvpack || exit /b 1
test.out\kvpack.exe gen -hb test.out -genansimethods ..\xpp\test_every.kvp || exit /b 1
copy /y *.prg test.out >nul || exit /b 1
copy /y test_hb.hbp test.out >nul || exit /b 1

cd test.out
hbmk2 test_hb.hbp || exit /b 1
.\test_hb.exe || exit /b 1

rem the messages it wrote, read by the Go code
for %%f in (empty nulls full) do (
   .\kvpack.exe validate ..\..\xpp\test_every.kvp %%f.bin >%%f.txt || exit /b 1
)
echo the Go code reads them too: empty.bin nulls.bin full.bin
