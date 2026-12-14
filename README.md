# Beat 'em up (C++ / SDL2)

A 2D beat 'em up game written in C++ with SDL2. The scene uses a pseudo-3D perspective: characters move along a floor that recedes towards a horizon line.

## Features
- Start menu and game loop with frame-rate-independent movement
- Player movement and attacks (hand and cane)
- Level layout loaded from `level.txt`
- A custom bitmap font (8×8 charset) and BMP sprites

## Build
Open `Beatemup.sln` in Visual Studio and build the project for x86. SDL2 2.0.10 is bundled with the repository (`SDL2-2.0.10/`, `SDL2.dll`).

## Tech
C++, SDL2, Visual Studio
