# Architecture

## From disc to program

```
user's CHD -> extract_disc.py -> code_survey.py -> recompile.py     -> C++ -> clang -> x64
                                 program images -> recompile_vu.py  -> C++ -> clang -> x64
```

| Part | Role |
|---|---|
| `engine/guest/guest.h` | Register context, memory access, arithmetic with console semantics |
| `engine/guest/kernel.cpp` | Threads (Windows fibers), semaphores, 59.94 Hz clock, interrupts callbacks |
| `engine/guest/services.cpp` | Disc access, module loading, text output, calls from services into the game |
| `engine/guest/memcard.cpp` | Memory card service backed by a Windows folder |
| `engine/guest/pad.cpp` | Controller service with a replaceable input source |
| `engine/guest/sound.cpp` | Replaces the Ubisoft sound modules: files, samples, voices, streams, mixing to 48 kHz |
| `engine/guest/camera.cpp` | The free camera; tells when a scene is running |
| `engine/guest/skip.cpp` | Holding a button to skip scenes, texts and films |
| `engine/guest/words.cpp` | Names of PlayStation buttons in the game's texts give way to the player's own |
| `engine/achievements/` | `ra.cpp` and `session.cpp`: RetroAchievements. `here.cpp`: the list and the unlocks of this computer |
| `engine/guest/voice.h` | The sound chip's decoding and its curve between samples |
| `engine/guest/overrides.txt` | Original library functions replaced by native ones |
| `engine/gfx/frontend.cpp` | Reads the game's vertex and drawing lists, runs the translated vertex programs |
| `engine/gfx/scene.cpp` | Turns drawing packets into textures, state and triangles |
| `engine/gfx/sharpen.cpp` | Makes signs, letters and panels larger with clean edges |
| `engine/gfx/render_d3d11.cpp` | Direct3D 11 renderer. Knows nothing about the console |
| `engine/media/` | MPEG-2 decoder and video player, written for this project |
| `engine/app/main.cpp` | The game window: SDL3 for window, input and sound output |
| `engine/app/prompts.cpp` | Pictures of the player's own buttons, the sign for skipping |
| `engine/app/mouse.h` | Aiming with the mouse |
| `engine/guest/boot_probe.cpp` | Development tool without a window: tests, pictures, sound recording |

## How graphics work, and where the boundary is

The game's OpenGL-style library builds lists of vertices, small vertex programs and drawing packets. Its functions
have no names and are spread through the engine, so the port does not replace them one by one. It lets the library
build its lists and translates the **result**:

- Vertex programs (VU0/VU1 microcode) are translated to C++ ahead of time, like the rest of the code.
- Drawing packets become Direct3D textures, blend states and triangles.

This is a translation layer for the console's drawing format. It decodes the packet and register layout, and keeps a
4 MB texture memory, because the game writes textures in one format and reads them in another. No processor is
interpreted and no emulator code is used. Drawing happens at any resolution (`render_scale`).

## Resolution, wide view and pictures in between

- **Recorded pictures.** `scene.cpp` turns the game's drawing into a `Frame`: a list of steps with their vertices.
  `render_d3d11.cpp` draws it at any size, and as often as needed.
- **Wide view.** The engine sets its perspective in two functions (`0x175DD0`, `0x2D2D70`). `hle_frustum` widens left
  and right before they run, so the engine's own visibility tests follow. The height of the view does not change. Flat
  things (HUD, text) keep their shape: groups stay on their side, full-width ones are stretched. Menu and credits are
  composed for 4:3 and stay so. Beyond 32:15 the engine would leave out objects at the sides, so the view stops there.
- **Pictures in between.** The game always runs at 59.94 steps per second; nothing goes faster. Each packet of the
  vertex program comes with its object's matrix. Objects are recognised in the next picture by their texture
  coordinates, and the matrix that takes one picture back to the other is applied by degrees. Things that cannot be
  recognised follow the camera; cuts are not blended. The view is drawn 6% larger and cropped, so that turning the
  camera uncovers no empty edges. Polygons are cut far outside the picture for the same reason, and sheets of fog, which the game cuts
  itself, keep still between two pictures. A picture there is no time to show is still drawn when it is small: the game may count on it
  later, as on the background of the loading screen. Poses, particles and the HUD still change 60 times per second.
- **Delay.** When the console puts a picture on screen the game has already finished the next one. The port shows that
  one, a picture earlier than the console. Pictures in between need to wait for the following one, which gives this back.

## Threads
On the console the processor, the vertex unit and the drawing chip work side by side, and the game waits for a signal
when a transfer ends. The port keeps that contract with separate threads, each strictly in order:

1. the translated game, sound and input;
2. vertex programs (`frontend.cpp`);
3. drawing packets, textures and Direct3D (`scene.cpp`, `render_d3d11.cpp`);
4. above 60 pictures per second, one more that draws and presents in step with the screen.

The data of a transfer is copied when it starts, because the game sometimes reuses the memory
at once. The game learns that a transfer ended only when it really has. Tests in virtual time (`PK_SPEED=0`) use one thread, so
that the same input always gives the same run. `PK_ONE_THREAD=1` does it at normal speed, to look for ordering faults.

Vertex programs are translated twice: a fast version that starts only at known places, and a complete one that can start
anywhere. The fast one hands over to the complete one when needed, so a missing entry costs speed, never correctness.

## Rules
- Translated code is ordinary compiled C++. There is no instruction interpreter.
- An unimplemented service stops with its name and caller instead of inventing a result.
  Exceptions: a few drawing modes are approximated and leave a note in the log when met. None was met in any of the 15 maps, nor by
  a random player in the 13 levels.
- Game data keeps its original addresses, so achievement conditions can later read them directly.
- While the game waits for the disc and nothing is audible, the clock jumps ahead. This shortens loading.

## Launcher and game

Two programs. The launcher knows nothing about the console or the rules of the game; the game knows nothing about the
launcher. They share `engine/core` (settings, mods, saves, installation) and meet only in these files, all inside the
project folder:

| File | Written by | Read by |
|---|---|---|
| `config/game.ini` | both | both. The game reads it when it starts |
| `config/mods.json` | launcher | game, when it starts |
| `mods/`, `saves/` | launcher; the game writes its own card | both |
| `logs/status.json` | game | launcher: `state` is `starting`, `running`, `closed` or `error`, with a `message` |
| `config/achievements.token`, `cache/achievements/`, `logs/achievements.json` | both; both; game | both; both; launcher (`RETROACHIEVEMENTS.md`) |
| `logs/game.log` | game | people |

The launcher starts the game's program from its own folder (`PKGame.exe`, or `pk_game_dev.exe` in development) with the project folder as
its argument, and waits for its end. A last state other than `closed` is reported as an error with the message.

Before that PLAY checks: settings applied, mods without problems, disc data complete and of the right version (SHA-256 of
the program), game program present, save card present, folders writable.

| Part | Role |
|---|---|
| `engine/core/` | Shared library, tested by `core_test` |
| `engine/guest/mod_layer.cpp` | Answers "is this file, texture or sound replaced?" for the disc, picture and sound services |
| `engine/achievements/` | RetroAchievements for both programs |
| `engine/ui/canvas.cpp` | Drawing for both, with Direct2D and DirectWrite, including the game's own lettering |
| `launcher/ui.cpp` | Buttons, lists, sliders; mouse, keyboard and controller |
| `launcher/pages.cpp`, `achievements.cpp`, `app.cpp` | The pages, and what they do |
| `launcher/facts.h` | Texts of the first page, each checked in the disc, the program or a run |
| `launcher/main.cpp` | Window (SDL3), and `--test <script>`, which drives the same pages without a window |

The launcher's pictures are made from the player's own disc by the launcher itself (`art.cpp`) after the
installation: it runs `PKGame.exe <root> --picture <map> <number> <folder>` a few times, unseen. They stay on that computer. Without them it draws simple shapes and ordinary letters.

**Mods and the disc.** The game walks the disc's index by itself for level files. For a replaced file the entry of the index is
changed as it is read, and points to sectors beyond the end of the disc that are served from the mod.
