@echo off
rem ---------------------------------------------------------------------------
rem The separate GUI build is gone. gui.cpp and gpustress.cpp are now linked into
rem ONE exe: double-click gpustress.exe for the window, add --cli for the
rem console tool. Use build.bat (it needs the CUDA Toolkit, because it also
rem rebuilds the embedded cubins).
rem ---------------------------------------------------------------------------
echo.
echo  gpustress-gui.exe no longer exists - the GUI and the console tool
echo  are a single binary now:  gpustress.exe  (--cli = console mode)
echo.
echo  To rebuild everything, run:  build.bat
echo.
pause
