# Little guy for Rocksmith 2014

[Little guy](https://github.com/FairlyLittleAlchemist/little-guy) listens to your guitar while you play Rocksmith and shows what he hears next to what the game wants, on the same strings and frets. If you like, he can judge your notes instead of the game.

## Put him in

1. Close Rocksmith.
2. Download **LittleGuy-Rocksmith-Setup.exe** from the [latest release](../../releases/latest), open it and choose **Add him to Rocksmith**.
3. Start Rocksmith and play.

Windows may say it does not know this program, because it is not signed: choose *More info*, then *Run anyway*.

## Take him out

Close Rocksmith, open the setup again and choose **Take him out**. The game folder goes back to how it was, including RSMods if you had it.

## You need

- Rocksmith 2014 Remastered on Windows, the September 2022 version
- [RS ASIO](https://github.com/mdias/rs_asio) in the game folder, and an audio interface. He gets your guitar from there, so a Real Tone Cable without RS ASIO does not work.
- the [Microsoft Visual C++ runtime, x86](https://aka.ms/vs/17/release/vc_redist.x86.exe). Most gaming PCs already have it.

If you already use RSMods: this puts in a build of RSMods that has Little guy in it, and keeps yours safe for when you take him out.

## In the game

**F9** opens the settings. At first the game judges your notes as always and he only shows what he hears. Set *who judges notes* to *Little guy* to let his answer count.

## How he decides

The same notes can be played in several places, and in a big chord the high strings hide in the overtones of the low ones. So he does not compare lists of notes. He asks which hand position explains best what he hears, starting from the one the game wants. That position is what you see, and the chord passes when the wanted notes are part of it.

On a guitarist he never learned from:

| Right strums that pass | Every note must be heard | This way |
|---|---|---|
| Real chords, 2 to 4 notes | 89% | 99% |
| Chords built from single strings, 5 to 6 notes | 73% | 93% |

The price: he also lets 1 to 3 of 100 wrong chords through (one string a fret or two off, or another chord), where the strict way lets almost none through.

## Good to know

- This is an early version. Replayed on a recording of a first real song, he agreed with 11 of the 27 chords that the game accepted, so letting him judge is still an experiment.
- So far it was only tried in standard tuning. Other tunings are built in but untested, and bass is not supported.
- Nothing is sent anywhere. He only saves your playing if you switch on *record my playing for testing*.

## Build it yourself

With git and Visual Studio 2022 or newer (C++ for x64 and x86), run `.\build.ps1`. It downloads Little guy and RSMods by itself. `mod` is the part inside the game, `setup` is the setup and the listener beside the game, `tests` are the tests.

## Thanks

RSMods, RS ASIO, RocksmithAudioBridge, JIT-MPE, GuitarSet and Guitar-TECHS: see [THIRD_PARTY.md](THIRD_PARTY.md). The code in this repository is under the [MIT licence](LICENSE).
