# Kvantum in OpsRemote

This is the style engine of [Kvantum](https://github.com/tsujan/Kvantum) 1.1.8
(released 2026-05-30), © Pedram Pourang (Tsu Jan) and contributors, under the
GNU General Public License version 3 or later (see [COPYING](COPYING)).
OpsRemote compiles it into the program instead of loading it as a Qt style
plugin, so it works the same in the portable Linux and Windows packages.

Only `Kvantum/style` (without the Qt 4 and Qt 5 variants, the build files and
the plugin entry point) and these themes from `Kvantum/themes/kvthemes` are
included: KvAdapta, KvAdaptaDark, KvArc, KvArcDark, KvFlat, KvFlatLight,
KvGnome, KvGnomeDark, KvMojave, KvMojaveLight, KvSimplicity, KvSimplicityDark,
KvYaru. KvMojaveLightOrange is made from KvMojaveLight by
`scripts/internal/make-kvantum-orange.py` (modified by Thanos Athanasopoulos,
2026): its blue accents and the selection colour are a pale orange. Kvantum Manager and Kvantum Preview are not included.

## Changes

Modified for OpsRemote by Thanos Athanasopoulos in 2026, as the GPL requires
changed files to state. The complete diff against the release is in
[OPSREMOTE-CHANGES.patch](OPSREMOTE-CHANGES.patch). The themes in `vendor/` are
exactly as published; our changes to them are in OpsRemote's `themes/` folder
(`fixes/`: the diffs, `made/`: the changed files), which the build lays over them.

| File | Change |
|---|---|
| `style/Kvantum.cpp` | With `KVANTUM_CONFIG_HOME` defined, `kvantum.kvconfig` and the user's themes are read from that folder (OpsRemote's `settings/`) instead of `~/.config`. `kvantum.kvconfig` is read as an INI file (`QSettings::IniFormat`): `NativeFormat` means the registry on Windows, so no theme was ever read there. |
| `style/Kvantum.h`, `style/Kvantum.cpp`, `style/rendering.cpp` (text colours) | Protected virtual functions: `labelSpecRead()`, called by `getLabelSpec()`; `labelColour()` and `labelIcon()`, called where a label, its icon and the title of a group are drawn, when their ground is already painted; and `themeColour()`. OpsRemote's own style class may correct a text colour or an icon of a theme that cannot be read on its ground, in every state. The engine itself draws as before. |
| `style/Kvantum.h`, `style/Kvantum.cpp` (fades) | `endFades()`: what is fading from one state to another (the frame of a list that got the keyboard, a scroll bar) is shown in its last state at once. OpsRemote calls it at the end of a change of look, so that all is seen in one step; fades by mouse and keyboard stay as they are. |
| `style/Kvantum.cpp` (`~Style`) | The animations still running are taken out of their hash all at once, then stopped and deleted. Before, they were taken out one by one while walking through the same hash; Qt 6 moves entries then, and choosing another theme while several bars were moving could read an empty place of it (a stop in builds with checks). |
| `style/themeconfig/ThemeConfig.cpp` | Theme `.kvconfig` files are read as INI files (`QSettings::IniFormat`) instead of `NativeFormat`, which is the registry on Windows. With `KVANTUM_NO_X11` defined, X11 is not used and compositing is never assumed, so menus and tooltips are opaque, without translucency or shadows (translucent popups showed black areas where Qt gives them no alpha channel). |
| `style/blur/blurhelper.h`, `style/blur/blurhelper.cpp` | With `KVANTUM_NO_X11` and `NO_KF` defined, neither X11 nor KDE Frameworks is used, so there is no blur behind translucent menus. |
| `themes/made/KvMojaveLight/KvMojaveLight.kvconfig`, `KvMojaveLight.svg` | Tree expanders are small triangles: `[TreeExpander]` uses the `arrow` element (size 9) instead of `sarrow` (large plus and minus signs), and the SVG gains `arrow-plus-*` and `arrow-minus-*` (Kvantum draws `<element>-plus`/`-minus` for expanders) as references to `arrow-right-*` and `arrow-down-*`. |
| `themes/made/KvMojave/KvMojave.svg` | Tree expanders are triangles here too: its `[TreeExpander]` uses the `arrow` element, but the SVG had no `arrow-plus-*`/`arrow-minus-*`, so Kvantum fell back to plus and minus signs. Added as references to the theme's own `tarrow-right-*` and `tarrow-down-*` (light on its dark colours). |
| `themes/made/KvMojave/KvMojave.kvconfig` | The texts of tabs in a window behind another one are `#f0f0f0` instead of `#e1e1e1` (`[Tab]`, two values): on the grey tabs they had a contrast of 4.1, now 4.7. KvMojaveDarkOrange, made from it, has the same. |
| `themes/made/KvMojaveDarkOrange/`, `themes/made/WhiteSur-opaqueOrange/`, `themes/made/WhiteSur-opaqueDarkOrange/` | **New**, made by `scripts/internal/make-kvantum-orange.py` like `KvMojaveLightOrange`: KvMojave (with the expander fix above), WhiteSur-opaque and WhiteSur-opaqueDark with their blue accents turned a pale orange; Mojave's grey selection and WhiteSur Dark's light one get explicit oranges that keep their text readable. |
| `opsremote-paths.h` | **New:** declares the two functions OpsRemote provides for the folders (`settings/` and `data/`). © 2026 Thanos Athanasopoulos, GPL-3.0-or-later. |

The build (OpsRemote's `CMakeLists.txt`) defines `NO_KF`, `KVANTUM_NO_X11`,
`KVANTUM_CONFIG_HOME=opsremoteKvantumConfigHome()` and
`DATADIR=opsremoteKvantumDataDir()`, so the bundled themes are found in
`data/Kvantum/` and the user's own in `settings/Kvantum/`.
