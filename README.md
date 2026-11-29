# Axis

Mod menu and macro bot for Geometry Dash 2.2091 built on [Geode](https://geode-sdk.org/) (SDK `6.0.0-beta.3`).

## Platforms

- Configured build targets: Windows (64-bit), Android (ARM64, ARMv7), and macOS.

## Features

- **Macro Bot & Replay:** record and play back macros, Continue mode, CBS/CBF support, autosave, and external macro import (`.cml` v1–v7, `.gdr`, `.gdr2`, `.slc`, `.pf`, `.mhr`, `.echo`, `.ybot`, `.txt`).
- **Level & Gameplay:** Noclip with accuracy/death limits, Show Hitboxes and Hitbox Trail, Show Trajectory, StartPos Switcher, Show Layout, Frame Stepper, Auto Clicker, and platformer toggles.
- **Status HUD:** 19 configurable on-screen labels (FPS, CPS, attempts, progress, noclip accuracy, clock, replay state).
- **Speedhack & Display:** Speedhack with Gameplay Only mode and audio pitch sync, FPS/TPS bypass, VSync, and resolution/fullscreen controls on desktop.
- **Creator, Cosmetic & Bypasses:** Editor extensions, Copy/Verify hacks, visual toggles, icon/shop/vault/slider bypasses, Safe Mode, and Auto Safe Mode.
- **Interface & Keybinds:** Dear ImGui dashboard on desktop (`Tab`), native Cocos2d UI with floating button on Android, themes, search, and keybinds.

## Installation

1. Install Geometry Dash 2.2091 and [Geode](https://geode-sdk.org/).
2. Download `axis.geode` from [Releases](https://github.com/Tronko104/Axis/releases) (or download the `Axis-Geode-Mod` artifact from the latest successful workflow on [Actions](https://github.com/Tronko104/Axis/actions)).
3. Install `axis.geode` via Geode (`Mods` -> `Install from File` on Android, or place it in your Geode `mods` folder on Windows) and restart the game.

## Building from Source

Requires CMake 3.21+, Geode CLI 4.0+, Geode SDK `6.0.0-beta.3` (`GEODE_SDK`), and a C++20 toolchain for your target:

```bash
geode build -p windows -- -DCMAKE_BUILD_TYPE=Release
geode build -p android64 -- -DCMAKE_BUILD_TYPE=Release
geode build -p android32 -- -DCMAKE_BUILD_TYPE=Release
```

## Credits

- [Geode SDK](https://github.com/geode-sdk/geode) by the Geode Team (`BSL-1.0`)
- [gd-imgui-cocos](https://github.com/matcool/gd-imgui-cocos) by matcool (`MIT`) and [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut (`MIT`)
- [EclipseMenu](https://git.eclipse.menu/EclipseMenu/EclipseMenu) by ninXout, FireMario211, Prevter, maxnut, and contributors (`EPL-2.0`) — isolated in `src/Hacks/EPL/`
- [Click Between Frames](https://github.com/theyareonit/Click-Between-Frames) by syzzi / theyareonit (`MIT`)
- [Lucide Icons](https://github.com/lucide-icons/lucide) (`ISC`), [Feather Icons](https://github.com/feathericons/feather) by Cole Bemis (`MIT`), and [Poppins](https://github.com/itfoundry/Poppins) by Indian Type Foundry (`SIL OFL-1.1`)
- Remaining third-party references and open attribution items are documented in [THIRD_PARTY.md](THIRD_PARTY.md).

## License

Axis is licensed under the [MIT License](LICENSE), except the files under `src/Hacks/EPL/` (`CompactLists.cpp`, `LayoutModeData.hpp`, `ShowLayout.hpp`, `ShowLayout.cpp`, `StatusHUD.cpp`), which remain licensed under the Eclipse Public License v2.0 ([LICENSES/EPL-2.0.txt](LICENSES/EPL-2.0.txt)). See [THIRD_PARTY.md](THIRD_PARTY.md) for details.