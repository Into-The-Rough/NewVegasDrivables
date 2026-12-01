@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b %errorlevel%
pushd "%~dp0.."
set "DRV_HARNESS=%TEMP%\NewVegasDrivables_ConfigKeysHarness"
if not exist "%DRV_HARNESS%" mkdir "%DRV_HARNESS%"
cl /nologo /std:c++17 /EHsc /O2 /Fo"%DRV_HARNESS%\\" /Fe:"%DRV_HARNESS%\ConfigKeysHarness.exe" tests\ConfigKeysHarness.cpp drivables\ConfigKeys.cpp
if errorlevel 1 exit /b %errorlevel%
"%DRV_HARNESS%\ConfigKeysHarness.exe"
popd
