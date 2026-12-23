# Encodetron (Fork of OBS Studio) — made by Ken

**Encodetron** is a high-precision, open-source fork of [OBS Studio](https://obsproject.com), created and maintained by **Ken**. It extends OBS Studio with an end-to-end ultra-high bit-depth color and encoding pipeline (**8-bit, 10-bit, 12-bit, 14-bit, and 16-bit** from **`P010` up to `P416` / `B416`** with **`High 10`, `High 4:2:2`, and `High 4:4:4` (`High444`)** profiles), universal **SDR & HDR color space support (including `SDR Rec. 2020`, `HDR10 / PQ`, and `HLG`) across all codecs (even `x264`)**, selectable **`RGBA` (8-bit), `RGBA16`, and `RGBA32`** framebuffer precision, interactive **Custom Quantization Matrix (`Custom` / `Flat`)** editors for `x264` and `x265`, **CPU Thread & Hybrid Core Isolation** with an **Opposite-Core Program Launcher**, unrestricted **Enhanced Broadcasting** with manual bitrate and **CPU/GPU encoder** selection, next-generation video codecs (**H.266 / VVC**), real-time **AI Background Removal** across all GPU vendors, and an integrated **Video Studio** for Linux, Windows, and macOS.

## What's New in Encodetron

* **CPU Thread & Hybrid Core Isolation (`Settings → Advanced → General`):** Cross-platform CPU topology isolation for **Linux**, **Windows**, and **macOS** (including Apple Silicon M-series and hybrid Intel/AMD CPUs), letting you run Encodetron on **All Threads**, **Physical Cores Only**, **Virtual Threads Only (SMT / Hyper-Threading)**, **Performance Cores Only (P-Cores)**, or **Efficiency Cores Only (E-Cores)** with an automatic restart prompt so the entire process tree initializes cleanly.
* **VRAM & System RAM Management (`VRAM Limit` & `Offload Encodetron to System RAM`):** Hard GPU VRAM cap for Encodetron itself across **Linux**, **Windows** (`D3D11 WARP` + `IDXGIAdapter3` reservation), and **macOS**, plus a dedicated **`Offload Encodetron to System RAM (0 MB VRAM)`** checkbox under **Settings → Advanced → Video** that runs Encodetron's entire UI and compositing pipeline in System RAM (`0 MB` GPU VRAM) while leaving 100% of GPU VRAM free for games. Automatically resets to classic OBS defaults with a restart prompt when switching back to **`Novice Mode`** (including profile switches).
* **Cross-Platform Program VRAM Limit & System RAM Spillover (`Program VRAM Limit`):** Enforces a configurable VRAM cap on external games and applications launched from Encodetron across **OpenGL** (Linux, Windows & macOS), **DirectX 8, 9, 10, 11 & 12** (Windows native & Linux/macOS via DXVK/VKD3D), **Vulkan**, and **Apple Metal** — featuring both a strict `Out of Memory` hard wall and an optional **`Spill over to System RAM when full (prevents crashes)`** mode that seamlessly redirects loading/cutscene peaks above the limit into System RAM without crashing.
* **Opposite-Core Program Launcher:** Built-in launcher directly under **Settings → Advanced → General** that starts external games or applications isolated on the opposite CPU core set (e.g. running your game on Physical Cores / P-Cores while Encodetron encodes on Virtual Threads / E-Cores, or vice versa).
* **GPU TPDF Dithering & Full-Brightness HDR10 / HLG Without Fallbacks:** Hardware-accelerated Triangular Probability Density Function (`TPDF`) dithering across all Y/U/V color conversion shaders, full-brightness `HDR10` (`smpte2084`) and `HLG` (`arib-std-b67`) output without darkening, and zero silent format or software fallbacks across **NVIDIA NVENC**, **Intel QuickSync**, **AMD AMF/VAAPI**, and **Apple VideoToolbox**.
* **Strict `x264` VBV Rate Control:** Tightened `x264` rate-tolerance and quantizer bounds (`f_rate_tolerance`, `i_qp_min`, `i_qp_step`) so high bit-depth and `4:4:4` frames stay strictly within target bitrates without `VBV underflow` spikes.
* **Dual Output Modes (`Novice Mode` Default & `Expert Mode`):** Built-in output mode dropdown letting beginners use `Novice Mode` (the clean classic OBS layout with hardware-compatible standard encoders) or switch anytime to `Expert Mode` for the full Encodetron Studio toolset.
* **Interactive Region of Interest (`ROI`) Encoding:** Visual canvas ROI editor allowing you to draw custom quality-priority zones (`QP` weighting) on your scene so faces, text, or focal areas stay sharp at lower bitrates.
* **Integrated `Source Record` Engine:** Built-in `Source Record` support for recording individual sources or scenes independently alongside your live stream or main recording.
* **Audio Mixer Solo Channel Recording (`●` Button):** Dedicated record button on every Audio Mixer channel strip for instant isolated track recording in **Lossless** (`FLAC`, `WAV 32-bit Float`, `ALAC`, `WavPack`, `AIFF`) or **Compressed** (`Opus`, `AAC`, `MP3`, `Vorbis`, `AC3` up to `4096 kbps`).
* **8-, 10-, 12-, 14- & 16-Bit Encoding Pipeline (`P010` to `P416` / `B416` & `High 10` / `High 4:2:2` / `High 4:4:4`):** Full multi-bit-depth encoding support (`8-bit`, `10-bit`, `12-bit`, `14-bit`, and `16-bit` across 4:2:0, 4:2:2, and 4:4:4 pixel formats from `P010` all the way up to `P416` / `B416`) unlocked directly for **`x264`** along with the **`High 10`**, **`High 4:2:2`**, and **`High 4:4:4` (`High444`)** encoder profiles.
* **Universal SDR & HDR Color Spaces (`SDR Rec. 2020` & More) Across All Codecs:** Full **SDR and HDR** color space selection — including **`SDR Rec. 2020`**, `Rec. 709`, `Rec. 2100 PQ`, and `Rec. 2100 HLG` — unlocked across **every codec, including `x264`**.
* **Selectable `RGBA` (8-bit), `RGBA16` & `RGBA32` Color Precision:** Configurable GPU compositing and framebuffer precision (`RGBA 8-bit`, `RGBA16`, and `RGBA32` floating-point) to preserve maximum dynamic range and color accuracy throughout the entire scene pipeline.
* **Custom Quantization Matrix (`Custom` / `Flat`) Editors for `x264` & `x265` (HEVC):** Interactive CQM matrix editors for `x264` (`4x4` & `8x8` intra/inter) and native `x265` / HEVC scaling lists (`4x4`, `8x8`, `16x16`, `32x32`), featuring live `.cfg`/`.txt` file import and an inline **Save** button next to **Browse**.
* **Unified GPU QP Controls (`Target / Min / Max QP`):** Direct **Target / Average QP**, **Minimum QP**, and **Maximum QP** overrides (defaulting to `-1` = encoder default, with stability warnings on Min/Max QP) across **NVIDIA NVENC**, **AMD (AMF & VAAPI)**, **Intel QuickSync (QSV)**, **Apple VideoToolbox**, and **Vulkan Video**.
* **Unrestricted Cross-Platform GPU Encoder Visibility & Hardware Safeguards:** All GPU and hardware encoders (**NVIDIA NVENC**, **AMD HW AMF**, **FFmpeg VAAPI**, **Intel QuickSync**, **Apple VideoToolbox**, **Vulkan Video**, **V4L2 M2M**, **Rockchip MPP**, and **MediaCodec**) remain selectable across **Linux, Windows, and macOS**, with automatic driver and vendor detection (`No work possible as there is no compatible gpu`) when picking an unsupported GPU encoder while keeping its settings menu accessible.
* **Custom Enhanced Broadcasting (Bitrate, Format & CPU/GPU Encoder Control):** Integrated Enhanced Broadcasting implementation giving full control over streaming bitrates, color formats, bit depths (8-bit through 16-bit), and explicit selection between **CPU** software encoders and **GPU** hardware encoders without forced downconversions.
* **Next-Generation Codecs (`H.266 / VVC` & Studio Formats):** Native **H.266 / VVC** encoding via `libvvenc`, alongside `SVT-AV1`, `x265`, `ProRes`, and `FFV1`.
* **AI Background Removal (All GPUs):** Real-time portrait segmentation without a green screen, powered by ONNX Runtime (`MODNet` neural matting), an asynchronous background worker thread for locked 30/60 FPS rendering, and a GPU Joint-Bilateral Edge Refinement shader (`Transparent Cutout`, `DSLR Bokeh Blur`, `Solid Studio Color`, plus low-light and contour recovery). Supports **NVIDIA CUDA**, **Windows DirectML (AMD/Intel/NVIDIA)**, **AMD ROCm**, **Intel OpenVINO**, **Apple CoreML / Metal**, and multi-threaded CPU execution.
* **Encodetron Video Studio:** Built-in post-production and media workflow integration directly inside the application.
* **Cross-Platform Builds:** Native releases for **Linux** (`x86_64 AppImage`, `Ubuntu x86_64 .deb`, and `x86_64 .flatpak`), **Windows** (`windows-x64` and `windows-arm64`), and **macOS** (`Apple Silicon` and `Intel x86_64`).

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
