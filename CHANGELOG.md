# Changelog

All notable changes to **SteelTemple · SMPJ-DiceBreaker** (*Super Mario Party Jamboree – Nintendo Switch 2 Edition + Jamboree TV* PC Recompilation) are documented here.

## `v0.1.1` — Initial Public Release (Windows x64 + Linux / Steam Deck)

### Highlights
- **100% Pure-Rust Native PC Toolchain (`SMPJLauncher`, `st-recomp`, `st-sm86-spirv`):**
  - Zero Python, zero `.NET`, zero prerequisites on end-user systems.
  - Native Windows MSVC animated Setup Wizard (`Full-Setup-Wizard.exe`), `Portable-StandAlone.zip`, `Update.zip`, and self-contained Linux / Steam Deck `AppImage`.
  - Direct in-place `.nup` (`TOTKRFS2`) and loose-folder (`TOTKRFS3`) RomFS mounting plus automatic Jamboree TV Switch 2 Upgrade Pack (`AoC0001:`) indexing with zero multi-GB disk duplication.
  - Automatic extraction and static lifting of all 3 static NSO modules (`main`, `subsdk3`, `sdk`) and all 110 dynamic `.nro` board/minigame modules.
  - Pure-Rust zero-PowerShell in-place auto-updater (`st-launcher`).
- **True Native Internal Resolution Scaling & Multi-Vendor Graphics Stack:**
  - Native Bezel Engine 14.3.0 hooks unlocking `720p` through true **Native 4K (`3840×2160`)** 3D rendering + half-res post-process scaling, custom Render Scale percentages, and exact temporal preset ratios.
  - Full multi-vendor upscaling (**NVIDIA DLSS 4.5 / DLAA**, **AMD FSR 4.1.2 / 3.1.6**, **Intel XeSS 2/3**, **FSR 1.0**, **NIS**, **MAKO**, Bilinear, Off), frame generation (**DLSS-G 2×–6× MFG**, **AMD Native Vulkan FSR FG**, **Intel XeSS-FG / MFG**, **Universal GPU Optical-Flow FG 2×–4×**), and low-latency pacing (**NVIDIA Reflex**, **AMD Anti-Lag 2**, **Intel XeLL**, opt-in **Experimental Frame Warp** off by default).
  - Vulkan 1.4 fast-path (`maintenance5` / `maintenance6` / `pushDescriptor` / `indexTypeUint8`) with automatic Vulkan 1.3 fallback, tear-free `FIFO` default, OLED VRR flicker guards, Win11 DWM-safe Borderless (`fullscreen = 2`), and universal `x86-64-v2` runtime compatibility.
- **4-Player Local Multiplayer & Controller Fixes:**
  - Full 4-player gamepad support (`P1`–`P4` stable hot-plug slots, per-player rumble, 250 Hz per-player 6-axis motion fusion) and dynamic Joy-Con/Pro Npad style negotiation (`FullKey` / `Handheld` / `JoyDual` / `JoyLeft` / `JoyRight`), preventing controller lockups in Joy-Con-only modes and minigames.
- **Graphics & Stability Fixes:**
  - Fixed *Scare-ousel* (`mg0106`) `VK_ERROR_DEVICE_LOST` GPU crash by extending NVIDIA `IABS` SPIR-V safety rewrites to cover duplicate `OpLoad` patterns on unpromoted `Function` variables.
  - Fixed stage/curtain shadow flickering, audience occlusion pop-in, speech-bubble transparency, and character shading across Jamboree TV, Boards, and Free Play minigames.
  - Added bespoke **Jamboree TV (Stage & Gold)**, **Party Island (Coral & Sky)**, and **Bowser Showtime (Crimson)** F1 overlay themes alongside Light and Dark themes.
