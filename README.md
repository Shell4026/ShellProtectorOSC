# ShellProtectorOSC
 OSC of ShellProtector for VRC

https://github.com/Shell4026/ShellProtector
## Linux

VRChat runs in Proton on Linux. The app sends OSC to `127.0.0.1:9000` the same way and finds protected avatars in:

- the OSC configs of VRChat's Proton prefix: `<Steam library>/steamapps/compatdata/438100/pfx/drive_c/users/steamuser/AppData/LocalLow/VRChat/VRChat/OSC`. Every Steam library in `libraryfolders.vdf` is searched, for native (`~/.local/share/Steam`, `~/.steam/steam`), Flatpak and Snap Steam.
- `$XDG_DATA_HOME/ShellProtector/salts.txt` (`~/.local/share/ShellProtector/salts.txt`), written by the Unity package when it runs on Linux.

Settings are saved to `~/.config/ShellProtectorOSC/save.sav`, and "Run on login" adds `~/.config/autostart/ShellProtectorOSC.desktop`. The tray icon uses `libayatana-appindicator3` or `libappindicator3`, whichever is installed; without either the app runs without a tray icon and its window can't be hidden. Put an `icon.png` next to the executable for the tray icon. On GNOME the tray icon needs the AppIndicator extension.

### Build

Debian / Ubuntu:

```bash
sudo apt install build-essential cmake ninja-build git pkg-config libx11-dev libxrandr-dev libxcursor-dev libudev-dev libgl1-mesa-dev libfreetype-dev libgtk-3-dev
```

Fedora / Nobara:

```bash
sudo dnf install gcc-c++ cmake ninja-build git pkgconf-pkg-config libX11-devel libXrandr-devel libXcursor-devel systemd-devel mesa-libGL-devel freetype-devel gtk3-devel
```

Arch:

```bash
sudo pacman -S base-devel cmake ninja git libx11 libxrandr libxcursor systemd-libs mesa freetype2 gtk3
```

Then:

```bash
cmake --preset linux-release
cmake --build out/build/linux-release
```

The executable is `out/build/linux-release/bin/ShellProtectorOSC`. SFML is linked statically, so the executable runs on its own on other distributions with the same or a newer glibc.
