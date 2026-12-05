# AGENTS.md — Axis (`Tronko104/Axis`)

This file is the persistent source of truth for AI coding agents working on **Axis** across different chats, tools, and sessions.

## 1. Keeping Context Up to Date
- Whenever the user states an important workflow rule, architectural decision, UI/UX preference, planned feature specification, or persistent technical constraint, **update `AGENTS.md`** (with user confirmation or when requested) so future sessions never lose context.
- Keep entries accurate, concise, and aligned with `origin/main`.

---

## 2. Project Overview & Targets
- **Mod Name / ID**: **Axis** (`"id": "axis"`, `"version": "v1.3.0"`)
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
     - `Auto Frame Window Counter` chat → branch **`auto-frame-window-counter`** *(retired / feature removed from `main` in `v1.2.0`; only use if explicitly revived)*
   - On startup (and before starting new work), each chat **MUST** sync with remote (`git fetch origin && git checkout <branch> && git pull origin <branch>`) and only push to that branch.
   - **Unification via Pull Request (`main`)**: Branches are unified into `main` **only** via the **Generale** chat when the user explicitly asks to merge them. When unifying the chat branches, **Generale** merges them into an integration branch (e.g. `merge/unify-...`) and opens a **Pull Request into `main`** for the user to review/accept and for **CodeRabbit** to review (instead of pushing unified code directly to `main`).
   - **Post-Merge Realignment**: Once the user merges the unification PR into `main`, **Generale** realigns `windows`, `android`, and `auto-frame-window-counter` to the updated `main`. If an agent sees new commits or updated code from other platforms/features on its branch after pulling, that is expected — do **not** revert or overwrite them.
2. **Unified Codebase (Windows + Android)**:
   - Axis is **one unified mod** across Windows and Android, not two separate menus with different hack logic.
   - All gameplay, cosmetic, bypass, creator, replay, and HUD logic lives in `src/Hacks/` and must share the same solid implementation across both platforms.
   - **CRITICAL**: Even when working inside the `windows` or `android` branch, if a shared hack (e.g., `Noclip`, `Hitboxes`, `Trajectory`, `Show Layout`, `Replay`, etc.) stops working or needs a fix that applies to both platforms, you **MUST** fix it for **both Windows and Android** — never leave the other platform broken!
   - Never leave Windows with worse or divergent hack implementations compared to Android.
   - Only exclude features on Android if they are strictly platform-specific and unsupported there (e.g., FPS Bypass, Borderless/Exclusive Fullscreen, Resolution selector).
3. **Keep Both UIs & Config in Sync**:
   - Whenever adding, fixing, or improving a hack or setting, update **all relevant layers**:
     - `src/Hacks/` (shared implementation)
     - `src/UI/` (`DashboardUI.hpp`, `Menu*.cpp`, `Panels*.cpp`, `Theme.cpp` for Desktop Dear ImGui dashboard via `gd-imgui-cocos`)
     - `src/UI/MobileUI.cpp` (Android native Cocos2d menu + draggable floating button)
     - `src/Core/Config.cpp` & `src/Core/Config.hpp` (persistent config + `FastConfig` cache)
4. **Public Text & Localisation**:
   - Keep all public documentation (`README.md`, `about.md`, `mod.json`), GitHub release notes, and in-game strings (`resources/langs/en-GB.json`) in clear, natural English.

---

## 4. UI & UX Expectations
- **Design language — "Aurora" (shared)**: one ink-black + cyan/violet identity across both shells. Tokens live in `src/UI/DashboardUI.hpp` (`bgCol`, `sidebarCol`, `cardCol`, `surfaceHighCol`, `borderCol`, `accentCol`, `accentAltCol`, `gradientFill`, `accentHalo`); Android mirrors the same values as the `kStage`/`kPanel`/`kRail`/`kCard`/`kBorder`/`kText`/`kDim` constants in `src/UI/MobileShell.cpp`. Change the palette in the tokens, never per-widget.
- **Desktop shell layout**: 236px grouped rail (`WORKSPACE` / `LOOK & FEEL` / `SYSTEM`) with a gliding active indicator, gradient brand badge, a **Commands** launcher and the live status pill in the footer; 56px command bar with breadcrumb (`Axis / <Section>`), inline filter, recent-changes (undo) button, theme, profiles and close; 34px footer with status, FPS/TPS/speed and shortcut hints.
- **Command palette (`Ctrl+K`, `src/UI/CommandPalette.{hpp,cpp}`)**: keyboard-first launcher that fuzzy-searches **every stored boolean key** (enumerated at runtime through `Config::boolKeys()`, so new toggles appear without a registry), jumps to any section, lists recent changes (click a row to revert it) and pinned favourites. It draws its own text input from `io.InputQueueCharacters`, so the shell's ImGui focus is never stolen; while it is open the shell must ignore Tab/Escape (see `MenuFrame.cpp`).
- **Undo / change journal**: `Config` records every real bool flip outside `home.*` (`ChangeRecord`, capped at 24). `Ctrl+Z` reverts the last change, the command bar's undo button shows the history popover, and `Config::revertChange(index)` reverts a single entry. Never call `setBool` during journal replay outside `m_undoing` (it would re-journal itself).
- **Desktop (`Menu*.cpp` / `Panels*.cpp` / `DashboardUI.hpp` / `Theme.cpp`)**:
  - `Tab` keybind must debounce micro double-presses so the menu opens cleanly instead of opening and immediately closing.
  - Closing the menu with `Tab` should clear previous search text so reopening shows a clean menu.
  - Search results must preserve active/selected hack highlight colours (never turn all active hacks plain white).
  - Avoid empty dark/black walls in tabs such as `Favorites`.
- **Android shell (`src/UI/MobileShell.cpp`) — prototype port**:
  - The layout is authored in **design units `840 x 430`** (the same numbers as the `docs/ui/axis-mobile-prototype.html` CSS: window inset `16 / 10` → `808 x 410` panel, rail `72`, top bar `46`, telemetry strip `28`, row `44`, switch `44 x 25`, radius `12`, card padding `13 / 12`, content padding `12 / 14 / 18`, gap `11`). Nothing is positioned in screen points.
  - At runtime the whole shell is scaled by `min(winWidth / 840, winHeight / 430)` (clamped `0.30 .. 4.0`) read from `CCDirector::sharedDirector()->getWinSize()`, recomputed every frame, so the same layout stays proportional on any density or aspect ratio. `MobileShell` is a `geode::Popup` opened at the window size (own scrim + tap-outside zones) and there is exactly **one** scaled stage node (`m_stageRoot`) holding the whole layout: scale that node, never the individual widgets, and hit-test through `convertToNodeSpace()` so touches follow the drawn transform.
  - Typography uses the generated bitmap atlases `resources/fonts/Inter-{Regular,Medium,SemiBold,Bold}.fnt` and `JetBrainsMono-{Medium,Bold}.fnt` (48 px faces, page PNG next to the `.fnt`, absolute paths resolved from `Mod::get()->getResourcesDir()` with a fallback to `bigFont.fnt` / `chatFont.fnt` if an atlas is missing). Sizes in code are design pixels divided by the atlas size.
  - Surfaces are drawn with `CCDrawNode` rounded polygons (`roundBox`), because a `CCDrawNode` **bakes its vertex colours**: never tint one with `setColor`/`setOpacity` after creation — recreate it or use `setVisible`.
  - Design tokens come from the config, not from literals: accent (`home.theme.*`), panel opacity `home.theme.panel_opacity` (clamped `0.72 .. 1.0`), corner radius `home.theme.corner_radius` (`4 .. 20` px), animation speed `home.anim_speed` (`100 .. 1200` ms) and touch-widget opacity `home.widgets.opacity` (`0.30 .. 1.0`).
  - Structure: 9-section rail (Home, Gameplay, Speedhack, Bot & Macros, Cosmetic, Creator, Bypass, Interface, Touch & Controls) with an active pill + indicator, top bar (title, subtitle, search pill, close), a scrolling column of cards with tracked uppercase captions and pill badges, collapsible drawers per row (open state lives in `m_openDrawers`, the page rebuilds and keeps the scroll offset), and a bottom telemetry strip (state dot, FPS/CPS, active count).
  - On-screen touch widgets live in `src/UI/MobileUI.cpp` and are attached once per `UILayer::init`: `AxisMobileFrameStepperUI` (+1f button, `level.frame_stepper.floating_btn`, hold-to-advance with `level.frame_stepper.hold_advance`) and `AxisMobileBotPillUI` (play/stop pill, `replay.floating_pill`). Their visibility is driven only by their own config keys plus the game state; the floating overlay button additionally hides while the shell is open (`AxisOverlayButton::hasActivePopup()`). The FAB itself also reads `home.floating_button.{size,snap_to_edge,idle_opacity}`. Because the shell is a modal `geode::Popup`, these widgets stay beneath it and are never tappable through it.
  - Overlays (search / theme / profiles / active modules) are dimmed sheets inside the same design space; the floating button stays hidden while the shell is open (`AxisOverlayButton::hasActivePopup()`, plus the hard `MobileUI::setFloatingButtonHidden()` override the shell applies on open/close, so the ball never sits on top of the panel).
  - The **Active Modules** sheet is built from `Config::getActiveCheatKeys()` — the same set behind the rail badge and the telemetry strip — and only borrows the prettier label from `catalog()`, so the list can never lag behind the toggles; `Disable All` re-opens the sheet on the next frame instead of leaving stale rows. The telemetry strip is read-only: the prototype opens that sheet from the rail status badge alone.
  - Layout numbers are measured, not eyeballed: `tests/layout_reference.json` records the rects read with `getBoundingClientRect()` from `docs/ui/axis-mobile-prototype.html` in Chromium (`#phoneStage` 840 x 430, Inter loaded) together with the selectors and the derivation of each value. The sheet is 295 x 410 at (10, 10), head 46, close 28 x 28 centred 29 from the right edge, body from 47 to the bottom, rows 42 tall with a 10 gap, label inset 11, switch 44 x 25 inset 11 from the right, action button 36 tall 13 above the bottom; the rail is 72 wide with a 58 x 36 status badge at (7, 9) and 11 units of clearance below the last section; the telemetry strip is 28 tall and lays out with a 12 lead, a 6px dot and a 12 gap between the real text widths. Change one of those constants and `tests/layout_reference_test.py` fails: the model dumps its values with `--dump` and the CI diffs them against the measured fixture (proven to fail on both a changed value and a removed key). `tests/measure_prototype.mjs` re-runs the same measurement with Playwright.
  - Shell decisions live in `src/UI/MobileShellModel.hpp` (standard library only): the active-status summary shared by the rail badge and the telemetry strip, the Active Modules row resolution, the sheet geometry and the floating-ball visibility predicate. `MobileShell.cpp` / `MobileUI.cpp` call it instead of re-inlining the numbers, because `tests/mobile_shell_model_test.cpp` compiles that header on its own; the wiring (deferred, in-place sheet rebuild; every teardown site handing the ball back) is guarded by `tests/source_contract_test.py`. A rebuild of an already-open sheet must never replay the slide-in.
  - Every row maps to a **real existing config key** or an existing hack entry point; the shell never invents a toggle. Re-check with a grep: every key string used by the shell must occur elsewhere in `src/` as well (currently 102 keys, 0 dead). Keep all `ScrollLayer` instances anchored at `{0.0f, 0.0f}` (see Geode v6 notes below) so content stays inside its container and clips properly.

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
- **Random Seed / Lock Variance (`2.2091`)**: the physics RNG cannot be hooked on Windows because every `GameToolbox` helper that touches it is `win inline` in Geode's `bindings/2.2091/GeometryDash.bro` (`fast_rand`, `fast_rand_0_1`, `fast_rand_minus1_1`, `fast_srand`, `getfast_srand`) — no out-of-line symbol exists. The state is the `uint64_t` at `base + 0x90bf68`, per the binding's own inline implementation (`bindings/2.2091/inline/GameToolbox.cpp`, MSVC LCG `state * 214013 + 2531011`), and Geode compiles `GameToolbox::fast_srand` for Windows mods. Axis therefore seeds that state directly in `applyRandomSeedToAttempt()` (`src/Hacks/LevelAndReplay.cpp`), called after `PlayLayer::init` and after `PlayLayer::resetLevel`; Android keeps the `fast_rand_0_1` hook (`AxisRandomSeedHook`) in the same file. Both platforms are deterministic per seed: locked variance reproduces the same sequence every attempt, unlocked variance folds the attempt counter in.

---

## 6. Repository Structure
```text
Axis/
├── AGENTS.md                 # Persistent agent instructions & context (this file)
├── CMakeLists.txt
├── mod.json
├── about.md
├── README.md
├── THIRD_PARTY.md            # Third-party attributions and licenses
├── LICENSES/
│   └── EPL-2.0.txt           # Eclipse Public License v2.0 text
├── logo.png
├── LICENSE                   # MIT License
├── resources/
│   ├── fonts/Poppins.ttf
│   ├── icons/
│   └── langs/en-GB.json
└── src/
    ├── main.cpp              # Entry point, keybinds (open-menu-keybind -> Tab), init
    ├── Core/                 # Config, KeybindManager, Localisation
    ├── Hacks/                # Hacks.hpp, BypassAndUniversal, CreatorAndCosmetic,
    │   │                     # LevelAndReplay, Hitboxes, Trajectory
    │   └── EPL/              # CompactLists, ShowLayout, StatusHUD (EPL-2.0 derived)
    └── UI/                   # DashboardUI.hpp, Menu*.cpp, Panels*.cpp (Desktop),
                              # MobileShell (Android shell), MobileUI (Android bridges), Theme
```

---

## 7. Build & Packaging Workflow
1. **Build targets in Release mode (Windows, Android64, Android32)**:
   ```bash
   geode build -p windows --config Release
   geode build -p android64 --config Release
   geode build -p android32 --config Release
   ```
2. **Releases & Artifacts**:
   - `bin/` is git-ignored and untracked. Mod binaries (`axis.geode`) are built and distributed via GitHub Actions CI / GitHub Releases artifacts.
3. **Clean Workspace**: Never commit `build/`, `build-win/`, `build-android64/`, or `build-android32/` directories.

---

## 8. Notes & Recent Changes
- **Clean-room Hitboxes & Trajectory**: Reimplemented from scratch using GD / Geode SDK APIs (no third-party proprietary dependencies).
- **EPL-2.0 Isolation**: EclipseMenu-derived components isolated in `src/Hacks/EPL/` with license headers and `LICENSES/EPL-2.0.txt`.
- **macOS Target**: Dropped from CI matrix (Windows and Android supported).
- **Auto Frame Window Counter**: Removed from codebase and assets (`v1.2.0` onward).
- **Hide Pause Menu**: Removed from codebase (`v1.2.0` onward) as it is now native in Geometry Dash `2.2091`.
- **Axis Mobile 1.1 shell (`v1.3.0`)**: Android menu rebuilt as `src/UI/MobileShell.{hpp,cpp}` (nav rail, card grid, slide-over sheets). `MobileUI.cpp` keeps the floating overlay button, macro studio, frame stepper and the rich option-popup bridge (`openHackOptionsPopup`).
- **Desktop dashboard rework (`v1.3.0`)**: Modular dashboard chrome/frames/sections with a Bot tab, per-attempt HUD stats and corrected Testmode label hiding on Windows.
- **Unified release `v1.3.0`**: `windows` and `android` were merged through `merge/unify-android-windows`; the Android shell was kept while porting `AxisOverlayButton` (gesture phases, screen clamping, multi-touch hook) from the Windows branch.
- **UI rewrite — Aurora (desktop shell + mobile retint)**: new token layer and card/rail/command-bar design; new command palette (`Ctrl+K`) and config change journal with `Ctrl+Z` undo. Panels, config keys and hack logic were not touched, so every existing feature keeps its key and its place.
- **Mobile shell ported from the mobile prototype**: design units `840 x 430` with runtime scaling (`geode::Popup` at window size, one scaled stage node), Inter/JetBrains Mono bitmap atlases, Lucide icons at three densities in `resources/icons`, `CCDrawNode` rounded surfaces, collapsible drawers, segmented controls, sliders with bubbles and in-shell toasts. Files touched by that port: `src/UI/MobileShell.cpp` (the shell), `src/UI/MobileUI.cpp` (two on-screen touch widgets plus FAB snap/size/idle opacity), `src/Core/Config.cpp` (ten new defaults — `home.theme.panel_opacity`, `home.theme.corner_radius`, `home.active_profile`, `home.widgets.opacity`, `home.floating_button.{snap_to_edge,size,idle_opacity}`, `level.frame_stepper.{floating_btn,hold_advance}`, `replay.floating_pill` — all consumed, no dead defaults), `mod.json` (font page `.png` moved from `sprites` to `files` so `.fnt` pages resolve), `resources/icons/*` and `docs/ui/*`. `src/Hacks/` and the desktop dashboard were **not** touched.
- **Texture density policy (whole UI surface)**: every texture the UI draws ships at the density it is drawn at, and every call site asks for it through `axis::ui::densityVariant()` (`src/UI/AssetDensity.hpp`: base 64 px, `-hd` 128, `-uhd` 256 — the smallest variant that already covers the drawn size, so no texture is ever magnified and the residual minification stays within one step). `tests/asset_quality_test.py` (1465 checks, `UI model tests` CI job) audits **every** texture under `resources/`, not just the icons: 41 icon families x 3 densities (40 icons + `axis_ui_glow`), the 6 brand logos at 128 (drawn at ~35 units by the floating button fallback, which 128 already covers), and the 6 bitmap atlases. For 35 of them it also reads the real draw size from the call sites (design units x the stage scale 1.66-4.0, plus the pixel sizes `MobileUI.cpp` passes to `makeIconSprite()`) and fails if the density the picker would choose magnifies the art or minifies it more than 3.4x. Per density it proves: square, power-of-two, white RGB where the shell tints with `setColor`, 0.4-90% alpha coverage, peak alpha >= 250 (the glow is a soft radial, >= 200), the same shape at every density (alpha IoU >= 0.90), and — for the atlases — a power-of-two page whose declared size matches the PNG with every glyph rect inside it and an advance on every printable glyph. It also fails if `MobileShell.cpp` or `MobileUI.cpp` stops going through the picker. `axis_ui_glow.png` gained `-hd`/`-uhd`: drawn at 58 design units it is 96-232 real pixels, so the old lone 64 px sprite was magnified up to 3.6x on a tablet. Facts that decided the scope: the font atlases hold 48 px glyphs drawn at 14-34 px (stems 3-6 texels wide, soft but never broken) and ImGui rasterises `Poppins.ttf` per size with `OversampleH/V = 2`, so neither needed a new density. `tests/raster_compare.py --report` is the reproducible proof: at the real draw size it renders before (old art, `GL_LINEAR`) vs after (shipped density, area-filtered) against an area-filtered reference and scores the RMSE — icons mean **8.62 -> 4.73**, `axis_ic_home` 99.93 -> 6.25 (redrawn art), glow 0.22 -> 0.00; it also writes the before/after/reference sheets per icon group, glow and caption glyphs.
- **Stroke integrity, read from the pixels**: the session's image viewer cannot be used here (it returns an empty result even for untouched PNGs such as `resources/fonts/Inter-Medium.png`), so the before/after proof is judged by `tests/stroke_integrity.py` instead: at the real draw size it renders the old art with `GL_LINEAR` (2x2 taps), the shipped density area-filtered, and the largest density area-filtered as reference, then measures the alpha channel — ink coverage, enclosed background holes (a broken outline opens its pocket, a missing wall removes it), ink components (>= 3 px) and debris (< 3 px), 1 px runs inside the shape (the signature of 2x2 aliasing) and the row/column alpha profile against the reference. `--ascii <name>` prints the three renders side by side at 1x, which is how the judgement was made: 42/42 renders keep the reference's holes and parts, `axis_ic_home` before shows the missing left wall, the roof detached from the walls and the door legs below the floor (coverage 25.1 %, 3 single-pixel runs) and after is a closed outline (42.3 %, 0 runs) matching the reference; `axis_ic_sliders_horizontal` and `axis_ic_settings` before show one-sided jagged edges and hairline rows, after show a symmetric ~1 px ramp on both sides of every stroke; the caption glyph is pixel-identical to its reference (the atlases were deliberately not touched). The glow reads coverage 39.4 % and profile RMSE 0.0 % before and after, which is the measured confirmation that it was never visibly broken — only magnified.
- **An open sheet is modal, and the page under it is dead**: `disableSubtree()` now also calls `setTouchEnabled(false)` on every `CCLayer` in the subtree (sliders, switches and the scroll layer are layers, not menus, so disabling only the `CCMenu`s left them live and a tap meant for the sheet flipped a hack behind it). `openSheet()` disables the window subtree and `closeSheet()` re-enables it with `enableSubtree()`, so the scroll offset survives instead of rebuilding. The sheet itself is dismissed only by a tap outside the panel: one `SheetDismissGate` that treats the panel as a hole, over a 0.80 backdrop (up from 0.65). The four edge rectangles it replaced left the bands outside the stage and the 10-unit strips above and below the panel dead, so in practice only the wide side of the panel dismissed. The gate sits at touch priority -1000 (menus are -128), so a scrim or menu cannot eat the tap first, and it returns false inside the panel so the sheet's own controls keep working. The accent swatch row draws its six colours directly into the row and takes the tap with an invisible `CCMenuItem` on top — routed through `CCMenuItemSpriteExtra` the row came up empty on device.
- **Floating button restyled**: circle instead of squircle (`r = half` instead of `0.30 * side`), body near-black `#060608` at 0.98 alpha with the accent ring as the only bright element, and the status dot pulled onto the rim along its own direction (`half - ringR`), because the prototype's dot spot is the squircle's corner and falls outside a circular silhouette. The accent halo sprite is gone and the body/ring ignore the idle fade: the fade is a 0.55 multiplier, and applying it to a 98%-opaque body let the halo show through the button, which is why it looked blue until a touch reset the fade and it turned black. Only the glyph fades now. `model::fabDotGeometry` still reports the measured prototype rects, so `tests/layout_rects_test.py` keeps its parity check; only the draw side is clamped.
- **Rounded surfaces were arriving degenerate, and that is what the "arrow" artifacts were**: the shell fed `CCDrawNode::drawPolygon` a fixed eight segments per corner regardless of size, and — the real defect — every *capsule* emitted its seam vertex twice. `tests/rounded_geometry_test.cpp` measures both on the shapes the shell actually builds: the search pill (196x32, r16), the quick chip (110x36, r18), the switch track (44x25, r12.5) and the slider track (300x7, r3.5) each arrived with **2 zero-length edges and neighbouring vertices 0.000 apart**, and the 6-unit status dot as a 36-gon with neighbours 0.5 apart. Triangles built on that are degenerate, and on a phone they rasterise as wedges: the dots over the chips, the switch knobs, the slider thumb and the 3x32 rail accent bar all read as little arrows. The outlines now come from `src/UI/RoundedGeometry.hpp` (no cocos, so the test compiles it alone): one vertex per ~1.8 design units of arc, corners below that pitch drawn sharp, seams deduplicated, `disc()` built from a 10..32-gon with an equal-area radius. Same result after the change on the same shapes: 34 verts / 0 zero-length edges / closest pair 2.45-3.53, dot 10 verts / 1.92 apart. Cards, pills and switches at r >= 14 keep the 8-segment corners they always had, so nothing moved visually. **Cocos children are laid out from the node's bottom-left, never from its anchor point.** The slider thumb and its value bubble were moved by (-9,-9) / (-6.5,-6.5) to "centre" them on a centre-anchored node, which actually pushed the whole knob one radius down-left of the track (the knob that sat under the speed line on device). The correct placement is the plainer one: an 18 unit ring at (0,0) and the 13 unit core at (2.5,2.5) inside the 18x18 thumb, and the 52 wide bubble at (0,0) in its bottom-centre host with the label at (26,10). What stays device-only: the driver's rasterisation of these outlines — no Cocos renderer here, so the pixel result still needs a phone screenshot.
- **Mipmaps rejected, measured**: the obvious next step — mipmaps + `GL_LINEAR_MIPMAP_LINEAR` on the now power-of-two textures — was implemented first and then **removed**, because it makes the shipped art worse. With densities matched to the drawn size the residual minification is only 1.5-2x, where a 2x2 bilinear tap already covers the whole footprint, while trilinear at LOD ~0.6 blends in the half-size mip and visibly softens the strokes. `tests/raster_compare.py --report --trilinear` measures both models on the same assets: 7 renders improve and 37 regress (icon mean RMSE 8.62 -> 9.19), so the shipping filter stays `GL_LINEAR` and the fix is the **density**, not the filter. Do not re-add mipmaps without a device screenshot showing they help. Still not measurable in this environment: the driver's actual filtering, `getWinSize()` on a real panel and the drawn pixels themselves (no Cocos renderer here) — those need a screenshot from a phone at a known density.
- **Icons redrawn where the art was wrong**: `axis_ic_home` was malformed — the rasterizer that produced the set never closed the Feather house outline, so the left wall was missing, the bottom edge stuck out past the corner and the door's ends hung below the floor (very visible: it is the first rail item). It is now rendered from the Feather `home` path (`M3 9l9-7 9 7v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z` + the door polyline) with the same 2/24 stroke, round caps and round joins as the rest of the set, at all three densities; the contact sheet of the other 39 names shows their art is already correct. The rail icon also went from 16 to the measured `17` (`.rail-item svg { width: 17px }`), and the active item keeps the prototype's `1.08` scale.
- **`docs/ui/axis-mobile-prototype.html`**: now carries the **full prototype** (single file, ~3.9k lines, `lang="it"`, design tokens, JS `TABS`/`MODULES` registry of 62 modules, sheets, touch widgets). Inter and JetBrains Mono are pulled from Google Fonts for fidelity, with `system-ui` / `ui-monospace` fallbacks so it still renders offline; it is **documentation only** — the runtime never reads it. Earlier versions of this repository only had a derived reference because the original was missing; that is obsolete, treat this file as the design source of truth for the mobile shell.
- **Mobile shell layout measurement**: the prototype's geometry was measured for real (Chromium via Playwright `page.evaluate`, `#phoneStage` 840 x 430, `document.fonts.check('12px Inter') === true`) instead of copied from the CSS: the sheet is 295 x 410 at (10, 10), `.sheet-head` 46, `.icon-btn` 28 x 28 centred 29 from the right, `.sheet-body` 47..409, `.active-row` 265 x 42 with a 10 gap, label at +11, `.switch` 44 x 25 inset 11, the danger button 265 x 36 sitting 13 above the bottom, `.rail-status` 58 x 36 at stage (23.5, 375), `.rail-item` 59 x 44 at a 47 pitch, `.telemetry-bar` 28 tall with items at bar-relative 12 / 60.2 / 116.3 / 172.4 (12 gap between real text widths), `.quick-chip` 36 tall and 34 x 34 top-bar buttons. The numbers live in `tests/layout_reference.json` (with selectors and provenance) and `tests/measure_prototype.mjs` reproduces them; the two deliberate divergences are documented there too (the prototype scrolls a 44px rail, the shell compresses; the search pill is flex-grown there, fixed here).
- **Mobile shell headless tests**: `tests/mobile_shell_model_test.cpp` (252 checks) compiles `src/UI/MobileShellModel.hpp` with a plain compiler and covers the active-status coherence between badge, telemetry and sheet, the Active Modules row resolution (a key the catalogue does not know still gets a row, nothing survives `Disable All`), the sheet geometry with and without the pinned `Disable All` bar, the rail pitch never sliding the last section under the status badge, the FAB composed at the runtime scale (scale derivation, clamp, exact doubling of rect/dot/snap, screen-pixel clamping) and the floating-ball predicate for all eight input combinations. `tests/source_contract_test.py` (52 checks) proves the shell actually calls those decisions and that every teardown site (`closeNow`, `onClose`, `onExit`) restores the ball. Both run in the `UI model tests` CI job and the `package` job needs them, so a shell regression fails CI before packaging.
- **Composite rects, not just constants**: `tests/mobile_shell_model_test --dump-rects` runs the layout code the shell
  actually places its controls with (`layoutSheet`, `layoutRail`, `layoutTelemetry`, the shared `stackedBottomFromTop`
  flip) and prints the composite rects: sheet panel, head, close, both rows, the pinned action, rail badge and logo,
  telemetry bar and the four slots, the FAB rect/dot/drag box/snap targets, plus the ball predicate. It also prints the
  FAB **after** the shell's `designScale` (`rect.fab.screen.rect`, `rect.fab.screen.dot`, `fab.screen.scale`,
  `fab.screen.size`) for a 1680x860 window, which is the 840x430 stage at exactly 2x. `tests/layout_rects_test.py` converts the measured fixture
  from CSS to Cocos coordinates (`y = 430 - y_css - h`) and compares every rect (64 checks) within 1.1 units (the
  prototype's 1px border). Break `kSheetActionBottom` (13 -> 20) and it reports `sheet.action.y: shell places 30.00 but the prototype
  measured 23.00` and exits 1; break the row gap (10 -> 12) and it reports `sheet.row1.y: 265.00 vs 267.00`. The shell
  wiring is checked too (50 contract checks), so the rects cannot drift away from the controls again.
- **FAB geometry, measured**: the floating Axis button is not free-form: the prototype puts a 52 x 52 squircle at
  (16, 180) from the stage top-left, its 11 x 11 status dot at (58.5, 178.5) (centre 4 design units inside the
  top-right corner, 2 unit ring drawn inside that box), clamps the drag to x in [12, 776] and y in [12, 366] and snaps
  to x = 12 / 776. All of that was measured on the live prototype by dragging it to both edges at a 900x520 viewport
  and then moved into `model::layoutFab` / `model::fabDotGeometry` / `model::fabDesignSize`, which `MobileUI.cpp` now
  calls for the default spot, the per-frame clamp, the snap target and the dot drawing. Two deliberate fidelity fixes
  came out of it: the default spot used to be `6% of the width / 50% of the height` (24.4 / 215 instead of 16 / 180
  on a 840 x 430 screen) and the dot ring used to be drawn outside the 11 unit box instead of inside it. Break
  `kFabDefaultLeft` (16 -> 24) and the rect test reports `fab.rect.x: shell places 24.00 but the prototype measured
  16.00`, exit 1; break `kFabDotInset` (4 -> 2) and it reports `fab.dot.x: 60.50 vs 58.50`.
- **FAB at the runtime scale, not just in design units**: `model::layoutFabScreen(winW, winH, size, cx, cy)` takes the
  window in screen pixels, derives the scale with `model::designScaleFor` = `min(w / 840, h / 430)` clamped `0.30 .. 4.0`
  (the single copy of that formula — the shell's `protoDesignScale()` now just calls it) and composes the squircle, the
  dot, the drag box and the snap edges in screen pixels. `MobileUI.cpp` uses it for the default spot, the per-frame
  clamp, the snap target and the dot offsets, so the shell no longer multiplies by the scale itself. The prototype was
  measured again with its stage scaled by 2 in a 1680x860 viewport (rect `32,360,104,104`, dot `117,357,22,22`), and
  those measurements are in `tests/layout_reference.json` under `rects.screen`, compared by the same script at 1.1
  units. Break the composition in `layoutFabScreen` (`r.pxSize = d.size * ds` -> `d.size`) and it reports
  `fab.screen.rect.w: shell places 52.00 but the prototype measured 104.00` with exit 1. What stays device-only after
  this is only what needs the real window or the real renderer: the value `CCDirector::getWinSize()` returns on a
  given device, the stage node's own `setScale` + `convertToNodeSpace` hit-testing, the drawn pixels (fonts, icons,
  anti-aliasing, `CCDrawNode` borders) and touch delivery.
- **Hack settings are a real popup, and the gear is only a glyph**: the per-row `gear-btn` box (32x32 rounded, bordered) is gone; the row draws the gear sprite alone at 16 units and its tap opens the hack's own `AxisMobileOptionsPopup` above the shell through `hasHackOptionsPopup(key)` / `openHackOptionsPopup(key,title)` (`hackOptionsBuilder` in `MobileUI.cpp` is the single registry). Modules with no popup (e.g. Frame Stepper) still expand their inline drawer, so no toggle is lost; the rows that used to live only in a drawer are also in the popup (`Noclip Accuracy HUD` in Noclip, `Smart StartPos` + `Reset Camera` in StartPos).
- **Speed presets are data, and the row is one menu**: `speedhack.speed.presets` (config string, default `0.25,0.5,0.75,1,1.5,2`) holds the chips; `loadSpeedPresets()` dedupes, clamps 0.05..5 and sorts, `saveSpeedPreset()` inserts the live multiplier and stores the list sorted, so a new chip lands left or right of the ones it belongs between. The `+` at the right end reads `speedhack.speed` at tap time (the slider writes the value while dragging and the row is not rebuilt per step). All the chips plus the `+` share **one** `CCMenu` over the row — the per-chip menus it used to build never received a tap on device. `Type exact value` opens the numeric keyboard editor (`openSpeedValueEditor` -> `AxisValueEditPopup`, 0.05x..5.00x, two decimals) and applies through the shell's `applyFloat` + `afterChange`.
- **The stray vertical accent bar is gone**: the rail's active `rail-indicator` drew a 3 x (itemH-12) accent bar at x = -1 and every `drawer-box` drew a 2.5 unit accent stripe; on a phone both read as a small vertical rectangle next to a selected icon. Selection is now the pill + accent icon + accent caption only.
- **Hack option popups are the shell's menu, not a QOL clone**: the per-hack options popup used `square02b_001.png` NineSlices, `bigFont.fnt`, the stock GD toggler and the Catppuccin `#1e1e2e` panel with the QOL violet accent, which is why it read as a different mod. `src/UI/MobileShell.hpp` now exposes `axis::ui::aurora` — the shell's own tokens (`accent/text/border/card/drawer/sheet/...`, all live from config), `label`/`labelWrapped` (Inter + JetBrains Mono atlases, design px), `box` (rounded fill + crisp 1-unit border), `circle` and the 44x25 spring `Switch` (the shell's `ToggleSwitch` is now an alias for it). `MobileUI.cpp` builds the popup chrome (`auroraPopupChrome`: ink-black rounded panel, Inter title, rounded axis-X close chip) and every option row from it — 2-column toggle cards, full-width toggles, sliders (rounded track + ring thumb), cycles (axis chevrons instead of `GJ_arrow_01`), colour rows, buttons, split/row buttons and the 9-cell position grid. `getPanelBgColor`/`getCardBgColor`/`getAccentColor` return those tokens, so one theme change reaches the popups and the macro/labels popups keep the same ink palette. Rows toggle by switching two pre-built surfaces (`kRowOnTag`/`kRowOffTag`) because a `CCDrawNode` bakes its vertex colours.
- **FAB is a real disc and only snaps near an edge**: the ball is drawn as two concentric `protoDrawDisc` outlines (48 sides; a 20-gon at the 100-230 px it occupies on a phone had visible facets, which was the "not round" look) instead of a rounded-rect with radius = half, the status dot is clamped inside the rim (`half - ringR - 1`), and `snap_to_edge` now engages only when the drop is within 30 design units of an edge — dropping it in the middle leaves it exactly there. `home.floating_button.allow_drag` ("Lock FAB Position") still disables dragging by request.
- **Menu frame pacing at 120 Hz**: `initShell` asks the director for at most a 1/120 interval (`raiseMenuFramePacing`, guarded by an SFINAE probe for `getAnimationInterval` so the binding gap cannot break the build) and every teardown path restores the saved interval. It is skipped over a live, unpaused attempt so opening the shell mid-run never changes gameplay pacing. Animations: sheet slide-in is a sine ease (a full-height panel with back-out overshoot wobbled), tab changes slide+fade on a sine, drawer open/close scales from 0.985 on the top edge instead of snapping the page.
- **Three glyphs were malformed and were redrawn**: `axis_ic_wrench` stopped in the upper third (handle and jaw missing), `axis_ic_sparkles` had its two small stars collapsed into rectangles and a horizontal bar, and `axis_ic_shield_check` lost the upper part of the right wall (a two-row gap) with the check running into it. They are now rendered from clean 24x24 geometry (2/24 stroke, round caps and joins; sparkles filled) at 64/128/256, area-filtered from one 4x master so all three densities are the same shape.
- **Mobile prototype parity (audited)**: the prototype's `MODULES` registry lists **62** modules. The shell ships **49** with the same label, **2** under the mod's own names (`cbs` → `level.cbf` "Click Between Frames" + `level.cbf.click_on_steps` "Click on Steps"; `instantRespawn` → `level.respawn_time` "Respawn Time"), and **11** are deliberate derogations because the mod has no backing config or feature to drive them: Safe Replay, Input Fixing, Checkpoint Sync, Practice Pulse, Solid Icon Colour, Sync Glow Colour, Object Limit Bypass, Character Filter Bypass, Practice Music Hack, Show Safe-Area Frame (`Hide Pause Menu` is native since `2.2091`, see above). Never close such a gap by inventing a toggle: a module may only ship with a real key. Re-audit by diffing the prototype's `MODULES` labels against the string literals in `MobileShell.cpp`, and by grepping every key the shell uses in the rest of `src/` (currently 102 keys, 0 dead).

---

## 9. GitHub-First / Low-Resource VM Mode (Freebuff & Constrained VMs Only)
> **Scope**: Follow this section **ONLY** if you are running on **Freebuff** or inside a **small / resource-constrained VM** (limited disk space, RAM, or CPU). On full-capacity environments (such as Antigravity with preconfigured toolchains), normal local builds are allowed when needed.

1. **GitHub as the Primary Workspace**:
   - Treat the connected GitHub repository (`Tronko104/Axis`) as the single source of truth.
   - Use your dedicated branch and commits to organize and persist all work immediately.
   - Do not create duplicate clones of the repository or store large local files/artifacts.
2. **Minimize VM Resource Usage**:
   - **Do NOT** use the VM to compile, build, link libraries, or generate packages locally.
   - **Do NOT** install heavy SDKs, compilers, toolchains (e.g. Android NDK, LLVM, xwin, Geode SDK), or large dependencies on the VM.
   - Avoid CPU-, RAM-, or disk-heavy commands, and do not create large `build*` or temporary cache directories. Clean up any unavoidable temporary files immediately.
   - Prefer lightweight GitHub API / `gh` operations over downloading heavy archives.
3. **Remote Building & CI Debugging (GitHub Actions)**:
   - Use **GitHub Actions** (`.github/workflows/build.yml`) as the default build and packaging environment for all target platforms.
   - When remote builds fail, inspect the CI logs remotely (`gh run view --log-failed`), fix the source code, push to your dedicated branch, and trigger/verify a new remote run — **do NOT** fall back to local compilation on the constrained VM.
   - Never download entire build environments or heavy artifacts just to inspect simple compiler errors.
4. **Strict Priority Order**:
   1. Lightweight GitHub API / remote repository operations.
   2. GitHub Actions for compilation, packaging, and automated checks.
   3. Minimal VM operations for tasks that cannot be delegated remotely.
   4. Heavy VM operations **only** as an absolute last resort, **after explaining why** and **obtaining explicit user approval first**.
5. **Always hand the user a download link after a build** (explicit standing request):
   - Host: the Freebuff Sites project `Axis Builds`, site id `3f6b9a52-7c1e-4c58-9a0d-6b2c1f8e4d17`, **preview** environment, published. The URL is stable across builds: `https://axis-builds-40cbqo-preview.freebuff.site/axis.geode` (page: `/`).
   - Use it instead of temporary links: GitHub artifact zips need an authenticated token and the signed R2 URL the integration returns expires in an hour, so neither is a link the user can keep.
   - Recipe: download the run's artifact (`GITHUB_DOWNLOAD_AN_ARTIFACT`, then `curl` the `s3url`) and check its `sha256` against the digest GitHub reports for that artifact; unzip it; copy `axis.geode` into `site-dist/public/` and `bin/` (both git-ignored); update the run/commit/sha text in `site-dist/index.js`; `sites_deploy` the preview with a **new** `requestId` and the same `manifestPath` (`site-dist/deploy.json`), then `sites_set_published` `true` only if the environment is not already published; verify with a real GET of `/axis.geode` (200, exact byte count, `sha256` equal to the local file, `unzip -l` opens) before giving the link.
   - Report byte count, `sha256`, run number and commit next to the link. The link is public: say so.
   - **Always hand the download over as a button, never as bare text** (explicit standing request): call `render_ui` with `{type: "button", variant: "primary"}` whose link is exactly `https://axis-builds-40cbqo-preview.freebuff.site/axis.geode` and whose label is readable, e.g. `Scarica axis.geode (build <short-sha> · run #<n> · <bytes> byte)`. Nothing else is clickable: `sha256`, run and commit stay plain text, and the URL is never pasted as raw text.
   - Do not upload the artifact to third-party hosts: `0x0.st` has uploads disabled, `catbox`/`litterbox` answer "Invalid uploader", `pixeldrain` requires an API key, `bashupload` does not resolve, `temp.sh` rejects PUT, `filebin` resets the connection, and `gofile` only gives a JS page rather than a direct file.
6. **Integrity & Honesty**:
   - Never overwrite existing work without checking remote branch state first, and never delete branches/history unnecessarily.
   - Always verify that changes were actually committed and pushed to your branch on GitHub.
   - Never claim a build succeeded without verifying the actual CI/build result.
