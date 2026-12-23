@ECHO Off
SETLOCAL
cd /d "%~dp0"
SET COMPILER_DIR=C:\joengine\Compiler
SET PATH=%COMPILER_DIR%\WINDOWS\Other Utilities;%COMPILER_DIR%\WINDOWS\bin;%PATH%
make re
