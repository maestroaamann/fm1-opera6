# OPERA-6 — SIEL Opera 6 Emulation for M-VAVE FM-1

A custom firmware for the **M-VAVE FM-1** emulating the 1983 **SIEL Opera 6** Italian six-voice analog polysynth (built on [fm1-base](https://github.com/charlesvestal/fm1-base) and [felucca-bsp](https://github.com/hugelton/felucca-bsp)).

## Architecture
- **6-Voice Polyphony** (`POLY6`), **6-Voice Stacked Unison** (`UNI6`), and **Legato Mono** (`MONO`) with portamento and adjustable per-voice analog component tolerance (`ANLG DRIFT`).
- **Dual PolyBLEP Oscillators per Voice (12 total)**:
  - **OSC A**: Ramp, Pulse, Both, or Off; `16' / 8' / 4'` footage; variable Pulse Width (`5%–95%`).
  - **OSC B**: Ramp, Pulse, Both, or Off; `16' / 8' / 4'` footage; Coarse (`-12..+12` st); Fine Detune (`-50..+50` cents); authentic `OFF / HALF / FULL` level switch.
  - **White Noise** generator mixed pre-filter.
- **SSM2044 24 dB/oct 4-Pole Resonant Low-Pass Filter**: Zero-delay feedback TPT topology with smooth OTA soft saturation, accurate `0–100%` keyboard tracking, and clean sine-wave self-oscillation at `RESO >= 82`.
- **SSM2056 Exponential Envelope Generator & Velocity Dynamics**:
  - Attack / Decay / Sustain / Release with authentic `BOTH` (VCF+VCA), `VCF+GATE`, and `VCA` routing modes.
  - Signature Opera 6 touch sensitivity: Velocity → VCF Cutoff, Velocity → VCA Level, Velocity → Attack speed, plus per-key pressure (aftertouch) modulation.
- **Triple LFOs**:
  - **LFO 1**: Pitch vibrato (`A+B`, `A`, or `B`; Triangle, Square, or Sample & Hold) + Mod Wheel (`CC 1`).
  - **LFO 2**: SSM2044 filter cutoff sweep.
  - **LFO 3**: Independent Pulse Width Modulation (PWM).
- **Stereo Vintage BBD Chorus & Italian Ensemble**: `OFF`, `CHOR I`, `CHOR II`, `ENSEM`, plus stereo voice pan spread.
- **95 Programmable Patch Slots (`00`–`94`)**: Slots `00`–`31` ship with voiced 1983 Italian analog factory patches; slots `32`–`94` are user memory persisted in flash (and backed up/restored via USB companion).
- **Connectivity**: USB Audio IN/OUT, USB-MIDI, TRS MIDI IN, and open-stack Bluetooth MIDI (`opera6-1.0.0.fwsc`, zero JieLi binary blobs). Supports both original Puya (`0x856014`) and newer UC25HQ80 (`0xB36014`) flash chips as well as newer ST7789V screens.

## FM-1 Front-Panel Controls
| Control | Function |
| --- | --- |
| `PRESET` encoder | Browse patches `00`–`94` (or pick destination slot when saving) |
| `SELECT` encoder | Cycle all 10 pages |
| `ALGO` encoder | Quick Chorus mode (or `OSC B Footage` on the OSC B page) |
| `HOME` | Performance view (`00–94` 7-seg LED, `V1–V6` meters, live VCF/ADSR curves; `K1` Cutoff, `K2` Reso, `K3` Env Amt, `K4` LFO3 PWM) |
| `EDIT` | Press repeatedly to toggle **OSC A (1/2)** and **OSC B (2/2)** |
| `SEL` | **VCF 2044** (Cutoff, Resonance, EG Depth, Key Track) |
| `ENV` | Press repeatedly to toggle **EG 2056 ADSR (1/2)** and **DYNAMICS (2/2)** |
| `LFO` | Press repeatedly to toggle **LFO 1+2 (1/2)** and **LFO 3 / Config (2/2)** |
| `FX` | **Voice Mode & Chorus** (Poly6/Uni6/Mono, Glide/Uni Detune, Chorus, Stereo Spread) |
| `GLO` | **Global / MIDI** (MIDI Ch OMNI/1–16, Velocity Curve, Pitch Bend Range, Analog Drift) |
| `PLAY` | Toggle built-in 80s Italian synth audition demo |
| `ARP` | A/B Compare (edited vs. saved patch) |
| `SEQ` | Quick-cycle Voice Mode (`POLY6` → `UNI6` → `MONO`) |
| `SAVE` | Press once to select target slot (`00`–`94`), press `SAVE` again to write to flash |
| `REC` | Tap: All Notes Off · Hold 1 s: Toggle Bluetooth MIDI On/Off |
| `OCT-` / `OCT+` | Transpose keyboard `-2..+2` octaves |

## MIDI CC Map
- `CC 1` Mod Wheel · `CC 64` Sustain · `CC 70` Pulse Width · `CC 71` Resonance · `CC 72` Release · `CC 73` Attack · `CC 74` Cutoff · `CC 75` Decay · `CC 93` Chorus · `Program Change 0–94` Patch Recall · Pitch Bend & Poly/Channel Aftertouch.

## Flashing & Recovery
> **Always take a full 1 MiB flash backup with [M-Flasher](https://github.com/jvitkauskas/m-flasher) before flashing any custom firmware.**

1. Connect your M-VAVE FM-1 via USB-C.
2. Flash `opera6-1.0.0.fwsc` (with Bluetooth MIDI) or `opera6-1.0.0-usb.fwsc` (USB-only) using:
   - `python3 fm1-base/tools/fm1_install.py build/opera6-1.0.0.fwsc`, or
   - [M-Flasher](https://github.com/jvitkauskas/m-flasher), or
   - Any compatible Web MIDI FM-1 installer in Chrome/Edge.
3. **Rescue**: Hold **REC** while powering on to enter ROM download mode (`4C4A:8057`).

## License
MPL-2.0. Built on `fm1-base` and `felucca-bsp` (MPL-2.0).
