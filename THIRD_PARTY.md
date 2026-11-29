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
| EclipseMenu | ninXout, FireMario211 (Firee), Prevter, maxnut, contributors | https://git.eclipse.menu/EclipseMenu/EclipseMenu | EPL-2.0 (`LICENSE.md`) | `BypassAndUniversal.cpp` (TPS Bypass, Compact Lists), `LayoutModeData.hpp` & `LevelAndReplay.cpp` (Show Layout, Frame Stepper), `StatusHUD.cpp` (LabelContainer stacking), `MobileUI.cpp` (floating button & stepper layout) | Weak copyleft (`EPL-2.0`): not compatible with pure MIT relicensing for derived code |
| Click Between Frames | syzzi / theyareonit | https://github.com/theyareonit/Click-Between-Frames | MIT (`LICENSE`) | `BypassAndUniversal.cpp` (runtime `soft-toggle` setting lookup only; no code copied) | Compatible |
| QOLMod (`GeodeMenu`) | TheSillyDoggo | https://github.com/TheSillyDoggo/GeodeMenu | All rights reserved (`LICENSE`: `"Dont use my code unless I let you"`) | **Unresolved (`non sicuri`):** `LevelAndReplay.cpp` (Show Hitboxes & Show Trajectory rendering approach). *(HUD scale formula/defaults and Floating Overlay Button were rewritten from scratch in `StatusHUD.cpp`, `Config.cpp`, and `MobileUI.cpp`.)* | Incompatible with MIT without author permission; Show Hitboxes & Show Trajectory require disabling or independent rewrite |
| BetterInfo | Cvolton | https://github.com/Cvolton/betterinfo-geode | No `LICENSE` file in repo | `BypassAndUniversal.cpp` (Compact Lists `CustomListView`/`LevelCell` concept, also reused in EclipseMenu with author consent) | No explicit open-source license |
| GDH | TobyAdd | https://gitlab.com/tobyadd/GDH | No `LICENSE` file in current GitLab repo | `LayoutModeData.hpp`, `LevelAndReplay.cpp` (Show Layout filter references) | No explicit license file verified |
| Scarlet Utils | Mefistic (scarlet) | https://github.com/Mefistic/scarletutils | No `LICENSE` file in repo | `LayoutModeData.hpp`, `LevelAndReplay.cpp` (Show Layout filter references) | No explicit license file verified |
| GDReplayFormat (`libGDR`) | maxnut | https://github.com/maxnut/GDReplayFormat | No `LICENSE` file in repo | `LevelAndReplay.cpp` (clean-room `.gdr`/`.gdr2` parser from format spec; library source not copied) | Format interoperability only; no repo `LICENSE` file |
| xdBot | ZiLko, Camellia | https://github.com/ZiLko/xdBot | Non verificata (repo returns HTTP 404) | `LayoutModeData.hpp`, `LevelAndReplay.cpp` (`.cml` v1–v7 file format parser & hold-on-pause behavior) | Unverified / unavailable |

Interoperability parsers in `src/Hacks/LevelAndReplay.cpp` also read external file formats from Silicate (`.slc`), Mega Hack Replay (`.mhr`), Echo (`.json`), TASBot (`.json`), Pathfinder, Razy/Tristi (`.fwm`), and yBot (`.ybot`) without embedding their source code; their upstream repository licenses were not audited here.
