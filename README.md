<p align="center">
  <img src="data/pelihalli.svg" width="96" alt="Pelihalli icon">
</p>

<h1 align="center">Pelihalli</h1>

<p align="center">
  A game library for Linux in Tokyo Night colours with Material&nbsp;3 Expressive shapes.<br>
  Built with C++, Qt&nbsp;6 and QML.
</p>

Pelihalli (Finnish for *arcade*) shows your games from Steam, Epic Games, GOG, itch.io and Humble
Bundle, and games you add yourself, in one library. It installs and starts them and keeps track of how long you've
played. Every menu works with a
controller, a keyboard or a mouse.

![The library](docs/screenshots/library.webp)

| | |
| --- | --- |
| ![A game's page](docs/screenshots/game.webp) | ![Downloads](docs/screenshots/downloads.webp) |
| ![Couch mode](docs/screenshots/couch.webp) | ![A game's page in couch mode](docs/screenshots/couch-game.webp) |

![The overlay over a game](docs/screenshots/overlay.webp)

## Features

**Library**
- Installed Steam games from every drive, native or Flatpak Steam, with the covers, backgrounds
  and logos Steam has already downloaded, and any artwork you've set yourself in Steam
- Steam games you own but haven't installed, with your own Steam Web API key
- Your own games: programs, scripts, AppImages and Windows `.exe` files
- Games for consoles, from folders you choose, each started in its emulator
- Your games from Epic Games, GOG, itch.io and Humble Bundle
- Games from the EA app, Ubisoft Connect and Battle.net, run through those with Proton
- Minecraft instances of Louhos and Prism Launcher, each as a game
- Games already installed with Epic's own launcher for Linux, Heroic, Legendary, Rare, Lutris or
  Bottles, used where they are
- Search, sorting (last played, name, most played, newly added), favourites and hidden games
- Separate views for games, soundtracks and tools, going by what Steam and its store say each
  one is. Anything can be moved by hand
- Notices when Steam installs or removes a game
- Downloads with a speed limit, pausing while a game runs, and set hours
- A game you have from several stores is one entry with its playtime added up, and you choose which
  copy to play

**Outside its window**
- Games start from the system's app menu, the desktop, the tray or a command
- Copies of saves after playing, with the last few of each game to go back to
- Stats of what you played by day, week, month and year, and a year in review that can be saved as a picture
- A report of each session: the frame rate, temperatures, and how much of the computer the game used
- Those reports compared by Proton version, switches and screen, to see what a game runs best with
- What games, their Proton folders, mods and backups take up on each drive, what removed games left behind, and
  moving games from the stores to another folder or drive

**Deals**
- Games that are free to keep right now, with a notification when there's a new one
- A wishlist with prices and the lowest ones so far, which can be taken over from Steam
- Which launcher each game on it activates on
- Bundles, with the games you have already marked

**Screenshots**
- Your own screenshots and recordings, sorted by the game that was on when they were made, with Steam's among them
- Take one with a controller's capture button, or a key of your choice

**Overlay**
- Opens on top of the game, Steam's games too, with Ctrl+Shift+Tab or by holding the controller's View button
- The time and date, and how long you've been playing
- The frame rate, and the load, temperature and memory of the graphics card and processor
- The batteries of the controller, headset, mouse, keyboard and computer
- What's playing in your music player or browser, with its progress, and its buttons
- The volume of everything, the game and the music, each by itself; the game's is remembered for each game
- The game's achievements and your notes about it
- Save states of RetroArch's games with a picture of each, going back a few seconds, and fast-forward
- A screenshot, a recording, and closing the game

**Notes and recordings**
- Notes for each game with checklists, on its page and in the overlay, kept as Markdown files
- A backup of Pelihalli itself in one file: settings, playtime, collections and notes
- Recordings with GPU Screen Recorder, and an instant replay that saves the last 15 seconds to 10 minutes
- A choice of what's heard in them: the game, music, other programs and the microphone, also as separate tracks

**Achievements**
- Steam, Epic Games, GOG and RPCS3's trophies, and RetroAchievements for other consoles
- Achievements unlock in the Windows versions of GOG games, and slide in over the game as they do, with a golden edge for rare ones
- What you have and what's left, when you earned it, and how many players have it
- Hidden ones stay hidden until you choose them
- The newest over all games under *Stats*

**Mods**
- Mods from Thunderstore, GameBanana and mod.io, found, installed and updated for games on this computer, with
  the other mods they need
- Each can be turned off, or all of them at once, and the game's own files come back
- Profiles with their own mods, versions and settings, shared with r2modman's codes
- Mods from a file on this computer, and updates for all games on the *Downloads* page
- What's installed from the Steam Workshop is listed

**Couch mode**
- Shelves of large covers in full screen, for a TV and a controller
- A game's notes, last session and system requirements are on its page there as well
- Everything in a game's menu works there too, along with search and putting the computer to sleep

**Collections and backlog**
- A backlog: mark games as want to play, playing, finished or dropped
- *Surprise me* picks a game for you
- Put games together by hand, or let a collection fill itself by genre, store, playtime and whether
  the games are installed
- Bring in the collections you made in Steam

**Epic Games and GOG**
- Sign in on the store's own page in your browser. Pelihalli never sees your password
- Install to any folder, with or without DLC, and in the language you choose (GOG)
- Downloads can be stopped and continued later, also after closing Pelihalli
- Updates, checking files, and uninstalling
- The Linux version of GOG games that have one, or the Windows version with Proton
- Launch options and a Proton version for each game
- Cloud saves for Windows versions, before a game starts and after it closes

**itch.io and Humble Bundle**
- The games you own there, without a launcher: Pelihalli downloads the file, unpacks it and finds what to start
- Choose between the files there are, such as another version or a demo, and which program in it Play starts
- Updates that take out what's no longer part of the game and leave what the game wrote itself
- Installers for Linux are unpacked, and the ones for Windows run with Proton before the first start

**Downloads**
- What's downloading now, with its progress, network speed, highest speed and disk usage
- Below it what's up next, updates, unfinished downloads and what has completed
- Change the order, or update everything at once

**Info and artwork**
- Descriptions, developers, genres, scores and screenshots from Steam's store, also for the
  others when they're sold there. No key needed
- Missing covers, backgrounds and logos are downloaded
- Pick other artwork from SteamGridDB, or use a picture of your own. When SteamGridDB has several
  games of nearly the same name, choose which one to see pictures of
- [ProtonDB](https://www.protondb.com)'s rating, and whether a game's anti-cheat works on Linux, from
  [Are We Anti-Cheat Yet?](https://areweanticheatyet.com)
- For games that aren't from Steam, the info comes from whichever knows most about the game: Steam's
  store, IGDB, or the store it was bought from
- Minimum and recommended system requirements, next to what your computer has
- How long a game takes to beat, next to how long you've played, with sorting and collections by it
- News and patch notes from the makers of your games
- Each game is looked up once and remembered. All of it can be turned off

**Playing**
- Steam games start through Steam, so its own settings, overlay and cloud saves apply
- Switches for MangoHud, GameMode, Gamescope and a frame limit, for all games or one by one
- Another resolution, refresh rate, variable refresh rate or HDR while a game runs, on Hyprland and niri, and everything back afterwards
- The same launch options for Steam's games, set in Steam for you
- Help when a game closes right after starting: what its output says, and what to try
- Steam-style launch options for the others, such as `MANGOHUD=1 gamemoderun %command% -w`
- Windows games run with Proton through umu-launcher, each with a prefix of its own
- Run installers, Wine settings and winetricks components in a game's prefix
- Playtime for all of them, also when a Steam game is started outside Pelihalli. Time the computer
  spends asleep isn't counted
- Turns on [NewShell](https://github.com/Su0pp/NewShell)'s game mode while a game runs, also for games
  in a window

**Proton**
- Download and remove versions of GE-Proton, dwproton and UMU-Proton, checked against their
  published checksums. Valve's own Proton is installed through Steam
- A default version, and another one for any game that needs it
- Downloads are placed where Steam finds them too

**Controller**
- A controller layout for each game that isn't Steam's: other buttons, keys, the mouse, and dead zones
- Set up the buttons by pressing each one when it's asked for. The layout also counts in your own
  games when they use SDL or run with Proton
- D-pad or left stick to move, with button hints for Xbox, PlayStation and Nintendo controllers
- On-screen keyboard, with capitals while RT is held, and a file picker that work without a mouse; with one, the desktop's own file dialog
  (through xdg-desktop-portal)
- Ignores the controller while another window, such as a game, has the focus

**Appearance**
- Colours that follow your wallpaper (from NewShell or hyprpaper), or plain Tokyo Night
- Adjustable cover size and scroll speed, and a full-screen mode

## Requirements

- Linux
- Qt 6.5 or newer: Qt Base (with Qt SQL and Qt Network) and Qt Declarative (Qt Quick, Quick
  Controls, Quick Dialogs, Quick Effects, Quick Layouts, Quick Shapes)
- SDL 3
- `tar` with xz support, for unpacking Proton
- `bsdtar` (from libarchive), for unpacking mods and games from itch.io and Humble Bundle. Arch Linux always has it; elsewhere `unzip` does for zip files
- `layer-shell-qt` 6 (optional), for the overlay and achievements on top of games on Wayland
- CMake 3.21 or newer and a C++20 compiler

Optional, at run time:

| Package | For |
| --- | --- |
| `steam` | Steam games |
| `python` 3.10 or newer | Epic Games and GOG |
| `umu-launcher` | Windows games that aren't from Steam |
| An emulator | Games for consoles; see [Emulators](#emulators) |
| `mangohud`, `gamemode`, `gamescope` | Their switches; MangoHud also for the frame rate in the overlay |
| `upower` | Batteries in the overlay |
| `qt6-svg` | The window icon |
| `qt6-imageformats` | WebP covers |
| `grim`, or `spectacle` on KDE | Taking screenshots |
| `ffmpeg` | Pictures of recordings |
| [GPU Screen Recorder](https://git.dec05eba.com/gpu-screen-recorder/about/), installed or as the Flatpak `com.dec05eba.gpu_screen_recorder` | Recording |
| `pactl` (from `libpulse` on Arch Linux) | The volumes in the overlay |
| `pw-play` (from `pipewire-audio` on Arch Linux) or `paplay` | The sound for achievements |

## Building

### Arch Linux, CachyOS

```sh
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-svg qt6-imageformats layer-shell-qt sdl3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/pelihalli
```

### Install

```sh
sudo cmake --install build
```

This installs the program, its desktop entry and its icon under `/usr/local` (change it with
`-DCMAKE_INSTALL_PREFIX=/usr` when configuring). To uninstall, remove the files listed in
`build/install_manifest.txt`.

### NixOS

Add Pelihalli to your system's flake. The address is that of the archive, since Nix can't read this repository's SHA-256 git
history, so `github:Su0pp/Pelihalli` doesn't work:

```nix
{
  inputs.pelihalli.url = "https://github.com/Su0pp/Pelihalli/archive/refs/heads/main.tar.gz";

  # in your system's modules, with specialArgs = { inherit inputs; }:
  imports = [ inputs.pelihalli.nixosModules.default ];
  programs.pelihalli.enable = true;
  programs.pelihalli.recording = true; # optional: GPU Screen Recorder

  # as you like:
  programs.steam.enable = true;
  programs.gamemode.enable = true;
  programs.gamescope.enable = true;
}
```

`nix flake update pelihalli` brings a newer one. Run it too if Nix says the hash of the archive doesn't match, which happens after
the repository has changed. To try it without installing:

```sh
nix run https://github.com/Su0pp/Pelihalli/archive/refs/heads/main.tar.gz
```

In a folder you cloned, use `nix build path:.` and `nix develop path:.`.

What's different there:

- Legendary, gogdl and Comet come from nixpkgs with the package instead of being downloaded, and so do `umu-launcher`, MangoHud
  and the other programs in the table above. What your system has goes first.
- Linux games from the stores, your own programs and AppImages are made for other distributions, so they're started in an
  environment that has the usual folders and libraries, 32-bit ones included. `nix-ld` isn't needed. If a game lacks a library:

  ```nix
  programs.pelihalli.package = inputs.pelihalli.packages.x86_64-linux.default.override {
    extraLibraries = pkgs: [ pkgs.libsodium ];
  };
  ```

- Emulators are found as nixpkgs' packages, RetroArch with its cores included (`retroarch.withCores`), or as Flatpaks.
- The module also turns on 32-bit graphics, access to controllers and `upower`, and gives Steam MangoHud and GameMode. Each can be turned off
  again as any option of NixOS. Without the module, the package alone can go in `environment.systemPackages`.

## Usage

`pelihalli --fullscreen` starts in full screen, and `pelihalli --couch` in couch mode.

### Controls

| Controller | Keyboard | Action |
| --- | --- | --- |
| D-pad, left stick | Arrow keys | Move |
| A | Enter | Choose |
| B | Esc | Back |
| X | Ctrl+D | Favourite |
| Y | Ctrl+F, or start typing | Search |
| Menu | Menu | Game menu |
| LB, RB | Ctrl+Shift+Tab, Ctrl+Tab | Previous or next page |
| LT, RT | Page Up, Page Down | Scroll faster |
| View (Share, −) | F10 | Couch mode |
| | Ctrl+1 … Ctrl+8, Ctrl+, | Library, Installed, Favourites, Collections, Downloads, Stats, Proton, Storage, Settings |
| | Ctrl+N | Add a game |
| | Ctrl+R | Look for games again |
| | F11 | Full screen |
| | Ctrl+W | Close the window |
| | Ctrl+Q | Quit |

The buttons are named after an Xbox controller; the others use the same positions, except that
Nintendo controllers keep A as confirm.

### System tray

The icon's menu lists the five games played last that are installed, and opens the library, couch mode or the settings.
Closing the window leaves Pelihalli running there, with its downloads; *Exit Pelihalli* or Ctrl+Q quits. Both
the icon and staying open can be turned off in Settings, under *Appearance*. Without a tray on the desktop,
closing the window quits. Starting Pelihalli while it's running brings its window back.

### Couch mode

Open it from the tray, with the sofa next to *Add game*, with F10 or with the controller's View button (Share
on PlayStation, − on Nintendo). The middle button does it too, but only while Steam isn't running, because Steam
answers to that one itself. *Start in couch mode* and the size of everything are in Settings, under *Appearance*.

Up and down (or LB and RB) go from shelf to shelf, left and right along one. The shelves are the games you
played last, your backlog, favourites, collections, installed games, consoles, and all games. *Collections* and
*Downloads* at the top open those pages, and *Sort* changes the order on all shelves but the first. It can also
show only the games of one store or one console. The button next to the clock has the settings and the Proton versions, leaves couch mode, and puts the computer to sleep, restarts
it or shuts it down.

A game that's starting has its artwork on the screen until its window opens. On Hyprland, Pelihalli then hides,
because a new window would stay behind one in full screen, and it's back when the game's last window closes. Windows
that only show up for a moment, as Proton's do the first time a game runs, don't count. Other
desktops put the game in front themselves. If nothing has come up there after ten seconds, Pelihalli leaves full
screen, in case the game's window is behind it.

A game that's in several stores has *Play from* on its page, to choose which one is used. Games from Steam and the other
launchers are installed in their own window: couch mode makes way when it opens, and is back when it's closed. That
needs Hyprland; elsewhere the desktop decides which window is in front.

The dice at the top picks a game by chance. After staying on a game for a few seconds, its screenshots take turns behind the
shelves: yours first, then the ones from the store. When nothing has been pressed for five minutes, pictures of your
games fill the screen until you press something, move the mouse, or start a game. Both can be changed in Settings, under
*Appearance*.

### Screenshots

The *Screenshots* page has what you captured while playing, and a game's own page has the ones of that game. In couch mode it's in
the menu next to the clock. Three dots, or the controller's Menu button, copy one, make it the game's background, show it in
its folder or put it in the trash.

Pelihalli doesn't care what they were made with. Steam's are found in Steam's folder. Everything else is looked for in
`Pictures/Screenshots`, `Videos/Recordings` and `Videos`, and one folder below those; Settings has the list, under
*Screenshots*. The time tells which game one belongs to, so it only works for games Pelihalli saw running, and
what you captured with no game on isn't shown.

To take them with Pelihalli, press the capture or share button of a controller that has one of its own. It rumbles once the
picture is saved. In Steam's games that's left to Steam. For a key, have your desktop run `pelihalli --screenshot`, for example in Hyprland's Lua config:

```lua
hl.bind("SUPER + F12", hl.dsp.exec_cmd("pelihalli --screenshot"))
```

### Recording

*Record* in the overlay closes it, says so in the corner for a moment and then begins, so neither is in the recording. The button
shows the time meanwhile, and stops it. It also stops when the game ends. `pelihalli --record` does both without the overlay, for a key:

```lua
hl.bind("SUPER + F11", hl.dsp.exec_cmd("pelihalli --record"))
```

Recordings go to `Videos/Pelihalli` and show up on the *Screenshots* page. Settings has the frame rate and the quality, under
*Overlay and recording*. The button with sliders next to *Record* has what's heard in them: the game, music, everything else and
the microphone. With separate tracks on, the first one still has all of it together, since many players only play that one.

**Instant replay** is off until you switch it on in Settings. It then keeps the last while of every game in memory, 30 seconds unless
you choose another length. Save it with the button in the overlay, by holding the controller's capture button, or with a key:

```lua
hl.bind("SUPER + F10", hl.dsp.exec_cmd("pelihalli --replay"))
```

It records all the time while a game is on, and uses some of the graphics card's video encoder and memory for that. It begins a few
seconds after the game's window has the focus. A recording can be made at the same time. With the button, the overlay itself is
at the end of the replay; the others leave it out.

- The whole screen that the game is on is recorded, with anything that's on top of the game, such as notifications.
- Telling the game, the music and other programs apart needs PipeWire and `pactl`. For a recording, it goes by what makes a sound when it
  begins. A replay waits up to a minute for the game's first sound. If neither is known, everything is heard.
- The Flatpak of GPU Screen Recorder has to be installed for the whole system on AMD and Intel, and asks for your password
  when it begins to record.

### Downloads

The *Downloads* page has the queue, a speed limit and a button that pauses everything. *Settings* → *Downloads* has the same limit and
two more ways to keep downloads out of the way. All of it is for what Pelihalli downloads itself; Steam has settings of its own.

- **Speed limit:** for all downloads together: games, mods, Proton and other launchers. It can be changed at any time. When there
  was none before, the game that's downloading stops for a moment and goes on through the limit.
- **While you play:** games go on downloading, are slowed down, or are paused until you close the game. That's any game that
  Pelihalli sees running, Steam's included.
- **Only at set hours:** for instance from 1 to 7 at night. Pelihalli has to be running then, which it can be in the tray.
- *Go on anyway* lets the queue run until the game is closed, or until the next time the hours begin.
- A paused game goes on where it was. Uninstalling isn't held up. The queue isn't kept when Pelihalli is closed; games
  that had begun are under *Unfinished*.

Legendary and gogdl have no speed limit of their own. With one set, their connections go through a small proxy inside Pelihalli, which
only this computer can reach, with a password made anew at every start. They stay encrypted all the way to the store. A proxy that's
set in `https_proxy` is still used.

### Controller layouts

*Controller layout…* in a game's menu changes what the controller does in that game. Each button can be another button, a key, a
mouse button or the wheel, and each stick the other stick, the d-pad, WASD, the arrow keys or the mouse. Start from one of the
ready ones, such as *WASD and mouse* for games without support for controllers. Changes count at once, also in the middle of a game.

- **How it works:** while the game is on, Pelihalli takes the controller for itself and gives the game another one, with a
  keyboard and mouse. The game is told to ignore the real one. Vibration is passed on. Motion and the touchpad's pointer aren't, and
  the game sees an Xbox controller, so it shows Xbox buttons.
- **The overlay** opens as before, whatever the button for it does in the game. In the overlay and in Pelihalli itself the
  controller works as it always does.
- **Pelihalli has to stay open** while such a game is on, in the tray is enough. Without it the game has no controller.
- **The system has to allow it**, through `/dev/uinput`. Steam's package for Arch Linux and the module for NixOS do. Otherwise the
  window shows a command that does.
- **Steam's games** have Steam's own layouts, **emulators** their own settings, and games of the EA app, Ubisoft Connect and
  Battle.net are started by those, so they aren't covered.

### Session reports

While a game runs, Pelihalli looks at the computer every five seconds. Afterwards the game's page shows how the last session
went, and opens the ones before it: the frame rate on average and in its slowest hundredth, the highest temperatures of the
processor and graphics card, how busy both were, and the most memory in use, with lines over the time of the session.

- **The frame rate** is read from MangoHud, so it's only there with *Frame rate* switched on in Settings, under
  *Overlay and recording*. Steam's games need it in their launch options as well. When it's missing, the sessions say why, with
  a button that puts it there.
- **Temperatures and memory** are the whole computer's, with everything else that was open.
- **A graphics card that's switched off**, as in a laptop using its other one, isn't asked, since that would wake it up.
- Sessions shorter than a minute have no report. The newest 50 of each game are kept, on this computer only.
- *Session reports* in Settings, under *Playing and saves*, switches them off.
- *Settings compared*, next to the sessions, puts them together by what the game ran with: the Proton version or
  emulator, GameMode, Gamescope, a frame limit, switches such as `DXVK_ASYNC=1`, and the screen's resolution. That's
  read from the running game, so it's also right for what was set in Steam. Long sessions count for more. When the
  averages are the same, as with a limit, the slowest moments decide. It starts with sessions from 0.37, and needs the
  frame rate. What's set in a game's own menus isn't seen.

### Time to beat

A game's page shows how long the story takes, with extras, and with everything there is to do, next to your own playtime. The times
come from players on [IGDB](https://www.igdb.com), so they need the [IGDB keys](#optional-keys), and some games have none.

- With keys, the whole library is asked about in the background, a hundred games at a time. A game is asked about again after four
  months, or after one if there was nothing.
- *Shortest first*, under *Sort and filter*, puts games that nobody has timed last. Collections that fill themselves can go by the
  length as well, for instance never played and under 5 hours. Both use the time with extras when there is one.
- A game that's in Steam's or GOG's store is found by its number there, others only by the very same name.

### News

The *News* page has what the makers of your games post on Steam, newest first: for the 40 games played last out of those that are
installed, favourites, or were played in the last 90 days. A game's own page shows its newest posts. In couch mode, *News* is in the
menu behind the power button.

- A blue dot marks what was posted since you last played the game. *Patch notes* shows only posts that list changes.
- Games from other stores have news too, when Steam sells the same game and Pelihalli has found it there.
- While reading with a controller, up and down scroll, and LT and RT go a page at a time. The menu button on the *News* page opens the game.
- No key is needed. Posts are asked for when the page opens and at most every three hours, or with the button in the corner.
  Videos aren't shown; *Open on Steam* has the whole post.

### Minecraft

Instances of [Louhos](https://github.com/Su0pp/Louhos), from version 0.5.0 on, and [Prism Launcher](https://prismlauncher.org),
from a package or Flathub, show up in the library by themselves, with their Minecraft version and mod loader. What's below about
Prism Launcher goes for Louhos as well, unless it says otherwise.

- **Starting one** hands it to Prism Launcher, which signs in and downloads what's missing. Playtime, the overlay, recording
  and screenshots work as with other games, also when you start it in Prism Launcher.
- **Playtime** from Prism Launcher is taken over when an instance is new here.
- **Mods, worlds and settings** stay in Prism Launcher: *Mods, worlds and settings…* in the menu opens the instance there.
  If Prism Launcher (not Louhos) is open already, it can't be told which instance to show, so only its own window comes to the front (on
  Hyprland and niri; on other desktops, switch to it yourself).
- **MangoHud, GameMode and the frame rate** only reach the game if Prism Launcher wasn't open yet. If it's always open, use
  the switches in the instance's own settings. The version from Flathub can't use the ones installed on your system.
- **When it crashes**, the crash report is shown with what it says.
- Worlds aren't in the save backups, as they can be many gigabytes.
- *Show them in the library* in Settings, under *Other stores*, takes them out again. Nothing in Prism Launcher is changed.

### Notes

Each game's page has a box for notes, and so has the overlay. They save themselves as Markdown files with the game's name in
`~/.local/share/pelihalli/notes/`, so other programs can open them too. Copies of a game from different stores share one. With
a controller, the confirm button opens the on-screen keyboard. A note that you empty is removed.

The button with the ticked circle adds something to tick off. In the file that's a line like `- [ ] Find the key`, which many
other programs show as a box too. Return begins the next one, and on an empty one ends the list. The pencil goes back to writing.

### Overlay

While a game has the focus, Ctrl+Shift+Tab opens the overlay on top of it, and closes it again. On a controller, hold the View
button (Share or Create on PlayStation, − on Nintendo) for a bit more than half a second; the same button or B closes it. Settings
has other keys, View together with Menu instead of holding, and a switch for all of it, under *Overlay*. On Hyprland and niri, both only work while
a game has the focus, and switching to another workspace or window closes the overlay.

- **It needs** `layer-shell-qt` when Pelihalli is built, and a Wayland desktop with the layer-shell protocol, such as Hyprland, niri,
  Sway or KDE. Pelihalli has to be running, which its tray icon is enough for.
- **The key on Hyprland** is set by Pelihalli, only while the game has the focus, and taken away after it. Your config isn't
  touched, and a key that you use for something already is left alone.
- **The key on other desktops** goes in their own settings. For niri, in its config:

  ```kdl
  binds {
      Ctrl+Shift+Tab { spawn "pelihalli" "--overlay"; }
  }
  ```

  There it's taken in every window, though it only does something in a game, so choose one you don't need elsewhere.
- **The controller** is kept from the game while the overlay is open. That works for games that read it from the kernel's
  input devices, which are most. One that reads it directly over USB or Bluetooth (hidraw), as Steam Input and some games do with PlayStation
  controllers, still hears the buttons.
- **The game isn't paused.** Many do that by themselves when they lose the keyboard.
- **The music** comes from players that tell the desktop about it (MPRIS), as most players and browsers do. The bar isn't there
  for those that don't say where they are in a song.
- **The frame rate** comes from MangoHud, as the game itself doesn't tell. Switch it on in Settings, under *Overlay*, and Pelihalli
  starts games with a MangoHud that can't be seen. *Frame rate while playing* keeps the number in the corner of the game too. It writes the frame rate to `~/.cache/pelihalli/fps/` once a second, where old
  files are cleared away. For Steam's games it has to be in their launch options: *In Steam's games too*, under *Playing*, sets it for all of them, and *Copy* gives the line. It isn't there for games
  in Gamescope and emulators from Flathub; the overlay says so when a game gives none. Many games slow down while the overlay has the keyboard; the average shows how it was before.
- **The graphics card** is read from the drivers of NVIDIA and AMD. Intel's doesn't tell.
- **Batteries** come from UPower. Some wireless headsets don't tell theirs to Linux.
- **The game's volume** is there once the game makes a sound. Emulators from Flathub have it too. What you
  choose in the overlay counts for that game the next time as well.
- **Closing the game** asks it to quit, the way a desktop does at the end. When it doesn't react, the button is there again and
  ends it at once.

### Deals

- **Free now** has games that are free to keep for a while, from Steam, Epic Games, GOG, itch.io and other places. Choosing
  one opens its page in your browser, where you claim it. The first button shows one store only. *Add-ons too* shows DLC as well. *Key* means that another site hands
  out a key, often after signing up there. The lists come from [GamerPower](https://www.gamerpower.com) and
  [freesteamgames.now](https://www.freesteamgames.now).
- **Wishlist:** search for games, take over your wishlist from Steam, or copy links to games and choose *Links I've
  copied*. Steam's is followed after that: what you add or remove there changes here too. It's only shown to others,
  and so to Pelihalli, when *Game details* is public in your Steam profile's privacy settings.
- **Activates on** tells which launcher a key is for. A game in Steam's store is at least for Steam; the others come from IGDB
  when its [keys](#optional-keys) are there, and without them only Steam is known. With more than one, it depends on the
  offer: GG.deals doesn't tell programs which launcher its price is for, so check that before buying.
- **Prices and bundles** come from [GG.deals](https://gg.deals) and need a free key; see [Optional keys](#optional-keys).
  Prices are official shops' unless you count key shops in Settings, where the country is chosen as well. In
  bundles, the games you have and the ones on your wishlist are marked, by their names.
- **A wishlist on GG.deals** can't be read from its link, as GG.deals doesn't allow programs on its pages. Open it in your
  browser, select the whole page, copy it, and choose *Links I've copied*; once for each page of the list. Other games
  linked on the page come along.
- **Notifications** tell of new free games, and of games on the wishlist that got down to their lowest price so far or to
  one you've set. They come while Pelihalli is open or in the tray. Both can be turned off in Settings.

Free games are looked up every three hours, prices and bundles twice a day. In couch mode, Deals is in the power
button's menu.

### Mods

*Mods…* in an installed game's menu has the ones it has and a page for each site.

- **[Thunderstore](https://thunderstore.io)** says itself which games it has and how their mods are put together, so
  everything goes where it belongs, along with the mod loader and other mods that are needed. Games that use BepInEx or
  MelonLoader work; that's most of them. So do the ones with shimloader (Unreal Engine), Lovely, Return of Modding,
  GDWeave, GDPatch, Godot Mod Loader, Unity Mod Manager, Rivet or MIO's. For the others, the page says so.
- **[GameBanana](https://gamebanana.com)** has games of all kinds. The game is found by its name; the pencil
  chooses another one. Where the files go is worked out when they have a folder that the game has as well, or are for
  Unreal Engine. Otherwise you're asked, and the mod's page usually has the answer.
- **[mod.io](https://mod.io)** works the same, with a key of your own; see [Optional keys](#optional-keys).
- **Steam Workshop:** what Steam has downloaded for a game. Steam looks after these, so its own pages open for
  adding or removing some.
- ***Add a file…*** takes a mod you've downloaded yourself: an archive or a single file. When it's a package from
  Thunderstore, it's treated as one, and updated from there if it still has its name (`Author-Mod-1.2.3.zip`).

The button with the profile's name has the **profiles**. Each has its own mods, versions and settings, and
one of them is in the game's folder at a time. *Import a code…* sets up a profile that somebody shared from
r2modman, the Thunderstore app or Pelihalli, next to yours. *Share this profile…* makes such a code: it puts the list
of the profile's mods from Thunderstore, and their settings if you like, on Thunderstore's server. Profiles saved to a
file by r2modman (`.r2z`) can be imported too. Of what comes with a profile, only settings are used, never programs.

Newer versions are looked for half a minute after Pelihalli starts, and listed under *Mods* on the *Downloads*
page. Only the profiles that are in use count.

Mods change the game's folder. A file that a mod replaces is kept, and comes back when the mod is turned off or
removed. *Play with mods* takes all of them out at once and puts them back. Settings of a mod that you've changed
stay through updates. What a game or a mod makes itself while playing, such as BepInEx's log, isn't cleaned up.

Mods can't be changed while the game is running. Some multiplayer games ban players for mods, and mods are
programs made by strangers: look at a mod's page before installing it.

Mod loaders need Proton to use a file in the game's folder. Pelihalli sees to that for games it starts itself. For
Steam games it notes it in the game's Proton folder, which exists after the game's first start; the window of the mods
says when that hasn't happened yet, with a line for the launch options that does the same. Mod loaders from
Thunderstore are for the Windows version of a game, so a game that runs as a Linux one needs a Proton version chosen
in Steam's properties.

Some mod loaders (shimloader, Lovely, Return of Modding, GDWeave, GDPatch, Godot Mod Loader, Unity Mod Manager, Rivet and
MIO's) have to be told where the mods are when the game starts. Pelihalli does that when you start the game there. To
start it from Steam itself, copy the line that the window of the mods shows into the game's launch options.

### Achievements

A game's page shows them, refreshed when you open it and after playing.

- **Steam:** without a key, the ones of games you've played on this computer. With a Steam Web API key, those of
  all your games, as long as *Game details* is public in your Steam profile's privacy settings.
- **Epic Games and GOG:** what your account has. For unlocking them in GOG games, see below.
- **PlayStation 3:** the trophies RPCS3 keeps, once a game has run there.
- **Other consoles:** from [RetroAchievements](https://retroachievements.org), with your user name and web API key
  added in Settings. They're earned in the emulator, so sign in there as well. Games are found by the contents
  of the cartridge's file, or by name for discs and archives.

#### Unlocking them in GOG games

GOG's games hand their achievements to GOG Galaxy, which there isn't for Linux.
[Comet](https://github.com/imLinguin/comet) (GPL-3.0) takes its place: Pelihalli starts it beside the Windows
version of a GOG game and stops it afterwards. What you earn goes to your GOG account, and shows up over the game.

- The first time, Comet is downloaded from its releases and checked against a checksum, and Comet gets GOG's library for
  the games from GOG. Until that's there, the game waits for up to a minute.
- In the game's Windows folder, a small helper of Comet's is registered as Galaxy's service. Games look for that.
- Earned offline, they're sent the next time you play that game online.
- Linux versions of GOG games can't do this. GOG's library for it doesn't exist there.
- Not every game with achievements on GOG works. `galaxy.log`, next to the games' logs, says what happened.
- Only one program can take Galaxy's place at a time. If Heroic is running a GOG game, that's the one.

#### How they show up

A card comes in from the left with the achievement's picture, opens to show its name and description, and goes by itself. One
that fewer than 10 % of players have gets a golden edge and another sound. Several take turns. The mouse and the
keyboard stay with the game. It's at the top; Settings has other places, the sound with its volume, and a sound file of your own, under *GOG*.

- The card needs `layer-shell-qt` when Pelihalli is built, and a Wayland desktop that has the layer-shell protocol, such as Hyprland,
  niri, Sway or KDE. Elsewhere, as on GNOME, it's a notification. That one is marked as important, because desktops tend to
  hold others back during games. You can also choose it in Settings.
- Steam, RPCS3 and emulators with RetroAchievements show theirs by themselves, in their own way.

Both the unlocking and what shows up can be switched off in Settings, under *GOG*.

### Starting games from outside

*Installed games in the app menu* in Settings, under *Library*, gives every installed game an entry that
your launcher finds. *Shortcuts…* in a game's menu does it for one game, or puts it on the desktop. Steam
games that already have an entry made by Steam don't get a second one.

```sh
pelihalli --play "Hollow Knight"   # by name or id
pelihalli --list                   # ids and names of the installed games
```

Started like this, a game doesn't open Pelihalli's window. When Pelihalli wasn't running yet, it follows the
game for its playtime and saves and quits afterwards.

### Save backups

After you play, a game's saves are copied when they've changed. The last 8 backups of each game are kept in
`~/.local/share/pelihalli/backups/`, or a folder chosen in Settings. *Save backups…* in a game's menu shows
where its saves are and the backups to go back to; the saves of that moment are backed up first.

- **Where saves are** comes from the list of the [Ludusavi](https://github.com/mtkennerly/ludusavi-manifest)
  project, made from PCGamingWiki. For a game that isn't in it, choose the folder yourself.
- **Settings of a game** aren't backed up unless they're in the same place, and neither is what a game keeps in
  Windows' registry.
- **Emulators:** saves of mGBA, melonDS and RetroArch are found by the game's file name. The others keep
  those of all games together, so their games share their backups. For Flycast and xemu, choose the folder yourself:
  xemu's saves are inside its hard disk image.
- **Epic and GOG games with cloud saves** have copies of their own, under *Cloud saves…*, and aren't backed up
  a second time.

### System requirements

A game's page lists what Steam's store says it needs, also for a copy from another store when Steam has a game with that name.
Memory and free space are compared: a green tick is enough for the recommended ones, a yellow one for the
minimum, and orange means there's less than that. Processors and graphics cards are only shown next to each other, as
their names don't tell which is quicker. The graphics card's name comes from the list that `hwdata` installs.

### Backup of Pelihalli

*Settings → Playing and saves → Backup of Pelihalli* puts settings, controllers you've set up, the library with its
playtime, collections, notes, achievements, the wishlist and artwork you've chosen into one file,
`pelihalli-<date>.tar.gz`. Games, their saves, mods and Proton prefixes aren't in it. Your sign-ins and keys only are when you
switch that on, and then anyone with the file can use them.

*Choose a file…* puts one back. Pelihalli shows what's in it and starts again with it. What was there before is moved to
`~/.local/share/pelihalli/before-restore/` and stays until the next time. On another computer, paths are
changed to your home folder there, and other artwork is downloaded again.

### Stats

Weeks, months and years are made from the sessions Pelihalli has seen, so they start when you first used it.
*All time* uses the games' own playtimes, which for Steam's go back further. Hidden games aren't counted.

Choosing a bar opens the day or month it stands for. A week or month also lists its days with the games of each, and a
day shows its hours and when each game was played.

### Year in review

*Year in review* on the *Stats* page (in couch mode, in the menu next to the clock) looks back on a year: your
games, busiest month, longest session, achievements and the kinds of games you played. The arrows go to other years.

Hours only go back to when you started using Pelihalli, since Steam and the other stores don't say when their hours
were played. Achievements know their day, though, and games when they were last played, so earlier years have
something too. *As a picture…* saves it in your *Pictures* folder.

### Storage

The *Storage* page measures what's on each drive: games, their Proton folders, mods, save backups, Proton versions
and shaders. Choose a game to open its folder, uninstall it, or move it.

- **Moving** works for games from Epic Games, GOG, itch.io and Humble Bundle. The game is copied first, and the old folder only goes once
  everything is in the new place. Stopping it leaves the game where it was. Steam, EA, Ubisoft Connect and Battle.net
  move their own games. If a game is also in Heroic's list, Heroic still looks for it in the old folder.
- **Left behind** lists what belongs to no installed game: Proton folders, shaders, mods, and folders among Steam's
  games. Nothing is deleted there. It goes to the trash, and the space is free once you empty that. Proton folders can
  hold saves that aren't in a cloud, so Pelihalli says so before you put one there. Proton folders of games you
  added to Steam yourself count as in use, and backups of saves are never listed.

### Collections

Make one on the *Collections* page, or from a game's menu. The genres for collections that fill
themselves are the tags Steam's players gave a game. Games of other stores are looked up by name one at a
time, so with a big library it can take a while until all of them have theirs.

*Bring in from Steam* shows up when you have collections there. It copies them; nothing is changed in
Steam. Steam's dynamic collections only bring the games you put in them by hand.

### The same game from several stores

Games with the same name in different stores become one entry. Its page lists the copies under *Play from*;
until you choose, an installed one is played. In a game's menu, *Copies…* shows each on its own again, and
*Merge with…* takes together two with different names. *One entry for each game* in Settings turns it off.

### MangoHud, GameMode, Gamescope and the frame limit

The switches under *Playing* in Settings count for every game Pelihalli starts itself. *Launch options…* in
a game's menu can differ from them, and takes options written as in Steam too.

- **Steam's games** are started by Steam, so they need the switches in their launch options there. *Set in Steam*, under
  *Launch options…*, does that for one game, and *In Steam's games too* in Settings for every installed one. They're
  kept the same as the switches from then on. What you wrote in Steam yourself stays, and can be changed in either place.
  - Steam only takes them while it's closed. With Steam open they're set once you close it, or with *Restart Steam now*, while Pelihalli is running.
  - They go into Steam's `userdata/<account>/config/localconfig.vdf`, where nothing else is changed. The file as it was is
    copied to `~/.local/state/pelihalli/steam/` each time, where the newest five are kept. If it looks different than
    expected, it's left alone.
  - *Take the switches out* leaves only what's yours.
  - Steam from Flathub can't use MangoHud and the like from your system, so there the text is only for copying.
- **Games in the EA app, Ubisoft Connect and Battle.net** run inside those programs, so the switches don't
  reach them.
- **The frame limit** is done by Gamescope when that's on, and otherwise by MangoHud, also when its numbers
  aren't shown. Without either of them, Proton's own limiters are used, which only work in Windows games.
- Your own MangoHud settings go on counting.
- **Gamescope's window** is a Wayland one by default. With NVIDIA's driver that can make Gamescope crash
  before a game shows up, so *Automatic* uses an X11 window there. If games still close right away, try the
  other choices in *Launch options…*.
- **Gamescope's Vulkan layer** is also turned off with NVIDIA's driver, as games may fail to open their
  picture through it. `DISABLE_GAMESCOPE_WSI= %command%` as a game's own option turns it on again.

### When a game doesn't start

A game that closes right after starting opens a window with what its output says about it, such as missing Windows
components, a missing library, a graphics driver that can't be reached or a full disk, and a button for what can be done
about it from here. *It doesn't start* under *Launch options…* opens it by hand.

- **Another Proton version** can be chosen there, and the game started again.
- **Once without switches and options** shows whether MangoHud, Gamescope or your own options are the reason.
- **Once with a detailed log** has Proton write down everything it does (`PROTON_LOG=1`) for that one start. That's what shows
  missing components. It's deleted at the game's next start.
- **Copy it** copies the end of the output, with `~` instead of your home folder. Look through it before you share it.
- **Steam's games and the launchers'** leave no output here. For Steam's you can check the files and open the game's
  properties, where another Proton version is chosen.
- The output is in `~/.local/state/pelihalli/logs/`. *Don't open this for this game* leaves it at a short message.

### The screen while a game runs

On Hyprland and niri, *Launch options…* in a game's menu can give it another resolution, refresh rate, and variable refresh
rate, and on Hyprland also HDR. *Playing* in Settings has the same for all games. It counts for games of every
store, Steam's too, also when they're started outside Pelihalli while it's open or in the tray.

- **Which screen:** the one that has the focus when the game starts. Only what the screen offers by itself can be chosen.
  On a screen without the chosen resolution nothing is changed; without the chosen refresh rate, it gets the highest.
- **Afterwards** everything is put back. If Pelihalli is closed before the game, that happens the next time it's
  opened. If you change the resolution or refresh rate yourself meanwhile, that stays.
- **Variable refresh rate and HDR on Hyprland:** it doesn't tell how these were set up, so Pelihalli has it read its settings
  again afterwards (`hyprctl reload`). Changes made by hand or by other programs without saving them are lost then.
  On niri, `on-demand` isn't known either: put `variable-refresh-rate on-demand=true` back by saving niri's settings.
- **HDR** tells the game that it may use HDR, through Proton's own Wayland window. That needs an HDR screen and a recent
  GE-Proton or CachyOS' Proton, and the game's own HDR setting. *Let Hyprland switch* leaves the screen to Hyprland, which
  changes it for a game in full screen (0.55 or newer, `render:cm_auto_hdr`). *On for the whole screen* forces it, for when
  that doesn't work. For Steam's games it's part of their launch options. It doesn't reach games in the EA app, Ubisoft Connect and Battle.net.
  With NVIDIA's driver this is still new. If a game closes right away or its colours are washed out, turn it off again.

### Backlog

Set where you are with a game with the bookmark on its page, or from its menu. The four lists are on top of
the *Collections* page. A game you want to play moves to *Playing* by itself when it's started. *Surprise
me* leaves out finished and dropped games.

### NewShell's game mode

When a game starts, Pelihalli tells NewShell (0.51 or newer) which program it is. NewShell keeps game mode
on until that program has closed, also if Pelihalli is closed first. It can be turned off in Settings,
under *Playing*.

### Emulators

*Add game*, *Folders for emulators…* adds folders of games. Choose one console's folder, or one that holds a
folder for each console; the consoles are recognised by the folders' names or by what's in them, and can be
corrected before adding. A folder with games for *Several consoles* works too: each file is judged by itself.
The folders your emulators already use, or last opened a game from, are offered right away, and so are
folders next to them that are named after an emulator or a console. Some files, such
as `.chd` and arcade games' `.zip`, don't say which console they're for, unless they're in a folder named after it.
The files are only read, and new ones show up by themselves. A single game can also be added with *A
game's file…*. Pelihalli doesn't come with games, or with the system files that some consoles need.

| Emulator | For | Flatpak |
| --- | --- | --- |
| Azahar | Nintendo 3DS | `org.azahar_emu.Azahar` |
| Cemu | Wii U | `info.cemu.Cemu` |
| Dolphin | GameCube, Wii | `org.DolphinEmu.dolphin-emu` |
| DuckStation | PlayStation | `org.duckstation.DuckStation` |
| Eden | Nintendo Switch | `dev.eden_emu.eden` |
| Flycast | Dreamcast, NAOMI and Atomiswave | `org.flycast.Flycast` |
| MAME | Arcade, Neo Geo | `org.mamedev.MAME` |
| melonDS | Nintendo DS | `net.kuribo64.melonDS` |
| mGBA | Game Boy, Game Boy Color, Game Boy Advance | `io.mgba.mGBA` |
| PCSX2 | PlayStation 2 | `net.pcsx2.PCSX2` |
| PPSSPP | PSP | `org.ppsspp.PPSSPP` |
| RPCS3 | PlayStation 3 | `net.rpcs3.RPCS3` |
| ScummVM | The games you've added in it | `org.scummvm.ScummVM` |
| shadPS4 | PlayStation 4 | `net.shadps4.shadPS4` |
| Vita3K | PlayStation Vita, the games installed in it | none; use its AppImage or a package |
| xemu | Xbox, as `.xiso` images | `app.xemu.xemu` |
| Xenia | Xbox 360 | none; use the AppImage of [Xenia Edge](https://github.com/has207/xenia-edge/releases) |
| RetroArch | see below | `org.libretro.RetroArch` |

RetroArch runs these with its cores, and most of the above as well:

| | |
| --- | --- |
| Nintendo | NES, Super Nintendo, Nintendo 64, Virtual Boy, Pokémon Mini |
| Sega | SG-1000, Master System, Game Gear, Mega Drive, Mega-CD, 32X, Saturn |
| Atari | 2600, 5200, 7800, Jaguar, Lynx |
| Others | PC Engine and its CDs, Neo Geo CD, Neo Geo Pocket, WonderSwan, 3DO, ColecoVision, Intellivision, Vectrex |
| Arcade | FinalBurn Neo and MAME, Neo Geo, NAOMI and Atomiswave |
| Computers | Amiga, Amiga CD32, Commodore 64, MSX, and DOS with DOSBox-pure |

- Each works as a regular program, a Flatpak, an AppImage, or any other file you choose. Settings, under
  *Emulators*, says which were found and lets you choose. The regular one is used first, then the Flatpak.
- **AppImages** are found in `~/Applications`, `~/AppImages`, `~/Games`, `~/Emulators`, in folders in those, in
  `~/.local/bin`, `~/bin`, the desktop and the downloads folder, once they're allowed to run. Of several versions
  the newest file is used, also when the one you chose has been replaced by an update.
- **Open** in Settings, or in *Emulator…* in a game's menu, starts the emulator by itself, for its settings.
- **RetroArch** runs a console with a core that you've downloaded in it, under *Online Updater*.
- **When several can run a console**, choose the usual one in Settings, or one for a single game with
  *Emulator…* in its menu.
- **Save states** of games in RetroArch are in the overlay, under *Save states*. *Save here* makes a new one each time
  instead of replacing the last. Choose one twice to go back to it, and press X or Delete twice to put it in the trash.
  *Back 5 s* and the others rewind, for consoles up to the Super Nintendo and Mega Drive and the handhelds of their time,
  or for all when rewinding is on in RetroArch itself. The overlay closes first, as RetroArch only listens while it has
  the focus. Not every core has save states, and RetroAchievements' hardcore mode doesn't allow them.
  - For this RetroArch is started with a few more settings, which let it take commands from Pelihalli and no one else;
    nothing is opened to the network. It writes its settings down when it closes, and Pelihalli then puts those lines
    back as they were. Both parts can be switched off in Settings, under *Emulators*.
- **Flatpaks** are let into the folder of the game for as long as it runs. mGBA, melonDS and RetroArch may
  write there, as they keep saves next to games; the others may only read. Their permissions aren't changed.
- **Set up controllers** in the emulator itself.
- **Covers** come from SteamGridDB with a key, and otherwise from RetroArch's collection, which goes by
  the usual names of files, such as `Name (USA).gba`. Info needs the IGDB keys.
- **Regions, revisions and discs** of a game are one entry, by the marks in the files' names, such as `(Europe)`,
  `(Rev 1)` and `(Disc 2)`. *Version* on the game's page chooses between them, and otherwise the one played last goes
  on. *Versions…* in its menu shows each on its own instead. Discs in an `.m3u` list are started through the list, so
  the emulator can change them.
- **System files** that DuckStation, PCSX2, xemu, RPCS3, Eden, Vita3K or RetroArch still need are named on the game's
  page and in Settings, along with where they belong. Pelihalli only looks whether they're there.
- **Xbox 360** games are found as `.iso` and `.zar` files, unpacked with their `default.xex`, and as the packages
  without an ending that the console's store and hard disk use, which go by the name written in them. Add-ons and
  updates aren't listed; install those in Xenia. A folder with games for both Xboxes works too.
- **Arcade games** stay in the zips they come in, under their short names such as `sf2.zip`, as the emulators
  go by those. Pelihalli knows the titles of about 34,000 of them, and leaves out BIOS files, devices and samples. Which
  set works depends on the version of the emulator; choose another in *Emulator…* when one doesn't. Neo Geo
  needs `neogeo.zip`, next to the games or among RetroArch's system files.
- **DOS** games are zips, one for each game, as DOSBox-pure takes them.
- **PlayStation 4 and Wii U** games can be unpacked folders. Updates and add-ons next to them aren't listed as games.
- **PlayStation, Dreamcast and Nintendo 3DS** had only RetroArch before 0.18. If you used it for them, it stays chosen,
  as your saves are there; Settings can change that.
- **The frame limit for all games** isn't applied, as it would upset a console's own speed. A game's own
  launch options can still set one.

### Epic Games and GOG

Choose *Sign in* under the store in Settings and follow the three steps. You sign in in your browser
and copy what the last page shows; Pelihalli picks it up from the clipboard when you come back.

[Legendary](https://github.com/legendary-gl/legendary) talks to Epic Games and
[gogdl](https://github.com/Heroic-Games-Launcher/heroic-gogdl) to GOG. Pelihalli downloads them from
their releases the first time they're needed and checks them against the published checksums.

What isn't supported yet:

- Cloud saves of GOG's Linux versions, which GOG doesn't have either
- Games on Epic that install through the EA app or Ubisoft Connect. They're listed, but can't be
  installed
- GOG Galaxy's multiplayer, and the Epic overlay

### itch.io and Humble Bundle

Both only give out files, so nothing else has to be fetched to talk to them. A game's file is downloaded into
the game's own folder, checked, unpacked and deleted again. Files with an installer:

- For Linux (MojoSetup and Makeself, `.sh`, `.run` and `.deb`): the files are taken out of it, without the rest of
  what the installer does, such as making menu entries.
- For Windows: it runs with Proton when you start the game for the first time, and again after an update. The usual
  kinds (Inno Setup, NSIS, `.msi`) install into the game's folder without asking anything, licence texts included.
  Others open a window; the folder they suggest is fine.

If Play starts the wrong thing, choose another program under *Launch options…*.

**itch.io** is asked with a key that you make on its site, under *Settings → API keys*. Games you bought or claimed
are listed. A free game you only downloaded isn't yours as far as itch.io knows: add it to one of your collections
there and it's listed too. Paid games in a collection aren't. Games for the browser and files kept on
other sites can't be installed.

**Humble Bundle** has nothing for other programs. In November 2026 it took down what they used until then, so
Pelihalli reads the pages of your library, with the sign-in of your browser. How to do that was worked out by
[humble-cli](https://github.com/smbl64/humble-cli) (MIT licence). Mind that:

- It can stop working any day, until Pelihalli is brought up to date.
- The sign-in lasts as long as your browser's. When it has ended, sign in again in the browser and in Settings.
- Only games with files for Linux or Windows are listed. Keys for Steam and others are redeemed there.
- What you bought is listed at every start, and each purchase is looked into once and then every month, or with *Refresh*.
- Humble's `robots.txt` asks automated programs to stay out of the pages for accounts, which these are. Pelihalli only reads
  your own library, a few pages at a time, but it's your choice whether to use it.

### Games from other launchers

*Look for games* in Settings, under Library, lists what's installed with Epic's new launcher, Heroic,
Legendary, Rare, Lutris and Bottles (native or Flatpak), and adds the ones you tick. For Epic Games and GOG games, sign in to
the store first. An Epic or GOG game that's installed some other way can be added from its *Install*
window: choose *It's already on this computer…* and its folder.

- Nothing is moved or downloaded again, and the other launcher's own files aren't changed.
- A Windows game goes on using the Windows folder (prefix) it has, with its saves. Pelihalli runs it with
  Proton. If the folder was made with plain Wine, Proton brings it up to its own version, and the other
  launcher may then have to do the same. 32-bit prefixes don't work with Proton, so those games get a new one.
- Launch options, environment variables, playtime and the last time played are taken over.
- Both launchers use the same files. Update a game from one of them only. Uninstalling it in Pelihalli
  deletes the game, but not the other launcher's Windows folder.

Games from Epic's new launcher have their files checked once after they're added, if the launcher left no
notes that Legendary understands. Its Linux versions of games aren't supported yet. The launcher is found
as a normal package and as a Flatpak. As a Flatpak it only knows a stand-in for a folder you've picked for
games; Pelihalli asks the desktop's document portal for the real one, and lets you choose it if that fails.

### EA app, Ubisoft Connect and Battle.net

Their games only run through these programs, so each is set up once, in Settings under *Other
launchers*. Pelihalli downloads the installer from its maker and runs it with Proton, in a Windows folder
of its own. Sign in and install games in the launcher's window; installed ones show up in the library
within a minute, and start from there.

Games you own but haven't installed are listed too:

- **Ubisoft Connect:** by itself, once you've signed in there.
- **EA app and Battle.net:** choose *My games* next to it in Settings. Your browser shows the list while
  you're signed in on their site, and you copy that page to Pelihalli. Do it again after buying a game.

*Install* on such a game opens the launcher with its install window for that game. The download itself is
the launcher's: Pelihalli can't do it or show its progress.

If you have one of them in Lutris, Heroic, Bottles or as a non-Steam game in Steam, choose *Look for
games* under Library instead. It's then used where it is, with its games.

- A launcher and its games share one Windows folder and one Proton version. Without a default version
  chosen, that's the newest GE-Proton. The launchers themselves are under *Tools* in the library, with
  their Proton version and launch options.
- Playtime is measured while a game's own program runs, also when it was started in the launcher.
- The launcher stays open after a game. Close it in Settings, or from its page under *Tools*.
- Removing a launcher that Pelihalli set up deletes its Windows folder and the games in it. One from
  another program only leaves the library.
- Games with anti-cheat that doesn't support Linux don't run this way either.

### Cloud saves

Saves are synced by themselves when only one side has changed. When both have, or when it isn't known
which is newer, Pelihalli shows both dates and asks. *Not now* changes nothing.

Before every sync, the saves on this computer are copied if they've changed, and the last eight copies
are kept. *Cloud saves…* in the game's menu lists them, puts one back, or turns syncing off for the
game. A game's first sync is right before its first start.

### Optional keys

All of them are free and are added in Settings.

| Key | For | Where |
| --- | --- | --- |
| Steam Web API | Listing games you own but haven't installed, and achievements of all of them | [steamcommunity.com/dev/apikey](https://steamcommunity.com/dev/apikey) |
| SteamGridDB | Choosing artwork | [steamgriddb.com/profile/preferences/api](https://www.steamgriddb.com/profile/preferences/api) |
| IGDB | More info for games that aren't from Steam, and how long games take | [dev.twitch.tv/console](https://dev.twitch.tv/console/apps/create): register an app with the type Confidential and `http://localhost` as the redirect address |
| RetroAchievements | Achievements of emulated games | [retroachievements.org/settings](https://retroachievements.org/settings) |
| GG.deals | Prices, lowest prices and bundles | [gg.deals/api](https://gg.deals/api/) |
| mod.io | Mods from there | [mod.io/me/access](https://mod.io/me/access): the key, and the address shown with it, such as `https://u-12345.modapi.io/v1` |

### Files

| Path | What |
| --- | --- |
| `~/.config/pelihalli/pelihalli.conf` | Settings |
| `~/.config/pelihalli/steam-api-key` | Your Steam Web API key, readable only by you |
| `~/.config/pelihalli/steamgriddb-key`, `igdb-keys` | Keys for SteamGridDB and IGDB, readable only by you |
| `~/.config/pelihalli/retroachievements` | Your name and key there, readable only by you |
| `~/.config/pelihalli/mod-io` | Your address and key there, readable only by you |
| `~/.config/pelihalli/gg-deals-key` | Your key for GG.deals, readable only by you |
| `~/.config/pelihalli/epic/`, `gog/` | Your sign-in and what's installed, readable only by you |
| `~/.config/pelihalli/itch/`, `humble/` | Your key for itch.io and your sign-in at Humble Bundle, readable only by you |
| `~/.local/share/pelihalli/before-restore/` | What a backup of Pelihalli replaced the last time, with sign-ins if they were in it, readable only by you |
| `~/.config/pelihalli/controllers.txt` | Controllers you've set up, as SDL mappings |
| `~/.config/pelihalli/layouts.json` | Controller layouts of games |
| `~/.local/share/pelihalli/library.db` | Library, playtime and session reports |
| `~/.local/share/pelihalli/achievements/` | Achievements of each game |
| `~/.local/share/pelihalli/retroachievements/` | RetroAchievements' lists of games |
| `~/.local/share/pelihalli/notes/` | Your notes |
| `~/.local/share/pelihalli/art/` | Downloaded and chosen artwork |
| `~/.local/share/pelihalli/prefixes/` | Proton prefixes of Windows games, except those added from another launcher |
| `~/.local/share/pelihalli/saves/` | Copies of saves, made before syncing |
| `~/.local/share/pelihalli/backups/` | Backups of saves |
| `~/.local/share/pelihalli/mods/` | Each game's mods, and in `placed/originals` the files they replaced |
| `~/.local/share/pelihalli/icons/` | Icons for the app menu |
| `~/.local/share/applications/pelihalli-*.desktop` | Games in the app menu |
| `~/.local/share/pelihalli/tools/` | Legendary, gogdl and Comet |
| `~/.local/share/pelihalli/gog/` | What GOG games need for their first start, such as Visual C++, and in `comet/` GOG's library for achievements and those not sent yet |
| `~/.local/share/pelihalli/deals.json` | Your wishlist, and the last free games, prices and bundles |
| `~/.local/share/pelihalli/humble.json` | Which games are in which of your purchases at Humble Bundle |
| `.pelihalli-files.json` in a game's folder | What was put there, for games from itch.io and Humble Bundle |
| `~/.cache/pelihalli/sounds/` | The sounds for achievements |
| `~/.cache/pelihalli/clips/` | Pictures of recordings |
| `~/.cache/pelihalli/news/` | The last posts about each game |
| `~/.cache/pelihalli/covers/` | Names of the covers RetroArch has for each console |
| `~/.cache/pelihalli/save-places.tsv` | Where games keep their saves |
| `~/.cache/pelihalli/installers/` | Installers of the EA app, Ubisoft Connect and Battle.net |
| `~/.cache/pelihalli/fps/` | The frame rates that MangoHud writes down for the overlay |
| `~/.local/state/pelihalli/hotkey` | The key for the overlay, while it's set in Hyprland |
| `~/.local/state/pelihalli/display.json` | How the screen was, while a game has changed it |
| `pelihalli.cfg`, `pelihalli-before.json` next to `retroarch.cfg` | What RetroArch is started with, and what those settings were, while a game is on |
| `~/.local/state/pelihalli/logs/` | Output of the last run of each game not from Steam, and of its first set-up |

Proton downloads go to `compatibilitytools.d` in Steam's folder. Apart from mods, nothing
else there is written to. Mods go in the game's own folder, and for mod loaders a line goes in `user.reg` in the game's
Proton folder (`steamapps/compatdata`), with the old file kept as `user.reg.before-mods`.

## Troubleshooting

- **Steam's wishlist stays empty:** set *Game details* to public in your Steam profile's privacy settings, then try again.
- **A game closes right after starting:** look at its log (above).
- **Every button press counts twice, or the pointer moves with the stick:** Steam is turning the
  controller into a mouse and keyboard. Turn off its desktop layout in Steam's controller settings.
- **An Epic or GOG game doesn't start:** try another Proton version (*Proton and Windows…* in its
  menu), then *Check files*. Its logs (above) say more.
- **A game from Humble Bundle isn't listed:** choose *Refresh* in Settings. If nothing can be installed, a message says what
  Humble lists for you instead, such as a key for Steam.
- **A game from Humble Bundle can't be downloaded:** download it on Humble's site, unpack it into a folder of its own,
  and choose *It's already on this computer…* in its *Install* window.
- **Saves weren't synced:** *Cloud saves…* in the game's menu says why. The game starts with the
  saves on this computer, and it's tried again next time.
- **The EA app, Ubisoft Connect or Battle.net doesn't open, or stays empty:** choose another Proton version
  for it (under *Tools*, *Proton and Windows…*), and look at its log (above).
- **A game of theirs stays at “Starting…”:** its launcher probably wants something, such as signing in or
  an update. Look at its window.
- **The first start takes long:** the Windows components a game needs are set up then, once.
- **Games for an emulator aren't found:** `pelihalli --emulators` prints where it looked and what was there.
- **A console game closes right after starting:** start it in the emulator itself once. System files or a first
  set-up may be missing there.
- **A store says its sign-in isn't accepted any more:** sign out and in again in Settings.
- **A game has the wrong info, or none:** choose *Find the game…* in its menu.
- **An emulated game has no achievements:** RetroAchievements doesn't have a set for every game. If it does, the
  file may have another name than the game has there. Cartridge files that aren't in an archive are found by their contents.
- **Mods don't do anything:** see whether the mod loader is in the list, and whether the window of the mods says
  something at the bottom. Then turn *Play with mods* off to see whether the game itself works.
- **A game doesn't start with mods any more:** often after an update of the game, until the mods have one too. Turn
  *Play with mods* off until then.
- **A session is missing from your playtime:** when Pelihalli is closed during a game that isn't
  from Steam, open it again before the game ends to have the whole session counted.

- **The overlay doesn't open:** see in Settings, under *Overlay*, whether its key is in use for something else. Then run
  `sleep 5; pelihalli --overlay` in a terminal and switch to the game. If that doesn't open it either, the window that has the focus may not belong
  to the game Pelihalli follows, such as a launcher's.
- **A Steam game should use another Proton version or launch options:** Steam keeps those itself.
  Choose *Steam properties* in the game's menu.
- **Proton lists don't load:** GitHub allows 60 requests an hour without signing in. Wait a while.
- **A new Proton version isn't in Steam:** restart Steam.

## Privacy

With *Look games up online* on, Pelihalli asks Steam's store about your Steam games by number and
sends the names of your other games to Steam's store. With keys added, it asks SteamGridDB and IGDB
the same way. Games for consoles aren't looked up on Steam; their covers come from thumbnails.libretro.com
when there's no SteamGridDB key. Steam's store is also asked which of your Steam entries are soundtracks. The Proton page asks GitHub (and dawn.wine if GitHub fails) for versions.

With IGDB's keys, IGDB is asked how long the games in your library take, by their numbers in Steam or GOG or by their names. Steam is asked
for news, by number, about a game when its page opens, and about the games you play when the *News* page does. Pictures in the posts
come from Steam or from where the post's author put them.

The list of save folders is downloaded whole from GitHub every two weeks, so it doesn't tell which games you
have.

The overlay loads the picture of what's playing from where the player says it is, which may be on the web.

Achievements come from Steam (by the game's number, and with your key also your profile's), Epic Games and GOG for
games there, and RetroAchievements when you've added its key; it gets your user name and which game it's about.

When you open a game's mods, Thunderstore's list of games is downloaded whole, once a week. Mods you have are
checked for updates then, and once after Pelihalli starts. A profile is only uploaded to Thunderstore when you make a
code for it. GameBanana and mod.io only hear of a game, by its name, when you open their page there. Steam is
asked for the names of Workshop items.

GamerPower and freesteamgames.now are asked for their whole lists of free games, which tells them nothing about you; pictures
in the lists come from where they say. With *Tell me about free games* and *Look games up online* on, that happens without opening the page. With a key,
GG.deals gets the key, the games on your wishlist and your country. IGDB, or Steam's store without its keys, is asked where those games are sold. Steam is asked for your wishlist, by your profile's number,
once you've taken it over. The games you own aren't sent: they're compared with the lists on this computer.

Signed in to Epic Games or GOG, their servers are asked for your games, updates, downloads and
saves, with your account. While you play a GOG game for Windows, Comet sends
its achievements, statistics, leaderboard scores and time played to GOG, as GOG Galaxy would. itch.io gets the key you made there. Humble Bundle gets the sign-in copied from your
browser, which stands for your whole account there, so treat it like a password: only the sign-in itself is kept
of what you copied, it's sent to humblebundle.com alone and not to where the files are, and it's cleared from the clipboard.
Signing out in Pelihalli deletes both from this computer. To make them worthless as well, delete the key on itch.io, or
sign out at Humble Bundle in your browser. For an installed game, its number or name at the store is sent to umu-launcher's public list
of game fixes. Setting up the EA app, Ubisoft Connect or Battle.net downloads its installer from EA,
Ubisoft or Blizzard. *My games* asks EA for your games with a pass that you copy from EA's site; it's used
once, not saved, and cleared from the clipboard. Battle.net's list is copied from its site as it is.
Nothing else is sent anywhere.

## Development

```
src/          C++
  library     the library: scanning, merging, starting games, playtime
  steam, vdf  reading Steam's files and Web API answers
  steamlines  setting launch options in Steam
  minecraft   instances of Minecraft launchers
  reports     how each session went
  windows     bringing another program's window to the front
  trouble     what a game that didn't start left behind
  appinfo     what each Steam app is, from Steam's binary app list
  proton      Proton versions: finding, downloading, removing
  online      info and artwork: Steam's store, SteamGridDB, IGDB
  beats       how long games take, from IGDB
  news        posts by games' makers, from Steam
  pace        when downloads may run and how fast
  relay       the proxy that keeps them at a speed limit
  host        what's different on NixOS
  stores      Epic Games and GOG, through Legendary and gogdl
  layer       windows on top of a game in full screen
  hotkey      the overlay's key, set in Hyprland while a game has the focus
  media       what's playing, through MPRIS
  notes       notes for each game, as files
  specs       what a game needs, and what the computer has
  archive     the backup of Pelihalli itself, and putting it back
  performance how busy and warm the computer is, and the game's frame rate
  batteries   of the computer and what's connected to it, through UPower
  recorder    recording and instant replay with GPU Screen Recorder
  volume      how loud the game and the music are, through pactl
  chime       the sounds for achievements, made by data/sounds/make.py
  gamedisplay resolution, refresh rate and HDR while a game runs
  galaxy      achievements in GOG games, through Comet
  direct      itch.io and Humble Bundle: files, unpacking, what to start
  saves       cloud saves: which side is newer, copies, asking
  launchers   the EA app, Ubisoft Connect and Battle.net: setting up, reading what they have
  importer    finding games other launchers have installed
  deals       free games, the wishlist, prices and bundles
  captures    the user's screenshots and recordings, and taking them
  storage     what's on the drives, leftovers, moving games
  mods        mods: the sites, downloading, what each game has
  modfiles    where a mod's files go, placing them and taking them out again
  yaml        reading the files Lutris and Bottles keep
  processes   finding running games in /proc, launch options
  database    SQLite storage
  input       controllers (SDL), turned into key presses
  calibration setting up a controller by hand
  nav         moving the focus with the arrow keys
  colorscheme wallpaper colours (OKLCH)
qml/          the interface; Theme.qml holds colours, shapes and motion
tests/        tests, with a made-up Steam folder, a virtual controller, and stand-ins for
              Legendary, gogdl and Comet
```

```sh
cmake -S . -B build -G Ninja -DBUILD_TESTING=ON && cmake --build build && dbus-run-session -- ctest --test-dir build
```

Any control with `property bool navigable: true` can be reached with a controller without
further wiring; `src/nav.h` explains how.

`PELIHALLI_TIMES=1 pelihalli` prints how far the start is after how many milliseconds, with the memory it uses, and
whatever keeps the window from drawing for longer than 12 ms. Pages and dialogs are made when they're first opened: in
`qml/Main.qml` they're in a `Later`, and `get()` makes them.

## License

Pelihalli is free software: you can redistribute it and/or modify it under the terms of the
[GNU General Public License](LICENSE) as published by the Free Software Foundation, either
version 3 of the License, or (at your option) any later version.

It is distributed in the hope that it will be useful, but without any warranty; without even
the implied warranty of merchantability or fitness for a particular purpose. See the
[LICENSE](LICENSE) file for details.

The icons in `qml/Icons.qml` come from [Material Design Icons](https://pictogrammers.com/library/mdi/)
by Pictogrammers, under the Apache License 2.0, and the Epic Games one from
[Simple Icons](https://simpleicons.org) (CC0), as do those of itch.io, Humble Bundle, EA, Ubisoft and Battle.net. Pelihalli isn't
affiliated with Valve, Epic Games, GOG, itch.io, Humble Bundle, EA, Ubisoft, Blizzard, SteamGridDB or IGDB.

The titles of arcade games in `data/arcade.txt` come from the lists for FBNeo and MAME in
[libretro-database](https://github.com/libretro/libretro-database), under the
[Creative Commons Attribution-ShareAlike 4.0](https://creativecommons.org/licenses/by-sa/4.0/) licence.
