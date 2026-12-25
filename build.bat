@echo off
setlocal
echo Building ECLIPSE BLADE (Native C++20 / OpenGL 3.3 Core / Procedural Stereo Audio)...
g++ -std=c++20 -O3 -s -Wall -Wextra -mwindows -static -static-libgcc -static-libstdc++ ^
    src/main.cpp src/game_sim.cpp src/game_render.cpp ^
    -o EclipseBlade.exe ^
    -lopengl32 -lgdi32 -luser32 -lwinmm -ldwmapi
if %errorlevel% neq 0 (
    echo BUILD FAILED!
    exit /b %errorlevel%
)
echo BUILD SUCCESSFUL: EclipseBlade.exe
dir EclipseBlade.exe
