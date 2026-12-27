<a id="readme-top"></a>

<!-- PROJECT SHIELDS -->
[![Contributors][contributors-shield]][contributors-url]
[![Forks][forks-shield]][forks-url]
[![Stargazers][stars-shield]][stars-url]
[![Issues][issues-shield]][issues-url]
[![MIT License][license-shield]][license-url]
[![Version][version-shield]][changelog-url]

<!-- PROJECT LOGO -->
<br />
<div align="center">
  <a href="https://github.com/aswin402/bloody_voice">
    <img src="assets/logo.svg" alt="bloody_voice floating pill logo" width="220" height="76">
  </a>

  <h3 align="center">bloody_voice</h3>

  <p align="center">
    An ultra-fast, open-source, local-first &amp; online-ready <strong>Wispr Flow alternative</strong> built from scratch in native <strong>Blood</strong> — zero Electron, zero <code>whisper.cpp</code>, zero <code>llama.cpp</code>, zero Python runtime.
    <br />
    <a href="#getting-started"><strong>Explore the docs »</strong></a>
    <br />
    <br />
    <a href="CHANGELOG.md">Changelog (v0.0.4)</a>
    &middot;
    <a href="https://github.com/aswin402/bloody_voice/issues/new?labels=bug">Report Bug</a>
    &middot;
    <a href="https://github.com/aswin402/bloody_voice/issues/new?labels=enhancement">Request Feature</a>
  </p>
</div>

<!-- TABLE OF CONTENTS -->
<details>
  <summary>Table of Contents</summary>
  <ol>
    <li>
      <a href="#about-the-project">About The Project</a>
      <ul>
        <li><a href="#key-highlights">Key Highlights</a></li>
        <li><a href="#real-world-benchmarks">Real-World Benchmarks</a></li>
        <li><a href="#workspace-architecture">Workspace Architecture</a></li>
        <li><a href="#built-with">Built With</a></li>
      </ul>
    </li>
    <li>
      <a href="#getting-started">Getting Started</a>
      <ul>
        <li><a href="#prerequisites">Prerequisites</a></li>
        <li><a href="#installation">Installation</a></li>
      </ul>
    </li>
    <li>
      <a href="#usage">Usage</a>
      <ul>
        <li><a href="#desktop-app--system-bar-toggle">Desktop App &amp; System Bar Toggle</a></li>
        <li><a href="#floating-pill-ui">Floating Pill UI</a></li>
        <li><a href="#local-model-switcher">Local Model Switcher</a></li>
        <li><a href="#cli--online-providers">CLI &amp; Online Providers</a></li>
      </ul>
    </li>
    <li><a href="#roadmap">Roadmap</a></li>
    <li><a href="#contributing">Contributing</a></li>
    <li><a href="#license">License</a></li>
    <li><a href="#contact">Contact</a></li>
    <li><a href="#acknowledgments">Acknowledgments</a></li>
  </ol>
</details>

<!-- ABOUT THE PROJECT -->
## About The Project

**bloody_voice** brings Wispr Flow-style voice-to-text dictation directly into your active cursor across editors, terminals, browsers, and note apps — compiled into a single **~2.0 MB native executable** running at **~92 MB steady-state RAM** and **0.25% idle Desktop App CPU** written from scratch in the [Blood](https://github.com/anomalyco/blood) programming language.

Instead of wrapping Electron, Python, ONNX Runtime, or `whisper.cpp`, every layer — Hann-sinc DSP, adaptive VAD, zero-alloc FFT spectrum analysis, streaming Safetensors/GGUF weight loading, BLIS-style 3×4 register-tiled `F16C`/`Q8_0`/`Q4_0` AVX2 SIMD neural inference, AVX2 vectorized activations, $O(L \log L)$ min-heap BPE tokenization, text cleanup, model management, and cursor routing — is written natively in Blood with strict compile-time capability isolation (`caps` in `package.blood`).

### Key Highlights

- **100% Pure-Blood Offline ML Engine** — Runs Hugging Face **Moonshine Tiny/Base** ASR and **Qwen / SmolLM / Llama** cleanup SLMs via zero-copy streaming `.safetensors` with multi-core `PoolTasks`, **3×4 register-tiled L2-blocked `F16C` GEMM**, zero-Im2Col token-major `Conv1d`, FMA-accumulated `Q8_0`/`Q4_0`, 8-wide AVX2 `exp`/`gelu`/`tanh`/`silu`/`softmax`, 4-query-tiled attention, head-major GQA `KvCache`, and precomputed RoPE (**21–84 ms** live utterances; **up to 68× faster than real time** on CPU).
- **0 ms Instant Trigger, 0.25% Idle CPU &amp; Zero Silence Hallucinations** — Keeps both the PipeWire microphone stream (300 ms pre-roll) and active ASR/SLM weights warm at **~92 MB RSS**, gates Cairo redraws to **0 draws/sec when idle**, and pairs temporal RMS modulation gating with silence trimming to eliminate ghost hallucinations (`0/4` on silence, room hiss, and keyboard clicks).
- **Record &amp; Text + Realtime Cursor Modes** — Switch with one click between full-utterance **Record &amp; Text** and Wispr Flow-style **Realtime Cursor** streaming with **320 ms** live underlined pre-edit previews.
- **Unified Native Cursor Injection Cascade (Zero Popups on GNOME Wayland)** — Automatically picks the cleanest backend per focused window:
  1. **Native IBus Engine** — Dynamic D-Bus registration with live **underlined pre-edit text** right at your cursor and atomic full-UTF-8/emoji commits (zero Remote Desktop prompt, zero orange top-bar indicator, zero `sudo`).
  2. **Pure-Blood `/dev/uinput` Virtual Keyboard** — 24-byte Linux `input_event` encoding in Blood with zero external `ydotool` / `dotool` dependency.
  3. **Ephemeral GNOME Portal Fallback** — Auto-opens silently via rotating `restore_token` for non-IME apps (e.g., Electron/Obsidian) and auto-closes after 8 s idle so GNOME's top-bar indicator disappears automatically.
  4. **Smart Hybrid Auto-Paste + Clipboard Restore** — Instant `Ctrl+V` / `Ctrl+Shift+V` paste for long paragraphs and emoji while preserving your previous clipboard.
  5. **Cross-Platform Adapters** — `wtype`, `xdotool`, `wl-copy`/`xclip`, macOS `pbcopy` + `osascript`, and Windows PowerShell `SendKeys`.
- **One-Click System Bar Toggle &amp; Native Desktop App (`bloody-voice app`)** — Toggle Bloody Voice **ON / OFF** right from your system notification bar (just like Wi-Fi &amp; Bluetooth) with zero browser extensions or third-party tray libs: pure-GIO D-Bus `StatusNotifierItem` on Linux (Ubuntu GNOME, KDE Plasma, XFCE, Waybar/Hyprland/Sway), native Win32 `Shell_NotifyIconW` on Windows, plus a built-in **GNOME 45–50 Quick Settings Pill** (`bloody-voice app install`). Toggling **OFF** stops the daemon and closes the microphone completely.
- **Minimal Floating Pill UI** — Frameless native GTK3 + Cairo capsule with a **zero-allocation 512-point FFT voice-synced 7-bar diamond waveform** (`6 µs/frame` — still in silence, reactive to live speech bands), Record/Stop circle, and customizable `∨` dropdown (themes, sizes, opacity, waveform styles, live model switching, and background model downloads).
- **Local-First &amp; Online-Ready** — Combine offline Moonshine + Tier-0 (`<1 ms` filler, stutter, phrase-loop, backtracking, snippet, personal dictionary, and `@filename` code tagging) or local SLMs with optional online providers (**Groq**, **Deepgram Nova-3**, **OpenAI**, **Cerebras**, **Fireworks**, **Ollama**).

### Real-World Benchmarks

Measured on AMD Ryzen 7 7730U (CPU-only, `moonshine-tiny`, native `blood build --release --opt 3`, zero GPU / zero `whisper.cpp`; `v0.0.3` vs `v0.0.4` measured strictly interleaved under identical CPU frequency &amp; governor):

| Benchmark | `v0.0.1` | `v0.0.3` | `v0.0.4` | Improvement vs `v0.0.1` (`v0.0.3`) |
| :--- | ---: | ---: | ---: | :--- |
| **Short speech (`1.43 s` WAV)** | `88–161 ms` | `29 ms` | **`21 ms`** | **4.2×–7.7×** (`1.38×`, **68× RT**) |
| **Padded silence (`4.13 s` WAV)** | `240 ms` | `38 ms` | **`30 ms`** | **8.0×** (`1.27×`, **138× RT**) |
| **5 s real human speech** | `333 ms` | `115 ms` | **`84 ms`** | **4.0×** (`1.37×`, **60× RT**) |
| **10 s real human speech** | `960 ms` | `267 ms` | **`193 ms`** | **5.0×** (`1.38×`, **52× RT**) |
| **29.4 s real human speech** | `4,933 ms` | `1,162 ms` | **`830 ms`** | **5.9×** (`1.40×`, **35.5× RT**) |
| **`512×512` `Q8_0` / `Q4_0` SIMD** | `—` | `23 / 39 µs` | **`13 / 16 µs`** | **`1.77× / 2.44×` faster** |
| **Desktop App steady-state idle CPU** | `—` | `1.90%` | **`0.25%`** | **7.6× lower idle CPU** (0 redraws/s) |
| **Peak RSS (cold) / Live daemon** | `183.7 MB` | `108.3 MB` | **`108.0 MB` / `91.7 MB`** | **-41.2% RAM** |
| **Silence / room noise / click hallucinations** | `4 / 4` | `0 / 4` | **`0 / 4`** | **100% eliminated** |
| **50 Hz 512-pt FFT voice spectrum** | `—` | `3 µs/frame` | **`3 µs/frame`** | **0.05% of 20 ms budget** |

### Workspace Architecture

Strict compile-time capability isolation (`caps`) guarantees offline audio and ML crates cannot touch the network:

| Package | Capabilities (`caps`) | Responsibility |
| :--- | :--- | :--- |
| `pkg/voice_dsp` | `[]` (pure math) | PCM `i16le`↔`f32`, resampler, DC blocker, Whisper Mode AGC, `AudioRing`, WAV codec, adaptive pre-roll VAD, Radix-2 FFT &amp; 7-band live voice spectrum |
| `pkg/voice_core` | `[]` (pure logic) | Swappable Blood `service` traits, PTT/Hands-Free `FlowMachine`, `<1 ms` Tier-0 filler/stutter/backtracking cleaner, snippets, dictionary, `@filename` tagger |
| `pkg/voice_tensor` | `[.Fs, .Scheduler]` (zero `.Net`) | `.safetensors` &amp; GGUF v2/v3 loaders, `f16`/`bf16`, `Q8_0`/`Q4_0`/`f32x8` SIMD matmul, `PoolTasks` parallelism, `Conv1d`, norms, Partial RoPE, `KvCache` |
| `pkg/voice_tok` | `[.Fs]` (zero `.Net`) | Hugging Face `tokenizer.json` SentencePiece (`▁` + byte fallback) &amp; GPT-2 Byte-Level BPE |
| `pkg/voice_asr` | `[.Fs, .Scheduler]` (zero `.Net`) | Offline **Moonshine** (`MoonshineForConditionalGeneration`), **Qwen/SmolLM/Llama** GQA/SwiGLU SLM, sliding-window streaming, auto `config.json` model classifier |
| `pkg/voice_config` | `[.Fs, .Env, .Clock]` | Cross-platform JSON config, UI customization settings, model directory discovery, env API-key lookup, local JSONL history &amp; WPM analytics |
| `pkg/voice_net` | `[.Net, .Process, .Fs, .Env, .Clock, .Random]` | Multipart WAV builder, HTTP/1.1 + localhost Ollama TCP, audited-TLS `curl -K -` transport, Hugging Face atomic model downloader, cloud ASR/LLM providers |
| `pkg/voice_os` | `[.Fs, .Process, .Env, .Net, .Clock]` | Platform detection, pure-Blood Linux `evdev` &amp; `/dev/uinput` 24-byte event codecs, IBus bus discovery, persistent `WarmMic`, Unix IPC, OS injection &amp; workspace scan |
| `pkg/voice_ui` | `[]` + thin OS `Ffi` | Native GTK3 + Cairo floating capsule pill, pure-GIO Linux `StatusNotifierItem` &amp; Windows `Shell_NotifyIconW` system tray, IBus D-Bus engine, `/dev/uinput` shim, ephemeral GNOME Portal bridge |
| `app/bloody-voice` | App host | `bloody-voice` CLI, unified Desktop App controller (`app`), desktop &amp; GNOME Quick Settings Pill installer (`app install`), warm IPC &amp; evdev daemons, `CursorCascade`, floating pill, ANSI HUD, SIMD benchmarks |

<p align="right">(<a href="#readme-top">back to top</a>)</p>

### Built With

* [![Blood][Blood-shield]][Blood-url]
* [![GTK3][GTK-shield]][GTK-url]
* [![Cairo][Cairo-shield]][Cairo-url]
* [![PipeWire][PipeWire-shield]][PipeWire-url]
* [![Safetensors][Safetensors-shield]][Safetensors-url]

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- GETTING STARTED -->
## Getting Started

### Prerequisites

- **Blood toolchain** `v0.0.24` (`blood --version`)
- **Clang 16+** (`clang --version`)
- **Linux (Ubuntu / Wayland / X11):**
  - Audio capture: `pipewire-bin` (`pw-cat`), `pulseaudio-utils` (`parec`), `alsa-utils` (`arecord`), or `ffmpeg`
  - Floating pill UI &amp; D-Bus bridges: `libgtk-3-dev` (includes Cairo, Pango, GLib/GIO)
  - Clipboard: `wl-clipboard` (Wayland) or `xclip` (X11)
  ```sh
  sudo apt install libgtk-3-dev wl-clipboard pipewire-bin
  ```
- **macOS / Windows:** Built-in clipboard &amp; paste adapters (`pbcopy`/`osascript`, PowerShell `SendKeys`) + `rec` or `ffmpeg` for audio capture.

### Installation

1. Clone the repository:
   ```sh
   git clone https://github.com/aswin402/bloody_voice.git
   cd bloody_voice
   ```
2. Run typecheck, lint, and the full 52-test suite:
   ```sh
   blood check && blood lint && blood test
   ```
3. Build the optimized native executable (`~2.0 MB`):
   ```sh
   blood build bloody_voice.main --release --opt 3 -o ./bloody-voice
   ```
4. Initialize starter configuration and download the default local offline ASR model (**Moonshine Tiny**, ~108 MB disk / ~29 MB Q8_0 RAM):
   ```sh
   ./bloody-voice init
   ./bloody-voice model pull moonshine-tiny --use
   ```
5. Install the Desktop App launcher, login autostart, and GNOME Quick Settings Pill (optional):
   ```sh
   ./bloody-voice app install
   ```
6. Verify your environment:
   ```sh
   ./bloody-voice doctor
   ```

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- USAGE EXAMPLES -->
## Usage

### Desktop App &amp; System Bar Toggle

Run Bloody Voice as a single-instance desktop app with a native **one-click ON / OFF toggle in your system notification bar** (no browser extension needed):

```sh
# Install app menu launcher, icon, login autostart (--standby), and GNOME 45–50 Quick Settings Pill
./bloody-voice app install

# Launch the Desktop App (opens system bar icon + managed warm daemon + floating pill)
./bloody-voice app
```

- **Top-Bar System Tray Icon (works immediately on Ubuntu GNOME, KDE Plasma, XFCE, Waybar, Windows):** Click the waveform icon next to Wi-Fi/Volume to toggle **Bloody Voice: ON / OFF**, start/stop dictating, show/hide the floating pill, switch modes (`Realtime Cursor` / `Record & Text`), or quit. Turning **OFF** stops the daemon and closes the microphone completely.
- **GNOME 45–50 Quick Settings Pill (next to Wi-Fi &amp; Bluetooth):** After logging out and back into GNOME once (required by GNOME Wayland to index newly installed extensions), enable the pill with:
  ```sh
  gnome-extensions enable bloody-voice@aswin402
  ```
- **CLI / Shortcut Controls:**
  ```sh
  ./bloody-voice app toggle    # Toggle ON / OFF (binds cleanly to a desktop hotkey)
  ./bloody-voice app on|off    # Power on or cleanly shut down daemon & mic
  ./bloody-voice app dictate   # Start / stop dictating
  ./bloody-voice app pill      # Show / hide floating pill while staying active
  ./bloody-voice app status    # Live JSON status snapshot
  ./bloody-voice app uninstall # Remove desktop launcher, autostart, and GNOME extension
  ```

### Floating Pill UI

Launch the warm background daemon and the minimal floating capsule pill:

```sh
./bloody-voice daemon &
./bloody-voice ui
```

- **Left-click circle (or waveform):** Start / stop dictating instantly (`0 ms` warm mic trigger).
- **Left-drag anywhere on the pill:** Reposition smoothly anywhere on screen.
- **Click `∨` (or right-click):**
  - Switch between **Record &amp; Text** and **Realtime Cursor (Wispr Flow)**
  - View live cursor backend status (`Native IBus`, `Native /dev/uinput`, `Ephemeral Portal`)
  - **Model Selection:** hot-swap installed local ASR/SLM models or download new ones in the background
  - **UI Customization:** change **Theme** (`Noir Black`, `Midnight Glass`, `Snow Light`, `Crimson Noir`), **Pill Size** (`Compact`, `Balanced`, `Large`), **Opacity** (`100%`, `96%`, `82%`), **Waveform Style** (`Diamond`, `Studio 11-bar`, `Minimal Dots`), and **Always on Top** — persisted automatically in `~/.config/bloody_voice/config.json`.

You can also bind a desktop keyboard shortcut (e.g., GNOME Settings → Keyboard → Custom Shortcuts) to:
```sh
/path/to/bloody-voice trigger toggle
```

### Local Model Switcher

Keep **Moonshine Tiny** as your instant default and install or hot-switch any compatible Hugging Face Safetensors ASR (`moonshine`) or cleanup SLM (`qwen2`, `qwen3`, `llama`, `mistral`, `smollm`) model at any time:

```sh
# List installed models, active ASR/SLM, and built-in catalog
./bloody-voice model list

# Download and immediately hot-reload into the running daemon
./bloody-voice model pull moonshine-base --use
./bloody-voice model pull smollm2-135m --use
./bloody-voice model pull qwen2.5-0.5b --use

# Pull any custom Hugging Face Safetensors repo
./bloody-voice model pull hf:UsefulSensors/moonshine-tiny-es --as moonshine-es --use

# Hot-switch back anytime (reloads daemon with zero restart)
./bloody-voice model use moonshine-tiny
./bloody-voice model use tier0
```

### CLI &amp; Online Providers

```sh
# One-shot offline dictation to stdout or active cursor
./bloody-voice dictate --asr moonshine --stdout
./bloody-voice dictate --model moonshine-base --file sample.wav --stdout

# Instant <1 ms Tier-0 cleanup (fillers, stutters, backtracking, @filename tags)
./bloody-voice clean --mode code "um check vad dot blood wait no wav dot blood in blood lang"

# Use optional online providers (keys resolved from env vars, never logged or passed in argv)
export GROQ_API_KEY="gsk_..."
./bloody-voice dictate --asr groq --cleaner groq --stdout

# Optional universal Linux /dev/uinput virtual keyboard setup (zero external ydotool)
./bloody-voice setup uinput

# Terminal ANSI waveform monitor, local WPM stats, & pure-Blood SIMD CPU benchmarks
./bloody-voice hud --whisper
./bloody-voice stats
./bloody-voice history --limit 15
./bloody-voice bench
```

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- ROADMAP -->
## Roadmap

- [x] Pure-Blood DSP, WAV codec, adaptive pre-roll VAD, Whisper/Think modes, &amp; 512-pt FFT voice spectrum
- [x] Pure-Blood tensor engine (`Safetensors`, `GGUF`, `Q8_0` `i8x32.sdot` &amp; `f32x8.fma` SIMD, multi-core `PoolTasks`)
- [x] Pure-Blood offline **Moonshine Tiny/Base** ASR &amp; **Qwen / SmolLM / Llama** local cleanup SLM
- [x] Zero-wait warm PipeWire microphone daemon with `0 ms` trigger &amp; 50 Hz HUD telemetry
- [x] Local model manager &amp; live daemon hot-switcher (`model list | pull | use`)
- [x] Minimal native floating capsule UI with real-time voice-synced waveform &amp; full UI customization
- [x] Native Linux IBus Engine (live underlined cursor pre-edit) + pure-Blood `/dev/uinput` + Ephemeral GNOME Portal + Hybrid Auto-Paste &amp; Clipboard Restore
- [x] Online provider integrations (Groq, Deepgram Nova-3, OpenAI, Cerebras, Fireworks, local Ollama)
- [x] Unified Desktop App (`bloody-voice app`), native System Notification Bar ON/OFF toggle (Linux SNI D-Bus &amp; Windows `Shell_NotifyIconW`), `.desktop` autostart installer, &amp; GNOME 45–50 Quick Settings Pill
- [ ] Native macOS AppKit &amp; Windows Win32 floating capsule pill backends
- [ ] Additional pure-Blood offline ASR architectures (Whisper &amp; SenseVoice)
- [ ] Native GPU compute acceleration via Blood's `pkg/gpu`
- [ ] Prebuilt release binaries &amp; packages

See the [open issues][issues-url] for a full list of proposed features and known issues.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- CONTRIBUTING -->
## Contributing

Contributions are what make the open source community such an amazing place to learn, inspire, and create. Any contributions you make are **greatly appreciated**.

1. Fork the Project
2. Create your Feature Branch (`git checkout -b feature/amazing-feature`)
3. Run `blood check && blood lint && blood test` to verify your changes
4. Commit your Changes (`git commit -m 'feat: add amazing feature'`)
5. Push to the Branch (`git push origin feature/amazing-feature`)
6. Open a Pull Request

<p align="right">(<a href="#readme-top">back to top</a>)</p>

### Top contributors:

<a href="https://github.com/aswin402/bloody_voice/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=aswin402/bloody_voice" alt="contrib.rocks image" />
</a>

<!-- LICENSE -->
## License

Distributed under the **MIT License**. See [`LICENSE`](LICENSE) for more information.

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- CONTACT -->
## Contact

**aswin402** — [GitHub Profile](https://github.com/aswin402)

Project Link: [https://github.com/aswin402/bloody_voice](https://github.com/aswin402/bloody_voice)

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- ACKNOWLEDGMENTS -->
## Acknowledgments

* [Blood Programming Language](https://github.com/anomalyco/blood) — compile-time capability isolation, linear ownership, SIMD, and `PoolTasks`
* [UsefulSensors Moonshine](https://huggingface.co/UsefulSensors/moonshine-tiny) — ultra-fast variable-length encoder-decoder speech recognition weights
* [Hugging Face Safetensors](https://huggingface.co/docs/safetensors) — clean, zero-pickle model weight format
* [Best-README-Template](https://github.com/othneildrew/Best-README-Template) — README structure inspiration
* Inspired by Wispr Flow, Vocalinux, Voxtype, and TypeMic

<p align="right">(<a href="#readme-top">back to top</a>)</p>

<!-- MARKDOWN LINKS & IMAGES -->
[contributors-shield]: https://img.shields.io/github/contributors/aswin402/bloody_voice.svg?style=for-the-badge
[contributors-url]: https://github.com/aswin402/bloody_voice/graphs/contributors
[forks-shield]: https://img.shields.io/github/forks/aswin402/bloody_voice.svg?style=for-the-badge
[forks-url]: https://github.com/aswin402/bloody_voice/network/members
[stars-shield]: https://img.shields.io/github/stars/aswin402/bloody_voice.svg?style=for-the-badge
[stars-url]: https://github.com/aswin402/bloody_voice/stargazers
[issues-shield]: https://img.shields.io/github/issues/aswin402/bloody_voice.svg?style=for-the-badge
[issues-url]: https://github.com/aswin402/bloody_voice/issues
[license-shield]: https://img.shields.io/github/license/aswin402/bloody_voice.svg?style=for-the-badge
[license-url]: https://github.com/aswin402/bloody_voice/blob/main/LICENSE
[version-shield]: https://img.shields.io/badge/version-0.0.4-0B0B0D?style=for-the-badge
[changelog-url]: https://github.com/aswin402/bloody_voice/blob/main/CHANGELOG.md
[Blood-shield]: https://img.shields.io/badge/Blood-v0.0.24-8B0000?style=for-the-badge
[Blood-url]: https://github.com/anomalyco/blood
[GTK-shield]: https://img.shields.io/badge/GTK3-4A86CF?style=for-the-badge&logo=gtk&logoColor=white
[GTK-url]: https://www.gtk.org/
[Cairo-shield]: https://img.shields.io/badge/Cairo-F39914?style=for-the-badge
[Cairo-url]: https://www.cairographics.org/
[PipeWire-shield]: https://img.shields.io/badge/PipeWire-1F2937?style=for-the-badge
[PipeWire-url]: https://pipewire.org/
[Safetensors-shield]: https://img.shields.io/badge/Safetensors-FFD21E?style=for-the-badge&logo=huggingface&logoColor=black
[Safetensors-url]: https://huggingface.co/docs/safetensors
