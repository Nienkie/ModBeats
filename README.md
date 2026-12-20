<p align="center"><img src="icon.svg" width="96" height="96" alt="ModBeats logo"></p>

# ModBeats

Play custom Beat Saber songs on your PS4, using nothing but the console.

![ModBeats on PS4](docs/img/start.jpg)

**[Download the latest release](https://github.com/Nienkie/ModBeats/releases/latest)** · [Website](https://nienkie.github.io/ModBeats/)

## What is it?

ModBeats is a small app for a PS4 with GoldHEN. You search the song library of [BeatSaver](https://beatsaver.com) with your controller, press X, and the song shows up in Beat Saber. It runs on the console, so you do not need a computer or a USB drive.

## What you can do

- Search BeatSaver and install songs. Pick as many as you like, they go into a queue
- See the coloured lights of Chroma maps, translated to what the PS4 game can show
- Add BeatSaver `.zip` files from a USB drive
- Look at the songs that are in the game: cover, artist, uploader, rating, BPM, levels
- Update songs you installed with an older version, all at once
- Remove songs again
- Back up songs to USB and put them on another PS4
- Get new versions of ModBeats automatically

Your custom songs sit in their own **ModBeats** pack. The official songs are not touched.

## Install

**You need:** a PS4 with GoldHEN (Plugins Loader on), Beat Saber for PS4 (CUSA12878) and an internet connection. A USB drive is optional.

1. Download `ModBeats-Beta-x.x.pkg` from the [Releases](https://github.com/Nienkie/ModBeats/releases/latest) page.
2. Install it with the GoldHEN Package Installer.
3. Turn on **Plugins Loader** in the GoldHEN settings and open ModBeats once.
4. Start Beat Saber. Wait in the main menu until **ModBeats - Template Copied** appears at the top left, then close the game.
5. Open ModBeats again and pick what you want to do.

Close Beat Saber completely before you add or remove songs.

## Using it

The start screen has three choices. Move with the D-pad and press X.

| Choice | What it does |
| --- | --- |
| Browse BeatSaver | X install (or add to the queue), Square search, Triangle sort, Left/Right page, L2 add by key or link |
| From your USB drive | X import the selected song, Square import all |
| In Beat Saber | X back up the song, L2 back up everything, R2 update old songs, Square remove |

USB songs go in the `songs` folder inside the `modbeats` folder on your drive. To move songs to another PS4, back them up first, then open *From your USB drive* on the other console.

## Good to know

- Maximum 64 custom songs.
- **Chroma:** the light colours are translated to six colours per level, the most the game can show. Single lamps do not get their own colour. A green **CHROMA** label means the song has them. Yellow means the song was installed with an older version: press R2 to update it.
- **Noodle Extensions and Mapping Extensions:** most of these songs can be played, but without the special effects (such as moving walls). They are marked **SIMPLIFIED** in the list. A level that cannot be played without the mod is left out.
- Songs that change the note jump speed halfway keep one speed.
- Made and tested for firmware 12.00. Other setups may work, but nobody promises that.

## Updates and privacy

When the PS4 is online, ModBeats checks this page at startup for a newer release and downloads the `.pkg` to `/data/pkg`. You install it yourself with the GoldHEN Package Installer. Open ModBeats once after an update: it also updates the mod inside Beat Saber.

To count how often the app is opened, it also downloads one tiny empty file (`stats/open.txt`). GitHub counts that as a download. Nothing about you or your console is sent. Create an empty file called `no-stats.txt` in the `modbeats` folder on your USB drive to turn it off.

## Credits and license

The backend is partly based on [OrBeats](https://github.com/Wkrotik/OrBeats) by Wkrotik. ModBeats is licensed under **GPL-3.0**, see [`LICENSE`](LICENSE).

ModBeats is a fan project. It has nothing to do with Beat Games, Meta, Sony or BeatSaver, and it does not contain any game files or music. Song makers keep the rights to their songs. Use it at your own risk, also with your PSN account.
