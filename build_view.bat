@echo off
setlocal
cd /d "%~dp0"

where cl.exe >nul 2>nul || (echo cl.exe not found - use the x64 Native Tools prompt & exit /b 1)
where rc.exe >nul 2>nul || (echo rc.exe not found & exit /b 1)

rem Resources
rc /nologo /i "The Last of Us - Part 1" /fo cant_deny_that_view.res cant_deny_that_view.rc
if errorlevel 1 (echo RC FAILED & exit /b 1)

rem DLL and map
cl /nologo /LD /O2 /EHsc /W4 /w14459 cant_deny_that_view.cpp ^
   cant_deny_that_view.res ^
   /link /OUT:cant_deny_that_view.dll /MAP:cant_deny_that_view.map
if errorlevel 1 (echo BUILD FAILED & exit /b 1)

del /q cant_deny_that_view.obj cant_deny_that_view.exp ^
       cant_deny_that_view.lib cant_deny_that_view.res 2>nul

echo.
echo Built cant_deny_that_view.dll
exit /b 0
