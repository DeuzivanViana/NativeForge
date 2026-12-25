# How Nightfile is organised

The project follows SOLID and Clean Code as strictly as is reasonable, as an experiment: does it help? The last
section gives an answer.

## The layers

```
main.cpp ─── creates everything and connects it
   │
   ├── platform/   SDL window and canvas, SVG pictures, sound, files
   ├── ui/         screens and widgets, drawn on an abstract Canvas
   ├── engine/     evaluation, search, levels: the CPU
   ├── game/       a game in progress: turns, clocks, premove, saving
   └── chess/      board, moves, rules, notation
```

A folder may only include the ones below it, and `engine/` and `ui/` do not know each other. The rules of chess do
not know that there is a screen. `tests/layering_test.cpp` reads every `#include` and fails when one breaks this.

Dependencies on the outside world point inwards. `game/` declares what it needs as an interface (`MoveAdvisor`,
`GameStore`, `GameObserver`), and so does `ui/` (`Canvas`, `SoundPlayer`); the outer layers implement them.

## One tap, from the screen to the CPU and back

1. `SdlWindow` turns the touch into a `PointerEvent`. `App` hands it to the `GameScreen`, and it to the `BoardPanel`.
2. `BoardInput` says "from e2 to e4", and `GameSession::play` checks the move with the rules and plays it.
3. The session tells its observers: the board starts the slide, `SoundEffects` picks a sound, `AutoSave` saves.
4. The session asks its `MoveAdvisor` for an answer. It is an `EngineAdvisor`, which searches on another thread,
   inside a `PacedAdvisor`, which keeps it from answering too fast to follow.
5. Each frame, `GameSession::update` asks whether the answer is ready, and plays it.

## SOLID, with examples from here

| Principle | Where to see it |
| --- | --- |
| **Single responsibility** | `ChessClock` counts time, `BoardInput` understands gestures, `BoardPainter` draws. None does two of these. |
| **Open/closed** | A new idea for the CPU is a new `EvaluationTerm`; a new level is a row in `difficulty.cpp`. The search stays as it is. |
| **Liskov substitution** | `PacedAdvisor`, `EngineAdvisor` and the tests' `FakeAdvisor` can each stand where a `MoveAdvisor` is expected. |
| **Interface segregation** | `MoveAdvisor` has three functions, `GameStore` three. `Navigator` shows screens only the part of `App` they use. |
| **Dependency inversion** | `ui/` draws on `Canvas`, not on SDL. Only `main.cpp` names the concrete classes. |

Some habits from Clean Code: names instead of comments for *what*, comments for *why*; short functions; no unexplained
numbers; `Position` never changes, so nobody can modify it behind another part's back.

## Where to change what

| To... | Edit |
| --- | --- |
| Change colors | `ui/theme.h` |
| Redraw a piece or an icon | `platform/vector_art.cpp` |
| Make a level easier or add one | the table in `engine/difficulty.cpp` |
| Teach the CPU something | a class in `engine/evaluation_terms.*` and one line in `makeStandardEvaluator()` |
| Add a time control | `kTimeOptions` in `ui/menu_choices.h` |
| Play against a person online | another `MoveAdvisor`, chosen in `main.cpp` |
| Use another graphics library | another `Canvas` and window in `platform/` |

## Was it worth it?

**Where it paid off**

- *Tests.* The tests play whole games through the real screens, with fingers, premoves and promotions, in well under
  a second and without a window. That is only possible because the screens do not know SDL.
- *The CPU on its own.* Levels were compared by letting them play each other, with no screen involved.
- *Changes stay small.* The table above mostly names one file per change.
- *Finding things.* No source file is longer than about 200 lines, and its name says what is in it.

**What it cost**

- *More files and more lines.* The same game would fit in five or six files with less text. Headers,
  interfaces and connections do not play chess.
- *Following a call takes jumps.* The tap above passes through several classes. In one big file you would scroll.
- *Slower first build.* Dozens of files each read their headers again. Later builds only compile what changed.
- *Some speed.* `Position::after` copies the board instead of undoing moves, and evaluation terms are virtual calls. A
  competitive engine would give up this tidiness in `engine/` and gain strength.

**When not to do this.** In a program of a few hundred lines, or one that will be thrown away, interfaces with a single
implementation are only ceremony. The parts that earn their place here first are the cheapest ones: rules without
a screen, a clock that is told the time, and tests. The rest pays when a project grows, or more people join it.
