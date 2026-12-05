@echo off
setlocal

rem ============================================================
rem gen_font_atlas.bat
rem
rem Usage: gen_font_atlas.bat <font-file> [output-name]
rem
rem  Arg1: font file path (.ttf / .otf)  [required]
rem  Arg2: output folder name            [optional, defaults to font filename]
rem
rem Output: %AQ_GAME_DIR%\Assets\Font\<output-name>\atlas.json / atlas.png
rem         (AQ_GAME_DIR unset: <engine root>\..\Game\Assets\Font)
rem ============================================================

if "%~1"=="" (
    echo.
    echo [Usage] %~nx0 ^<font-file^> [output-name]
    echo.
    echo  Arg1 : font file path  (required)
    echo  Arg2 : output folder   (optional - defaults to font filename)
    echo.
    echo [Example]
    echo  %~nx0 "C:\Git\<game>\Game\Assets\Font\MyFont.otf"
    echo  %~nx0 "C:\Git\<game>\Game\Assets\Font\MyFont.otf" MyFont
    echo.
    exit /b 1
)

set FONT_FILE=%~1

if not exist "%FONT_FILE%" (
    echo [ERROR] Font file not found: %FONT_FILE%
    exit /b 1
)

if "%~2"=="" (
    set OUTPUT_NAME=%~n1
) else (
    set OUTPUT_NAME=%~2
)

set TOOLS_DIR=%~dp0
set ASSETS_FONT_DIR=%TOOLS_DIR%..\..\..\Game\Assets\Font
if defined AQ_GAME_DIR set ASSETS_FONT_DIR=%AQ_GAME_DIR%\Assets\Font

if not exist "%ASSETS_FONT_DIR%\" (
    echo [ERROR] Output folder not found: %ASSETS_FONT_DIR%
    echo         Set AQ_GAME_DIR to the game's Game folder ^(it must contain Assets\Font^),
    echo         or place the engine as a submodule at ^<game^>\Engine.
    exit /b 1
)
set CHARSET_FILE=%ASSETS_FONT_DIR%\charset.txt
set OUTPUT_DIR=%ASSETS_FONT_DIR%\%OUTPUT_NAME%

if not exist "%CHARSET_FILE%" (
    echo [ERROR] charset.txt not found: %CHARSET_FILE%
    exit /b 1
)

if not exist "%OUTPUT_DIR%" (
    echo Creating folder: %OUTPUT_DIR%
    mkdir "%OUTPUT_DIR%"
)

echo.
echo [MSDF Atlas Generate]
echo   Font    : %FONT_FILE%
echo   Output  : %OUTPUT_DIR%
echo   Charset : %CHARSET_FILE%
echo   Size    : 32px  pxRange: 4  Atlas: 4096x4096
echo.

"%TOOLS_DIR%msdf-atlas-gen.exe" ^
  -font "%FONT_FILE%" ^
  -type msdf ^
  -format png ^
  -imageout "%OUTPUT_DIR%\atlas.png" ^
  -json     "%OUTPUT_DIR%\atlas.json" ^
  -charset  "%CHARSET_FILE%" ^
  -size 32 ^
  -pxrange 4 ^
  -dimensions 4096 4096

if %errorlevel% neq 0 (
    echo.
    echo [ERROR] Atlas generation failed (exit code: %errorlevel%)
    exit /b %errorlevel%
)

echo.
echo [Done] atlas.json / atlas.png saved to:
echo   %OUTPUT_DIR%
echo.
endlocal