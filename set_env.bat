@echo off

rem Copyright (c) 2026 Aleksandr Bocharov
rem SPDX-License-Identifier: MIT
rem 2026-11-28
rem https://github.com/Aleksandr3Bocharov/refalab

rem *******************************************************************
rem set_env.bat
rem set environment variables for RefalAB (user environment, setx)
rem *******************************************************************

rem Check for spaces in the folder path
set "current_dir=%~dp0"
if not "%current_dir%"=="%current_dir: =%" (
    echo ============================================================
    echo [ERROR] The folder path contains spaces!
    echo Current path: %~dp0
    echo.
    echo Please rename the folders or move the project to a path
    echo without spaces ^(for example, C:\refalab\^).
    echo ============================================================
    pause
    exit /b
)

rem If there are no spaces, set environment variables
rem Environment variables of RefalAB (used by the scripts):
rem REFALABBIN, REFALABLIB, REFALABINCLUDE - the directories of the compiler binaries, of the libraries and of the headers
rem REFALABLLFLAGS, REFALABLLFLAGS_DBG - the options of clang for the LLVM IR of a RefalAB module (release, debug)
rem REFALABCFLAGS, REFALABCFLAGS_DBG - the options of the C compiler for the modules in C (release, debug with -Dmdebug)
rem REFALABLFLAGS, REFALABLFLAGS_DBG - the linker options of a program: the standard initiator and the library (release, debug)
rem REFALABLFLAGS_DEBUGGER, REFALABLFLAGS_DEBUGGER_DBG - the same with the debugger initiator
rem These values are stored in the user environment, they are available in new command prompts.
rem
setx REFALABBIN %~dp0bin
setx REFALABLIB %~dp0lib
setx REFALABINCLUDE %~dp0include
setx REFALABLLFLAGS "-O2 -Wno-override-module"
setx REFALABLLFLAGS_DBG "-O0 -g -Wno-override-module"
setx REFALABCFLAGS "-pipe -Wall -O2"
setx REFALABCFLAGS_DBG "-pipe -Wall -O0 -g -Dmdebug"
setx REFALABLFLAGS "%~dp0lib\obj\refalab_initiator.o -L%~dp0lib -lrefalab -pthread"
setx REFALABLFLAGS_DBG "%~dp0lib\obj\refalab_initiator_dbg.o -L%~dp0lib -lrefalab_dbg -pthread"
setx REFALABLFLAGS_DEBUGGER "%~dp0lib\obj\refalab_debugger.o -L%~dp0lib -lrefalab -pthread"
setx REFALABLFLAGS_DEBUGGER_DBG "%~dp0lib\obj\refalab_debugger_dbg.o -L%~dp0lib -lrefalab_dbg -pthread"

echo ============================================================
echo [SUCCESS] All environment variables for RefalAB are set!
echo [IMPORTANT] Please restart your command prompt (cmd) for changes to take effect.
echo ============================================================
pause
exit /b 0