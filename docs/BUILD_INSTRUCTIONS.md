# Build instructions

All tools are portable and live in `D:\PKport\tools`. Python 3 is the only system tool used.

| Tool | Version | SHA-256 of the download |
|---|---|---|
| MinGit | 2.56.1.2 | `e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28` |
| CMake | 4.5.2 | `146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d` |
| Ninja | 1.13.2 | `07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65` |
| llvm-mingw | 20261215 ucrt x86_64 | `3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797` |
| MAME (for `chdman`) | 0.289 | `a1aa7912168c9d1b05e611906bc21b8b9be3935822aead36d12a1da363150b7d` |

Run these from `D:\PKport`. The first two are needed once.

```powershell
tools\mame\chdman.exe extractcd -i disneyspkoutoftheshadows.chd -o assets\extracted\disc\game.cue -ob assets\extracted\disc\game.bin
```

```powershell
python -I tools\scripts\extract_disc.py assets\extracted\disc\game.bin assets\extracted\files assets\extracted\manifest.json
```

Translate and build (create `assets\extracted\analysis` first if it is missing):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\scripts\build.ps1 -Translate
```

Run the boot probe (memory card folder, then the time limit in seconds):

```powershell
build\dev\boot_probe.exe assets\extracted\files\SLUS_204.78 assets\extracted\disc\game.bin saves\memcard1 10
```

Run the tests:

```powershell
build\dev\guest_math_test.exe
```

The optional last argument of `boot_probe` presses buttons at given frames, for example `start@60,cross@600`.

Start-up test, about 20 seconds:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\boot_test.ps1
```

The second argument must be a new or empty folder:

```powershell
build\dev\service_test.exe assets\extracted\files\SLUS_204.78 temp\card_test
```

`build\generated` is derived from the game. Never distribute or commit it, or binaries built from it.
