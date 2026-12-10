@echo off
rem Rebuilds the C++ code of the rebuild project.
call "C:\Users\finol\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" DeathlessLandsEditor Win64 Development -Project="%~dp0DeathlessLandsR.uproject" -WaitMutex
