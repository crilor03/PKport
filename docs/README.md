# PK: Out of the Shadows, on PC

I wanted to play *PK: Out of the Shadows* on a PC without an emulator. The game only ever came out on consoles, so this is
an unofficial port of the PlayStation 2 version.

It runs as a normal Windows program: the game's own code was translated so that a PC can run it directly, and everything
around it (the picture, the sound, the controls, the launcher) was written new.

You bring your disc, the launcher does the rest.

## What you get

- The game in widescreen, at your monitor's resolution, and smoother than the original's 60 frames per second if your screen can do it
- Keyboard and mouse, Xbox or PlayStation controller. The game shows the buttons of whatever you're holding
- A free camera, if you want one. The original never had it
- Cutscenes you can finally skip: hold the jump button until the ring is full
- A launcher that looks after your saves, mods, settings and achievements, in English and Italian

## Getting started

1. Download `PK-Port-1.0.0.zip` from the [releases](../../../releases) and unpack it anywhere.
2. Open `PK Launcher.exe`.
3. Show it your own disc image (a `.chd` file). It gets copied and is never changed.
4. Wait about a minute, then press **PLAY**.

**Which disc?** The American PlayStation 2 version, SLUS-20478. Other versions won't work, and the launcher will tell you so.
Please don't ask me for a copy: I can't help with that.

**Windows shows a warning?** That's because the programs aren't signed. The source code is all here if you'd like to look first.

You need Windows 10 or 11 (64-bit), a graphics card with Direct3D 11, a processor with SSE4.1 (any from the last fifteen
years or so) and about 1.5 GB of space.

## Controls

A controller just works. On the keyboard, these are the ones to know:

| To do this | Press |
|---|---|
| Move | W A S D |
| Jump, confirm | Space |
| Shoot, use things | F or left mouse button |
| Look around | Left Shift or right mouse button, held |
| Lock on to an enemy | 3, held. Swipe the mouse left or right to change target |
| Change outfit | E or wheel button |
| Back, cancel | Q |
| Pause | Enter |
| Full screen | F11 |

You can change every one of them in the launcher. The complete list of keys and settings, and what's different from the console, is in
[SETTINGS.md](SETTINGS.md).

## Is it finished?

Nearly everything is there: all the levels load, films, music, saves and achievements work, and a long list of automatic tests
passes before every version. But tests don't play like people do. Two things still need a human:

- playing the whole story from start to finish
- unlocking an achievement on the RetroAchievements website with a real account

If you do either, please tell me how it went, good or bad. [VALIDATION.md](VALIDATION.md) has the honest, detailed list.

## Something broke?

Open an [issue](../../../issues) and tell me which level you were in and what you were doing. If you can, add the file
`logs\game.log` from the game's folder: it often helps to find the cause.

## For the curious

- [MODDING_GUIDE.md](MODDING_GUIDE.md): swap textures, music and sounds
- [ARCHITECTURE.md](ARCHITECTURE.md): how a PlayStation 2 game becomes a Windows program
- [REVERSE_ENGINEERING_NOTES.md](REVERSE_ENGINEERING_NOTES.md): what turned up inside the game along the way
- [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md): build it yourself
- [CHANGELOG.md](CHANGELOG.md): what changed, version by version

## Thanks

To the people behind [SDL](https://www.libsdl.org), [RetroAchievements](https://retroachievements.org) and
[MAME](https://www.mamedev.org), whose work this port stands on, and to the authors of Raymap, whose notes on the game's file
formats saved a lot of guessing. Licences and versions are in [THIRD_PARTY.md](THIRD_PARTY.md).

## The legal part

This is a fan project. It has nothing to do with Disney, Ubisoft, Sony or RetroAchievements, and *PK: Out of the Shadows*
belongs to its owners. There are no levels, sounds, films or disc images in here; the only picture from the game is the PK logo, used
as the icon of the programs. `PKGame.exe` was made by translating the game's own program, so it is derived from it.

The code written for this project is under the GPL, version 3 (see `LICENSE`). That does not cover the game itself or anything that
comes from it.
