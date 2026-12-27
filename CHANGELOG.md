# Changelog

All notable user-facing changes to **bloody_voice** are documented in this file.

---

## v0.0.4 — 2026-12-27

A full-codebase audit and 5-round performance/reliability release that replaces brittle string hacks, `if/else` ladders, and idle UI polling with proper data structures and BLIS-style AVX2 SIMD kernels — making offline transcription **21%–40% faster (`1.27×–1.40×`, up to 68× real-time)**, speeding up quantized SIMD kernels by **1.77×–2.44×**, and cutting Desktop App idle CPU usage by **7.6× (`1.90%` → `0.25%`)**.

### ⚡ Performance

- **1.27×–1.40× Faster Offline Speech-to-Text (`21 ms` short clips, `84 ms` 5 s, `830 ms` 29.4 s — sub-second for 30 s speech!):**
  - Added a **3×4 register-tiled, L2-blocked F16C + AVX2 FMA GEMM microkernel** (`gemm_f16_3rows_4tokens_strided_simd`, 12 FMAs per 7 loads fitting cleanly in all 16 YMM registers over 32-token L2 panels), cutting L3 weight traffic by **~8×**.
  - Replaced Moonshine's Im2Col + transpose stem with **Zero-Im2Col, Zero-Transpose token-major `Conv1d`** (`conv1d_mono_to_seq_major_par`, `group_norm_1_seq_major_in_place_par`, `conv1d_token_major_par`) backed by multi-core K-major F16 pre-transposition at load time.
  - Replaced scalar `libm` transcendental calls in hot attention/activation loops with **8-wide AVX2 SIMD** `fast_exp_f32x8` (Cody-Waite range reduction + degree-6 polynomial + branchless IEEE-754 `rotate_left` bitcast), sign-free Abramowitz &amp; Stegun 7.1.26 `fast_gelu_f32x8`, `fast_tanh_f32x8`, fused `swiglu_split_into` / `swiglu_mul_in_place`, and 100% SIMD `softmax_in_place_len`.
  - Upgraded `Q8_0` and `Q4_0` dot products to accumulate in `f32x8.fma` vectors without per-block horizontal `reduce_add` stalls and added 4-row-tiled `Q4_0` (**1.77× faster `512×512` `Q8_0`**, **2.44× faster `512×512` `Q4_0`**, **1.90× faster `2048×2048` `Q4_0`**).
  - Upgraded `KvCache` to head-major `[layer, kv_head, pos, head_dim]` with GQA KV-group sharing, upgraded `bidirectional_attention_par` to **4-query-tiled AVX2**, fused decoder `self_qkv` via `WeightMatrix.concat_rows`, and split `SlmModel.forward_hidden_step` to skip $P - 1$ redundant `[151936 × dim]` LM-head projections during prompt prefill.
- **7.6× Lower Desktop App Idle CPU (`1.90%` → `0.25%` CPU):**
  - Gated GTK3/Cairo pill repaints with dirty-flag tracking (**0 Cairo redraws/sec when idle or hidden** vs 71/sec), switched animations/VU ballistics to monotonic wall-clock time, added adaptive HUD polling (`50 Hz` active / `4 Hz` idle / `0 Hz` OFF), Blood-side `TrayState` deduplication (0 idle FFI allocations), mtime-gated config/model scans, and zero-allocation `WarmMic.pump_frame_into`.

### 🧠 Algorithmic &amp; Accuracy Improvements

- **Exact 256-Byte GPT-2 Tokenizer &amp; $O(L \log L)$ Min-Heap BPE (`pkg/voice_tok`):** Replaced the hardcoded 7-entry GPT-2 decode map and $O(L^2)$ string-merge loop with the exact 256-byte `bytes_to_unicode()` bijection, precomputed `id_to_bytes` zero-`.replace()` decode, atomic special-token pre-splitting (`<|im_start|>` etc.), `u64`-packed merge keys, and an $O(L \log L)$ doubly-linked-list + min-heap BPE encoder.
- **LocalAgreement-2 Bounded Rolling-Window Streaming (`pkg/voice_asr/stream.blood`):** Added `word_lcp_len` prefix stabilization and `merge_overlap_words` boundary deduplication over a bounded 12 s / 1.5 s-overlap rolling window ($O(T)$ compute).
- **Zero-Hardcoding Cleaner &amp; Fixed 6 Real-World English/Code Bugs (`pkg/voice_core`):**
  - Fixed `"today we actually use Rust"`, `"don't scratch that itch"`, `"10 - 5 equals 5"`, `"red dot on screen"` (Code mode), `"she had had enough"`, abbreviations (`"e.g."`), and self-containing dictionary double-expansion (`"flow" → "Wispr Flow"`).
  - Upgraded dictionary application to single-pass first-byte-indexed longest-match with UTF-8 word boundaries, workspace `@file` tagging to a pre-indexed `Map`, app-mode routing to token matching (so `"BarcodeScanner"` no longer matches `"code"`), and `learn_corrections` to LCS alignment.
- **Audio DSP &amp; Anti-Hallucination Hardening (`pkg/voice_dsp`):** Upgraded resampling to Hann-windowed sinc anti-aliasing for all downsample ratios `> 1.01`, added zero-click DC filter + per-sample AGC ramp, adaptive cached Hann windows in `SpectrumAnalyzer`, and temporal RMS modulation depth (`rms_cv >= 0.24`) in `condition_speech_for_asr` to preserve **0/4** noise hallucinations.

### 🐛 Reliability, Security &amp; C-Bridge Fixes

- **Replaced Brittle Ladders &amp; Offsets:** Replaced the 95-line US-QWERTY `if` chain with an $O(1)$ `ASCII_EVDEV_LUT: [u16; 128]`, replaced `evdev` and `voice_ui` `if` chains with `match`, and replaced hardcoded byte-offset slices in UI command parsing with `.split(":")` dispatch.
- **Fixed Native C-Bridge &amp; Shell Bugs:** Fixed `GtkMenu` widget leaks and cleanup in `gtk_pill.c`, fixed Cairo premultiplied→straight alpha SNI tray icons in `tray_sni.c`, fixed uninitialized Win32 `CreateBitmap` mask in `tray_win.c`, guaranteed `Ctrl`/`Shift` release on error in `portal_input.c`, fixed non-blocking short-write &amp; native `struct input_event` serialization in `uinput_ioctl.c`, fixed `cmd_hud` EOF 100% CPU busy-spin, and added `Gio.Cancellable` + `_destroyed` teardown guards in the GNOME Shell extension.
- **Config &amp; Download Hardening:** Atomic config writes (`std.sys.Fs.write_atomic`), $O(1)$ `OpenHow.Append` history writes, proper HTTP `transfer-encoding` + overflow-safe chunked hex parsing, dynamic multipart nonce boundaries, `$HF_ENDPOINT` support, resumable stall-guarded downloads, and path-traversal checks.

### 🔧 Verification

- Full 10-package workspace passes `blood check`, `blood lint` (**0 warnings**), and `blood test` (**52/52 tests**, including AVX2 `exp`/`gelu`/`tanh`/`silu`/`softmax` `< 1e-5` parity vs `libm`, zero-Im2Col `Conv1d` parity, `Q4_0` 4-row-tiled parity, and `LocalAgreement-2` tests).
- Verified live on Ubuntu GNOME Wayland (`0.25%` steady-state Desktop App idle CPU, `0.44%` daemon idle CPU, `0` zombies across `OFF → ON → quit`).

---

## v0.0.3 — 2026-12-27

Adds a standalone cross-platform **Desktop App** (`bloody-voice app`) with a **one-click ON / OFF toggle right in your system notification bar** (like Wi-Fi &amp; Bluetooth) — eliminating any need for browser or IDE extensions while giving you instant mic kill-switch control across every app on your machine.

### ✨ New Features

- **Unified Single-Instance Desktop App (`bloody-voice app`):** Launches the system bar toggle, minimal floating capsule pill, and managed warm `bloody-voice daemon` together with a single command (`bloody-voice app` or `--standby` at login).
- **Native Cross-Platform System Bar / Tray Toggle (Zero Extra Dependencies):**
  - **Linux (`pkg/voice_ui/tray_sni.c`):** Pure GIO D-Bus `org.kde.StatusNotifierItem` + `com.canonical.dbusmenu` implementation with Cairo-rendered dynamic 24×24 waveform icons (gray = OFF, white capsule = ON, crimson = Listening, amber = Transcribing) and quick menu (`Bloody Voice: ON/OFF`, `Start/Stop Dictating`, `Floating Pill`, `Realtime Cursor`, `Record & Text`, active model, `Quit`). Works immediately on Ubuntu GNOME (`ubuntu-appindicators`), KDE Plasma, XFCE, and Waybar/Hyprland/Sway without installing `libayatana-appindicator`.
  - **Windows (`pkg/voice_ui/tray_win.c`):** Native Win32 `Shell_NotifyIconW` notification area icon and popup menu.
- **Built-In GNOME 45–50 Quick Settings Pill:** `bloody-voice app install` installs a native ESM `QuickSettings.QuickToggle` + `SystemIndicator` extension (`bloody-voice@aswin402`) that adds a **Bloody Voice** toggle pill directly inside GNOME's top-right Quick Settings panel next to Wi-Fi and Bluetooth.
- **Cross-Platform Desktop Installer (`bloody-voice app install` / `uninstall`):** Installs the scalable SVG app icon, freedesktop `.desktop` Applications Menu launcher (with right-click quick actions), login autostart entry (`--standby`), GNOME Quick Settings extension on Linux, and macOS LaunchAgent `.plist`.
- **Desktop App CLI Controls:** Added `bloody-voice app [start|--standby|on|off|toggle|dictate|pill|status|quit|install|uninstall]` over `$XDG_RUNTIME_DIR/bloody_voice_app.sock` returning structured JSON status (`AppStatusSnapshot`).

### 🔧 Improvements &amp; Fixes

- **Clean Hardware Mic Kill-Switch &amp; Zero Zombie Processes:** Toggling **OFF** stops and reaps the managed `std.sys.IoChild` daemon cleanly (`0` `<defunct>` processes across repeated ON/OFF cycles), closes the PipeWire microphone completely, hides the floating pill (`FloatingPill.set_visible(false)`), and drops HUD polling to zero.
- **Pill Close-to-Standby Behavior:** Closing the floating pill while the system tray is active cleanly powers Bloody Voice OFF into standby rather than exiting the tray icon, so one click brings it right back.

### 🔧 Verification

- Full 10-package workspace passes `blood check`, `blood lint` (0 errors), and `blood test` (**47/47 tests**).
- Verified live on Ubuntu GNOME Shell 50.1 (Wayland): `org.kde.StatusNotifierItem` live in `StatusNotifierWatcher`, 0 GNOME Shell journal errors, and 0 zombie processes across repeated `OFF → ON` cycles.

---

## v0.0.2 — 2026-12-27

A major real-world performance, accuracy, and stability release driven by 4 rounds of end-to-end speech benchmarking, static spill/trap profiling, and live Wayland daemon testing — making offline transcription **3.1× faster (up to 34× real-time)**, cutting peak memory usage by **41.5%**, and eliminating silence/room-noise hallucinations completely.

### ⚡ Performance

- **3.1× Faster Offline Speech-to-Text (`33–152 ms` phrases, `34×` real-time):**
  - Added hardware **F16C SIMD** (`std.simd.f16x8.to_f32` + `f32x8.fma`), 4-row-tiled `matvec`, and 4-token-tiled `matmul_seq` kernels for encoder/decoder layers.
  - Upgraded `Q8_0` and `Q4_0` dot products to low-register-pressure `i16x16.widen_i8` + `i16x16.madd` (`vpmaddwd`) + branchless SIMD rounding, eliminating all 138 register spills and 28 loop traps in the previous quantized kernel (**3.3×–5.3× faster Q4_0**, **2.8× faster LM head**).
  - Upgraded Moonshine `conv2` (`kernel=7`) and `conv3` (`kernel=3`) from scalar loops to multi-core **Im2Col + 4-token-tiled AVX2 SIMD** (`conv1d_par_seq_major`), eliminating the post-stem transpose.
  - Precomputed RoPE `cos`/`sin` tables (`RopeTable`) once at model load, removing hundreds of thousands of `pow()` and `sin_cos()` calls per utterance.
  - Added multi-core head-contiguous `bidirectional_attention_par`, head-contiguous `cross_attention_step_head_major`, SIMD `axpy_f32_simd`, SIMD LayerNorm/RMSNorm, and multi-core exact GELU (`gelu_in_place_par`).
  - Eliminated 878 stack spills in `MoonshineModel.decode_greedy` by extracting out-of-line `run_decoder_layer_step`.
- **2× Faster Cold Startup &amp; 41.5% Less Memory (`184 MB` → `107 MB` peak RSS, `89.4 MB` live warm daemon):**
  - Added zero-copy streaming `SafeTensorsStream` (`std.sys.Fs.read_exact_at`) with direct multi-core raw-F32 → F16/Q8_0 conversion so the full `.safetensors` file is never duplicated in RAM.
  - Stored decoder embeddings as compact `F16` and the 32K-vocab LM head (`proj_out`) as L3-cache-resident `Q8_0`.
- **Zero-Allocation 50 Hz Live Voice Spectrum (`6 µs/frame`):** Added precomputed-twiddle `SpectrumAnalyzer` (0.03% of the 20 ms frame budget) and zero-per-step-allocation `SlmScratch` + `RopeTable` for local cleanup SLMs.

### 🐛 Fixes

- **Eliminated Silence, Room-Noise &amp; Click Hallucinations (`4/4` → `0/4`):** Added adaptive percentile noise-floor speech gating, ZCR/spectral-slope rejection, voiced-only normalization, and leading/trailing silence trimming (`condition_speech_for_asr`), stopping phantom `"You"` / `"Oh"` / `"Daniel"` outputs and speeding up silence-padded clips by **3.9×**.
- **Fixed Realtime Ghost Duplicates &amp; Faster Pre-Edit Streaming:** Added `should_drop_realtime_chunk` to suppress low-SNR phantom tails and consecutive short duplicate chunks (e.g., `"+ Daniel"` / `"+ Daniel"`), conditioned live pre-edit drafts, and tightened pre-edit refresh (`650 ms` → `320 ms`) and natural pause commits (`480 ms` → `400 ms`).
- **Fixed 8 Tier-0 Cleaner Edge-Case Bugs (`8/16` → `16/16`):**
  - Fixed `"actually"` backtracking corrupting ordinary English sentences (e.g., `"This new engine is actually really good"` is now preserved verbatim while explicit `"actually make it ..."` / comma-paused corrections still resolve).
  - Fixed dangling `",."` punctuation, orphan commas left after parenthetical fillers (`"I, uh, think"` → `"I think"`), and dropped standalone punctuation tokens (`"hello , world !"` → `"Hello, world!"`).
  - Added 2..8-word phrase repetition collapse, English pronoun `"I"` / contraction capitalization (`"i'm"`, `"i'll"`, `"i've"`, `"i'd"`), post-sentence capitalization after `.`/`?`/`!`, and preposition preservation during backtracking.
- **Fixed Decoder N-Gram Repetition Loops:** Added `detect_ngram_loop` (2..8-token cycles) in greedy Moonshine decoding to cleanly stop runaway repeated clauses.
- **Fixed CLI &amp; Audio Fidelity Edge Cases:** Wired `--app NAME` flag in `bloody-voice dictate`, added triangular anti-aliasing when downsampling 48 kHz → 16 kHz WAVs, preserved phase cleanly on DC-centered audio with 280 ms trailing consonant padding, and added GNOME XWayland active app detection for `history.jsonl`.

### 🔧 Verification

- Full 10-package workspace passes `blood check`, `blood lint` (0 warnings), and `blood test` (**46/46 tests**).
- Verified live on Ubuntu GNOME Wayland (`cursor=ibus`, `89.4 MB` steady-state daemon RSS, `~20.4 ms` IPC latency).

---

## v0.0.1 — 2026-12-27

Initial public release of **bloody_voice** — a fast, open-source, local-first &amp; online-ready Wispr Flow alternative built from scratch in native **Blood (`v0.0.24`)** as a single ~1.7 MB executable with zero Electron, zero `whisper.cpp`, zero `llama.cpp`, and zero Python runtime.

### ✨ New Features

- **Pure-Blood Offline Speech-to-Text (Moonshine ASR):** Full native implementation of `MoonshineForConditionalGeneration` loading Hugging Face `.safetensors`, `config.json`, and `tokenizer.json` directly with automatic on-load `Q8_0` SIMD quantization and multi-core CPU inference (~94–350 ms live phrases, ~10× real-time).
- **Pure-Blood Offline Local Cleanup SLMs:** Built-in GQA + RMSNorm + Split-Half RoPE + SwiGLU + KV-cache transformer supporting local Qwen2.5, SmolLM2, and Llama checkpoints alongside `<1 ms` deterministic Tier-0 cleanup.
- **Record &amp; Text + Realtime Cursor Modes:** Switch seamlessly between full-utterance **Record &amp; Text** and Wispr Flow-style **Realtime Cursor** dictation that streams cleaned phrases straight into your active text field.
- **Local Model Manager &amp; Live Hot-Switcher:** List, download, and switch models on the fly (`bloody-voice model list | pull <id|hf:owner/repo> [--as NAME] [--use] | use <id|path>`), keeping `moonshine-tiny` ready while supporting `moonshine-base`, `smollm2-135m`, `smollm2-360m`, `qwen2.5-0.5b`, `qwen2.5-1.5b`, and custom Hugging Face repositories with zero daemon restart.
- **Smart Text Cleanup &amp; Vibe-Coding Tools:** Automatic filler and stutter removal, backtracking self-correction resolution (`"wait no..."`), dynamic voice snippets (`{{date}}`, `{{app}}`), personal dictionary, app-aware tone routing, and automatic `@filename` local workspace tagging (privacy-first, zero screenshots).
- **Online Provider Integrations:** Optional cloud ASR (**Groq Whisper**, **Deepgram Nova-3**, **OpenAI**) and cloud/local LLM cleanup (**Groq**, **Cerebras**, **Fireworks**, **OpenAI**, localhost **Ollama**) using audited TLS with API keys isolated from process arguments.
- **Local Analytics &amp; History:** Privacy-preserving local JSONL dictation history (`history.jsonl`) with WPM and estimated typing time-saved tracking (`bloody-voice history`, `bloody-voice stats`).

### 🖥️ Minimal Floating Pill UI

- **Clean Floating Capsule Design:** Frameless matte-black native GTK3 + Cairo capsule pill with symmetrical 7-bar diamond waveform, hairline divider, Record/Stop (`■`) action ring, and `∨` dropdown chevron — draggable anywhere on screen and non-focus-stealing.
- **True Real-Time Voice-Synced Waveform:** Powered by a pure-Blood 512-point Radix-2 FFT 7-band speech spectrum analyzer gated against the live ambient room noise floor with fast-attack / smooth-release VU ballistics (still in silence, synced 1:1 with live speech at 50 Hz / 60 FPS).
- **Live UI Customization (`∨` Dropdown):** Customize **Theme** (`Noir Black`, `Midnight Glass`, `Snow Light`, `Crimson Noir`), **Pill Size** (`Compact`, `Balanced`, `Large`), **Opacity** (`100%`, `96%`, `82%`), **Waveform Style** (`Diamond`, `Studio 11-bar`, `Minimal Dots`), and **Always on Top** — all persisted automatically to `config.json`.
- **In-Pill Model Switching &amp; Downloads:** Switch active ASR/SLM models or trigger background Hugging Face model downloads directly from the `∨` dropdown menu.

### 🔌 Native OS &amp; Cursor Injection Cascade

- **Native Linux IBus Engine (Primary on GNOME Wayland):** Pure-Blood bus discovery + native D-Bus IBus engine providing **live underlined pre-edit text right at your cursor** and atomic full-UTF-8/emoji commits with zero Remote Desktop prompts, zero orange top-bar indicator, and zero `sudo`.
- **Pure-Blood `/dev/uinput` Virtual Keyboard:** Native 24-byte Linux `input_event` synthesis and US-QWERTY keycode/chord encoder with zero external `ydotool` or `dotool` dependency (`bloody-voice setup uinput` prints the one-time `udev` rule).
- **Focus-Aware Ephemeral GNOME Portal Fallback:** Automatically detects non-IME Wayland apps (such as Electron / Obsidian / VS Code), silently opens GNOME's RemoteDesktop keyboard portal using a rotating `restore_token`, and auto-closes after 8 seconds of idle so GNOME's top-bar indicator disappears when not dictating.
- **Hybrid Auto-Paste + Clipboard Restore:** Uses instant `Ctrl+V` (or `Ctrl+Shift+V` for terminals) for long paragraphs and emoji while saving and restoring your original clipboard automatically.
- **Cross-Platform Support:** Linux Wayland &amp; X11 (`pw-cat`, `parec`, `arecord`, `wtype`, `ydotool`, `xdotool`, `wl-copy`, `xclip`), macOS (`rec`/`ffmpeg`, `pbcopy`, `osascript`), Windows (`ffmpeg`, PowerShell clipboard &amp; `SendKeys`), and pure-Blood Linux `evdev` Push-to-Talk + Double-Tap Hands-Free support.

### ⚡ Performance &amp; Fixes

- **0 ms Warm Microphone Trigger:** Persistent PipeWire `WarmMic` stream keeps the audio hardware awake with a rolling 300 ms pre-roll, eliminating cold-open hardware DC-settle ramps on Ryzen/laptop codecs.
- **Pure-Blood SIMD &amp; Multi-Core Parallelism:** 2×-unrolled `f32x8.fma`, 4×-unrolled `Q8_0` `i8x32.sdot`, `Q4_0`, and `std.tasks.PoolTasks` multi-core kernels (~7.4× speedup on 2048×2048 matvec vs single-core FP32).
- **Streaming Accuracy Hardening:** Added adaptive noise-floor gating, DC-settle filtering, short-chunk noise-artifact filtering, and natural pause/valley splitting for cleaner live dictation.
- **Clean Quality Gate:** Full 10-package workspace passes `blood check`, `blood lint` (0 warnings), and `blood test` (43/43 tests).
