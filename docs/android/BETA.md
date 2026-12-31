# PokeV-Recomp for Android: test build (0.1.0-beta1)

An early test build. It has only been tried on a **Pixel 8 Pro**; other phones may not start it or may show graphical
errors. Android only (no iOS).

The game is not in the kit. You build the game's code on your computer from **your own copy**. The file this makes
(`lasgame.so`) contains the game's code: **do not share it**.

## What you need

- A **Linux** computer (or Windows, see below) with `podman`, `adb` and `unzip`, and about 10 GB of free disk.
- **8 GB of free RAM** while building (16 GB or more in the computer). Close games and heavy programs first.
- Pokémon Violet or Scarlet **4.0.0**, already set up in PokeV-Recomp on the computer. Its data folder has `exefs/`
  and `romfs.bin` (the **Game Folder** button shows where).
- An ARM64 phone with Android 11 or newer, about 11 GB free, and **USB debugging** on (Settings > About phone > tap
  "Build number" 7 times; then Developer options > USB debugging).

## Install

1. Unzip the kit and open a terminal in its folder.
2. Connect the phone by cable and accept the debugging prompt on its screen.
3. Run, with your own path:

       tools/android/prepare_beta.sh /path/to/the/game/folder

The first run takes a while: it downloads the build tools (a few GB), compiles the game (about 7 minutes on a
16-thread CPU, longer on smaller ones) and copies ~10 GB to the phone. If it stops, run it again: finished work is
reused.

## On Windows (WSL2)

Not tried on a real Windows computer yet: if something fails, please send the whole terminal output. Windows 10 or 11,
16 GB of RAM or more preferred.

1. In PowerShell as administrator: `wsl --install -d Ubuntu`. Restart and create the Ubuntu user.
2. Download Google's [platform-tools](https://developer.android.com/tools/releases/platform-tools), unzip them to
   `C:\platform-tools` and add that folder to the Windows **Path**. The phone is reached through it: do not install
   `adb` inside Ubuntu.
3. With 16 GB of RAM or less only: WSL uses half of it by default. Create `C:\Users\YOU\.wslconfig` with the lines
   below, then run `wsl --shutdown` in PowerShell.

       [wsl2]
       memory=12GB
       swap=8GB

4. In Ubuntu: `sudo apt update && sudo apt install -y podman unzip`
5. Still in Ubuntu, copy the kit in and unzip it (Windows drives are under `/mnt/c`):

       cp /mnt/c/Users/YOU/Downloads/PokeV-Recomp-*-android-kit.zip ~
       cd ~ && unzip PokeV-Recomp-*-android-kit.zip && cd PokeV-Recomp-*-android-kit

6. Connect the phone, accept the debugging prompt and run, pointing at the game folder on Windows:

       tools/android/prepare_beta.sh "/mnt/c/path/to/the/game/folder"

## Playing

- Tap **Play**. The first start, and the first visit to each place, may stutter (shaders).
- The round button at the top centre opens the menu. Under **Video > Quality preset** choose **Mobile**.
- The left stick is fixed. To turn the camera, drag on the right side of the screen.
- Leaving the app (Home button or screen off) pauses the game.

## Known limits

- 20 to 30 fps on a Pixel 8 Pro.
- The phone gets hot and slows down with the heat.
- Some on-screen buttons cover parts of the battle menus.
- The start screen's Updates page is about the PC version: ignore it here.
- Untried: physical controllers, mods, DLC, long sessions, other phones.

## Your save

The script never touches the phone's save. Save in the game often.

**Uninstalling the app erases the save and the ~10 GB copied.** Copy the save to the computer first:

    adb pull /storage/emulated/0/Android/data/com.pokevrecomp.android/files/save phone-save

## If something goes wrong

Send your phone model, what you were doing, a screenshot and the logs folder:

    adb pull /storage/emulated/0/Android/data/com.pokevrecomp.android/files/logs pokev-logs
