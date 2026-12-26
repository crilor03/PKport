# Architecture

## Implemented

```
user's CHD -> extract_disc.py -> code_survey.py -> recompile.py -> C++ -> clang -> x64
```

| Part | Role |
|---|---|
| `engine/guest/guest.h` | Register context, memory access, arithmetic with console semantics |
| `engine/guest/kernel.cpp` | Threads (Windows fibers), semaphores, 59.94 Hz vertical blank |
| `engine/guest/services.cpp` | Disc access, module loading, text output |
| `engine/guest/memcard.cpp` | Memory card service backed by a Windows folder |
| `engine/guest/pad.cpp` | Controller service: XInput now, replaceable input source for the game window |
| `engine/guest/sound.cpp` | Stand-in for the Ubisoft sound modules: files, samples, voices and streams with real timing, no output yet |
| `engine/guest/runtime.cpp` | Dispatch, memory views, diagnostics |
| `engine/guest/boot_probe.cpp` | Development program that runs the start-up sequence |
| `engine/guest/overrides.txt` | Original library functions replaced by native ones |

Rules:

- Translated code is ordinary compiled C++. There is no instruction interpreter.
- Console libraries are replaced at function level. Hardware is not modelled.
- An unimplemented service stops with its name and caller. It never returns a made-up success silently.
  Known exceptions: graphics device registers read as zero and ignore writes; videos are skipped with a message;
  sound volume and reverb commands are accepted without effect.
- Game data keeps its original addresses, so achievement conditions can later read them directly.

## Planned, not implemented

- Native renderer behind the PS2GL API (SDL3 window; graphics API to be chosen after the VU1 study).
- Audio mixing and output, video playback, keyboard input and button remapping.
- `PKGame.exe` and a separate launcher exchanging settings through files in `config/` and process exit codes.
- Mod loading at the disc service: a file request is first resolved against enabled mods.
