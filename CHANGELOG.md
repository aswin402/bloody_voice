# Changelog

All notable user-facing changes to **bloody_voice** are documented in this file.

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
