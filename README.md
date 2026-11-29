# Axis — Geometry Dash Mod Menu

**Axis** is a multi-platform mod menu for **Geometry Dash 2.2091**, built with the [Geode SDK](https://geode-sdk.org/). It combines gameplay, creator, cosmetic, display, utility and macro/replay tools in one mod.

[Features](#features) · [Installation](#installation) · [Building](#building-from-source) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md)

## Compatibility

| Target | Architecture | Status |
| --- | --- | --- |
| Windows | 64-bit | Release target |
| Android | ARM64 | Release target |
| Android | ARMv7 | Release target |

- Geometry Dash: **2.2091**
- Geode SDK: **6.0.0-beta.3**
- Geode CLI: **4.0.0 or newer**
- Language standard: **C++20**

The repository contains a GitHub Actions workflow with additional build-matrix entries. A workflow entry or platform identifier in `mod.json` is not, by itself, a guarantee that a downloadable release or runtime-tested build exists for that platform. The release targets above are the platforms currently documented for the distributed package. Compatibility may change as Geometry Dash or Geode changes.

## Features

- **Macro and replay tools:** record and play back macros, Continue mode, CBF/CBS support, automatic saving, macro detection/import and format conversion.
- **Macro import formats:** `.cml` (v1–v7), `.gdr`, `.gdr2`, `.slc`, `.pf`, `.mhr`, `.echo`, `.ybot` and `.txt`.
- **Gameplay and level tools:** Noclip and limits, hitbox display/trail, StartPos Switcher, platformer options, layout/trajectory display, Frame Stepper, Auto Clicker and other level utilities.
- **Status HUD:** live labels including FPS, CPS, best run, attempts, percentage, level time and replay state, with configurable appearance and positioning.
- **Speed and display:** Speedhack with Gameplay Only mode, audio pitch synchronisation, FPS/TPS options, VSync and fullscreen/resolution controls where supported.
- **Creator tools:** editor extensions, Copy Hack, Verify Hack, object/level editing utilities and related bypasses.
- **Cosmetic and interface options:** particle, glow, trail, camera and other visual settings; configurable themes, scaling, search and keybinds.
- **Safety options:** Safe Mode, Auto Safe Mode and selectable rulesets.

Feature availability can differ by platform and game state. Some options intentionally do not apply on every device.

## User interface

- **Windows:** press `Tab` to toggle the Axis desktop interface. The keybind can be changed in Geode settings.
- **Android:** tap the draggable floating Axis button to open the native mobile interface.

## Installation

1. Install [Geometry Dash 2.2091](https://store.steampowered.com/app/322170/Geometry_Dash/) and a compatible [Geode](https://geode-sdk.org/) installation.
2. Download the latest `axis.geode` package from [GitHub Releases](https://github.com/Tronko104/Axis/releases).
3. Install the package through Geode. On Android, use Geode Launcher → **Mods** → **Install from File**. On Windows, open the package with Geode or place it in the Geode mods directory.
4. Launch the game and open Axis using the platform-specific control above.

Only install builds from this repository's Releases page or another source you explicitly trust. Back up your game/mod data before testing development builds.

## Building from source

### Requirements

- A working Geode SDK environment matching the version above
- Geode CLI 4.0.0 or newer
- CMake 3.21 or newer
- A C++20-capable toolchain supported by Geode for the selected target

### Build commands

Run these from the repository root in an environment where Geode CLI and the required platform toolchains are configured:

```bash
geode build -p windows -- -DCMAKE_BUILD_TYPE=Release
geode build -p android64 -- -DCMAKE_BUILD_TYPE=Release
geode build -p android32 -- -DCMAKE_BUILD_TYPE=Release
```

The GitHub Actions workflow is defined in `.github/workflows/build.yml`. It builds a matrix of targets and packages the resulting artifacts. Check the [Actions page](https://github.com/Tronko104/Axis/actions) for the actual status of each run; a configured workflow is not proof that a build completed successfully.

## Project layout

```text
.
├── .github/workflows/   # CI configuration
├── bin/                 # Distributed Geode package
├── resources/           # Fonts, icons and translations
├── src/
│   ├── Core/             # Configuration, keybinds and localisation
│   ├── Hacks/            # Gameplay, replay, creator and HUD logic
│   └── UI/               # Desktop and mobile interfaces
├── CMakeLists.txt
├── mod.json
├── about.md
└── LICENSE
```

## Contributing

Bug reports, reproducible test cases and pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request. Please include the Geometry Dash version, Geode version, platform/architecture, steps to reproduce and relevant logs when reporting a bug.

## Security

Do not publish exploit details, private user data, credentials or vulnerability proof-of-concept code in public issues. See [SECURITY.md](SECURITY.md) for responsible disclosure guidance.

## License

Axis is distributed under the [MIT License](LICENSE). Third-party components and assets may have their own licenses; see their accompanying notices, including `resources/icons/LICENSE-lucide.txt`.

## Disclaimer

Axis is an unofficial community mod and is not affiliated with, endorsed by or sponsored by RobTop Games or the Geode project. Use mods at your own risk. Online services, leaderboards and game rules may treat mod usage differently; users are responsible for understanding and following the rules that apply to them.