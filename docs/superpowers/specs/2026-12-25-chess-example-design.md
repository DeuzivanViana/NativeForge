# Chess example (Nightfile): design

Owner's ask (2026-12-25): a chess example with the game experience of the well-known chess sites, difficulty
levels against the CPU, a modern slim dark UI, and SOLID and Clean Code taken to the extreme, "to see what an
extremely organised project looks like and whether it really has an impact".

Name, pieces, colours, icons and sounds are original; only the rules of chess and common interface habits
(tap or drag, dots on legal squares, premove, players above and below the board) are shared.

## Approaches considered

1. **One folder, a few large files, like the other tools.** Quick, but does not answer the owner's question.
2. **Layers in one build target.** Tidy, but nothing stops the rules from including SDL one day.
3. **Layers as separate CMake libraries, with the tests as another program.** Chosen: the build itself refuses
   a dependency in the wrong direction, and "Run tests (CTest)" checks rules, CPU and screens without a phone.

## Layers (each may only use the ones above it)

| Folder | Holds | Knows about |
| --- | --- | --- |
| `chess/` | board, moves, rules, FEN, SAN | nothing else |
| `engine/` | evaluation, search, difficulty, CPU opponent | `chess/`, the `Opponent` interface |
| `game/` | session, clocks, premove, saved game; interfaces it needs | `chess/` |
| `ui/` | screens and widgets drawn on an abstract `Canvas` | `game/`, `chess/` |
| `platform/` | SDL canvas, SVG pictures, synthesized sound, files | implements the interfaces |
| `main.cpp` | creates the concrete objects and connects them | everything |

## Decisions

- C++20, SDL3 + SDL3_image (SVG pieces) + SDL3_ttf. No assets to load: art is SVG text, sound is synthesized.
- Moves copy the position. Simpler than make/unmake and fast enough for the levels offered.
- Evaluation is a list of terms and a level is a row in a table: both grow without editing the search.
- Eight levels from depth 1 with large random errors to a timed full search. No Elo claims: not measured.
- CMake first (it brings the tests); the built-in build works too.
- The project's `docs/ARCHITECTURE.md` says where the organisation paid off and what it cost, for the owner.

## Tests

Perft counts from published positions, rules and draws, SAN and FEN round trips, clock, session, saved game,
mates and level behaviour, board geometry, and whole taps through the screens with a fake canvas. A JVM test pins the
template's files, packages and layering (no SDL outside `platform/` and `main.cpp`).
