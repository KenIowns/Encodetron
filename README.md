# Encodetron (Fork of OBS Studio) — made by Ken

**Encodetron** is a high-precision, open-source fork of [OBS Studio](https://obsproject.com), created and maintained by **Ken**. It extends OBS Studio with an end-to-end ultra-high bit-depth color and encoding pipeline (**8-bit, 10-bit, 12-bit, 14-bit, and 16-bit** from **`P010` up to `P416` / `B416`** with **`High 10`, `High 4:2:2`, and `High 4:4:4` (`High444`)** profiles), universal **SDR & HDR color space support (including `SDR Rec. 2020`) across all codecs (even `x264`)**, selectable **`RGBA` (8-bit), `RGBA16`, and `RGBA32`** framebuffer precision, a built-in **Custom Quantization Matrix (`Custom` / `Flat`)** designer for `x264`, custom **Enhanced Broadcasting** with manual bitrate and **CPU/GPU encoder** selection, next-generation video codecs (**H.266 / VVC**), real-time **AI Background Removal** across all GPU vendors, and an integrated **Video Studio** for Linux, Windows, and macOS.

## What's New in Encodetron

- **Dual Output Modes (`Old Advanced` Default & `New Advanced`):** Built-in output mode dropdown letting beginners use `Old Advanced` (the clean classic OBS layout with only hardware-compatible standard encoders) or switch anytime to `New Advanced` for the full Encodetron Studio toolset.
- **Interactive Region of Interest (`ROI`) Encoding:** Visual canvas ROI editor allowing you to draw custom quality-priority zones (`QP` weighting) on your scene so faces, text, or focal areas stay sharp at lower bitrates.
- **Integrated `Source Record` Engine:** Built-in `Source Record` support for recording individual sources or scenes independently alongside your live stream or main recording.
- **Audio Mixer Solo Channel Recording (`●` Button):** Dedicated record button on every Audio Mixer channel strip for instant isolated track recording in **Lossless** (`FLAC`, `WAV 32-bit Float`, `ALAC`, `WavPack`, `AIFF`) or **Compressed** (`Opus`, `AAC`, `MP3`, `Vorbis`, `AC3` up to `4096 kbps`).
* **8-, 10-, 12-, 14- & 16-Bit Encoding Pipeline (`P010` to `P416` / `B416` & `High 10` / `High 4:2:2` / `High 4:4:4`):** Full multi-bit-depth encoding support (`8-bit`, `10-bit`, `12-bit`, `14-bit`, and `16-bit` across 4:2:0, 4:2:2, and 4:4:4 pixel formats from `P010` all the way up to `P416` / `B416`) unlocked directly for **`x264`** along with the **`High 10`**, **`High 4:2:2`**, and **`High 4:4:4` (`High444`)** encoder profiles.
* **Universal SDR & HDR Color Spaces (`SDR Rec. 2020` & More) Across All Codecs:** Full **SDR and HDR** color space selection — including newly added **`SDR Rec. 2020`**, `Rec. 709`, `Rec. 2100 PQ`, and `Rec. 2100 HLG` — unlocked across **every codec, including `x264`**.
* **Selectable `RGBA` (8-bit), `RGBA16` & `RGBA32` Color Precision:** Configurable GPU compositing and framebuffer precision (`RGBA 8-bit`, `RGBA16`, and `RGBA32` floating-point) to preserve maximum dynamic range and color accuracy throughout the entire scene pipeline.
* **Custom Quantization Matrix (`Custom` / `Flat`) for `x264`:** Built-in Custom Matrix options (`Custom` and `Flat`) enabling users to create, customize, and apply custom quantization matrices (`CQM`) directly to `x264` encodes for fine-grained texture preservation and bitrate control.
* **Custom Quantization Matrix (`Custom` / `Flat`) Editors for `x264` & `x265` (HEVC):** Interactive CQM matrix editors for `x264` (`4x4` & `8x8` intra/inter) and native `x265` / HEVC scaling lists (`4x4`, `8x8`, `16x16`, `32x32`), featuring live `.cfg`/`.txt` file import and an inline **Save** button next to **Browse**.
* **Unified GPU QP Controls (`Target / Min / Max QP`):** Direct **Target / Average QP**, **Minimum QP**, and **Maximum QP** overrides (defaulting to `-1` = encoder default, with stability warnings on Min/Max QP) across **NVIDIA NVENC**, **AMD (AMF & VAAPI)**, **Intel QuickSync (QSV)**, **Apple VideoToolbox**, and **Vulkan Video**.
* **Unrestricted Cross-Platform GPU Encoder Visibility & Hardware Safeguards:** All GPU and hardware encoders (**NVIDIA NVENC**, **AMD HW AMF**, **FFmpeg VAAPI**, **Intel QuickSync**, **Apple VideoToolbox**, **Vulkan Video**, **V4L2 M2M**, **Rockchip MPP**, and **MediaCodec**) remain selectable across **Linux, Windows, and macOS**. Automatic driver and vendor detection (`sysfs` on Linux, `DXGI` + runtime checks on Windows, `VideoToolbox` on macOS) shows an immediate warning popup (`No work possible as there is no compatible gpu`) when picking an unsupported GPU encoder while keeping its settings menu accessible, and blocks starting streams or recordings only for incompatible GPU encoders with the same message.

* **Custom Enhanced Broadcasting (Bitrate & CPU/GPU Encoder Control):** Integrated Enhanced Broadcasting implementation giving full control over streaming bitrates and explicit selection between **CPU** software encoders and **GPU** hardware encoders.
* **Next-Generation Codecs (`H.266 / VVC` & Studio Formats):** Native **H.266 / VVC** encoding via `libvvenc`, alongside `SVT-AV1`, `x265`, `ProRes`, and `FFV1`.
* **AI Background Removal (All GPUs):** Real-time portrait segmentation without a green screen, powered by ONNX Runtime (`MODNet` neural matting), an asynchronous background worker thread for locked 30/60 FPS rendering, and a GPU Joint-Bilateral Edge Refinement shader (`Transparent Cutout`, `DSLR Bokeh Blur`, `Solid Studio Color`, plus low-light and contour recovery). Supports **NVIDIA CUDA**, **Windows DirectML (AMD/Intel/NVIDIA)**, **AMD ROCm**, **Intel OpenVINO**, **Apple CoreML / Metal**, and multi-threaded CPU execution.
* **Encodetron Video Studio:** Built-in post-production and media workflow integration directly inside the application.
* **Cross-Platform Builds:** Native support for **Linux** (including portable `AppImage` packaging), **Windows** (`windows-x64`), and **macOS** (Apple Silicon & Intel).
* **Smart Streaming Safeguards & Enhanced Broadcasting Fallback:**
* **Standard Live Streaming (Unrestricted with Warning):** Manual streaming imposes zero artificial format locks — you can stream in high bit-depths (10-bit to 16-bit) or 4:2:2 / 4:4:4 chroma subsampling for private SRT, studio, or LAN workflows. If a non-`yuv420p` format is selected, Encodetron displays a non-blocking warning so you stay informed about standard platform requirements without losing control.
* **Enhanced Broadcasting (Automatic `yuv420p` Fallback):** When using Enhanced Broadcasting for public streaming platforms, Encodetron automatically falls back to `yuv420p` (8-bit) for the stream output while keeping your full high-bit-depth pipeline (`RGBA16` / `P010`–`P416`) untouched for simultaneous local recordings.


## Building Encodetron

### Linux
```bash
cmake --preset linux-x86_64
cmake --build build_linux -j\$(nproc)
```

### Windows
```powershell
cmake --preset windows-x64
cmake --build build_x64 --config Release
```

### macOS
```bash
bash scripts/build-macos-bg.sh
```

## Attribution & License

* **Encodetron** — Fork of OBS Studio, made by **Ken**.
* **Upstream Project:** Based on [OBS Studio](https://github.com) (Copyright © Hugh Bailey & OBS Project Contributors).
* **License:** Distributed under the **GNU General Public License v2.0 or later (GPLv2+)** — see the accompanying [`COPYING`](COPYING) file for full details.
