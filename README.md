# ECLIPSE BLADE — Crimson Sanctuary

A lightweight, native Windows C++20 Hack-and-Slash action game engineered with a custom **OpenGL 3.3 Core HDR Rendering Engine** and a **Real-Time Procedural Stereo Audio Synthesizer** — compiled into a single standalone ~1.2 MB executable with zero external DLL or asset dependencies.

## Features

- **Ultra-Lightweight Native Desktop Binary**: Standalone `EclipseBlade.exe` (~1.2 MB), instant startup (<50ms), zero Electron/runtime bloat, locked VSync frame pacing, High-DPI aware, Windows 10/11 Dark Titlebar, Borderless Fullscreen (`F11`).
- **Custom OpenGL 3.3 Core HDR Pipeline**:
  - Procedural gothic stonework sanctuary floor with real-time dynamic point lights (up to 16 simultaneous lights) and wet puddle specular highlights.
  - Anti-aliased SDF primitives + 4x sub-stepped HDR emissive blade arc ribbons + flowing physics-driven scarf strip.
  - Dual-pass separable Gaussian Bloom, ACES Filmic Tone Mapping, Radial Shockwave Refraction Ripples, Chromatic Aberration, Vignette, and 1-frame Perfect Parry Impact Flash.
- **AAA Hack-and-Slash Combat System**:
  - **Input Buffering (160ms)** & **Animation Canceling** into Dash/Parry.
  - **4-Hit Light Combo Chain**: Fast slashes → 360° whirlwind → **Crimson Crescent** piercing wave finisher.
  - **Heavy / Charged Judgment Cut**: Tap for Shield-Breaking Eclipse Cleave, or Hold (`0.42s`) for **Judgment Cut** (high-speed Iaijutsu dash-slash with delayed cross-slashes!).
  - **Shadow Dash & Shadow Step (Perfect Dodge)**: Dash right before an enemy attack lands to trigger **Eclipse Slow-Mo**, instant Stamina refill, and guaranteed Critical Hit empowerment.
  - **Sekiro-Style Perfect Parry & Deflect**: Chain-parry melee strikes to stagger/armor-break enemies for 2.5× Critical Ripostes, and deflect enemy void orbs straight back into the crowd!
  - **Eclipse Overdrive Ultimate**: Build 100% Wrath to unleash crimson overdrive (+attack speed, blade waves on every slash, lifesteal).
  - **DMC-Inspired Style Rank (`D` → `SSS`)**: Dynamically boosts score multipliers and layers the procedural combat music.
- **5 Enemy Archetypes + Multi-Phase Boss**:
  - *Ash Stalker*, *Iron Halberdier* (front energy shield), *Hex Weaver* (deflectable void orbs), *Blight Juggernaut* (molten ground slams), *Phantom Assassin* (shadow teleport ambush), and **MALAKOR, THE ECLIPSE ARCHON** (Wave 5, 10, 15... with Phase II *Blood Eclipse* lightning pillars).
- **9 Stackable Roguelite Eclipse Boons**: Draft upgrades between waves (*Thunderstep*, *Vampiric Edge*, *Crimson Wave*, *Iron Riposte*, *Phantom Echo*, *Relentless Tempo*, *Executioner's Mark*, *Aegis Pulse*, *Soul Siphon*).
- **Zero-Asset Procedural Audio Engine**: Real-time 44.1 kHz stereo `waveOut` synthesizer generating dynamic combat SFX (steel whooshes, resonant bell parries, sub-bass slams, witch-time warps) and an adaptive 132 BPM D-Phrygian dark-synth soundtrack.

## Controls

| Action | Keyboard & Mouse | Gamepad (XInput) |
| :--- | :--- | :--- |
| **Move** | `W A S D` / Arrow Keys | Left Stick |
| **Aim** | Mouse Cursor | Right Stick |
| **Light Combo (4-Hit)** | `LMB` / `J` | `X` |
| **Heavy Cleave / Hold Judgment Cut** | `RMB` / `K` | `Y` |
| **Shadow Dash (Perfect Dodge)** | `SPACE` / `Shift` | `A` / `RT` |
| **Perfect Parry / Deflect** | `Q` / `E` / `MMB` | `B` / `LB` / `LT` |
| **Eclipse Overdrive (100% Wrath)** | `R` / `F` | `RB` |
| **Boon Selection** | Click Card or `1` `2` `3` | — |
| **Pause / Resume** | `ESC` | `Start` |
| **Toggle Mute** | `M` | — |
| **Borderless Fullscreen** | `F11` / `Alt+Enter` | — |
| **Save GPU Screenshot** | `F12` | — |

## Project Structure

```text
.
├── build.bat            # MinGW-w64 C++20 static build script
├── README.md            # Documentation & controls
└── src/
    ├── main.cpp         # Win32 window, High-DPI, WGL OpenGL 3.3 context, XInput & game loop
    ├── game.h           # Core game state, entities, combat constants, boons & structs
    ├── game_sim.cpp     # Combat simulation, AI archetypes, boss phases, parry/dodge & waves
    ├── game_render.cpp  # Arena, characters, blade ribbons, particles, boss & HUD rendering
    ├── renderer.h       # OpenGL 3.3 Core HDR pipeline, dynamic lights, Gaussian bloom & ACES
    ├── audio.h          # Real-time 44.1 kHz stereo procedural SFX & D-Phrygian music synth
    ├── gl_loader.h      # Lightweight runtime OpenGL 3.3 function loader (no GLEW/GLAD)
    └── math_util.h      # Vectors, matrices, easing, noise & geometry helpers
```

## Build From Source

Requires MinGW-w64 `g++` (C++20) on Windows:

```bat
build.bat
```

Then run `EclipseBlade.exe`!

### Linked System Libraries
`-lopengl32 -lgdi32 -luser32 -lwinmm -ldwmapi` (100% Windows built-ins, statically linked `libgcc`/`libstdc++`).

## Technical Notes

- **Zero External Assets / DLLs**: All visuals (procedural gothic floor, SDF shapes, emissive blade ribbons, bloom shaders) and audio (SFX + 132 BPM dark-synth soundtrack) are generated mathematically at runtime.
- **Persistent High Score**: Saved locally in `eclipse_save.dat` (excluded from Git via `.gitignore`).
- **Prebuilt Binary**: `EclipseBlade.exe` is excluded from Git to keep the repository lightweight; compile it locally with `build.bat`.
