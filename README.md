# Super Mario Galaxy for PS Vita — Version 3.2.5

**The full Nintendo Wii classic running natively on PlayStation Vita: 60 FPS at native 960×544 in most galaxies (the heaviest moments step down to a steady 30), a 30 FPS Quality mode with 2× anti-aliasing, 5,651 shaders compiled ahead of time so the game doesn't pause to build them, right-stick Free Camera, and 2–4 player local and online multiplayer.**

No emulator, no PC streaming, no compromises on portability: Super Mario Galaxy's own code runs directly on the PS Vita's ARM CPU and GPU, rebuilt from the ground up for handheld controls — smooth right-stick Free Camera, touch screen Wii pointer, optional rear-touch Star Bit aiming, motion-sensor (or stick) tilt steering, and instant button spin.

![Good Egg Galaxy on a PS Vita running 3.1.2](store/screenshots/3.1.2/01-good-egg.png)

[3.2.5 Release Notes](docs/RELEASE-NOTES-3.2.5.md) · [3.2.4 Release Notes](docs/RELEASE-NOTES-3.2.4.md) · [3.2.3 Release Notes](docs/RELEASE-NOTES-3.2.3.md) · [3.2.2 Release Notes](docs/RELEASE-NOTES-3.2.2.md) · [3.2.1 Release Notes](docs/RELEASE-NOTES-3.2.1.md) · [3.2 Release Notes](docs/RELEASE-NOTES-3.2.md) · [3.0 Showcase](docs/RELEASE-3.0.md) · [Multiplayer Guide](docs/MULTIPLAYER.md) · [Install Guide](MANUAL-INSTALL.md) · [Controls](CONTROLS.md) · [Full Changelog](CHANGELOG.md)

> You'll need your own legally dumped copy of Super Mario Galaxy (Wii, USA, `RMGE01`). **Upgrading from 2.x or any 3.x?** Just install `Galaxy-Vita.vpk` over your existing install — your saves, settings, and `hdtex.pack` stay untouched, the 5,651 precompiled shaders come inside the VPK, and 3.2.5 uses the same multiplayer build id as 3.0–3.2.4 (`3.0.0`, protocol 5).

---

## New in Version 3.2.5

**Water that keeps up with the camera, much smoother swimming at Beach Bowl, no more white glare in Good Egg's glass capsule, and more faults from #56 fixed.** Outside the water, speed is about the same as 3.2.4.

* **Water:** at Beach Bowl and Sea Slide the water moves with the camera, and swimming at Beach Bowl runs at 53 to 60 pictures a second instead of 34 (Performance mode, camera under water).
* **Picture:** no white glare inside Good Egg's glass capsule, no black line down Rosalina's dress, and a clean zoom into the first-person view.
* **Game files not found?** The game now says which file is missing or damaged, and finds your files on any memory card.
* **Safer saves:** a card that fails at the wrong moment can no longer cost you both the old and the new file.

Full notes: [3.2.5 Release Notes](docs/RELEASE-NOTES-3.2.5.md) · Engineering details: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-325-changes).

## Version 3.2.4 in brief

**The picture and sound faults from #56, and saves that no longer freeze the game.** Speed is about the same as 3.2.3; on a Vita with stock clocks Beach Bowl is faster (about 39 to 45 pictures a second).

* **Lights:** lamps, windows and castle lights glow softly again in Performance mode, without square plates.
* **The Bowser emblem** on the "life lost" screen is whole, and **Mario's eyes** should no longer turn white when you switch to the first-person view.
* **Flower beds:** the nearest far ones stay in view in Performance mode.
* **Saving** is tried again when the memory card is slow to wake up. If it still fails you can keep playing.
* **Also:** fixes for damaged pictures in the bottom left corner, for pictures from the previous save, and for the jingle when you leave a dome.

Full notes: [3.2.4 Release Notes](docs/RELEASE-NOTES-3.2.4.md) · Engineering details: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-324-changes).

## Version 3.2.3 in brief

**Faster on stock Vitas, smoother stage starts, sharper Quality bloom, and graphics & stability fixes.**

* **Stock PS Vita boost (442 MHz, 3 cores):** Observatory `51.96 → 52.56 FPS`, Good Egg `58.06 → 58.63 FPS` (`0` hitches, worst frame `50.1 ms`), Freezeflame `57.61 → 57.86 FPS`.
* **Smoother stage starts & 500 MHz Performance:** pre-builds stage display lists behind loading wipes (`GXV_PREWARM312=1`) with `3 MiB` disc prefetch and direct EFB colour-load reuse (`GXV_VGL_LOADFROM=1`: ~12,000 scene loads/tour, `0` fallbacks); Freezeflame `58.44 → 58.90 FPS` (`-29%` missed frames vs 3.2.2), Good Egg `59.65 FPS` (`0` hitches), Observatory `57.70 FPS` (`0` hitches).
* **Picture fixes (#56 & Quality mode):** fixes Rosalina's white eyes and missing eyelids (`automip::Coverage()` opaque alpha preservation), fixes Gateway Galaxy's skybox clouds (`VROrbit.bdl`), restores full-resolution bloom in Quality mode (`29.65–30.11 FPS`, `0` shader compiles), and stamps `q30lock.txt` per release so upgrades start fresh.
* **Upgraded `libvitaGL` (`vdeps-323`) & stability hardening:** patch `0061` (stale-sampler unit mask, synchronised GXM mipmap downscale + D-cache flush, VRAM display-texture guard, bounds checks), Star Ball / camera audit fixes, cleaner audio reopen & sleep/resume recovery, Play by Address UDP port `24120` on Vita, and `59` hardware-verified Safe Mode keys.

Full notes: [3.2.3 Release Notes](docs/RELEASE-NOTES-3.2.3.md) · Engineering details: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-323-changes).

## Version 3.2.2 in brief

**The Star Ball fix, all the way down.** 3.2.1 caught the blue screen at the end of the rolling-ball courses; 3.2.2 removes its cause and fixes the frozen picture some players still saw in Rolling Green (#54, #55, #57).

* **The Star Ball's real bug is fixed.** Off the ground (jump holes, rails) the ball's spin was worked out from a value that had already gone out of scope. The Wii got away with it; the Vita didn't. Now it's fixed at the source, and checked on a PS Vita with every safety check off.
* **No more frozen picture in Rolling Green (#57).** Same cause, same fix: the log from #57 shows the ball going wrong at the first jump hole.
* **Toads and other characters look right up close in Performance mode (#56).** Nearby characters keep their full model; distant ones still use the cheaper one.
* **Steadier lamp glows in Performance mode (#56).** Small glows like the lamps in the opening town are drawn complete or not at all, so they no longer flicker.
* **Everything else is the same.** Same picture, same speed, same 5,651 shaders, same saves and settings, same multiplayer.

**Also in 3.2.1:** starts normally on a Vita with an older `kubridge` plug-in (#53), a log that names its version, and `log.crash.txt` kept from a failed start.

Full notes: [3.2.2 Release Notes](docs/RELEASE-NOTES-3.2.2.md) · Engineering details: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-322-changes).

## Version 3.2 in brief


A faster engine and a long list of reliability fixes, with the same picture as 3.1.4 (no shader changed). Measured on a PS Vita, alternating 3.2 and 3.1.4 on the same route:

* **Stock PS Vita (442 MHz, 3 cores):** Comet Observatory 45.2 → **52.0 FPS**, and it no longer drops to the steady 30. Good Egg 56.5 → **58.1 FPS**.
* **Overclocked (500 MHz, 4 cores):**
  * Fewer missed frames in every test stage: Comet Observatory 58.0 FPS (16% fewer), Good Egg 59.5 (31% fewer), Freezeflame 58.7 (10% fewer), Honeyhive 54.7 (5% fewer).
  * Beach Bowl averages 48.5 FPS, up from 44.1; this stage varies a lot from run to run.
* **Quality mode:** 29.5–30.1 FPS in all five test stages.
* **Fixes:**
  * Restarting from Settings no longer forces Safe Mode on the next boot.
  * A possible display-list cache crash is fixed.
  * A timer jump after long sleeps is fixed.
  * A 10-second online keep-alive stall is fixed.
* **Open source:** the upgraded graphics library is published in full in `tools/vitagl/`.

Full player-friendly notes: [3.2 Release Notes](docs/RELEASE-NOTES-3.2.md) · Engineering details: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-32-changes).

## Version 3.1.4 in brief

**Rolling Green Galaxy & launch-physics bugfix update:** fixes jumping into Star Ball holes (`JumpHole` / `BallOpener`) teleporting Mario to `(0, 0, 0)` in empty blue sky (GitHub #54), fixes a non-tutorial Star Ball null-pointer crash and force-cancel softlock, fixes a Big Bubble `NaN` bug, and guards launcher parabolas and fixed-point cameras against divide-by-zero / `NaN` — with zero change to performance, visuals, the 5,651-shader package seed, or the 21-route PGO profile.

## New in Version 3.1.3

**Start-up crash and Safe Mode hotfix for 3.1.2:** fixes the early launch crash reported on some consoles in 3.1.2 (including non-`kubridge` and stock 444 MHz setups) and makes automatic Launch Guard Safe Mode cleanly fall back to a 3.0.4-safe runtime baseline — with zero change to normal-boot performance, visuals, the 5,651-shader package seed, or the 21-route PGO profile.

## New in Version 3.1.2

**The Beach Bowl and crash-fix update:** a lighter underwater Beach Bowl, a quicker engine and two crash fixes. Your saves and settings carry over.

* **Smoother Beach Bowl.** About 44 fps on average through the stage (41–48 across runs), up from 41 in 3.1.1, with about a quarter fewer long frames (PS Vita at 500 MHz, 4th core unlocked). The ocean is drawn as one grid and the drifting snow in batches, with the same picture.
* **Back to 60 sooner.** After a heavy moment drops the picture to a smooth 30, the game returns to 60 as soon as it can.
* **A quicker engine everywhere.** Comet Observatory 56.6 → 57.7 fps, Good Egg 58.4 → 59.0, Honey Hive 52.1 → 52.8 (its slowest stretch 43 → 46).
* **Every shader ready from the start.** Every scenario of every galaxy was played on a real PS Vita in both picture modes, and every material each stage can draw was compiled ahead of time: 5,651 shaders come in the package, and stages prepare far more of what they draw while they load.
* **Bee Mushroom crash fixed.** Grabbing a Bee Mushroom in Honey Hive, and changing into any other Mario or Luigi form, no longer crashes.
* **Start-up crash fixed, and safer when memory is tight.** The boot crash some players saw is gone, and the cold-water effect and other allocations now back off instead of closing the game.
* **More free video memory.** Grey textures take half the space and look the same.
* **Still plays online with 3.0–3.1.1 players.**

Full details are in the [Full Changelog](CHANGELOG.md).

### Screenshots

Captured on a PS Vita running 3.1.2 in Performance mode, at the full 960×544 (3.2 preserves the same visuals).

| | |
|---|---|
| ![Honeyhive Galaxy](store/screenshots/3.1.2/03-honeyhive.png) | ![Gusty Garden Galaxy](store/screenshots/3.1.2/04-gusty-garden.png) |
| ![Beach Bowl Galaxy](store/screenshots/3.1.2/05-beach-bowl.png) | ![Freezeflame Galaxy](store/screenshots/3.1.2/06-freezeflame.png) |
| ![Toy Time Galaxy](store/screenshots/3.1.2/07-toy-time.png) | ![Melty Molten Galaxy](store/screenshots/3.1.2/08-melty-molten.png) |
| ![Space Junk Galaxy](store/screenshots/3.1.2/09-space-junk.png) | ![Battlerock Galaxy](store/screenshots/3.1.2/10-battlerock.png) |
| ![Ghostly Galaxy](store/screenshots/3.1.2/11-ghostly.png) | |

---

## Version 3.1.1 in brief

3.1.1 fixed the launch crash of 3.1, made saves safer, recovered online play after Wi-Fi loss and fixed audio clicks. It is included in 3.1.2.

---

## Highlights Since Version 2.0

Version 3.0 is a generational leap over 2.0 — faster, sharper, rock-solid, and playable with friends for the very first time:

### 1. First-Ever Super Mario Galaxy Multiplayer (Local & Online-Ready)
![Two players in the Comet Observatory garden](store/screenshots/3.0/mp-garden.png)

* **Play Together (2–4 Players):** Explore the entire adventure side by side in a shared galaxy. Switches, Star Bits, purple coins, enemies, and Power Stars count for the whole team — and if someone falls, a **rescue bubble** floats them smoothly back to a teammate with a live follow camera.
* **Star Race (2–4 Players):** Go head-to-head for the same Power Star from a synchronized countdown, complete with live race timer, standings, series points, and automatic comeback handicaps so every race stays close.
* **Jump In With One Button:** Pick **Multiplayer** right after the title screen — no messy host/join setup. Friends on the **same Wi-Fi** appear automatically as 3D character faces on the gathering screen; press **START** and fly out together. Also built with **Nearby** (console-to-console, no router), **Far-Away Friend Codes**, and live **Online Play** on **`https://galaxy.psvita.dev`** (**Play with Anyone**, **Friends**, **Star Race Leaderboards**, and Cloudflare TURN relay).
* **6 Playable Characters & Chat:** Play as **Mario, Luigi, Toad, Yellow Toad, Cosmic Mario, or Cosmic Luigi**, with quick messages and typed chat.
* **Built Smooth & Safe:** Encrypted sessions, smooth remote character motion, automatic drop-in reconnection (up to 75 seconds), and dedicated **Team Files** so your single-player save is never touched unless you explicitly choose to share it.

### 2. Full-Resolution 60 FPS Across Most Gameplay — Plus Hardware 2× MSAA Quality Mode
* **Full Native Resolution (`960×544`) at 60 FPS:** Major GPU, shader, and CPU breakthroughs since 2.0 push most of the game to crisp **native resolution at 55–60 FPS** — including demanding favorites like **Honeyhive**, **Good Egg**, **Gusty Garden**, **Melty Molten**, and **2-player Flipswitch (60.0 FPS)**. (Back in v1.2, Honeyhive ran at 12 FPS.)
* **Zero Uneven 48–50 FPS Stutter:** Performance mode now locks cleanly to **even 60 FPS** — and if an ultra-heavy overlook or busy 2-player planet can't hold 60, it transitions smoothly to a **locked, even 30 FPS** instead of choppy 45–50 FPS judder, then automatically returns to 60 as soon as headroom opens up.
* **New Quality Mode (`30 FPS` + Hardware `2× MSAA`):** Want the sharpest possible image on the Vita's OLED/LCD screen? Switch to **Full Detail (Quality)** for a rock-solid **30 FPS** at native **`960×544`** with **hardware `2× MSAA` anti-aliasing** and crisp anisotropic filtering.

### 3. Instant First-Boot Shader Loading (Zero Mid-Game Stutter)
* **5,651 Native PS Vita Wave 7 FP16 Shaders Precompiled Ahead of Time (`8ab5b3ee`, ABI `36a1ddf20df1d2e6`):** Harvested directly on real PS Vita hardware across every scenario of all 46 tour galaxies in both picture modes, midpoints, boss fights, underwater/shell levels, final stages, all 7 power-ups, multiplayer menus/puppets, and Settings (`0` missing shaders, `0` open stage records).
* **~0.4-Second RAM Preload:** All 5,651 shaders load straight into memory in **about 0.4 seconds** at startup with **zero mid-game shader compiles** across tested galaxies.

### 4. Over 30 Major Crash, Visual, Audio, Control & Multiplayer Fixes Since 2.0
Every single pain point from earlier releases has been hunted down and squashed across versions 2.1 through 3.0:

#### Crashes & Freezes Fixed
* **Bee Mushroom & Power-Up Transformation Crashes:** Grabbing a Bee Mushroom, Ice Flower, Spring Mushroom, Rainbow Star, or taking an electric shock no longer crashes Mario or Luigi when switching bodies.
* **No More Wasted Power-Ups:** If a form's models aren't loaded yet, touching the power-up leaves it intact instead of consuming it with no effect.
* **Comet Observatory & Kitchen Dome Crashes:** Fixed the graphics-memory lifetime bug that caused crashes entering the Observatory and Kitchen Dome.
* **Loading-Screen Hangs & Resolution-Switch Crashes:** Fixed infinite black screens when loading galaxies in Performance mode and crashes triggered by picture-size changes right after a stage load.
* **Cleaner Boot Diagnostics:** Fixed false "Taking longer than usual" stall messages while shaders are actively compiling, and added automatic crash details (`log.txt` + `psp2dmp`) if the game ever exits unexpectedly.

#### Visual & Graphics Fixes
* **Black-Hole Flicker & Crosshair Glitch:** Fixed white flashing and crosshair artifacts while Mario is pulled into a black hole.
* **Missing Fog & Swapped Object Textures:** Fixed shader fog-slot alignment so fog and materials render reliably on every console.
* **Blinking Ground Shadows:** Stabilized Mario's shadow on small planets and Dreadnought's starting disc.
* **No Vanishing Objectives:** Distant Bunnies, Toads, Rosalina, Lumas, switches, and bosses are guaranteed to stay visible in Performance mode.
* **Bad Precompiled Shader Glitches (2.1):** Removed misplaced-object shader bugs — all 5,651 Wave 7 FP16 shaders in 3.1.2+ are precompiled directly on real PS Vita hardware.
* **Upgraded Home Screen Bubble, LiveArea & Launch Splash (`content-rev 6`):** Community-contributed 8-bit palette artwork built specifically for the PS Vita's LiveArea and Home Screen bubble.

#### Stutter, Audio & Engine Fixes
* **20-Second Micro-Hitch Eliminated:** Fixed the periodic "little stutter here and there" by spreading thread checks smoothly across frames.
* **48 FPS Lock & 50 FPS Judder Eliminated:** Removed the old pacing cap that trapped stages like Beach Bowl at 48 FPS, and replaced uneven 45–52 FPS stutter with clean even 60 / locked even 30 transitions.
* **Music Cutouts During Loading Fixed:** Large memory-card reads are now chunked so background music streams never pause behind archive loads.
* **Resolution-Switch & Menu Stutters Gone:** Next picture sizes are pre-allocated (~1 ms swap instead of a visible skip) and menus pre-warm at startup.
* **Major Engine Speed-Ups:** Split branchless vertex shaders, half-precision fog, exact 1-byte intensity textures, fast ARMv7 geometry welding, `4×` faster CPU texture swizzling, fewer shadow/water/heat-haze GPU passes, direct-to-screen presentation, `8–10 MiB` extra free VRAM in Honeyhive, quieter card logging, faster startup, and a freshly re-recorded 7-route ARMv7 CPU PGO profile (24+ galaxies plus boot/title/menus/opening, 0 mismatches, recorded in Vita3K).

#### Controls, Camera, Saves & Console Polish
* **Automatic Left-Stick Fallback for Dead Motion Sensors:** On Manta Surfing and Star Ball levels, Vitas with unresponsive motion sensors now switch seamlessly to left-stick steering automatically.
* **Zoomed-In Off-Screen Pull Stars & Star Bits Fixed:** At `1.5×` zoom, nearby coins, Star Bits, Launch Stars, and Pull Stars just outside the frame stay active — and the camera eases smoothly to `1.0×` when aiming at Pull Stars or entering fixed dome shots.
* **Galaxy Map Edge Targeting Fixed:** Bowser's planet and other edge planets can now be pointed at wherever their disc is visible on screen.
* **"Controller Disconnected" Settings Lockup Fixed:** Settings falls back cleanly to direct Vita button reads if a pad query hiccups.
* **Built-In Settings & Auto Language:** Settings now lives directly inside the game (start screen & **△** in pause) with a clean 2-mode Picture choice, automatic Vita system language detection (English, French, Spanish, German, Italian), and one-tap **Save and Start Again**.
* **Safe Saves Always On & OLED-Safe Keep-Awake:** Atomic temp-file saving with automatic `.mpbak` backups protects single-player and Team Files from power loss or crashes, and OLED-safe keep-awake prevents screen dimming mid-session.

#### Multiplayer Polish (Hardware Verified on PS Vita)
* **Smooth Remote Character Motion:** Hardened pose interpolation, velocity-matched gliding, and 30 FPS puppet animation remove jumpy remote movement.
* **Zero Fly-In Pushing:** Players no longer bump each other off the starting platform when flying into a galaxy.
* **Full Luigi Body on Face-First Fly-Ins:** Fixed partial/missing Luigi body rendering during launch-ring entrances.
* **Bubble Rescue Follow Camera & Anti-Double-Death:** The camera now smoothly tracks you while floating in a rescue bubble until a teammate pops you free, and clears leftover death-zone hits on pop.
* **Multiplayer Pause Zoom, Faster Gathering & Reconnect Hardening:** Restored camera zoom (`L`/`R`) in the MP pause menu, sped up the gathering screen, hardened group-restart synchronization, and added encrypted sessions with up to 75-second silent-link reconnection.

---

## Performance at a Glance (Real PS Vita Hardware)

Measured on a real PS Vita overclocked to **500 MHz CPU / 222 MHz GPU / 222 MHz BUS** with **PSVshell** and the 4th CPU core unlocked via **CapUnlocker**. Stage numbers are averages over a play-through:

| Mode / Galaxy | Frame Rate & Resolution |
|---|---|
| **Comet Observatory** | **58.0 FPS** average at 500 MHz / 4 cores; **52.0 FPS** on a stock 442 MHz / 3-core Vita |
| **Good Egg Galaxy** | **59.5 FPS** average at native `960×544`; **58.1 FPS** stock |
| **Honeyhive Galaxy** | **54.7 FPS** average at native `960×544`; **53.3 FPS** stock |
| **Beach Bowl Galaxy** | **45–52 FPS** average over the stage (varies by run); its busiest swimming stretch steps to a steady 30 FPS |
| **Freezeflame Galaxy** | **58.7 FPS** average at native `960×544`; **57.6 FPS** stock |
| **Dreadnought & Final Bowser Fight** | **55–60 FPS** in normal play; clean **locked 30 FPS** on the heaviest overlooks |
| **Multiplayer (2P Wi-Fi)** | **60.0 FPS** on compact galaxies (Flipswitch); clean **locked 30 FPS** on heavy open planets (Good Egg) |
| **Quality Mode (Full Detail)** | **29.5–30.1 FPS** at native **`960×544` with hardware `2× MSAA`** |
| **Shader Load** | **5,651 precompiled shaders loaded into memory in about 0.5 s at start-up**; 0 compiled during Performance play in our tests |
| **Download / Install Size** | **14.1 MB** VPK (~2.5 GB on memory card with your prepared game files) |

> **Stock consoles:** Galaxy 3.2 plays on a stock PS Vita / PS TV (444 MHz, 3 cores) with no PSVshellPlus or kubridge. Measured with the overclock profile set to stock and the 4th core unused: **Comet Observatory 52.0 fps**, **Good Egg 58.1**, **Honeyhive 53.3**, **Freezeflame 57.6**, **Beach Bowl 37–38**. For the most headroom in heavy stages we still recommend **CapUnlocker plus a 500 MHz overclock**:
> * **CapUnlocker (`capunlocker.skprx`)** — unlocks the PS Vita's 4th CPU core so sound, animation, and graphics work run across all four cores.
> * **PSVshell / PSVshellPlus** (or your preferred Vita overclock plug-in) — set **500 MHz CPU / 222 MHz GPU / 222 MHz BUS** (Galaxy automatically detects and keeps your 500 MHz overclock profile).

Full benchmark tables and camera-zoom comparisons are in [Performance](docs/PERFORMANCE.md).

![The Comet Observatory on a PS Vita running 3.1.2](store/screenshots/3.1.2/02-comet-observatory.png)

---

## Multiplayer Status & Transparency

Multiplayer is brand-new in 3.0 and has been **live-tested on a real PS Vita** over Wi-Fi (5–16 ms ping: menus, gathering screen, fly-in, co-op play, smooth remote movement, full Luigi fly-in, bubble-follow rescue camera, checkpoints, even 60/30 pacing, and clean leaving all passed on hardware).

* **Local Wi-Fi, Nearby (no router), Far-Away Codes, and Online Play (`https://galaxy.psvita.dev`)** are all live in 3.0–3.2. Version 3.2 uses multiplayer build id `3.0.0` (MP protocol `5`), so it plays seamlessly with 3.0–3.1.4 consoles.
* **Good to know:** Two physical Vitas together, Nearby (ad-hoc), far-away codes across real routers, live online sessions from a console, and 4-player console stress tests have only been tested on computers so far — see [Known Issues](KNOWN-ISSUES.md) and [Multiplayer](docs/MULTIPLAYER.md) for full details.
* Your single-player save stays completely separate in Team Files unless you choose **Play This File** (which backs up first); we still recommend backing up `ux0:data/smg/saves` before your first multiplayer session.

---

## Built for the PS Vita

Galaxy was designed around the Wii Remote pointer, so the Vita controls were crafted with extra care:

* **Front Touch Screen:** Tap anywhere to collect Star Bits, talk, navigate menus, or hold on a **Pull Star** to grapple across space.
* **Rear Touch Pad (Optional):** Slide a finger on the back pad like a laptop trackpad to aim the Star Bit pointer while keeping your thumbs on the sticks and face buttons (resting fingers are ignored). Enable anytime via **△ Settings**.
* **Tilt Steering (with Auto Stick Fallback):** Tilt your Vita to surf the Manta Ray or roll the Star Ball (`Select` re-centers). Broken motion sensor? The game automatically hands steering to the left stick (or pick Left Stick anytime in Controls).
* **Effortless Buttons:** Spin with **Square** or **R**, shoot Star Bits with **Circle**, crouch/ground-pound with **L**, and adjust camera zoom (`1.0×` to `2.0×`) right inside the pause menu.

| Button | Action |
|---|---|
| **Left Stick** | Move Mario / Luigi |
| **Cross (×)** | Jump |
| **Square (□)** or **R** | Spin |
| **L** | Crouch / Ground Pound |
| **Circle (○)** | Shoot Star Bit at pointer |
| **Right Stick** | Camera (or aim pointer) |
| **Triangle (△)** | Center camera behind player (in pause menu: open **Settings**) |
| **Touch Screen** | Point, grab Star Bits, select, hold to grab Pull Stars |
| **Rear Touch** *(optional)* | Trackpad-style Star Bit aiming |
| **START** | Pause (`L`/`R` for camera zoom, `△` for Settings) |

Full control options and remapping guide: [Controls](CONTROLS.md).

---

## Install in Minutes

**What you need:** A homebrew-enabled PS Vita (VitaShell), ~2.5 GB free space, your own Super Mario Galaxy Wii USA (`RMGE01`) disc image, and `libshacccg.suprx` installed once on your Vita.

**Strongly recommended for full 60 FPS:** Install **CapUnlocker** (unlocks the Vita's 4th CPU core) and **PSVshell / PSVshellPlus** (overclock to **500 MHz CPU / 222 MHz GPU / 222 MHz BUS** — Galaxy leaves your 500 MHz profile untouched automatically).

### Option 1: CBOC Vita Installer (Recommended)
Open **[CBOC Vita Installer](https://github.com/CBOC-Vita-Lab/vita-installer/releases/latest)**, select **Super Mario Galaxy**, pick your disc image, and click **Install**. It prepares your game files and transfers everything to your Vita over Wi-Fi or USB automatically. ([Desktop Installer Guide](EASY-INSTALL.md))

### Option 2: Manual Install
1. Download `Galaxy-Vita.vpk` from the **[latest release](https://github.com/CBOC-Vita-Lab/galaxy-vita/releases/latest)**.
2. Extract and prepare your disc files ([Prepare Your Game](MANUAL-PREPARE-GAME.md) — shrinking cutscene videos is optional and saves card space).
3. Copy the prepared files to `ux0:data/smg/game/` and copy `Galaxy-Vita.vpk` to your Vita.
4. Install the VPK in **VitaShell** and launch from the LiveArea.

**Updating from 2.x or any 3.x?** Install the new VPK right over your old one — your saves, settings, `hdtex.pack`, and game files stay untouched. If the Vita Home Screen still shows the old bubble or Settings tile, run **Refresh LiveArea** in VitaShell.

---

## Download Contents & Developer Docs

| File / Doc | Description |
|---|---|
| `Galaxy-Vita.vpk` | Complete PS Vita application (14.1 MB) including the 5,651-shader Wave 7 FP16 native seed pack (`8ab5b3ee`, ABI `36a1ddf20df1d2e6`). |
| [3.0 Release Showcase](docs/RELEASE-3.0.md) | Visual tour of everything new in Version 3.0. |
| [Multiplayer Guide](docs/MULTIPLAYER.md) | Quick-start guide for Play Together, Star Race, Wi-Fi, Nearby, Codes & Online. |
| [Known Issues](KNOWN-ISSUES.md) | Honest list of open items and untested console paths. |
| [Building from Source](docs/BUILDING.md) | How to compile the VPK yourself (`decomp/`, `vita/`, `platform/vgx/`). |
| [Technical Notes](docs/TECHNICAL.md) · [Source Record](docs/SOURCE.md) | Renderer architecture, runtime switches, and verified build records. |
| [Verify Your Download](docs/CHECK-DOWNLOAD.md) | Check every file against `SHA256SUMS`. |

## Credits

Created by **CBOC Vita** (AI-assisted engineering directed and hardware-tested on real PS Vita consoles), building on the shoulders of the **[Petari](https://github.com/SMGCommunity/Petari)** decompilation project, GalaxyQuest, vitaGL, and the PlayStation Vita homebrew community. See [Credits](CREDITS.md) and [Privacy](docs/PRIVACY.md).

*An unofficial fan port, not affiliated with Nintendo or Sony. You must own a legal copy of Super Mario Galaxy.*
