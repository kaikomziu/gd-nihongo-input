@echo off
rem Nihongo Input ?????????? GD ? geode\mods ???????
set "PATH=%PATH%;C:\Program Files (x86)\Microsoft Visual Studio\Installer"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "GEODE_SDK=%USERPROFILE%\Desktop\Claude\geode-sdk"
set "GEODE_BINDINGS_REPO_PATH=%USERPROFILE%\Desktop\Claude\geode-bindings"
set "PATH=%USERPROFILE%\Desktop\Claude\geode-cli;%PATH%"
cd /d %~dp0
if not exist build\build.ninja (
  cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_C_COMPILER=C:/Program Files/LLVM/bin/clang-cl.exe" "-DCMAKE_CXX_COMPILER=C:/Program Files/LLVM/bin/clang-cl.exe" "-DCMAKE_LINKER=C:/Program Files/LLVM/bin/lld-link.exe" -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DFMT_MODULE=OFF || exit /b 1
)
cmake --build build || exit /b 1
