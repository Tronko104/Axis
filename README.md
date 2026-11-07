# Axis — Geometry Dash Mod Menu

**Axis** is a full-featured **Geometry Dash** mod menu built with [Geode SDK](https://geode-sdk.org/) and `gd-imgui-cocos` (Dear ImGui), designed to replicate the exact layout, styling, color palette (`#e83866` header/accent on `#2a2a2a` panels), popups (`◢`), and feature set of **Mega Hack v9** in English (`en-GB`).

---

## Features & 15-Window Layout

| Column | Windows | Highlights |
| :--- | :--- | :--- |
| **1** | **Axis** + **Screenshot** | Search + Auto-Select, Auto-Update, `Language: en-GB`, Theme customiser, Rulesets, Alt/Icon Hotkeys, `Interface Scale 1.2x`, `Animations 250ms`, Sort Interface, Screenshot (`Mode: Save & copy`) |
| **2** | **Bypass** + **Speedhack** | Anti-Kick, Challenge Level, Keymaster, Main Levels, Music Customiser, Slider Limit, Text Length, Treasure Room, Unlock Icons, Unlock Shops, Unlock Vaults, `Speed 0.5x` + `Speedhack Audio` |
| **3** | **Creator** | Copy Hack, Custom Object Bypass/Limit, Default Song Bypass, Editor Extension, Free Scroll, Hide Grid/Preview Line/Trigger Lines/UI, Level Edit, No C Mark, Scale Snap, Slider Limit, Smooth Trail, Toolbox Button, Trigger Orb Scale, Verify Hack |
| **4** | **Cosmetic** | 32 visual modifiers including Coins Practice, Force Don't Enter/Fade, Hide Endscreen, Inversed Trail, No Background Flash/Camera Move/Camera Shake/Death Effect/Dash Fire/Ghost Trail/Glow/Lightning/Mirror Portal/New Best/Orb Pulse/Orb Ring/Particles/Player Rotation/Portal Lightning/Pulse/Respawn Blink/Robot Fire/Shaders/Spider Dash/Trail, Opaque Checkpoints, Practice Music, Solid Trail, Solid Wave Trail, Trail Cutting, `Wave Trail Size 1.0x` |
| **5** | **Level** | 33 gameplay & practice utilities including 0% Practice Complete, All Modes Platformer, Auto Clicker, Auto Kill, Auto Pickup Coins, Confirm Exit/Practice/Restart, Force Ice/Platformer, Frame Stepper, Freeze Player, Hitbox Multiplier, Instant Complete, Instant Triggers, Jump Hack, Noclip, Noclip Limits, No Collision, Pause During Complete, Practice Bug Fix, Random Seed, Replay Last Checkpoint, `Respawn Time 1.0s`, Shipcopter, Show Hitboxes / on Death / Trail, Show Layout, Show Trajectory, Show Triggers, Smart StartPos, StartPos Switcher |
| **6** | **Status** | `Opacity 0.80`, `Scale 0.50`, Font picker, and 19 customizable on-screen HUD labels with 6 anchor positions |
| **7** | **Universal** | 21 global enhancements including Allow Low Volume, Always Show Coins, Auto Deafen, Auto Safe Mode, Custom Background (with inline color picker), Discord Rich Presence, Fast Alt-Tab, Fast Chest Open, Force Visibility, Free Window Resize, High FPS Rotation Fix, Immortal Icons, Lock Cursor, Mute Background Audio, No Shade Effect, No Transition, `Pitch Shifter 1.00x`, Safe Mode, Short Numbers, TransparentBG, Transparent Lists |
| **8** | **Cheat Safety** + **Interface** | `Ruleset: Axis`, Auto Safe Mode, Safe Mode, Safe Mode Popup; Hide Attempt, Hide Pause Button, Hide Pause Menu, Hide Playtest Text, Hide Practice Buttons, Menu Gameplay |
| **9** | **Display** + **Keybinds** | `240 FPS` + `Unlock FPS`, `360 Hz` TPS Bypass, Vertical Sync, No Lag Spike, `Fullscreen` + `Fullscreen Mode`, `Resolution: 1920x1080`; Choose Keybind, Choose Hack to Set, View Keybinds, Remove Keybinds, `Disable in Editor` |
| **10** | **Utility** + **Replay** | P1/P2 Click/Left/Right keybinds, Uncomplete Level, Restart Level, Practice Mode, Settings, Resources/AppData, Toggle DevTools, Crash Game; Record/Play macro engine, Filename dropdown, `Auto-save` / Save, Clear & New / Delete, Gameplay Options, Convert (`.json`, `.gdr`), Open Folder |

---

## Project Structure

```text
Axis/
├── CMakeLists.txt
├── mod.json
├── about.md
├── logo.png
├── resources/
│   ├── fonts/Poppins.ttf
│   └── langs/en-GB.json
└── src/
    ├── main.cpp
    ├── Core/
    │   ├── Config.hpp / Config.cpp
    │   ├── KeybindManager.hpp / KeybindManager.cpp
    │   └── Localisation.hpp / Localisation.cpp
    ├── UI/
    │   ├── Theme.hpp / Theme.cpp
    │   └── Menu.hpp / Menu.cpp
    └── Hacks/
        ├── Hacks.hpp
        ├── BypassAndUniversal.cpp
        ├── CreatorAndCosmetic.cpp
        ├── LevelAndReplay.cpp
        └── StatusHUD.cpp
```

---

## Building

### With Geode CLI (Local)
```bash
geode build
```

### With GitHub Actions
Pushing to `main` automatically builds `.geode` packages via `.github/workflows/build.yml` (`geode-sdk/build-geode-mod@main`).
