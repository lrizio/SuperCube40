@echo off
rem Builds the caller map test with Visual Studio's compiler.  build.bat LVGL_FOLDER WORK_FOLDER
rem LVGL_FOLDER is .pio\libdeps\touch5\lvgl after a firmware build; the pictures land in WORK_FOLDER.
setlocal
set "SRC=%~dp0..\..\src"
set "LV=%~f1"
set "OUT=%~f2"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -products * -latest -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%OUT%\obj" mkdir "%OUT%\obj"
cd /d "%OUT%\obj" || exit /b 1
set "FL=/nologo /c /O1 /MP8 /utf-8 /DLV_CONF_INCLUDE_SIMPLE /DLV_COLOR_FORMAT_DEFAULT=LV_COLOR_FORMAT_RGB565 /I"%SRC%" /I"%LV%" /I"%LV%\src" /I"%LV%\include""
if not exist lvgl.lib (
  if exist files.rsp del files.rsp
  for /r "%LV%\src" %%f in (*.c) do echo "%%f">>files.rsp
  cl %FL% /W0 @files.rsp >lvgl.log || (findstr /c:": error" /c:"fatal" lvgl.log & exit /b 1)
  lib /nologo /out:lvgl.lib *.obj >nul || exit /b 1
  del *.obj
)
cl %FL% /std:c++20 /W3 /EHsc "%SRC%\callloc.cpp" "%SRC%\ui\worldmap.cpp" "%~dp0test_map.cpp" || exit /b 1
link /nologo /out:"%OUT%\test_map.exe" callloc.obj worldmap.obj test_map.obj lvgl.lib || exit /b 1
"%OUT%\test_map.exe" "%OUT%"
