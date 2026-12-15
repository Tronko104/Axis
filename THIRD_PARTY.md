# Third-Party Notices & Attributions

This file lists external dependencies, bundled assets, and Geometry Dash modding projects referenced or adapted in Axis. Each entry states the license actually verified in the upstream repository.

## Dependencies & Bundled Assets

| Project / Asset | Authors / Maintainers | Source | License | Compatibility with MIT |
| --- | --- | --- | --- | --- |
| Geode SDK | Geode Team | https://github.com/geode-sdk/geode | BSL-1.0 | Compatible |
| gd-imgui-cocos | matcool | https://github.com/matcool/gd-imgui-cocos | MIT | Compatible |
| Dear ImGui | Omar Cornut | https://github.com/ocornut/imgui | MIT | Compatible |
| fmt | Victor Zverovich & contributors | https://github.com/fmtlib/fmt | MIT | Compatible |
| asp2 | dankmeme01 | https://github.com/dankmeme01/asp2 | MIT | Compatible |
| arc | dankmeme01 | https://github.com/dankmeme01/arc | MIT | Compatible |
| TulipHook | Geode Team | https://github.com/geode-sdk/TulipHook | BSL-1.0 | Compatible |
| Geode JSON (`mat-json`) | Geode Team | https://github.com/geode-sdk/json | BSL-1.0 | Compatible |
| Geode Result | Geode Team | https://github.com/geode-sdk/result | BSL-1.0 | Compatible |
| nontype_functional | Geode Team | https://github.com/geode-sdk/nontype_functional | BSD-2-Clause | Compatible |
| Geode Bindings | Geode Team | https://github.com/geode-sdk/bindings | Unverified (no `LICENSE` file in repo) | Review pending |
| Lucide Icons (`resources/icons/axis_ic_*.png`) | Lucide Contributors | https://github.com/lucide-icons/lucide | ISC (`resources/icons/LICENSE-lucide.txt`) | Compatible |
| Feather Icons (subset inside Lucide) | Cole Bemis | https://github.com/feathericons/feather | MIT (`resources/icons/LICENSE-lucide.txt`) | Compatible |
| Poppins Font (`resources/fonts/Poppins.ttf`) | Indian Type Foundry (Johnny Pinhorn, Ninad Kale) | https://github.com/itfoundry/Poppins | SIL OFL-1.1 (`resources/fonts/OFL.txt`) | Compatible (font bundled with OFL notice) |

## Referenced & Adapted Mod Projects

| Project | Authors | Source | Verified License | Where Used in Axis | Compatibility Notes |
| --- | --- | --- | --- | --- | --- |
| EclipseMenu | ninXout, FireMario211 (Firee), Prevter, maxnut, contributors | https://git.eclipse.menu/EclipseMenu/EclipseMenu | EPL-2.0 (`LICENSES/EPL-2.0.txt`) | **Isolated under `src/Hacks/EPL/` (`EPL-2.0`):** `CompactLists.cpp`, `LayoutModeData.hpp`, `ShowLayout.hpp`, `ShowLayout.cpp`, `StatusHUD.cpp` | Compatible with MIT larger work when derived files stay separate under `EPL-2.0` with license text and headers (`EPL-2.0` Sec. 3.1-3.3) |
| Click Between Frames | syzzi / theyareonit | https://github.com/theyareonit/Click-Between-Frames | MIT (`LICENSE`) | `BypassAndUniversal.cpp` (runtime `soft-toggle` setting lookup only; no code copied); `InputBuffer.cpp` runs alongside it and never registers sub-tick input itself | Compatible |
| GMD-Buffer-Mod | Lyoph | https://github.com/Lyoph/GMD-Buffer-Mod | MIT (`LICENSE`, copy in `LICENSES/MIT-GMD-Buffer-Mod.txt`) | `src/Hacks/InputBuffer.cpp` (landing buffer, flight minimum hold, prediction and state-reset logic adapted for Axis) | Compatible |
| Predictive-Input-Buffer | Mifu999, lilWC | https://github.com/Mifu999/Predictive-Input-Buffer | No `LICENSE` file in repo | `src/Hacks/InputBuffer.cpp` (per-gamemode strategy idea; code not copied) | No explicit open-source license |
| GD-Input-Buffer (Nova) | bockatta / AlQuerez23 | https://github.com/bockatta/GD-Input-Buffer | No `LICENSE` file in repo | `src/Hacks/InputBuffer.cpp` (method only: deliver through `handleButton`, verify the player got it, direct fallback; no code copied) | No explicit open-source license |
| Click Before Frames (`basu.input-buffer`) | BASU | https://github.com/raresdalas1009/-predictive-input-buffer | No `LICENSE` file in repo | `src/Hacks/InputBuffer.cpp` looks up the mod id only, to turn prediction off while it is loaded (it hooks the same jump command) | No explicit open-source license; runtime coexistence only |
| BetterInfo | Cvolton | https://github.com/Cvolton/betterinfo-geode | No `LICENSE` file in repo | `src/Hacks/EPL/CompactLists.cpp` (`CustomListView`/`LevelCell` compact view concept, also reused in EclipseMenu with reported author consent) | No explicit open-source license |
| GDReplayFormat (`libGDR`) | maxnut | https://github.com/maxnut/GDReplayFormat | No `LICENSE` file in repo | `LevelAndReplay.cpp` (clean-room `.gdr`/`.gdr2` parser from format spec; library source not copied) | Format interoperability only; no repo `LICENSE` file |
| xdBot | ZiLko, Camellia | https://github.com/ZiLko/xdBot | Non verificata (repo returns HTTP 404) | `LevelAndReplay.cpp` (`.cml` v1–v7 file format parser & hold-on-pause behavior) | Unverified / unavailable |

Interoperability parsers in `src/Hacks/LevelAndReplay.cpp` also read external file formats from Silicate (`.slc`), Mega Hack Replay (`.mhr`), Echo (`.json`), TASBot (`.json`), Pathfinder, Razy/Tristi (`.fwm`), and yBot (`.ybot`) without embedding their source code; their upstream repository licenses were not audited here.
