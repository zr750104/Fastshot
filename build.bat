@echo off
setlocal enabledelayedexpansion
rem ============================================================
rem  FastShot ビルドスクリプト
rem  Visual Studio Build Tools (C++) が入っていれば、
rem  このバッチをダブルクリックするだけで FastShot.exe が出来ます。
rem ============================================================

cd /d "%~dp0"

rem --- Visual Studio の場所を vswhere で探す -------------------
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

if not exist "%VSWHERE%" (
    echo [エラー] Visual Studio Build Tools が見つかりません。
    echo         README.md の「ビルド環境の準備」を参照してください。
    pause
    exit /b 1
)

rem  行継続 (^) を for /f のバッククォート内で使うと環境によって壊れるため 1 行で書く
set "VSPATH="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"

if not defined VSPATH (
    echo [エラー] C++ ビルドツール ^(MSVC^) がインストールされていません。
    echo         Visual Studio Installer で「C++ によるデスクトップ開発」を追加してください。
    pause
    exit /b 1
)

call "%VSPATH%\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 (
    echo [エラー] ビルド環境の初期化に失敗しました。
    pause
    exit /b 1
)

rem --- リソース（アイコン）------------------------------------
if not exist build mkdir build
if not exist assets\app.ico (
    echo [エラー] assets\app.ico がありません。
    echo         python3 tools/make-icon.py で生成してください。
    pause
    exit /b 1
)
rc /nologo /fo build\app.res app.rc
if errorlevel 1 (
    echo [エラー] リソースのコンパイルに失敗しました。
    pause
    exit /b 1
)

rem --- コンパイル ---------------------------------------------

rem  /utf-8 は必須。ソースは BOM なし UTF-8 で日本語リテラルを含むため、
rem  これが無いと日本語版 Windows (CP932) でメニューが文字化けします。
rem  /Fo /Fe はコロン無しの形式で書く（どの MSVC バージョンでも確実に通るため）
cl /nologo /std:c++17 /EHsc /O2 /W3 /MT /utf-8 /DUNICODE /D_UNICODE ^
   /Fobuild\ /FeFastShot.exe ^
   src\main.cpp src\overlay.cpp src\editor.cpp src\annot.cpp src\capture.cpp src\imageio.cpp src\config.cpp src\appicon.cpp src\hotkeydlg.cpp src\update.cpp build\app.res ^
   /link /SUBSYSTEM:WINDOWS

if errorlevel 1 (
    echo.
    echo [エラー] ビルドに失敗しました。
    pause
    exit /b 1
)

echo.
echo ============================================================
echo  ビルド成功: %CD%\FastShot.exe
echo  実行するとタスクトレイに常駐します。Ctrl+Alt+S でキャプチャ。
echo ============================================================
pause
