# Little guy for Rocksmith 2014

A mod that replaces Rocksmith's chord detection. It listens to your guitar with a small neural network ([Little guy](https://github.com/FairlyLittleAlchemist/little-guy)), decides if you hit the chord, and shows which notes it heard.

<img src="setup/chord-box.png" width="440" alt="The chord box: a chord that was hit, and one with a wrong note on the G string">

## Requirements

- Rocksmith 2014 Remastered on Windows, version from September 2022
- [RS ASIO](https://github.com/mdias/rs_asio) and an audio interface. A Real Tone Cable without RS ASIO won't work.
- [Visual C++ runtime, x86](https://aka.ms/vs/17/release/vc_redist.x86.exe). You probably have it already.

## Install

1. Close Rocksmith.
2. Download `LittleGuy-Rocksmith-Setup.exe` from [Releases](../../releases) and run it.
3. Start the game.

The exe isn't signed, so Windows may show a warning. Click *More info*, then *Run anyway*.

To uninstall, close the game and run the setup again. It puts your original files back.

**If you already use RSMods:** this installs its own build of RSMods 2.1 with Little guy included. Your current version is backed up and restored when you uninstall.

## What it does

- Checks chords in songs and chord lessons. Single notes, slides, bends, hammer-ons and harmonics are still checked by the game.
- In chord lessons, a chord counts if either the game or Little guy hears it.
- One strum counts for one chord. If the song repeats a chord, you have to strum again.
- Follows the tuning of the song.
- Boosts a quiet input for its own detection. Your calibration isn't changed.

In the chord box, a hollow dot is a note to play, a filled dot is a note it heard, and an X is an extra note. When you play something the song doesn't have nearby, like in the menus, the box guesses where your hand is.

## Settings

Open `RSMods.exe` (2.0 or newer) and look for Little guy under *Mods*. You can switch chord checking back to the game, change the detection delay, and move, resize or hide the chord box.

## Accuracy

Tested on recordings of a guitarist who wasn't in the training data, at the default 20 ms setting:

| | Correct chords accepted within 0.2 s | Wrong chords accepted |
|---|---|---|
| 1,154 real strums | 99.7% | 1.9% |
| 921 strums of 5 and 6 strings, put together from single-string recordings | 96.7% | 2.5% |

Most of the wrong ones it lets through are a single string that's one or two frets off. About 1 in 20 of those get accepted.

These numbers come from recordings, not from people playing the game.

## Known issues

- Palm-muted chords haven't been tested.
- No bass support.
- This is an early version and hasn't been tried on many setups. If something goes wrong, open an issue and tell me your guitar, your interface and the chord.

## Building

You need git and Visual Studio 2022 or newer with C++ for x64 and x86. Run `.\build.ps1`. It downloads Little guy and RSMods for you.

## Credits

Uses RSMods, RS ASIO, RocksmithAudioBridge, JIT-MPE, GuitarSet, Guitar-TECHS, chords-db and DadaGP. Details are in [THIRD_PARTY.md](THIRD_PARTY.md). MIT license.

Fan project, not affiliated with Ubisoft.
