# Day & Night City — Computer Graphics Project

A 3D city you can drive around in, built with **C++ and OpenGL (fixed pipeline) + GLUT** in Visual Studio.
The project was made for the Computer Graphics course and covers every topic from the lectures and the lab sessions in one interactive scene.

## Screenshots

**Day**
![Day](images/day.png)

**Sunset**: the sky and light colours change with the time of day
![Sunset](images/sunset.png)

**Night**: window lights, street lamps and car headlights switch on automatically
![Night](images/night.png)

**The park at night**: the fountain, the pond and lit streets
![Park at night](images/night_park.png)

**Top view (orthographic camera, key C)**: the whole city with the mirror pond, shadows and the minimap
![Top view](images/top_view.png)

## Features → course topics

| Course topic | Where it appears in the project |
|---|---|
| **Scan conversion** | Bresenham line, Midpoint circle and scanline polygon fill, used to draw the speedometer and the minimap |
| **Clipping** | Cohen–Sutherland (lines) and Sutherland–Hodgman (polygons) on the minimap |
| **Geometric transformations** | translate / rotate / scale for the car, its wheels, walking people, trees and wind turbines |
| **3D viewing** | perspective chase camera, bumper camera, and an orthographic top view |
| **Lighting** | the sun (changes during the day), two headlight spotlights, glowing windows and street lamps at night |
| **Colours** | Gouraud shading, sky and light colours that change with the time of day, fog |
| **Shadows** | planar projected shadows (shadow matrix) with the stencil buffer |
| **Reflection** | a mirror pond drawn with the stencil buffer |
| **Animation** | driving, day/night cycle, walking people, fountain, wind turbines, swaying trees, moving clouds |
| **Collision** | the car collides with buildings, the pond, trees, lamps, benches, people and the city border |
| **Sound** | engine sound whose pitch follows the speed, background music, brake, crash and horn (miniaudio) |

## Controls

| Key | Action |
|---|---|
| `W` / `S` or ↑ / ↓ | accelerate / brake |
| `A` / `D` or ← / → | steer |
| `Space` | horn |
| `C` | switch camera (chase / bumper / top view) |
| `H` | headlights on / off |
| `M` | music on / off |
| `P` | pause the day/night cycle |
| hold `T` | fast-forward the time |
| `R` | respawn the car |
| `I` | show / hide help |
| `Esc` | exit |

## How to run

1. Open `OpenGL_Project/OpenGL_Project.slnx` in **Visual Studio** (2022 or newer).
2. Visual Studio restores the **nupengl.core** NuGet package (GLUT / GLEW) automatically.
   If it does not, right-click the solution → *Restore NuGet Packages*.
3. Choose **Debug | x64** and press **F5**.

The `.wav` sound files and `miniaudio.h` must stay in the same folder as `main_1.cpp` and the `.vcxproj` file.

## Project structure

```
OpenGL_Project/
├── main_1.cpp            # the whole program
├── miniaudio.h           # single-header audio library
├── *.wav                 # engine, music, brake, crash, horn sounds
├── OpenGL_Project.slnx   # Visual Studio solution
├── OpenGL_Project.vcxproj
├── packages.config       # NuGet: nupengl.core (GLUT, GLEW)
└── Dependencies/         # glut headers and libraries
```

## Tools

C++ · OpenGL 1.x (fixed pipeline) · GLUT / freeglut · miniaudio · Visual Studio
