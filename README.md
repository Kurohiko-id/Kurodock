# Kuro Dock

Docks for OBS Studio that keep a live stream under control: a faster scene list, an emergency screen, quick buttons and notes.

## Features

**Kuro Scenes**
- Search scenes and sources. Typing a source type (for example `browser`) finds every source of that type.
- Right-click a source in the results to jump to a scene that uses it, or show/hide it per scene.
- ★ Favorites, and your own tabs with groups. A tab can be detached into its own dock and merged back.
- Scene colors, drag and drop, delete scenes from the All tab (with a confirmation).

**Kuro Bar**
- **Emergency**: switches Program to a calm, looping "be right back" screen with music, and can mute every other audio source. Leaving the scene or pressing it again restores everything.
- **Refresh**: reloads every browser source.
- **Back**: returns to the previous scene (switch between the last two, or step back through all of them).
- **1–4**: save and restore window layouts.

**Kuro Notes**: notes in tabs, saved automatically.

Available in English and Bahasa Indonesia.

## Install (Windows)

1. Close OBS.
2. Copy `kuro-scenes.dll` to `obs-studio/obs-plugins/64bit/`.
3. Copy the `data` folder to `obs-studio/data/obs-plugins/kuro-scenes/`.
4. Start OBS and open the docks from the **Docks** menu.

Settings: right-click any Kuro dock and choose **Kuro settings…**

## Build

Requires CMake 3.28+ and Visual Studio 2026 (for Visual Studio 2022, change the generator in `CMakePresets.json` to `Visual Studio 17 2022`).

```
cmake --preset windows-x64
cmake --build --preset windows-x64
```

The plugin is written to `build_x64/rundir/RelWithDebInfo/`.

## Support the developer

[kurohiko.id](https://kurohiko.id) · [kurohikotopup.com](https://kurohikotopup.com)

## License

GPL-2.0. See [LICENSE](LICENSE). The emergency screens and music in `data/emergency` are original works under the same license.
