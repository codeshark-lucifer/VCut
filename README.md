# VCut

**VCut** is a fast, lightweight desktop video editor inspired by CapCut, built in **C++20** with **Dear ImGui (Docking)**, **SDL3**, **OpenGL 3.3**, **FFmpeg**, **FreeType2**, and **HarfBuzz**.

---

## Features

- **Media Bin, Complex Text, Shapes & Subtitles**
  - Import video (`.mp4`, `.mov`, `.mkv`, `.webm`, `.avi`), audio (`.mp3`, `.wav`, `.aac`, `.flac`, `.ogg`), images (`.png`, `.jpg`, `.bmp`), and `.srt` subtitles via native file dialog or OS drag-and-drop.
  - One-click **+ Text** overlay clips powered by **HarfBuzz + FreeType2** with proper OpenType complex-script shaping (including Khmer subscripts/split vowels and automatic script font fallback), style presets (`Sub`, `Outline`, `Neon`, `Badge`, `Clean`), font & alignment selectors, stroked text outlines, soft neon glow, bordered rounded boxes, and drop shadows.
  - One-click **+ Shape** vector overlay clips (**Rectangle**, **Circle / Ellipse**, **Triangle**, **Star**, **Arrow**) with customizable width/height, corner radius, **fill color & opacity**, **border color, border width & opacity**, drop shadow, and interactive Preview drag/resize handles.
  - Automatic scene thumbnail extraction (skipping black fade-in frames), media type badges, and duration/resolution metadata.
- **Multi-Track Non-Linear Timeline**
  - Multiple video (`Video 1`, `Video 2`, ...) and audio (`Audio 1`, `Audio 2`, ...) tracks with per-track **Mute**, **Hide**, **Move Up/Down**, add, and delete controls.
  - Switch between **Select (`V`)**, **Razor (`C`)** (click anywhere on a clip to slice), and **Hand (`H`)** pan tools.
  - Multi-clip selection: **marquee box-select** on empty timeline space (`Ctrl`/`Shift` drag to add), **`Ctrl+Click`** to toggle, **`Shift+Click`** for range selection, **`Ctrl+A`** to select all, plus synchronized **group Move**, **Copy/Paste/Duplicate (`Ctrl+C`/`Ctrl+V`/`Ctrl+D`)**, **Split (`S`/`Ctrl+B`)**, **Mute**, **Delete (`Del`)**, and **Ripple Delete (`Shift+Del`)**.
  - Drag-and-drop assets from Media Bin, trim edges, magnetic snapping, smooth horizontal/vertical panning (Middle/Right-drag, `Alt+Left-drag`, `Hand (H)` tool, mouse wheel, bottom scrollbar), and cursor-anchored zoom (`Ctrl + Mouse Wheel`).
- **Visual Transforms, Color Grading, Chroma Key & Transitions**
  - **Transform, Framing & Picture-in-Picture**: per-clip **Fit (Contain) / Fill (Cover)** framing, **Scale (`10%–400%`)**, **Pos X / Pos Y**, **Opacity (`0%–100%`)**, **Video Fade In / Out**, plus **interactive drag and corner resize handles** directly in the Preview canvas.
  - **Speed Control (`0.25x–4.0x`)**: adjust clip playback speed for both video and audio while preserving non-overlapping timeline layout.
  - **Color & Filters**: per-clip **Brightness**, **Contrast**, **Saturation**, **Vignette**, and **Black & White** toggle.
  - **Chroma Key (Green Screen)**: key color picker with **Similarity**, **Edge Blend**, and spill reduction for transparent overlays.
  - **Transitions**: **Cross Dissolve**, **Dip to Black**, **Wipe Left**, and **Wipe Right** at clip seams.
- **Audio Editing & Waveforms**
  - Real-time audio waveforms and fade envelopes rendered directly on timeline clips.
  - Per-clip **Volume (`0%–200%`)**, **Mute**, **Fade In**, and **Fade Out** controls in the Inspector.
  - **Extract Audio**: detach embedded audio from any video clip onto an independent Audio track with one click.
  - Live **Stereo Peak Level Meter (L/R)** and Master Volume / Mute controls in the Preview transport bar.
- **Real-Time Multi-Aspect Preview & Shuttle Playback**
  - Switchable canvas aspect ratios right from the Preview toolbar (`16:9` Landscape, `9:16` Vertical Reels/Shorts/TikTok, `1:1` Square, `4:5` Portrait Feed, `4:3` Classic, `3:4` Portrait, `21:9` Cinema, and Custom WxH) with 1-click **Swap W<->H**, **Match Clip**, `480p`–`4K` aspect scaling, and short-edge-proportional text/shape scaling.
  - Aspect-fair preview resolution and multi-track stereo audio mixing.
  - Transport controls: Play/Pause (`Space`), **Shuttle speed (`J` / `K` / `L`)** from `-4x` to `+4x`, single-frame step (`Left`/`Right`), jump to start/end (`Home`), loop toggle, and scrubber bar.
- **Auto Captions & AI Speech Transcription (CapCut-Style)**
  - Built-in offline speech-to-text powered by **`whisper.cpp` (`libwhisper` with Vulkan GPU & CPU fallback)** to transcribe the full timeline mix or a selected clip into timestamped caption clips on an **`Auto Captions`** track.
  - Supports **Auto-Detect** plus 16+ languages (English, Khmer, Thai, Vietnamese, Chinese, Japanese, Korean, etc.) and optional **Translate to English**, plus an in-app **1-click GGML Whisper model downloader** (`libcurl` -> `tiny`, `base`, `small`, `medium`, `large-v3-turbo-q5_0`) and `.bin` model browser.
  - Pre-generation **Caption Style Customizer & Live Visual Preview** rendered by VCut's `Compositor` (over the timeline video frame at the playhead or a studio backdrop), supporting interactive vertical drag-to-reposition (`posY`), editable HarfBuzz-shaped `EN`/`KH` sample text, presets (`Classic Subtitle`, `CapCut Pop`, `Neon Glow`, `Accent Badge`, `Clean`), and full font, color, outline, glow, box, and shadow styling.
  - UTF-8 & Khmer-syllable-safe phrase splitting, clickable timestamp seek, HarfBuzz-shaped transcript editor, and `.srt` export.
- **Customizable User Settings & Themes (`Ctrl+,`)**
  - Configure 5 UI themes (`Studio Dark`, `Midnight Indigo`, `Warm Obsidian`, `Clean Daylight`, `High Contrast`), custom accent colors, corner rounding, UI scaling, independent Regular & Bold UI font families/sizes (with Khmer fallback merge), project/overlay defaults, export presets, and background auto-save (`%APPDATA%\VCut\settings.json`).
- **Multi-Aspect, 4K UHD & GPU Hardware MP4 Export**
  - Background-threaded export to `.mp4` (**H.264 + AAC**, Rec.709 color-tagged with `+faststart`) supporting **Match Project Aspect** or target aspect conversion (`16:9`, `9:16`, `1:1`, `4:5`, `4:3`, `3:4`, `21:9`, **Custom**) across **4K (`2160p`)**, `1440p`, `1080p`, `720p`, and `480p` at `24`/`30`/`60 fps`.
  - **Cross-Aspect Framing** when exporting to a different aspect ratio: **Fit Project (Letterbox)**, **Fill / Crop Project (Cover + Pan X/Y)**, or **Reflow Layers to Export Canvas** with a live framing diagram.
  - Quality presets (**High CRF 18**, **Balanced CRF 21**, **Compact CRF 25**) and **Encoder** selection (**Auto GPU NVENC / AMF / QSV with CPU fallback**, or explicit **CPU libx264** / **NVENC** / **AMF** / **QSV**).
- **Project Save / Load & Undo / Redo**
  - Save and open `.vcut` JSON project files (`Ctrl+S` / `Ctrl+O`, backwards-compatible with v1 projects).
  - Full Undo / Redo history (`Ctrl+Z` / `Ctrl+Y`) with coalesced slider and drag gestures.

---

## Prerequisites (Windows / MSYS2 UCRT64)

Make sure MSYS2 (`D:\msys64` or `C:\msys64`) has the UCRT64 toolchain, SDL3, FFmpeg, FreeType2, HarfBuzz, `whisper.cpp`, `curl`, and `nlohmann-json` installed:

```powershell
pacman -S --needed `
  mingw-w64-ucrt-x86_64-gcc `
  mingw-w64-ucrt-x86_64-ninja `
  mingw-w64-ucrt-x86_64-pkgconf `
  mingw-w64-ucrt-x86_64-sdl3 `
  mingw-w64-ucrt-x86_64-ffmpeg `
  mingw-w64-ucrt-x86_64-freetype `
  mingw-w64-ucrt-x86_64-harfbuzz `
  mingw-w64-ucrt-x86_64-whisper.cpp `
  mingw-w64-ucrt-x86_64-curl `
  mingw-w64-ucrt-x86_64-nlohmann-json
```

Dear ImGui (docking branch) is vendored under `external/imgui/`.

---

## Building & Running

### Quick Build with `compile.bat`

```bat
:: Build Debug (build\debug\vcut.exe)
.\compile.bat

:: Build and launch VCut immediately
.\compile.bat run

:: Build Release (no console window)
.\compile.bat release

:: Build and run unit & media pipeline tests
.\compile.bat test

:: Clean and rebuild
.\compile.bat clean
```

### Manual CMake Build

```powershell
cmake --preset debug
cmake --build --preset debug
.\build\debug\vcut.exe
```

You can also pass media files or a `.vcut` project file directly on the command line:

```powershell
.\build\debug\vcut.exe my_video.mp4
.\build\debug\vcut.exe my_project.vcut
```

---

## Keyboard & Mouse Controls

| Shortcut / Action | Description |
|---|---|
| `Space` | Play / Pause preview |
| `J` / `K` / `L` | Shuttle reverse (`-1x/-2x/-4x`), Pause, Shuttle forward (`1x/2x/4x`) |
| `V` / `C` / `H` | Select tool / Razor blade tool / Hand pan tool |
| `Ctrl + Click` / `Shift + Click` | Toggle clip in selection / Range-select across tracks & time |
| `Drag Empty Space` (Select) | Marquee box-select clips (`Ctrl` or `Shift` + drag to add) |
| `Ctrl + A` / `Escape` | Select all clips on timeline / Clear selection |
| `S` or `Ctrl + B` | Split selected clip(s) (or all clips) at the playhead |
| `Ctrl + C` / `Ctrl + V` / `Ctrl + D` | Copy, Paste at playhead, or Duplicate selected clip(s) |
| `Delete` / `Backspace` | Delete selected timeline clip(s) |
| `Shift + Delete` | Ripple Delete selected clip(s) (closes gaps) |
| `Left` / `Right` | Step 1 frame backward / forward |
| `Home` | Jump playhead to `00:00:00.00` |
| `Ctrl + Z` / `Ctrl + Y` | Undo / Redo |
| `Ctrl + N` / `Ctrl + O` / `Ctrl + S` | New / Open / Save `.vcut` project (with unsaved-changes check) |
| `Ctrl + I` / `Ctrl + E` / `Ctrl + ,` | Import media / Export MP4 / User Settings |
| `Preview Drag / Corner Handles` | Move and resize Picture-in-Picture, Text, or Shape overlays directly in Preview |
| `Mouse Wheel` (in Timeline) | Pan timeline horizontally |
| `Shift + Mouse Wheel` | Scroll timeline tracks vertically |
| `Ctrl + Mouse Wheel` | Zoom timeline in / out at mouse cursor |
| `Middle / Right Drag` or `Alt + Left Drag` | Pan timeline horizontally & vertically |
| `Right-Click Clip(s)` | Open single or batch clip context menu (Split, Duplicate, Copy, Extract Audio, Mute, Delete, Ripple Delete) |

---

## Project Structure

- `src/core/` — `Time`, `Project` (with aspect helpers), `UserSettings`, `TimelineOps`, and `Editor` (multi-selection & undo/redo state).
- `src/media/` — FFmpeg, FreeType2, HarfBuzz, Whisper (`whisper.cpp` + `ggml`), and `libcurl` wrappers (`MediaProbe`, `VideoDecoder`, `AudioDecoder`, `FrameBlit`, `ShapeRenderer`, `TextRenderer`, `Transcriber`, `Waveform`).
- `src/engine/` — Real-time `Compositor` (plus caption visual preview), `AudioMixer`, and `PlaybackEngine`.
- `src/export/` — MP4 (`H.264 + AAC`) `Exporter` (aspect-aware framing, CPU `libx264` & GPU `NVENC`/`AMF`/`QSV`) and background `ExportJob`.
- `src/io/` — `.vcut` JSON `ProjectSerializer` (v2 with v1 compatibility) and `SettingsSerializer`.
- `src/ui/` — OpenGL `GlTexture`, `ThumbnailCache`, dynamic `ThemePalette` & `Widgets`, and dockable `Panels`.
- `src/app/` — `App` window/GL/ImGui initialization, docking layout, dialogs, close confirmation, and shortcuts.
- `tests/` — Automated unit tests (`test_timeline.cpp`) and end-to-end media/export/4K/UI-text/caption pipeline tests (`test_pipeline.cpp`).
