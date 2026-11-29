# Axis — Geometry Dash Mod Menu

**Axis** is a comprehensive gameplay, creator, cosmetic, and replay mod menu for **Geometry Dash 2.2091**, built with the [Geode SDK](https://geode-sdk.org/) for **Windows (64-bit)** and **Android (ARM64 & ARMv7)**.

- **Desktop (Windows)**: Modern Dear ImGui dashboard interface (`gd-imgui-cocos`) with pill switches, gradient sliders, global search, and **Axis Cyan** theme, toggled with `Tab` (customisable in Geode settings).
- **Mobile (Android)**: Native Cocos2d mobile interface opened via a draggable floating **Axis** button.

---

## Key Features

- **Macro Bot & Replay**: Record, play back, and auto-save macros with **Continue** mode, **Click Between Frames (CBF)** / **CBS** support, **Detect Macros** universal multi-bot importer (`.cml` v1-v7, `.gdr`, `.gdr2`, `.slc`, `.pf`, `.mhr`, `.echo`, `.ybot`, `.txt`), and `.json` / `.gdr` format conversion.
- **Status HUD**: 19 live on-screen status labels (`FPS Counter`, `CPS Counter`, `Best Run`, `Noclip Accuracy`, `Noclip Deaths`, `Attempts`, `Percentage`, `Level Time`, `Replay State`, and more) with customisable opacity, scale, fonts, and draggable/anchored positioning.
- **Level & Gameplay**: Noclip, Noclip Limits, Show Hitboxes (with On-Death & persistent Hitbox Trail), **StartPos Switcher**, **All Modes Platformer**, **Show Layout**, Force Platformer, Frame Stepper, Auto Clicker, Shipcopter, Smart StartPos, and Instant Complete.
- **Speedhack & Display**: Smooth Speedhack with **Gameplay Only** mode and audio pitch sync, FPS Unlocker, TPS Bypass, Vertical Sync, No Lag Spike, and Borderless/Exclusive Fullscreen & resolution controls.
- **Cheat Safety**: Safe Mode, Auto Safe Mode, Safe Mode Popup, and Ruleset presets (`Axis`, `Demon List`, `Leaderboards`, `None`).
- **Cosmetic, Bypass & Creator**: 30+ cosmetic toggles (No Particles, Solid Wave Trail, No Glow, Practice Music, etc.), Icon/Vault/Shop/Main Level/Music/Slider bypasses, and Creator tools (Copy Hack, Verify Hack, Editor Extension, Free Scroll, Hide Grid/UI, Level Edit).
- **Keybinds & Customisation**: Built-in keybind manager, global search bar, theme colour customiser, and interface scaling.

---

## Installation

1. Install [Geode](https://geode-sdk.org/) for **Geometry Dash 2.2091** (Windows or Android).
2. Download `axis.geode` from the [Releases](https://github.com/Tronko104/Axis/releases) page (or grab `bin/axis.geode` from this repository).
3. Install the `.geode` file:
   - **Windows**: Place `axis.geode` in `<Geometry Dash>/geode/mods/` or open it directly with Geode.
   - **Android**: Open Geode Launcher → **Mods** → **Install from File** and select `axis.geode`.
4. Launch Geometry Dash and press `Tab` (Windows) or tap the floating **Axis** button (Android).

---

## Categories Overview

| Category | Highlights |
| :--- | :--- |
| **Axis** | Search, Auto-Select, Language (`en-GB`), Theme Customiser (`Axis Cyan` default), Rulesets, Alt/Icon Hotkeys, Interface Scale, Animations |
| **Screenshot** | Instant viewport capture (`Save & copy`, `Copy to clipboard`, `Save to file`) |
| **Bypass** | Anti-Kick, Challenge Level, Keymaster, Main Levels, Music Customiser, Slider Limit, Text Length, Treasure Room, Unlock Icons/Shops/Vaults |
| **Speedhack** | Speed multiplier, **Gameplay Only** mode, Speedhack Audio pitch sync |
| **Creator** | Copy Hack, Custom Object Bypass/Limit, Default Song Bypass, Editor Extension, Free Scroll, Hide Grid/Preview/Trigger Lines/UI, Level Edit, No C Mark, Scale Snap, Verify Hack |
| **Cosmetic** | Coins Practice, Force Don't Enter/Fade, Hide Endscreen, No Camera Move/Shake, No Death Effect, No Glow, No Particles, No Pulse, No Shaders, Practice Music, Solid Wave Trail, Wave Trail Size |
| **Level** | 0% Practice Complete, All Modes Platformer, Auto Clicker, Auto Kill, Auto Pickup Coins, Force Ice/Platformer, Frame Stepper, Hitbox Multiplier, Instant Complete, Noclip, Show Hitboxes / on Death / Trail, Show Layout, Show Trajectory, Show Triggers, Smart StartPos, StartPos Switcher |
| **Status** | Opacity, Scale, Font picker, and 19 live draggable/anchored HUD labels |
| **Universal** | Allow Low Volume, Always Show Coins, Auto Deafen, Custom Background, Discord Rich Presence, Fast Alt-Tab, High FPS Rotation Fix, Pitch Shifter, TransparentBG/Lists |
| **Cheat Safety** | Rulesets (`Axis`, `Demon List`, `Leaderboards`, `None`), Auto Safe Mode, Safe Mode, Safe Mode Popup |
| **Interface** | Hide Attempt, Hide Pause Button, Hide Playtest Text, Hide Practice Buttons, Menu Gameplay |
| **Display** | Unlock FPS, TPS Bypass, Vertical Sync, No Lag Spike, Fullscreen Mode, Resolution selector |
| **Keybinds** | Choose Keybind, Choose Hack to Set, View/Remove Keybinds, Disable in Editor |
| **Utility** | P1/P2 Click/Left/Right custom bindings, Uncomplete/Restart Level, Practice Mode, Resources/AppData folders, DevTools |
| **Replay** | Macro Bot (Record/Play, Continue, CBF/CBS, **Detect Macros** multi-bot importer), Filename selector, Auto-save/Save, Gameplay Options, Convert (`.json`, `.gdr`) |

---

## Project Structure

```text
Axis/
├── AGENTS.md                 # Persistent context & development rules
├── CMakeLists.txt
├── mod.json
├── about.md
├── logo.png
├── LICENSE
├── bin/
│   └── axis.geode          # Prebuilt multi-platform package (Win64, Android64, Android32)
├── resources/
│   ├── fonts/Poppins.ttf
│   ├── icons/
│   └── langs/en-GB.json
└── src/
    ├── main.cpp
    ├── Core/
    │   ├── Config.hpp / Config.cpp
    │   ├── KeybindManager.hpp / KeybindManager.cpp
    │   └── Localisation.hpp / Localisation.cpp
    ├── UI/
    │   ├── DashboardUI.hpp
    │   ├── Menu.hpp / Menu.cpp / MenuCards.cpp / MenuChrome.cpp / MenuFrame.cpp / MenuSections.cpp
    │   ├── PanelsAxisAndCreator.cpp / PanelsCosmetic.cpp / PanelsLevel.cpp / PanelsMisc.cpp / PanelsStatusAndReplay.cpp
    │   ├── MobileUI.hpp / MobileUI.cpp
    │   └── Theme.hpp / Theme.cpp
    └── Hacks/
        ├── Hacks.hpp
        ├── BypassAndUniversal.cpp
        ├── CreatorAndCosmetic.cpp
        ├── LevelAndReplay.cpp
        ├── LayoutModeData.hpp
        └── StatusHUD.cpp
```

---

## Building

Requires **Geode SDK `v6.0.0-beta.3`** and **Geode CLI `>= 4.0.0`** (C++20).

### Local (Geode CLI)
```bash
geode build -p windows -- -DCMAKE_BUILD_TYPE=Release
geode build -p android64 -- -DCMAKE_BUILD_TYPE=Release
geode build -p android32 -- -DCMAKE_BUILD_TYPE=Release
```

### GitHub Actions
Pushing to `main` triggers `.github/workflows/build.yml` (`geode-sdk/build-geode-mod@main`) to build `.geode` packages.
