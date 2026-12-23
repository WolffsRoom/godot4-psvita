
<p align="center">
  <img
    src="docs/images/Godot4Vita-Black.png#gh-light-mode-only"
    alt="Godot 4 for PlayStation Vita"
    width="1025"
  />
  <img
    src="docs/images/Godot4Vita-White.png#gh-dark-mode-only"
    alt="Godot 4 for PlayStation Vita"
    width="1025"
  />
</p>

<p align="center">
  <em>A custom Godot 4.8-dev7 runtime with native GXM rendering, plus desktop editors that export PS Vita VPKs directly.<br>
  This is not an official Godot release.</em>
</p>

<div align="center">
  <a href="https://github.com/WolffsRoom/godot4-psvita/releases/latest"><img src="https://img.shields.io/github/v/release/WolffsRoom/godot4-psvita?style=for-the-badge&label=RELEASE&color=377bb5" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/GODOT-4.8--dev7-478cbf?style=for-the-badge&logo=godotengine&logoColor=white" alt="Godot 4.8-dev7">
	<a href="https://github.com/WolffsRoom/godot4-psvita/releases"><img src="https://img.shields.io/github/downloads/WolffsRoom/godot4-psvita/total?style=for-the-badge&color=blue&logo=github" alt="Downloads"></a>
  <img src="https://img.shields.io/badge/2D-NATIVE%20GXM-4caf50?style=for-the-badge" alt="Native GXM 2D">
  <img src="https://img.shields.io/badge/3D-EXPERIMENTAL-ffc107?style=for-the-badge" alt="Experimental 3D">
</div>
<br>
<div align="center">
  <i>If you enjoy my work, consider supporting the development!</i>
	<br>
  <br
  <a href="https://www.buymeacoffee.com/5rsrt7j4z8f">
    <img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="48">
  </a>
</div>

---

<details open>
<summary><b>Overview and Features</b></summary>

- [What This Project Is](#what-this-project-is)
- [What's New in v0.4](#whats-new-in-v04)
- [What's New in v0.3](#whats-new-in-v03)
- [Desktop Editors with PS Vita Export](#desktop-editors-with-ps-vita-export)
- [LiveArea Template Selection with Previews](#livearea-template-selection-with-previews)
- [PS Vita Trophies (In Development)](#ps-vita-trophies-in-development)

</details>

<details open>
<summary><b>Engine and Architecture</b></summary>

- [Runtime Architecture](#runtime-architecture)
- [Native GXM 2D Renderer](#native-gxm-2d-renderer)
- [Experimental GXM 3D Renderer](#experimental-gxm-3d-renderer)
- [Audio, Input, Memory and Data Loading](#audio-input-memory-and-data-loading)

</details>

<details open>
<summary><b>Getting Started</b></summary>

- [Games Running on This Engine](#games-running-on-this-engine)
- [Download and Quick Start](#download-and-quick-start)
- [Limitations](#limitations)

</details>

<details open>
<summary><b>Development and Resources</b></summary>

- [Building from Source](#building-from-source)
- [Repository Structure](#repository-structure)
- [Contributors](#contributors)
- [Credits](#credits)

</details>

---

<a id="what-this-project-is"></a>
<h2 align="center"><img src="docs/images/headings/light/what-this-project-is.png#gh-light-mode-only" alt="What this project is" width="900"><img src="docs/images/headings/dark/what-this-project-is.png#gh-dark-mode-only" alt="What this project is" width="900"></h2>

Godot 4 does not run on the PS Vita out of the box: the Vita has a 444 MHz quad-core ARM Cortex-A9, an SGX543 GPU driven through Sony's **GXM** API, 512 MB of RAM and no Vulkan or desktop OpenGL. This port has three parts:

| Part | What it does |
|---|---|
| **Runtime** (`platform/vita`) | Godot 4.8-dev7 compiled for ARM as a position-independent `libgodot.so`, with a Vita OS layer, native GXM 2D/3D renderers, audio, input and file access. |
| **Loader** (`platform/vita/loader`) | A small Vita `eboot.bin` that maps, relocates and starts `libgodot.so`, resolves its imports against the Vita SDK, shows the loading animation and manages CapUnlocker, logs and data paths. |
| **Desktop editors** (`modules/vita_editor` + `platform/vita/editor`) | Godot 4.8-dev7 editor builds for Windows x64, Linux x86_64 and universal macOS in which **PS Vita is a built-in export platform**. They turn any compatible project into an installable VPK, with LiveArea, trophies and a separate data folder. |

---

<a id="whats-new-in-v04"></a>
<h2 align="center"><img src="docs/images/headings/light/whats-new-in-v04.png#gh-light-mode-only" alt="What's new in v0.4" width="900"><img src="docs/images/headings/dark/whats-new-in-v04.png#gh-dark-mode-only" alt="What's new in v0.4" width="900"></h2>

Version 0.4 reworks the on-console shader compiler, fixes exporting and the desktop editors, and lays the groundwork for faster games:

- **Export no longer blocked ([#7](https://github.com/WolffsRoom/godot4-psvita/issues/7)):** v0.3 presets stored `Desativado:disabled` for CapUnlocker and the shader compiler, so validation always failed. Old presets are converted when they are validated.
- **Vita project overrides work:** the platform feature tag is now `vita`, as the editor and runtime compare it. **Preparar configurações para PS Vita** writes `.vita` keys and removes the old `.Vita` ones; the runtime still accepts `Vita`.
- **Editors open Forward+/Mobile projects ([#6](https://github.com/WolffsRoom/godot4-psvita/issues/6)):** they fall back to Compatibility instead of failing with "Video driver not found". The Linux editor supports X11 and Wayland.
- **Shader compiler, new translator:** the CanvasItem → Cg translation now follows the forms that compiled on hardware (no variable named after the `COLOR` semantic, every uniform passed to `main()`), sends shader defaults to the GPU, keeps Godot's modulate rules, and adds `TEXTURE_PIXEL_SIZE`, `FRAGCOORD`, a real `SCREEN_UV`, `textureLod` on the screen texture, GLSL `mod()` and `atan(y, x)`. Compiled programs are cached in `ux0:data/<folder>/shadercache/` (or shipped in `app0:shadercache/`). See [SHADER_COMPILER.md](platform/vita/SHADER_COMPILER.md).
- **Performance groundwork:** GDScript, Godot Physics 3D and the fog module are built with `-O2` inside the size-optimised template; textures decode only mip level 0; `print()` reaches `godot_stdout.log`; `[vita-prof]` reports slow frames and physics ticks per frame, and `debug/vita/profile_nodes` lists the slowest nodes. See [PERFORMANCE_V04.md](platform/vita/PERFORMANCE_V04.md).
- **GXM per-frame updates:** meshes and textures can be updated in place (`vita_gxm_mesh_update_indexed`, `vita_gxm_texture_update`) without reallocating CDRAM, and the CPU ground fog module (`FogFluidSim`) can run on a second core.
- **v0.4 self test:** the self test adds a shader stage with eight CanvasItem shaders and writes which ones compiled to `ux0:data/g4v04selftest/logs/selftest_report.txt`.

**Upgrading from v0.3:** re-export with the v0.4 editor and click **Preparar configurações para PS Vita** again to move `.Vita` overrides to `.vita`. Games with a forked loader must add the `vita_gxm_mesh_update_indexed`, `vita_gxm_mesh_filter`, `vita_gxm_texture_update`, `vita_gxm_light_triangles`, `vita_gxm_shadow_triangles` and `setvbuf` imports, or they abort at boot. Delete `ux0:data/<folder>/shadercache/` after updating the runtime.

<a id="whats-new-in-v03"></a>
<h2 align="center"><img src="docs/images/headings/light/whats-new-in-v03.png#gh-light-mode-only" alt="What's new in v0.3" width="900"><img src="docs/images/headings/dark/whats-new-in-v03.png#gh-dark-mode-only" alt="What's new in v0.3" width="900"></h2>

Version 0.3 focuses on memory, storage I/O and the native GXM renderer, and brings the PS Vita export to Linux and macOS:

- **Desktop editors for Windows, Linux and macOS:** portable editors for Windows x64, Linux x86_64 and universal macOS (Intel + Apple Silicon), all with the same built-in PS Vita export platform and runtime template.
- **PCK prefetch:** with CapUnlocker installed, a worker on the fourth CPU core reads ahead sequential `game.pck` reads (up to three 128 KiB blocks). On hardware, reading a 1.5 MiB file from the PCK went from about 470 ms to about 265 ms (44% faster). Enabled by default with **Performance > PCK Prefetch**; without CapUnlocker the game runs normally without it.
- **Lower memory use:** textures are uploaded to the GPU when they load and the RGBA8 copy in RAM is freed (images stay readable through GPU readback with `Texture2D.get_image()`). The GXM 3D mesh arena now lives in CDRAM instead of user memory.
- **Godot 3 audio layout by default:** `audio/vita/output_mode="godot3"` keeps the BGM port at the project mix rate with a dedicated mixer thread, the layout that plays without distortion on hardware.
- **Simpler data folder:** with **Separate Folder** on, the export produces the VPK and one `<folder>/` with `game.pck` and `logs/`; copy that whole folder to `ux0:data/`. All five startup and runtime logs go to `ux0:data/<folder>/logs/`, and a missing external PCK is reported instead of starting an empty project.
- **Native GXM 3D fixes:** Sprite3D, AnimatedSprite3D and Label3D updates are written at draw time after the previous frame finishes, surfaces on the CPU fallback path join the sorted transparent pass, and custom AABBs reset correctly. Thanks to [jeeve-javari](https://github.com/jeeve-javari) for the investigation and fixes.
- **Faster 2D canvas:** texture lookups are cached across draws; in the mixed-texture benchmark canvas CPU time dropped from 5.5–6.5 ms to 3.1–4.0 ms per frame. The project's startup V-Sync mode is honoured.
- **Experimental shader compiler (off by default):** **Rendering > Shader Compiler** can compile translated CanvasItem shaders on the console with vitaShaRK and the user's own `libshacccg.suprx` (never bundled). Simple Cg programs compile on hardware, translated CanvasItem shaders do not yet; keep it on `disabled` for releases.
- **v0.3 self test:** [`platform/vita/tests/v0_3_selftest`](platform/vita/tests/v0_3_selftest) is one VPK that runs the renderer benchmark, the GXM 3D feature test and the v0.3 showcase (PCK prefetch comparison and audio) by itself, then writes a report to `ux0:data/g4v03selftest/logs/`.

**Upgrading from v0.2:** re-export your projects with the v0.3 editor. Games with a forked loader (their own `gxm_bridge.c` / `default_dynlib.c`) must add the `vita_gxm_texture_readback_supported` and `vita_gxm_texture_read` imports, or they abort at boot. The v0.2 changes are listed in the [v0.2 release](https://github.com/WolffsRoom/godot4-psvita/releases/tag/v0.2).

The 3D renderer is still experimental. Compatibility and performance must be validated on real PS Vita hardware for each project.

---

<a id="desktop-editors-with-ps-vita-export"></a>
<h2 align="center"><img src="docs/images/headings/light/desktop-editors-with-ps-vita-export.png#gh-light-mode-only" alt="Desktop editors with PS Vita export" width="900"><img src="docs/images/headings/dark/desktop-editors-with-ps-vita-export.png#gh-dark-mode-only" alt="Desktop editors with PS Vita export" width="900"></h2>

Starting with v0.3, the distribution set includes portable editors for Windows x64 (**`Godot4Vita.exe`**), Linux x86_64 (**`Godot4Vita`**) and universal macOS (**`Godot4Vita.app`**, Intel + Apple Silicon). PS Vita appears in **Project > Export > Add…** for every project, without installing an addon, Python, WSL or VitaSDK.

<p align="center">
  <img src="docs/images/export_dialog.png" alt="PS Vita export preset in the Godot editor" width="900">
</p>

<a id="how-the-export-platform-was-integrated"></a>
<h3 align="center"><img src="docs/images/headings/light/how-the-export-platform-was-integrated.png#gh-light-mode-only" alt="How the export platform was integrated" width="720"><img src="docs/images/headings/dark/how-the-export-platform-was-integrated.png#gh-dark-mode-only" alt="How the export platform was integrated" width="720"></h3>

- **`modules/vita_editor`** is a small engine module compiled into the desktop editors. At startup it registers a native `EditorPlugin` that loads three scripts from the portable `vita/` folder: the export platform (`platform.gd`, an `EditorExportPlatformExtension`), an inspector plugin (`defaults_inspector.gd`) and the trophy panel (`trophy_panel.gd`). On Windows and Linux that folder is beside the executable; on macOS it is under `Godot4Vita.app/Contents/MacOS`. Keeping the logic outside the binary lets the export pipeline be updated without recompiling the editor.
- The same scripts also work as a classic addon (`addons/psvita`) for the official 4.8-dev7 editor. When the native plugin is present, the addon detects it and does not register a second platform.
- **Preset validation** checks the title, a 9-character Title ID, version `NN.NN`, the Compatibility renderer, a 960 × 544 viewport, the worker-thread count, the script export mode (text scripts) and the presence of the template. **Prepare settings for PS Vita** writes the required Vita overrides into the project; **Apply PS Vita defaults** restores the default images and the `a5` LiveArea.
- **Export** uses Godot's own resource exporter, so scenes are remapped and textures, fonts and audio are taken from `.godot/imported`. The Vita never imports assets. The runtime template (`vita/templates/vita_release.zip`) contains the loader, `libgodot.so`, the boot animation and a manifest with SHA-256 hashes; hashes are verified before packaging, and the destination VPK is only replaced after a successful build.
- `PARAM.SFO`, the LiveArea XML and the VPK are generated in GDScript, with no external tools. Export is always Release; **Export With Debug** is accepted but produces a Release package.

<a id="export-options"></a>
<h3 align="center"><img src="docs/images/headings/light/export-options.png#gh-light-mode-only" alt="Export options" width="720"><img src="docs/images/headings/dark/export-options.png#gh-dark-mode-only" alt="Export options" width="720"></h3>

| Option | Effect |
|---|---|
| **Data > Separate Folder** (default on) | Produces `Game.vpk` and a sibling `<Folder Name>/` containing only `game.pck` and an empty `logs/` directory. Install the VPK normally and copy that complete folder to `ux0:data/`. Re-installing a large game no longer requires rebuilding a huge VPK. Turn it off to put everything inside the VPK. Earlier exports are kept with a `.previous-…` suffix. |
| **Data > Package Format** | `PCK` (default, one `game.pck`) or loose files under `game_data`, useful for testing or patching. |
| **Performance > CapUnlocker** | `disabled`, `optional` (uses the fourth CPU core when the CapUnlocker plugin is installed) or `required` (shows instructions and exits when missing). |
| **Performance > PCK Prefetch** (default on) | With CapUnlocker available, reads ahead sequential `game.pck` reads on the fourth core. Has no effect without CapUnlocker or with loose files. Its counters are written to `godot_stderr.log` when the game exits. |
| **Textures > GPU Format** | `RGBA4444` (default, half the GPU memory and transfer size) or `RGBA8888` (full precision for gradients and soft alpha). The conversion happens when the loader uploads each texture; project files are not changed. |
| **Rendering > Shader Compiler** | `disabled` (default), `safe` or `experimental`. Experimental on-console compilation of translated CanvasItem shaders; needs the user's own `ur0:data/libshacccg.suprx`. Keep `disabled` for releases. |
| **LiveArea > Style** | The `template.xml` layout, with visual previews (see below). |
| **Application** | Title, Title ID and version written to `PARAM.SFO`. |
| **Custom Template / Assets** | Optional custom runtime template and 8-bit indexed PNG images: icon 128 × 128, background 840 × 500 and startup button 280 × 158. Empty fields use the bundled Godot Vita images. |

<p align="center">
  <img src="docs/images/export_options.png" alt="PS Vita export options" width="900">
</p>

<a id="projects-opened-in-the-editor"></a>
<h3 align="center"><img src="docs/images/headings/light/projects-opened-in-the-editor.png#gh-light-mode-only" alt="Projects opened in the editor" width="720"><img src="docs/images/headings/dark/projects-opened-in-the-editor.png#gh-dark-mode-only" alt="Projects opened in the editor" width="720"></h3>

The same editor opens and exports the ported games. These projects were adapted for the Vita runtime (960 × 544 viewport, Compatibility renderer, PS Vita preset) and open normally on the PC:

<p align="center">
  <img src="docs/images/editor_dodge_the_creeps.png" alt="Dodge the Creeps open in Godot4Vita" width="900">
  <br><em>Dodge the Creeps (2D, the engine's first test game)</em>
</p>
<p align="center">
  <img src="docs/images/editor_tenebrarium.png" alt="Tenebrarium open in Godot4Vita" width="900">
  <br><em>Tenebrarium (2D, native GXM canvas with NinePatch and polygons)</em>
</p>
<p align="center">
  <img src="docs/images/editor_overburden.png" alt="Overburden open in Godot4Vita" width="900">
  <br><em>OVERBURDEN (first 3D port, experimental GXM 3D)</em>
</p>

<a id="example-export"></a>
<h3 align="center"><img src="docs/images/headings/light/example-export.png#gh-light-mode-only" alt="Example export" width="720"><img src="docs/images/headings/dark/example-export.png#gh-dark-mode-only" alt="Example export" width="720"></h3>

[`examples/vita_export`](examples/vita_export) contains a minimal project, the `Exemplo.vpk` exported from it and its `ux0:data/exemplovita` data folder. Use it as a reference for the expected VPK and data layout, or install it to check that a Vita is ready for this runtime.

For example, a preset with Title ID `SPME40001`, Folder Name `splitmemories`, PCK format and **Separate Folder** enabled produces:

```text
SplitMemories.vpk
splitmemories/
├─ game.pck
└─ logs/
```

After installing the VPK and copying the sibling folder, the Vita layout is:

```text
ux0:app/SPME40001/
ux0:data/splitmemories/
├─ game.pck
└─ logs/
   ├─ godot_diag.log
   ├─ godot_loader.log
   ├─ godot_engine.log
   ├─ godot_stdout.log
   └─ godot_stderr.log
```

---

<a id="livearea-template-selection-with-previews"></a>
<h2 align="center"><img src="docs/images/headings/light/livearea-template-selection-with-previews.png#gh-light-mode-only" alt="LiveArea template selection with previews" width="900"><img src="docs/images/headings/dark/livearea-template-selection-with-previews.png#gh-dark-mode-only" alt="LiveArea template selection with previews" width="900"></h2>

The LiveArea is the Vita home screen page of a game. Its layout is defined by `sce_sys/livearea/contents/template.xml`. The export preset exposes the **LiveArea > Style** list (`a1`–`a5` for games, plus the other system layouts for reference) and **Show template previews**, a horizontally scrolling strip with a picture of each layout, so the right `template.xml` can be chosen without guessing.

<p align="center">
  <img src="docs/images/livearea_previews.png" alt="LiveArea template previews in the export dialog" width="900">
</p>

- The exporter writes a `template.xml` matching the selected style, with the background and startup images, and validates that game styles are used for games.
- Previews come from PSDevWiki (GFDL 1.2, see `previews/ATTRIBUTION.md`) and are shipped with the editor.
- Icon, background and startup images must be **8-bit indexed PNG** (palette PNG, not RGB/RGBA) with exactly the sizes of the default files: `icon0.png` 128 × 128, `bg0.png` 840 × 500 and `startup.png` 280 × 158. Use the bundled defaults in `vita/defaults/` as the format reference; the exporter rejects images that do not match.

---


<a id="default-game-loading-screen"></a>
<h2 align="center"><img src="docs/images/headings/light/default-game-loading-screen.png#gh-light-mode-only" alt="Default game loading screen" width="900"><img src="docs/images/headings/dark/default-game-loading-screen.png#gh-dark-mode-only" alt="Default game loading screen" width="900"></h2>

Every game exported with this engine opens with the same native loading animation. After the LiveArea `pic0`, the Vita loader shows this 960 × 544 animation **while `libgodot.so` is being loaded and relocated**, before the engine itself exists. It replaces the black screen that used to last several seconds.

<p align="center">
  <img src="docs/images/godot_vita_loading.gif" alt="Godot 4 Vita loading animation" width="720">
</p>

How it works:

- The animation is adapted from Godot's official `custom_splash_screen` demo (MIT). It was rendered offline into a **DVAN** sequence: 180 PNG frames, 30 FPS, six seconds (`platform/vita/loader/boot_assets/custom_splash_960x544.dat`, packaged as `app0:boot_anim.dat`).
- The loader does not run GDScript or Godot resources at that point, so the animation is drawn by plain C code straight to a CPU framebuffer with `sceDisplaySetFrameBuf`, without `vita2d_init`.
- **Two decoder threads** (cores 1 and 2) decode PNG frames into a ring of four CDRAM buffers, while core 0 keeps loading the engine. A presenter shows frames strictly in order at up to 30 FPS (one decoder used to reach only ~15–20 FPS).
- The first cycle always completes. When the engine is ready, the display is blanked, the buffers are released and Godot's GXM renderer takes over.
- Godot's own project boot splash (`application/boot_splash`) is then drawn by the GXM renderer while scripts and the main scene load, instead of a black screen.
- The canonical animation is part of the export template; game-specific animations are refused by the template builder. Diagnostic builds can disable it with `-DVITA_BOOT_ANIMATION:FILEPATH=OFF`.

---

<a id="ps-vita-trophies-in-development"></a>
<h2 align="center"><img src="docs/images/headings/light/ps-vita-trophies-in-development.png#gh-light-mode-only" alt="PS Vita trophies - in development" width="900"><img src="docs/images/headings/dark/ps-vita-trophies-in-development.png#gh-dark-mode-only" alt="PS Vita trophies - in development" width="900"></h2>

A **PS Vita Trophies** tab is added to the editor's bottom panel. It builds a real trophy package for the VPK.

<p align="center">
  <img src="docs/images/trophies_set.png" alt="Trophy set configuration" width="49%">
  <img src="docs/images/trophies_list.png" alt="Trophy list editor" width="49%">
</p>

1. **Set**: enables trophies in the VPK and sets the title, description and Communication ID (defaults to the Title ID + `_00`).
2. **Import Steam**: imports a game's achievements from the Steam Web API (`GetSchemaForGame/v2`) with a user key, or from a saved JSON response. Names, descriptions, hidden flags and icons are imported; re-importing keeps existing IDs and edits. The key is only kept for the session.
3. **Trophies**: edit each trophy's key, name, description, grade (Bronze/Silver/Gold/Platinum), visibility and icon, or add trophies manually.

**Generate base files + TRP** writes `vita_trophies/` in the project (`TROPCONF.SFM`, `TROP.SFM`, 8-bit PNG icons at 320 × 176 and 240 × 240, an achievement-to-trophy map) and a **TRP v2** container (64-byte big-endian entries, 16-byte aligned data, SHA-1). The exporter regenerates the TRP and places it at `sce_sys/trophy/<COMMUNICATION_ID>/TROPHY.TRP` in both data modes. Packages are unsigned and intended for [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm).

> [!NOTE]
> Status: the editor panel, Steam schema import, PNG-8 conversion, TRP generation and VPK packaging are implemented and tested on Windows. **The runtime unlock bridge (`sceNpTrophy`) is not implemented yet**, so games cannot unlock trophies in this release.

---

<a id="runtime-architecture"></a>
<h2 align="center"><img src="docs/images/headings/light/runtime-architecture.png#gh-light-mode-only" alt="Runtime architecture" width="900"><img src="docs/images/headings/dark/runtime-architecture.png#gh-dark-mode-only" alt="Runtime architecture" width="900"></h2>

```
eboot.bin (loader, C)                      libgodot.so (Godot 4.8-dev7, C++)
├─ boot animation (2 decoder threads)      ├─ OS_Vita / DisplayServerVita
├─ ELF loader + relocations (so_util)      ├─ RasterizerGXMVita (2D canvas, 3D scene)
├─ default_dynlib: SDK import table        ├─ AudioDriverVita (SceAudio)
├─ GXM bridge (vita2d + GXM programs)  ◄───┤ JoypadVita + front touch
├─ CapUnlocker probe / logs                └─ godot_vita.cpp entry: data folder + game.pck
└─ game_data/  or  ux0:data/<folder>/
```

- **Why a shared library:** the engine is built once as a PIC `libgodot.so` with unresolved SDK imports. The loader resolves those imports from its own table (`default_dynlib.c`), applies relocations and jumps into Godot. This avoids linking the whole engine into one huge eboot and lets the same runtime be reused by every game.
- **Memory:** the package requests the extended application budget (`ATTRIBUTE2=12`, about 365 MiB of user memory), a large newlib heap for Godot, and leaves CDRAM to the GPU (textures and the 3D mesh arena). Textures keep no RAM copy after upload. Free memory is logged periodically (`[vita-memory]`).
- **Clocks:** CPU 444 MHz, bus 222 MHz, GPU 222 MHz.
- **Stability:** a `WorkerThreadPool` out-of-range crash, decoded from a real Vita coredump, was fixed; projects use two worker threads. A PSP2 coredump analyzer is in `platform/vita/tools/analyze_psp2_core.py`.

---

<a id="native-gxm-2d-renderer"></a>
<h2 align="center"><img src="docs/images/headings/light/native-gxm-2d-renderer.png#gh-light-mode-only" alt="Native GXM 2D renderer" width="900"><img src="docs/images/headings/dark/native-gxm-2d-renderer.png#gh-dark-mode-only" alt="Native GXM 2D renderer" width="900"></h2>

Godot's Compatibility renderer relies on GLES3 shaders that the Vita's shader compiler cannot handle reliably. Instead, `rasterizer_gxm_vita.cpp` + `gxm_canvas_vita.inc` translate Godot **CanvasItem** commands directly into GXM draws through a pinned [libvita2d](https://github.com/xerpi/libvita2d) context. No GLES shaders are used for 2D.

Implemented and validated in real games:

- Rectangles, sprites, atlas/texture regions, flips, transposes, transforms, modulation and tinting, clipping (`clip_children`, `clip_ignore`).
- **NinePatch** (StyleBoxTexture panels), **polygons** (StyleBoxFlat, `draw_circle`, `draw_polyline`), primitives and lines, tiled rectangles.
- Bitmap/atlas fonts and the bundled default font (Lato).
- **SubViewport render targets**: an offscreen GXM scene is rendered before the main scene and used as a texture (used for Tenebrarium's magnifier).
- **Draw batching**: consecutive quads that share texture, filter and tint are merged into one draw; redundant clip changes are skipped. Per-frame statistics are logged as `[gxm2d-perf]`.
- A 4 MiB vertex pool (the vita2d default of 1 MiB silently dropped draws in tile-heavy scenes).
- **CPU/GPU overlap**: the CPU builds the next frame (scripts, physics) while the GPU renders the current one; vertices and retired textures are released only when that frame is done.
- Textures uploaded as RGBA4444 or RGBA8888 (see export options), with a 64 MiB texture budget.
- Viewport scaling to 960 × 544, optional aspect preservation (`rendering/vita/keep_aspect`) and project boot-splash display.

Validated on hardware with [Dodge the Creeps](https://github.com/WolffsRoom/DodgeTheCreeps-PSVita), [Ambidextro](https://github.com/WolffsRoom/Ambidextro-Vita), Deltarune Lightners Live Plus and [Tenebrarium](https://github.com/WolffsRoom/TenebrariumVita).

---

<a id="experimental-gxm-3d-renderer"></a>
<h2 align="center"><img src="docs/images/headings/light/experimental-gxm-3d-renderer.png#gh-light-mode-only" alt="Experimental GXM 3D renderer" width="900"><img src="docs/images/headings/dark/experimental-gxm-3d-renderer.png#gh-dark-mode-only" alt="Experimental GXM 3D renderer" width="900"></h2>

`rasterizer_scene_gxm_vita.inc` (built into `libgodot_gxm3d.so`, enabled at run time by `gxm3d.cfg`) draws Godot **MeshInstance3D** scenes with GXM, sharing the 2D canvas for UI. It is used by the Overburden port and by the Buckshot Roulette validation.

- Static and skinned meshes (CPU skinning), textured materials with alpha, a 24 MiB mesh arena in CDRAM, depth testing.
- Sprite3D, AnimatedSprite3D and Label3D, with frame, text and tint updates written at draw time; sorted transparency, including surfaces drawn on the CPU fallback path.
- Per-vertex lighting in a second multiplicative pass, light flares, additive blending, decals without depth writes.
- Distance and screen-size culling with hysteresis (`gxm_camera_lod.h`), a configurable triangle budget and distance darkening.
- Tuning through project settings: `rendering/vita/triangle_budget`, `vertex_lighting`, `per_object_lighting`, `light_floor`, `light_flares`, `distance_darkening`, `shadow_rays`, `brightness`.

Not available yet: real-time shadow maps, fog, screen-space effects, custom spatial shaders, post-processing and billboard modes for Sprite3D/Label3D.

---

<a id="audio-input-memory-and-data-loading"></a>
<h2 align="center"><img src="docs/images/headings/light/audio-input-memory-and-data-loading.png#gh-light-mode-only" alt="Audio, input, memory and data loading" width="900"><img src="docs/images/headings/dark/audio-input-memory-and-data-loading.png#gh-dark-mode-only" alt="Audio, input, memory and data loading" width="900"></h2>

- **Audio:** Godot's AudioServer mixes as usual; the Vita driver sends PCM16 to SceAudio. The default `audio/vita/output_mode="godot3"` reproduces the layout of the Godot 3 Vita driver that plays without distortion on hardware (BGM port, project mix rate, 512-frame blocks). `main48` keeps the earlier 48 kHz / 2048-frame layout. See [AUDIO_BACKEND.md](platform/vita/AUDIO_BACKEND.md).
- **Input:** D-pad, both analog sticks, face buttons, shoulders, START/SELECT as Godot joypad 0, plus **front touch screen** events.
- **Storage I/O:** with CapUnlocker and **PCK Prefetch**, sequential `game.pck` reads are served from a read-ahead buffer filled on the fourth core (`[vita-io]` lines in the log).
- **Data loading:** the runtime reads `app0:game_data_folder.cfg` and mounts `ux0:data/<folder>/game.pck` with `--main-pack`. The legacy `<folder>/game_data/game.pck` and loose `<folder>/game_data/` layouts remain readable. Every loose file on `ux0:` costs a directory lookup (about 150 ms measured per resource), so one pack loads much faster. All five startup/runtime logs are written to `ux0:data/<folder>/logs/`.

---

<a id="games-running-on-this-engine"></a>
<h2 align="center"><img src="docs/images/headings/light/games-running-on-this-engine.png#gh-light-mode-only" alt="Games running on this engine" width="900"><img src="docs/images/headings/dark/games-running-on-this-engine.png#gh-dark-mode-only" alt="Games running on this engine" width="900"></h2>

The clips below were recorded directly from the local Godot project builds. They show the projects running on the desktop editor/runtime, not Vita emulation; hardware status is described under each game.

<details>
<summary><b>View games and gameplay previews</b></summary>

<p align="center">
  <img src="docs/images/games/showcase-slider.gif" alt="Animated Godot4Vita game showcase" width="720">
</p>

<a id="dodge-the-creeps"></a>
<h3 align="center"><a href="https://github.com/WolffsRoom/DodgeTheCreeps-PSVita"><img src="docs/images/headings/light/dodge-the-creeps.png#gh-light-mode-only" alt="Dodge the Creeps" width="600"><img src="docs/images/headings/dark/dodge-the-creeps.png#gh-dark-mode-only" alt="Dodge the Creeps" width="600"></a></h3>

<p align="center"><a href="https://github.com/WolffsRoom/DodgeTheCreeps-PSVita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="Dodge the Creeps repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="Dodge the Creeps repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/dodge-the-creeps.gif" alt="Dodge the Creeps running on Godot4Vita" width="640">
</p>

**2D - Godot's official demo.** The first game on the engine. Gameplay, collisions, HUD, audio and controls are confirmed on a physical Vita.

<a id="ambidextro"></a>
<h3 align="center"><a href="https://github.com/WolffsRoom/Ambidextro-Vita"><img src="docs/images/headings/light/ambidextro.png#gh-light-mode-only" alt="Ambidextro" width="600"><img src="docs/images/headings/dark/ambidextro.png#gh-dark-mode-only" alt="Ambidextro" width="600"></a></h3>

<p align="center"><a href="https://github.com/WolffsRoom/Ambidextro-Vita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="Ambidextro repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="Ambidextro repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/ambidextro.gif" alt="Ambidextro running on Godot4Vita" width="640">
</p>

**2D commercial game.** Beta release; playable on hardware with the native GXM 2D renderer.

<a id="deltarune-lightners-live-plus"></a>
<h3 align="center"><a href="https://github.com/WolffsRoom/DeltaruneLightnersVita"><img src="docs/images/headings/light/deltarune-lightners-live-plus.png#gh-light-mode-only" alt="Deltarune Lightners Live Plus" width="600"><img src="docs/images/headings/dark/deltarune-lightners-live-plus.png#gh-dark-mode-only" alt="Deltarune Lightners Live Plus" width="600"></a></h3>

<p align="center"><a href="https://github.com/WolffsRoom/DeltaruneLightnersVita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="Deltarune Lightners Live Plus repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="Deltarune Lightners Live Plus repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/deltarune-lightners-live-plus.gif" alt="Deltarune Lightners Live Plus running on Godot4Vita" width="640">
</p>

**2D fan game.** Playable on hardware; v1.0 is available and runs at 60 FPS.

<a id="tenebrarium"></a>
<h3 align="center"><a href="https://github.com/WolffsRoom/TenebrariumVita"><img src="docs/images/headings/light/tenebrarium.png#gh-light-mode-only" alt="Tenebrarium" width="600"><img src="docs/images/headings/dark/tenebrarium.png#gh-dark-mode-only" alt="Tenebrarium" width="600"></a></h3>

<p align="center"><a href="https://github.com/WolffsRoom/TenebrariumVita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="Tenebrarium repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="Tenebrarium repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/tenebrarium.gif" alt="Tenebrarium running on Godot4Vita" width="640">
</p>

**2D.** Alpha running on hardware. The port drove NinePatch, polygon, SubViewport, batching and touch support in the native renderer.

<a id="overburden"></a>
<h3 align="center"><a href="https://github.com/WolffsRoom/OVERBURDEN-Vita"><img src="docs/images/headings/light/overburden.png#gh-light-mode-only" alt="OVERBURDEN" width="600"><img src="docs/images/headings/dark/overburden.png#gh-dark-mode-only" alt="OVERBURDEN" width="600"></a></h3>

<p align="center"><a href="https://github.com/WolffsRoom/OVERBURDEN-Vita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="OVERBURDEN repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="OVERBURDEN repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/overburden.gif" alt="OVERBURDEN running on Godot4Vita" width="640">
</p>

**First 3D game.** The full game is playable on hardware at approximately 30 FPS with the experimental GXM 3D renderer.

<a id="buckshot-roulette"></a>
<h3 align="center"><img src="docs/images/headings/light/buckshot-roulette.png#gh-light-mode-only" alt="Buckshot Roulette" width="600"><img src="docs/images/headings/dark/buckshot-roulette.png#gh-dark-mode-only" alt="Buckshot Roulette" width="600"></h3>

<p align="center">
  <img src="docs/images/games/buckshot-roulette.gif" alt="Buckshot Roulette running on Godot4Vita" width="640">
</p>

**3D validation project.** It boots and its main menu and options work. Gameplay does not start yet because of the complexity of its 3D scene.

<a id="lantern-crossing"></a>
<h3 align="center"><a href="https://github.com/jeeve-javari/lantern-crossing-vita"><img src="docs/images/headings/light/lantern-crossing.png#gh-light-mode-only" alt="Lantern Crossing" width="600"><img src="docs/images/headings/dark/lantern-crossing.png#gh-dark-mode-only" alt="Lantern Crossing" width="600"></a></h3>

<p align="center"><a href="https://github.com/jeeve-javari/lantern-crossing-vita"><img src="docs/images/github-mark-light.svg#gh-light-mode-only" width="32" alt="Lantern Crossing repository on GitHub"><img src="docs/images/github-mark-dark.svg#gh-dark-mode-only" width="32" alt="Lantern Crossing repository on GitHub"></a></p>

<p align="center">
  <img src="docs/images/games/lantern-crossing.gif" alt="Lantern Crossing running on Godot4Vita" width="640">
</p>

**3D.** A PS Vita port by [jeeve-javari](https://github.com/jeeve-javari), using the experimental GXM 3D renderer and Vita-specific scene adaptations.

</details>

---

<a id="download-and-quick-start"></a>
<h2 align="center"><img src="docs/images/headings/light/download-and-quick-start.png#gh-light-mode-only" alt="Download and quick start" width="900"><img src="docs/images/headings/dark/download-and-quick-start.png#gh-dark-mode-only" alt="Download and quick start" width="900"></h2>

1. Download the ZIP for your system from the [latest release](https://github.com/WolffsRoom/godot4-psvita/releases/latest): **Windows x64**, **Linux x86_64** or **macOS universal**. Extract the entire folder; do not move the executable or `.app` away from its bundled `vita/` support files.
2. Open or create a project. In **Project > Export > Add…** choose **PS Vita** and click **Prepare settings for PS Vita**.
3. Set the title, a unique 9-character Title ID and the version, choose the LiveArea style and the data folder name.
4. Click **Export Project** and save the `.vpk`.
5. On the Vita (HENkaku/Ensō with kubridge installed), install the VPK with VitaShell and copy the generated data folder to `ux0:data/`. Install [CapUnlocker](https://github.com/GrapheneCt/CapUnlocker) to enable the fourth CPU core and the PCK prefetch (optional).

The PS Vita export and trophy panels are currently labelled in Portuguese (for example **Preparar configurações para PS Vita**, **Mostrar prévias dos modelos**, **Troféus PS Vita**). The `Exemplo/` project in the release is a ready-to-export example. Detailed Portuguese guides are included: `LEIA-ME.md`, `TROFEUS.md`, `RGBA4444.md`.

---

<a id="limitations"></a>
<h2 align="center"><img src="docs/images/headings/light/limitations.png#gh-light-mode-only" alt="Limitations" width="900"><img src="docs/images/headings/dark/limitations.png#gh-dark-mode-only" alt="Limitations" width="900"></h2>

- Canvas 2D is a subset: CanvasItem shaders/materials, CanvasGroup effects, GPU particles and some text modes are not rendered (unsupported materials fall back to unshaded drawing).
- 3D is experimental (see above); performance and memory must be checked per game. Many animated Sprite3D or Label3D nodes whose text changes every frame are expensive on the CPU (24 live Label3D took about 120 ms per frame in the self test).
- The shader compiler is experimental and off by default. Only fragment CanvasItem shaders are translated (no `vertex()`, `varying`, `light()`, matrices or Light2D); check every shader on hardware before shipping with it on.
- No C#, GDExtension or remote debugging on the Vita. Scripts are exported as text.
- The runtime is pinned to **Godot 4.8-dev7**; projects from other 4.x versions usually open after conversion, but the template is not interchangeable with other engine builds.
- Trophies are packaged but not unlocked at run time yet.
- The desktop editor uses the host Compatibility renderer; what you see on the computer is not a Vita emulator.

---

<a id="building-from-source"></a>
<h2 align="center"><img src="docs/images/headings/light/building-from-source.png#gh-light-mode-only" alt="Building from source" width="900"><img src="docs/images/headings/dark/building-from-source.png#gh-dark-mode-only" alt="Building from source" width="900"></h2>

**Runtime requirements:** Linux/WSL, [VitaSDK](https://vitasdk.org), Python 3, SCons, CMake and the patched [VitaGL](https://github.com/Rinnegatamante/vitagl) build described in [platform/vita/vitagl](platform/vita/vitagl/README.md). The Windows editor additionally needs MinGW-w64 (POSIX threads); Linux builds natively; the universal macOS editor must be built on macOS with Xcode command-line tools.

Runtime, loader and export template (WSL):

```bash
export VITASDK=/usr/local/vitasdk
platform/vita/tools/build_release_template.sh /path/to/vitagl /path/to/output
# -> libgodot.so, loader/godot_loader.vpk, vita_release.zip
```

Windows editor (WSL with MinGW), then assemble the portable folder (Windows Python):

```bash
platform/vita/tools/build_windows_editor.sh
python platform/vita/tools/package_windows_editor.py
python platform/vita/tools/archive_windows_editor.py
```

Linux x86_64 editor and portable ZIP:

```bash
platform/vita/tools/build_linux_editor.sh "$PWD/_build/editor-linux"
python platform/vita/tools/package_editor_distribution.py --platform linux --arch x86_64 --payload _build/editor-linux/Godot4Vita --support /path/to/portable-support --output releases/Godot4Vita-v0.4-Linux-x86_64.zip
```

Universal macOS editor (Intel + Apple Silicon) and portable ZIP:

```bash
platform/vita/tools/build_macos_editor.sh "$PWD/_build/editor-macos"
python platform/vita/tools/package_editor_distribution.py --platform macos --arch universal --payload _build/editor-macos/Godot4Vita.app --support /path/to/portable-support --output releases/Godot4Vita-v0.4-macOS-universal.zip
```

`portable-support` is the extracted editor distribution containing `vita/templates/vita_release.zip`. Linux display drivers, the Compatibility fallback and validation are described in [INTEGRATED_LINUX.md](platform/vita/editor/INTEGRATED_LINUX.md). Without an argument the build scripts write to `../_build/` beside the checkout. The **Godot4Vita editor distributions** workflow builds the Linux editor on Ubuntu 22.04 and the macOS editor on macOS 15, exports a sample project to a VPK with each, and publishes checksummed artifacts for validation before a release.

See [BUILDING.md](platform/vita/BUILDING.md), [INTEGRATED_WINDOWS.md](platform/vita/editor/INTEGRATED_WINDOWS.md) and [GXM_BACKEND.md](platform/vita/GXM_BACKEND.md).

---

<a id="repository-structure"></a>
<h2 align="center"><img src="docs/images/headings/light/repository-structure.png#gh-light-mode-only" alt="Repository structure" width="900"><img src="docs/images/headings/dark/repository-structure.png#gh-dark-mode-only" alt="Repository structure" width="900"></h2>

| Path | Purpose |
|---|---|
| `platform/vita/` | Vita OS, display, input, audio and file access |
| `platform/vita/rasterizer_gxm_vita.cpp`, `gxm_canvas_vita.inc` | Native GXM 2D renderer |
| `platform/vita/rasterizer_scene_gxm_vita.inc`, `godot_vita_gxm3d.cpp` | Experimental GXM 3D renderer and its entry point |
| `platform/vita/loader/` | Loader, ELF relocation, SDK import table, GXM bridge, boot animation |
| `platform/vita/editor/addons/psvita/` | Export platform, LiveArea previews, trophy tools (GDScript) |
| `modules/vita_editor/` | Native editor plugin that registers PS Vita in the desktop editors |
| `platform/vita/tools/` | Build, packaging, template, validation and coredump tools |
| `platform/vita/tests/` | Test projects: ColorRect, canvas, 3D mesh, Dodge the Creeps, renderer benchmark, GXM 3D feature test, v0.2/v0.3 showcases and the self test (v0.4) |

---


<a id="contributors"></a>
<p align="center">
  <a href="https://github.com/WolffsRoom/godot4-psvita/graphs/contributors">
    <img src="docs/images/headings/light/contributors.png#gh-light-mode-only" alt="Contributors" width="720">
    <img src="docs/images/headings/dark/contributors.png#gh-dark-mode-only" alt="Contributors" width="720">
  </a>
  <br>
  <sub>People who have contributed code and project improvements to Godot4Vita.</sub>
  <br>
  <br>
  <a href="https://github.com/WolffsRoom/godot4-psvita/graphs/contributors">
    <img src="https://contrib.rocks/image?repo=WolffsRoom/godot4-psvita" alt="Godot4Vita contributors">
  </a>
  <br>
  <sub><a href="https://github.com/WolffsRoom/godot4-psvita/graphs/contributors">View all contributors</a></sub>
</p>

---

<a id="credits"></a>
<h2 align="center"><img src="docs/images/headings/light/credits.png#gh-light-mode-only" alt="Credits" width="900"><img src="docs/images/headings/dark/credits.png#gh-dark-mode-only" alt="Credits" width="900"></h2>

- [Godot Engine](https://github.com/godotengine/godot) for upstream engine ([README.godot.md](README.godot.md)); loading animation adapted from the official `custom_splash_screen` demo.
- [VitaSDK](https://vitasdk.org), [VitaGL](https://github.com/Rinnegatamante/vitagl), [libvita2d](https://github.com/xerpi/libvita2d), [kuBridge](https://github.com/TheOfficialFloW/kuBridge), [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm).
- [SonicMastr/godot-vita](https://github.com/SonicMastr/godot-vita) for Godot 3.x Vita port reference.
- [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) for on-console shader compilation, and [CapUnlocker](https://github.com/GrapheneCt/CapUnlocker) for the fourth CPU core.
- [jeeve-javari](https://github.com/jeeve-javari) for the GXM 3D fixes ported in v0.3.
- LiveArea layout previews: [PSDevWiki](https://www.psdevwiki.com/vita/) (GFDL 1.2).

_Godot engine code and port additions are provided under the [MIT license](LICENSE.txt); third-party components retain their respective licenses._
