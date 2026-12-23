<p align="center"><img src="assets/banner.png" alt="Kuro Dock: the Kuro Scenes dock, the Kuro Bar buttons and the emergency screen" width="100%"></p>

<h1 align="center">Kuro Dock</h1>

<p align="center"><b>OBS plugin: Scene Organizer · Search · Notes · Toolbar · Emergency Button</b></p>

<p align="center">
  <a href="https://kurohiko.id">kurohiko.id</a> ·
  <a href="https://ko-fi.com/kurohikoid">Support on Ko-fi</a> ·
  <a href="https://saweria.co/Kurohiko">Donate via Saweria</a> ·
  <a href="https://kurohikotopup.com">Game top-ups at KurohikoTopUp</a>
</p>

<p align="center"><b>English</b> · <a href="README.id.md">Bahasa Indonesia</a></p>

---

**Your whole stream in one dock.**

I'm Kurohiko. My scene collection kept growing, and the OBS scene list turned into a long scroll in the middle of a live stream. Kuro Dock is the fix: tabs and favorites for the scenes I use, search that finds any source, a button that puts up a calm "be right back" screen when something goes wrong, and a back button for the scene I just left.

*Kuro* means black in Japanese.

## Features

**Kuro Scenes**
- Search scenes and sources. Typing a source type (for example `browser`) finds every source of that type.
- Right-click a source in the results to jump to a scene that uses it, or show/hide it per scene.
- ★ Favorites, and your own tabs with groups. A tab can be detached into its own dock and merged back.
- Scene colors as a bar on the left, drag and drop, delete scenes from the All tab (with a confirmation).
- Right-click to add, rename or duplicate a scene, or open its filters. A scene added from ★ or one of your tabs lands there too.

**Kuro Bar**
- **Emergency**: switches Program to a calm, looping "be right back" screen with music, and can mute every other audio source. Leaving the scene or pressing it again restores everything.
- **Refresh**: reloads every browser source.
- **Back**: returns to the previous scene (switch between the last two, or step back through all of them).
- **1–4**: save and restore window layouts.

**Kuro Notes**: notes in tabs, saved automatically.

Two looks: the Kuro theme, or the look of your OBS theme. Available in English and Bahasa Indonesia.

## Install (Windows)

Requires OBS Studio 31 or newer, 64-bit.

1. Download `KuroDock-Setup-<version>.exe` from [Releases](https://github.com/Kurohiko-id/Kurodock/releases/latest) and run it. It finds your OBS folder; for a portable OBS, pick its folder with **Browse**.
2. Start OBS and open Kuro Scenes, Kuro Bar and Kuro Notes from the **Docks** menu.

Windows may show "Windows protected your PC" because the installer is not code-signed. Click **More info**, then **Run anyway**.

Prefer no installer? Download `kurodock-<version>-windows-x64.zip` instead, close OBS, and extract it into your OBS folder (the one that holds `bin`, `data` and `obs-plugins`). Uninstall the installer version from Windows Settings > Apps.

Settings: right-click any Kuro dock and choose **Kuro settings…**. The settings also check for updates.

## Build

Requires CMake 3.28+ and Visual Studio 2026 (for Visual Studio 2022, change the generator in `CMakePresets.json` to `Visual Studio 17 2022`).

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

The plugin is written to `build_x64/rundir/RelWithDebInfo/`.

## License

GPL-2.0. See [LICENSE](LICENSE). The emergency screens and music in `data/emergency` are original works under the same license. The Inter font in `data/fonts` is under the SIL Open Font License ([OFL.txt](data/fonts/OFL.txt)).
