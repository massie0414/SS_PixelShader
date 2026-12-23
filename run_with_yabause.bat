@ECHO Off
cd /d "%~dp0"
if exist game.iso (
"C:\joengine\Emulators\yabause\yabause.exe" -a -i "%cd%\game.iso"
) else (
echo Please compile first !
pause
)
