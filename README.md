<div align="center">

<img src="runtime/smpj.png" width="128" height="128" alt="SMPJ-DiceBreaker" />

# SteelTemple · SMPJ-DiceBreaker `v0.1.1`

**100% Pure-Rust Native PC Static Recompilation of *Super Mario Party Jamboree – Nintendo Switch 2 Edition + Jamboree TV***

[![Release](https://img.shields.io/badge/release-v0.1.1-ffb81c?style=flat-square)](https://github.com/STS78721/SMPJ-DiceBreaker/releases/tag/v0.1.1)
[![Toolchain](https://img.shields.io/badge/toolchain-100%25%20Pure%20Rust-orange?style=flat-square&logo=rust)](https://github.com/STS78721/SMPJ-DiceBreaker/releases)
[![Vulkan](https://img.shields.io/badge/Vulkan-1.4%20%2F%201.3-ac162c?style=flat-square&logo=vulkan)](https://github.com/STS78721/SMPJ-DiceBreaker/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%7C%20Linux%20%2F%20Steam%20Deck-ff3b5c?style=flat-square)](https://github.com/STS78721/SMPJ-DiceBreaker/releases)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=flat-square)](LICENSE)

</div>

**SMPJ-DiceBreaker** statically recompiles *Super Mario Party Jamboree – Nintendo Switch 2 Edition + Jamboree TV* v2.4.0 (Title ID `0400965017338001`, including all 110 dynamic minigame/board `.nro` modules and the Jamboree TV Switch 2 Upgrade Pack) into a native x86-64 executable (`smpj.exe` on Windows, `smpj` on Linux / Steam Deck) powered by a **Vulkan 1.4 / 1.3** renderer, our **100% Pure-Rust** toolchain (`SMPJLauncher`, `st-recomp`, and offline Ampere SM86 shader compiler), full 4-player local multiplayer controller support, and the complete multi-vendor upscaling, frame generation, and low-latency stack.

> [!IMPORTANT]
> **No game files, ROMs, assets, or cryptographic keys are included, and none ever will be.** You must supply your own legal dump of *Super Mario Party Jamboree – Nintendo Switch 2 Edition + Jamboree TV* v2.4.0 from your own console. Everyone compiles `smpj.exe` locally from their own dump.

---

## What's New in `v0.1.1` (Initial Public Release)

- **100% Pure-Rust Zero-Prerequisite Toolchain (Windows + Linux / Steam Deck):**
  - Native Rust GUI Launcher (**`SMPJLauncher`**) with 1-click `.nup` / loose-folder setup, zero-copy in-place RomFS + Jamboree TV Upgrade Pack (`AoC0001:`) mounting (`TOTKRFS2` / `TOTKRFS3`), automatic lifting of all 3 static NSO modules + 110 dynamic `.nro` board/minigame modules, offline Pure-Rust shader compiler (`st-sm86-spirv`), single-file `shader-cache.pack`, and zero-PowerShell in-place auto-updater.
  - Native MSVC animated **Jamboree TV Setup Wizard** on Windows (`Full-Setup-Wizard.exe`, `Portable-StandAlone.zip`, `Update.zip`) and self-contained **Steam Runtime 3 AppImage** on Linux & Steam Deck (with native `libffx_vk_linux.so` FSR 4.1.2 INT8 Lite support).
- **True Native Internal Resolution Scaling (`720p`–`2160p`) & Full Multi-Vendor Upscaling:**
  - Native Nintendo Bezel Engine 14.3.0 resolution hooks unlocking true native **4K (`3840×2160`)** 3D scene + post-process rendering (raising SMPJ's stock `2560×1440` docked cap), custom render scale percentages, and exact temporal preset ratios (`DLAA / Native`, `Ultra Quality`, `Quality`, `Balanced`, `Performance`, `Ultra Performance`).
  - Full multi-vendor upscaling, frame generation, and low-latency stack: **NVIDIA DLSS 4.5 / DLAA + DLSS-G 2×–6× MFG + Reflex**, **AMD FSR 4.1.2 / 3.1.6 + Native Vulkan FSR FG + Anti-Lag 2**, **Intel XeSS 2/3 + XeSS-FG + XeLL**, **AMD FSR 1.0**, **NVIDIA NIS**, **MAKO Spatial Scaler**, **Universal GPU Optical-Flow FG (2×–4×)**, and opt-in **Experimental Frame Warp (Reflex 2–style, Off by default)**.
- **4-Player Local Multiplayer & Dynamic Joy-Con Style Negotiation:**
  - Full 4-player gamepad support (`P1`–`P4` stable hot-plug slots, per-player rumble, and 250 Hz per-player 6-axis motion fusion) plus dynamic Npad style negotiation (`FullKey`, `Handheld`, `JoyDual`, `JoyLeft`, `JoyRight`) so minigames and Jamboree modes that request Joy-Con styles never lock up controllers.
- **Minigame & Rendering Stability Fixes:**
  - Resolved Free Play *Scare-ousel* (`mg0106`) GPU crash (`VK_ERROR_DEVICE_LOST`) via duplicate-`OpLoad` `IABS` SPIR-V safety rewrites in both the runtime and Pure-Rust shader compiler.
  - Fixed stage/curtain shadow flickering, audience occlusion pop-in, speech-bubble transparency, character shading, and Win11 DWM-safe Borderless (`fullscreen = 2`) support.

---

## Feature Matrix

| Subsystem | Support |
| --- | --- |
| **Game Version** | *Super Mario Party Jamboree – Switch 2 Edition + Jamboree TV* v2.4.0 (`0400965017338001`) |
| **Platforms** | Windows 10/11 x64 (`Full-Setup-Wizard.exe`, `Portable-StandAlone.zip`, `Update.zip`) · Linux / Steam Deck (`AppImage`) |
| **Renderer** | Vulkan 1.4 fast-path (automatic Vulkan 1.3 fallback), Graphics Pipeline Libraries, single-file shader cache |
| **Resolution** | `Original` (default), `720p`, `900p`, `1080p`, `1440p`, **Native 4K (`2160p`)**, plus custom Render Scale |
| **Upscaling** | **DLSS 4.5 / 4 / DLAA**, **FSR 4.1.2 ML / 3.1.6**, **XeSS 2 / 3**, **FSR 1.0 (default)**, **NIS**, **MAKO**, Bilinear, Off |
| **Frame Generation** | **DLSS-G 2×–6× MFG**, **AMD Native Vulkan FSR FG 2×**, **Intel XeSS-FG / MFG**, **Universal Optical-Flow FG 2×–4×**, Off (default) |
| **Low Latency** | **NVIDIA Reflex**, **AMD Anti-Lag 2**, **Intel XeLL**, Experimental Frame Warp (Off by default) |
| **Controllers** | Up to **4 local gamepads** (`P1`–`P4` hot-plug, per-player rumble & 6-axis gyro) + dynamic Joy-Con/Pro style negotiation + keyboard |
| **In-Game Menu** | Live overlay (`F1` / `Back + Y`) with **Jamboree TV**, **Party Island**, **Bowser Showtime**, Light, and Dark themes |
| **Languages** | 17 languages (`en-US`, `en-GB`, `ja`, `fr`, `fr-CA`, `de`, `it`, `es`, `es-419`, `nl`, `pt-BR`, `ru`, `pl`, `th`, `ko`, `zh-Hans`, `zh-Hant`) |
| **Clean Defaults** | `1920×1080` Windowed, `FIFO` V-Sync, `FSR 1.0`, Frame Gen `Off`, Low Latency `Off`, Frame Warp `Off` |

---

## Quick Start

### Windows (Zero Prerequisites)
1. Download **`SteelTemple-SMPJ-DiceBreaker-0.1.1-Full-Setup-Wizard.exe`** (or **`Portable-StandAlone.zip`**) from [Releases](https://github.com/STS78721/SMPJ-DiceBreaker/releases/tag/v0.1.1).
2. Run the Setup Wizard (or extract the portable archive) and open **`SMPJLauncher.exe`**.
3. In **Setup & Build**, select your *Super Mario Party Jamboree – Switch 2 Edition + Jamboree TV* v2.4.0 `.nup` or unpacked `exefs/` + `romfs/` dump folder and click **Build**.
4. Click **Play**, and press **`F1`** (or **`Back + Y`** on controller) anytime in-game to change resolution, upscaling, frame generation, low latency, and menu themes live.

### Linux & Steam Deck
1. Download **`SteelTemple-SMPJ-DiceBreaker-0.1.1-x86_64.AppImage`** from [Releases](https://github.com/STS78721/SMPJ-DiceBreaker/releases/tag/v0.1.1).
2. Make it executable and launch:
   ```bash
   chmod +x SteelTemple-SMPJ-DiceBreaker-0.1.1-x86_64.AppImage
   ./SteelTemple-SMPJ-DiceBreaker-0.1.1-x86_64.AppImage
   ```
3. Self-contained Steam Runtime 3 AppImage with native Steam Deck FSR 4.1.2 INT8 Lite / FSR 3.1.6 support.

---

## 🙏 Credits & licence

Part of the SteelTemple recomp family alongside **[SkywardTears](https://github.com/STS78721/SkywardTears)**, **[WildWinds](https://github.com/STS78721/WildWinds)**, **[MKW-THWOMP](https://github.com/STS78721/MKW-THWOMP)**, **[YATMB](https://github.com/STS78721/YATMB)**, **[MTF-ShadowRacket](https://github.com/STS78721/MTF-ShadowRacket)**, **[SlowSeparation](https://github.com/STS78721/SlowSeparation)**, **[OOT-MASTERSWORD](https://github.com/STS78721/OOT-MASTERSWORD)**, **[dkb-BANANAS](https://github.com/STS78721/dkb-BANANAS)**, **[ORBIT](https://github.com/STS78721/ORBIT)**, **[SUNHOUND](https://github.com/STS78721/SUNHOUND)**, **[SMBWONDERBLOOM](https://github.com/STS78721/SMBWONDERBLOOM)**, **[BYEGUIDE](https://github.com/STS78721/BYEGUIDE)**, **[SteelTempleSanctum](https://github.com/STS78721/SteelTempleSanctum)**, and **[totk-pc-recomp-SteelTempleBuild](https://github.com/STS78721/totk-pc-recomp-SteelTempleBuild)**. Built on **SteelTemple-RS** (`st-recomp`, `st-sm86-spirv`, `st-launcher`), **Universal NS2 to PC**, **Eglantine** (Ampere SM86 shader lowering), **Ryujinx**, **SDL3**, **Dear ImGui**, **Vulkan Memory Allocator (VMA)**, **NVIDIA Streamline SDK** (DLSS 4.5 / DLSS-G / Reflex), **AMD FidelityFX SDK 2.4.0** (FSR 4.1.2 / FSR 3.1.6 / Native Vulkan FSR FG / `ffx-vk-linux`), **Intel XeSS SDK 3.0.2** (XeSS / XeSS-FG / XeLL), **MAKO Spatial Scaler**, **FFmpeg (LGPL)**, **libopus**, **libvpx**, **dav1d**, and **zstd**.

Licensed under the **GNU GPL v3 or later** (see [LICENSE](LICENSE)); permissive and third-party notices are preserved in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Independent, non-commercial project, not affiliated with or endorsed by Nintendo.
