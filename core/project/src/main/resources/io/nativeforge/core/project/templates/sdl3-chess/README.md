# Nightfile

Chess against the CPU, with eight levels, in C++20 with SDL3.

- Tap or drag pieces; dots show where they may go. Move while the CPU thinks to leave a premove.
- Clocks from 1 to 15 minutes, or none. Take back, hints, flip the board, and tap any move to look back at it.
- An unfinished game is saved after every move and waits on the first screen.
- The pieces, icons and sounds are made by the code: there are no files to load.

## Build

Press Run in NativeForge. With CMake there is also **Run tests (CTest)**, which checks the rules, the CPU and the
screens without opening the game. On a computer with SDL3, SDL3_image and SDL3_ttf installed:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Read the code

Start with `src/main.cpp`, then [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how the parts fit, where to make each
kind of change, and what this much organisation costs.
