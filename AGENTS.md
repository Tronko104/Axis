# AGENTS.md — Axis (`Tronko104/Axis`)

This file is the persistent source of truth for AI coding agents working on **Axis** across different chats, tools, and sessions.

## 1. Keeping Context Up to Date
- Whenever the user states an important workflow rule, architectural decision, UI/UX preference, planned feature specification, or persistent technical constraint, **update `AGENTS.md`** (with user confirmation or when requested) so future sessions never lose context.
- Keep entries accurate, concise, and aligned with `origin/main`.

---

## 2. Project Overview & Targets
- **Mod Name / ID**: **Axis** (`"id": "axis"`, `"version": "v1.1.0"`)
- **Description**: Comprehensive Mega Hack / Eclipse style mod menu for **Geometry Dash `2.2091`**
- **SDK**: **Geode SDK `v6.0.0-beta.3`** (Geode CLI `>= 4.0.0`, C++20)
- **Target Platforms**:
  - **Windows 64-bit** (`windows` → `axis.dll`)
  - **Android ARM64** (`android64` → `axis.android64.so`)
  - **Android ARMv7** (`android32` → `axis.android32.so`)
- **Distribution Package**: `bin/axis.geode` (must bundle all 3 updated binaries + resources).

---

## 3. Core Working Rules (Non-Negotiable)
1. **Strict Branch-per-Chat Workflow**:
   - `main` is the stable unified branch managed exclusively by the **Generale** chat.
   - All other chats (in both **Antigravity** and **Freebuff**) **MUST work ONLY on their own dedicated branch** and **MUST NEVER commit or push directly to `main`**:
     - `Windows` chat → branch **`windows`**
     - `Android` chat → branch **`android`**
     - `Auto Frame Window Counter` chat → branch **`auto-frame-window-counter`**
   - On startup, each chat should check out / pull its own branch (`git checkout <branch> && git pull origin <branch>`) and only push to that branch.
   - **Push after every finished step**: as soon as a change or task step is completed and verified, commit and push it to the chat's own branch (never `main`), so work is not lost if the session, VM or environment dies.
   - Branches are merged into `main` **only** via the **Generale** chat when the user explicitly asks to unify them.
2. **Unified Codebase (Windows + Android)**:
   - Axis is **one unified mod** across Windows and Android, not two separate menus with different hack logic.
   - All gameplay, cosmetic, bypass, creator, replay, and HUD logic lives in `src/Hacks/` and must share the same solid implementation across both platforms.
   - **CRITICAL**: Even when working inside the `windows` or `android` branch, if a shared hack (e.g., `Noclip`, `Hitboxes`, `Trajectory`, `Show Layout`, `Replay`, etc.) stops working or needs a fix that applies to both platforms, you **MUST** fix it for **both Windows and Android** — never leave the other platform broken!
   - Never leave Windows with worse or divergent hack implementations compared to Android.
   - Only exclude features on Android if they are strictly platform-specific and unsupported there (e.g., FPS Bypass, Borderless/Exclusive Fullscreen, Resolution selector).
3. **Keep Both UIs & Config in Sync**:
   - Whenever adding, fixing, or improving a hack or setting, update **all relevant layers**:
     - `src/Hacks/` (shared implementation)
     - `src/UI/Menu.cpp` & `src/UI/Theme.cpp` (Desktop Dear ImGui menu via `gd-imgui-cocos`)
     - `src/UI/MobileUI.cpp` (Android native Cocos2d menu + draggable floating button)
     - `src/Core/Config.cpp` & `src/Core/Config.hpp` (persistent config + `FastConfig` cache)
4. **Public Text & Localisation**:
   - Keep all public documentation (`README.md`, `about.md`, `mod.json`), GitHub release notes, and in-game strings (`resources/langs/en-GB.json`) in clear, natural English.

---

## 4. UI & UX Expectations
- **Desktop (`Menu.cpp` / `Theme.cpp`)**:
  - `Tab` keybind must debounce micro double-presses so the menu opens cleanly instead of opening and immediately closing.
  - Closing the menu with `Tab` should clear previous search text so reopening shows a clean menu.
  - Search results must preserve active/selected hack highlight colours (never turn all active hacks plain white).
  - Avoid empty dark/black walls in tabs such as `Favorites`.
- **Android (`MobileUI.cpp`)**:
  - Native Cocos2d UI opened from the draggable floating Axis button.
  - Keep all `ScrollLayer` instances anchored at `{0.0f, 0.0f}` (see Geode v6 notes below) so content stays inside its container and clips properly.

---

## 5. Geode v6 & GD `2.2091` Technical Constraints
- **Removed `gd::` containers**: `gd::string` and `gd::vector` were removed in Geode v6 — always use `std::string` and `std::vector`.
- **Filesystem (`asp::fs::Path`)**: `Mod::get()->getSaveDir()` and `Mod::get()->getResourcesDir()` return `asp::fs::Path` in Geode v6. Convert via `.native()` for `std::filesystem::path` or `.string()` for `PathView` APIs (e.g. `geode::utils::file::openFolder`).
- **`geode::ScrollLayer` Anchor Point**: Defaults to `{0.5f, 0.5f}` in Geode v6 (was `{0.0f, 0.0f}` in v5). Always call `scroll->setAnchorPoint({0.0f, 0.0f})` when positioning with bottom-left coordinates.
- **`PlayLayer` & `GJBaseGameLayer` (`2.2091`)**:
  - `PlayLayer::init` signature is `bool init(GJGameLevel* level, bool dontCreateObjects)` (the `useReplay` argument was removed).
  - Use `pl->removeAllCheckpoints()`, `pl->getLastCheckpoint()`, and `pl->setActiveStartPosObject(sp)` (`m_currentCheckpoint`, `setStartPosObject`, and `m_allowedButtons` were removed/renamed).
- **Windows `2.2091` Bindings Gap**: `EditorOptionsLayer` (`onButtonRows` / `onButtonsPerRow`) bindings are not yet present on Windows in Geode `v6.0.0-beta.3` and are guarded with `#ifndef GEODE_IS_WINDOWS` in `src/Hacks/CreatorAndCosmetic.cpp`.
- **Geode CMake Binary Path**: `geode-sdk/geode` links against `bin/<PROJECT_VERSION>/` (`bin/6.0.0/` for `v6.0.0-beta.3`).

---

## 6. Repository Structure
```text
Axis/
├── AGENTS.md                 # Persistent agent instructions & context (this file)
├── CMakeLists.txt
├── mod.json
├── about.md
├── README.md
├── logo.png
├── bin/
│   └── axis.geode            # Combined Win64 + Android64 + Android32 package
├── resources/
│   ├── fonts/Poppins.ttf
│   ├── icons/
│   └── langs/en-GB.json
└── src/
    ├── main.cpp              # Entry point, keybinds (open-menu-keybind -> Tab), init
    ├── Core/                 # Config, KeybindManager, Localisation
    ├── Hacks/                # Hacks.hpp, BypassAndUniversal, CreatorAndCosmetic,
    │                         # LevelAndReplay, LayoutModeData.hpp, StatusHUD
    └── UI/                   # Menu (Desktop), MobileUI (Android), Theme
```

---

## 7. Build & Packaging Workflow
1. **Build all 3 targets in Release mode**:
   ```bash
   geode build -p windows -- -DCMAKE_BUILD_TYPE=Release
   geode build -p android64 -- -DCMAKE_BUILD_TYPE=Release
   geode build -p android32 -- -DCMAKE_BUILD_TYPE=Release
   ```
2. **Merge into `bin/axis.geode`**:
   - If updating an existing `bin/axis.geode`, delete old binaries first (`zip -d bin/axis.geode ...`) to avoid duplicate entry errors in `geode package merge`.
   - Run `geode package merge` so `bin/axis.geode` contains `axis.dll`, `axis.android64.so`, and `axis.android32.so`.
   - Always verify archive integrity with `unzip -t bin/axis.geode` and inspect contents with `unzip -l bin/axis.geode`.
3. **Clean Workspace**: Never commit `build/`, `build-win/`, `build-android64/`, or `build-android32/` directories.
4. **Where builds run**: compile on a machine with a persistent filesystem and enough space - the user's PC (toolchain in `~/.local/share/axis-toolchain`) or **Antigravity**, which has enough space. The ephemeral Freebuff cloud workspace is **code-only**: no toolchain installs and no build directories, because its VM and `/tmp` disappear with the session, so from there just edit, review and push code (e.g. from a phone while the PC is off). Toolchain reference (Android NDK r29 `29.0.14206865`, portable CMake 3.31.5, Geode CLI 4.0.2, Geode SDK `v6.0.0-beta.3` with prebuilt `bin/6.0.0/`); builds run without a GD profile via raw CMake:
   ```bash
   source ~/.local/share/axis-toolchain/env.sh
   cmake -S . -B build-android64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake \
     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=23 -DANDROID_STL=c++_shared \
     -DGEODE_CLI=$AXIS_TOOLCHAIN/cli/geode -DGEODE_DONT_INSTALL_MODS=1
   cmake --build build-android64 -j4
   ```
   For `android32` use `-DANDROID_ABI=armeabi-v7a`. The SDK requires Geode CLI `>= 4.0.1`, so `-DGEODE_CLI` must point at the toolchain CLI (otherwise CMake picks the older `~/.local/bin/geode` 4.0.0 and fails).

---

## 8. Frame Counter Architecture & Pending Tasks
- **Auto Frame Window Counter (`FrameCounter.hpp` / `FrameCounter.cpp`, `resources/sfx/*.wav`)** *(implemented on `main`)*:
  - Dedicated UI on Desktop (`Menu.cpp`) and Android (`MobileUI.cpp`) — **not** a regular hack toggle mixed into `Level`/`Replay`.
  - Live HUD ("Axis Counter") showing the 9-tier colour-coded buckets, `+1` pop animations, `Raw Precision` + `With Nerves`, world-space persistent rings on `PlayerObject`, and procedural glockenspiel/chime SFX (`resources/sfx/{1f,2f,3f,4f,5-6f,7-8f,9-12f}.wav`) with polyphonic anti-clipping playback and master SFX volume control.
- **GitHub Release (`v1.1.0`)**: Publish a GitHub Release with `bin/axis.geode` attached once `uploads.github.com` upload credentials are available.
