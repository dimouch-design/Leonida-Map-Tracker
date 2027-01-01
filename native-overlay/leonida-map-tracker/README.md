# Leonida-Map-Tracker for PengVIn

PengVIn (shared over [Radicle](https://radicle.xyz)) runs the game natively on Linux, the same build the mod
knows (1.0.2.1, `1794606036`), and loads native mods: `.so` libraries with a C interface (`sdk/pengvin_mod.h`).
This folder builds the mod as one of them, from `native-overlay/src` **unchanged**.

Experimental: built and tested without the game (below), not yet confirmed in the game.

## How it works

The sources are compiled against stand-ins for the Windows headers they include (`include/`), and the part of
Windows they call is done with PengVIn's interface (`src/`):

| Windows / ViceHook | PengVIn |
|---|---|
| `DllMain`, the plugin folder beside the `.asi` | `pengvin_mod_entry`; the folder is `LeonidaMap` in the mod's data folder |
| ViceHook's script, `scriptWait` | a PengVIn fiber on the script thread, `fibers.wait` |
| ViceHook's natives (`nativeInit`, `nativePush64`, `nativeCall`) | `natives.invoke` |
| ViceHook's keyboard handler, `blockGameInput`, pad, notifications, log | `on_key`, `input.block_title`, `input.pad_state`, `toast`, `log` |
| VISE's `vise_core.dll` (`vise_core_get_gameui_api`), for the mod's icons on the game's blips | the VISE of PengVIn's mod catalogue, optional: its table comes over PengVIn's events (`vise.gameui.query`, answered by `vise.gameui.ready`; `src/vise.cpp`, `../src/vise_link.h`). Not the `libvise_core.so` of VISE's own Linux bundle, which does not hand out that table |
| `__try` / `__except` around reads of the game's memory | `memory_ext.run_guarded` |
| the overlay window and its messages | the overlay window takes PengVIn's exclusive input focus while the menu is open; keys, typed text, mouse and wheel become its messages |
| Direct2D drawing, DirectWrite text, WIC pictures, the swap chain | each frame is recorded as triangles in output pixels (with a one-pixel fading edge for antialiasing) and text boxes; `Present` hands it to PengVIn's overlay callback, which draws it with `draw_mesh`; pictures become canvases, in halved sizes for icons drawn small |
| DirectWrite's fonts (Segoe UI, and the system's fallbacks) | the mod's own: Noto Sans Regular and Bold (Latin, Cyrillic; semibold and heavier is Bold) and Noto Sans Symbols 2 from `fonts/`, then the system's Chinese font (`fc-match 'sans-serif:lang=zh-cn'`); glyphs rasterised with stb_truetype into one 1024×1024 canvas and drawn as textured quads. Without `fonts/`, PengVIn's own font (ASCII and a few symbols, the rest as `?`) |
| `PlaySoundW` (collect chime), `ShellExecuteW` (links), WinHTTP (update check) | `audio.clip_play_pcm`, `xdg-open` and `curl` started through `programs.run` (with the network: `curl` for the update check, when the player agreed to it, and `xdg-open` for http(s) links, as the browser has it on Windows) |

What is not there: pasting into the search box (no clipboard), the font's family (always Noto Sans), emoji (not
drawn: the four in Gamersky's Chinese notes), pre-drawn pin sprites (pins are drawn directly), and the copied
window of Proton (not needed).

The default quick-collect key on PengVIn is `T` instead of `C`, because PengVIn binds `C` to the pause map's 2D view.

Chinese needs a CJK font installed on the system, none being shipped: `noto-fonts-cjk` (Arch), `fonts-noto-cjk`
(Debian, Ubuntu), `google-noto-sans-cjk-fonts` (Fedora) or `wqy-zenhei`. Without one, Chinese text shows as `?`
and PengVIn's log says `no CJK font found`.

## Installing from PengVIn's launcher

In the launcher, **Mods > Browse > Sources**, add this folder's link:
`https://github.com/dimouch-design/Leonida-Map-Tracker/tree/main/native-overlay/leonida-map-tracker`. The launcher builds the
mod with Rust (`cargo`) and a C++ compiler (g++ 12 or later), installs it, and offers it again when `version` in
`mod.toml` goes up.

The launcher names a mod from a folder link after the folder: here `leonida-map-tracker`, the name of the mod's
folder in PengVIn's mods folder and of its data folder (`.pengvin/data/leonida-map-tracker/`, where `LeonidaMap/`
keeps the settings and progress). It is the same name as the copy `build.sh` lays out in `dist/leonida-map-tracker/`,
so both installs share one data folder. The launcher does not overwrite a copy put in the mods folder by hand: remove
that folder first, and the settings and progress stay.

`Cargo.toml` and `build.rs` are only for that: `build.rs` compiles the same sources with the same options as
`build.sh`, and copies `LeonidaMap/` (data and icons, from `assets/`) and the licences into this folder, where the
launcher takes them (none of them is versioned here). `src/lib.rs` hands PengVIn's entry point over to the C++ one.
The launcher also copies `include/`, `sdk/` and `build.sh` into the installed mod: unused there, and harmless.
The CI builds it that way too, lays it out as the launcher does (`tests/stage_like_launcher.sh`) and runs the
smoke test on it.

## Building

g++ 12 or later (or clang++ 15 or later):

```sh
native-overlay/leonida-map-tracker/build.sh            # or --debug; CXX, CXXFLAGS and LDFLAGS are used
native-overlay/leonida-map-tracker/tests/smoke.sh      # loads the built mod into a stand-in for PengVIn
native-overlay/leonida-map-tracker/tests/picture.sh    # reads the icon pictures as the mod does for VISE
```

`dist/leonida-map-tracker/` is the mod's folder: `mod.toml`, `libleonida_map_tracker.so`, `fonts/` (read from
there) and `LeonidaMap/` (the shipped data and icons, copied into the data folder at each start, except the files changed there since
the last copy; settings, progress and presets stay there). Copy it into PengVIn's mods folder and turn it on
in the launcher's **Mods** tab.

The smoke test starts the mod without the game in English, French, Russian and Chinese (it follows `LANG` on
its first start), opens its menu with `N`, checks that it draws its text with its own fonts and has a glyph for
every character (Chinese ones only when `fc-match` finds a CJK font), takes and gives back the input focus, finds a
stand-in for VISE that starts after it, and stops in time. It leaves the menu as drawn in `build/smoke_menu.rgba` (English) and `build/smoke_menu-fr.rgba`,
`-ru`, `-zh` (1920×1080 RGBA: `magick -size 1920x1080 -depth 8 rgba:build/smoke_menu.rgba menu.png`).

## Licences

The code of this folder is MIT, as the rest of the mod. `sdk/pengvin_mod.h` is PengVIn's, under
**GPL-3.0-or-later** ([licenses/GPL-3.0.txt](../../licenses/GPL-3.0.txt)): the Linux library built with it is
distributed under GPL-3.0-or-later as a whole. `third_party/stb_image.h` and `third_party/stb_truetype.h` are
Sean Barrett's, MIT or public domain. The fonts in `fonts/` (Noto Sans Regular and Bold, Noto Sans Symbols 2,
release 2026.12.01) are the Noto Project Authors', under the **SIL Open Font License 1.1** (`fonts/OFL.txt`),
shipped unchanged.
