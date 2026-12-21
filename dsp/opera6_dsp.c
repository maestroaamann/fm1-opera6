/* SPDX-License-Identifier: MPL-2.0 */
/* SIEL Opera 6 DSP engine:
 *   - 6-voice polyphonic / 6x stacked unison / legato mono allocation
 *   - Dual PolyBLEP anti-aliased oscillators per voice (Ramp / Pulse / Both, 16'/8'/4', PWM)
 *   - White noise generator (XorShift32)
 *   - 4-pole ZDF/TPT SSM2044 24dB/oct low-pass filter with OTA soft saturation,
 *     accurate 0..100% keyboard tracking, and clean sine self-oscillation
 *   - SSM2056 exponential ADSR (BOTH / VCF+GATE / VCA) + velocity to VCF/VCA/Attack
 *   - Triple LFOs: LFO1 (Pitch, Tri/Sqr/S&H), LFO2 (VCF), LFO3 (independent PWM)
 *   - Stereo vintage BBD Chorus I / II / Italian Ensemble + stereo voice pan
 *   - Built-in 80s Italian synth audition demo (PLAY button)
 *
 * Compiled as a separate -O2 unit (fm1.toml: o2 = ["dsp/opera6_dsp.c"]).
 * Hot per-sample inner loop runs from SRAM (PLAT_RAM_CODE) with zero XIP calls.
 * Single-precision float only; no doubles, no libm, no 64-bit divisions. */

#include <stdint.h>
#include "plat.h"
#include "fastmath.h"
#include "opera6_dsp.h"

#define OP6_SR 44117.6f                 /* measured FM-1 ALNK0 audio rate */
#define OP6_INV_SR (1.0f / OP6_SR)
#define OP6_CHOR_MASK 1023u             /* 1024-sample stereo BBD delay (~23.2 ms) */

enum {
    ENV_IDLE = 0,
    ENV_ATK,
    ENV_DEC,
    ENV_SUS,
    ENV_REL
};

/* Per-voice persistent DSP state */
typedef struct {
    int32_t  note;                      /* MIDI note, or -1 if unused */
    uint32_t age;                       /* voice allocation timestamp */
    uint8_t  gate;                      /* 1 while key/sustain held */
    uint8_t  held;                      /* 1 while physical/MIDI key held */
    uint8_t  env_stage;                 /* ENV_* */
    uint8_t  vel;                       /* 1..127 */
    uint8_t  prs;                       /* 0..127 poly aftertouch */
    float    vel_f;                     /* curved velocity 0..1 */
    float    pitch_cur;                 /* current MIDI note (float, for glide) */
    float    pitch_tgt;                 /* target MIDI note */
    float    ph_a;                      /* OSC A phase 0..1 */
    float    ph_b;                      /* OSC B phase 0..1 */
    float    env;                       /* SSM2056 EG 0..1 */
    float    vca_gate;                  /* fast gate+release VCA for VCF+GATE mode */
    float    s0, s1, s2, s3;            /* 4-pole SSM2044 TPT integrator states */
    /* Per-block control-rate parameters (computed in XIP, consumed in SRAM loop) */
    float    inc_a;
    float    inc_b;
    float    pw;
    float    g;                         /* TPT 1-pole gain G = tan/(1+tan) */
    float    k;                         /* SSM2044 resonance feedback 0..4.08 */
    float    env_atk_c;                 /* attack coeff per sample */
    float    env_dec_c;                 /* decay coeff per sample */
    float    env_rel_c;                 /* release coeff per sample */
    float    env_sus;                   /* sustain level 0..1 */
    float    vca_scale;                 /* velocity-scaled voice amplitude */
    float    pan_l;
    float    pan_r;
    uint8_t  active;                    /* 1 if voice renders this block */
} op6_voice_t;

/* Block-constant render parameters passed to the SRAM inner loop */
typedef struct {
    uint32_t n;
    uint8_t  osc_a_wave;
    uint8_t  osc_b_wave;
    uint8_t  eg_mode;
    uint8_t  chorus_mode;
    float    osc_b_gain;
    float    noise_gain;
    float    master_tgt;
    float    chor_inc1;
    float    chor_inc2;
    float    chor_inc3;
    float    chor_depth;
    float    chor_wet;
} op6_block_t;

/* Subtle analog component tolerances per voice (SSM2031/SSM2044 card spread) */
static const float VOICE_PITCH_TOL[OPERA6_VOICES] = { -0.025f, 0.018f, -0.012f, 0.028f, -0.020f, 0.014f };
static const float VOICE_CUT_TOL[OPERA6_VOICES]   = {  0.980f, 1.022f,  0.992f, 1.018f,  0.985f, 1.010f };
static const float VOICE_PAN_POS[OPERA6_VOICES]   = { -0.85f,  0.85f, -0.50f,  0.50f,  -0.20f,  0.20f  };
static const float UNISON_DET[OPERA6_VOICES]      = { -1.00f,  1.00f, -0.55f,  0.55f,  -0.22f,  0.22f  };

/* Stereo chorus delay buffer in the 336 KB .pool region (8 KB) */
static float chor_l[OP6_CHOR_MASK + 1u] PLAT_POOL;
static float chor_r[OP6_CHOR_MASK + 1u] PLAT_POOL;

/* Engine state */
static opera6_patch_t cur_patch;
static op6_voice_t voices[OPERA6_VOICES];
static uint32_t voice_clock = 1u;
static uint32_t rng_state = 0x19830606u;
static uint32_t chor_wr = 0u;
static float    chor_ph1 = 0.0f, chor_ph2 = 0.33f, chor_ph3 = 0.67f;
static float    gain_now = 0.0f;

/* Triple LFO phases & S&H value */
static float    lfo1_ph = 0.0f, lfo2_ph = 0.0f, lfo3_ph = 0.0f;
static float    lfo1_sh = 0.0f;

/* Performance controllers */
static float    ctrl_bend = 0.0f;       /* -1 .. +1 */
static float    ctrl_mod  = 0.0f;       /* 0 .. 1 */
static float    ctrl_cprs = 0.0f;       /* 0 .. 1 channel pressure */
static uint8_t  ctrl_sustain = 0u;
static uint8_t  cfg_bend_range = 2u;    /* semitones (default 2, Opera 6 up to 7 = fifth) */
static uint8_t  cfg_drift = 35u;        /* analog component spread 0..100 */
static uint8_t  cfg_vel_curve = 1u;     /* 0=SOFT, 1=NORM, 2=HARD */
static int32_t  mono_last_note = -1;

/* Built-in 80s Italian synth demo sequence (toggled by PLAY) */
static volatile uint8_t demo_on = 0u;
static uint32_t demo_samples = 0u;
static uint32_t demo_step = 0u;
static int8_t   demo_held[4] = { -1, -1, -1, -1 };

/* Telemetry for UI */
static opera6_meter_t meter;

/* ----------------------------------------------------- inline SRAM helpers --- */

/* Fast rational tanh approximation: smooth saturation, exact near 0, clamps [-1, 1],
 * zero exp(), zero branches inside [-3, 3], ideal for SSM2044 OTA warmth. */
static inline __attribute__((always_inline)) float op6_tanh(float x)
{
    float x2;
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* PolyBLEP residual for band-limited Ramp & Pulse oscillators */
static inline __attribute__((always_inline)) float op6_blep(float t, float dt)
{
    if (dt <= 0.0f)
        return 0.0f;
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

/* Fast triangle LFO from phase [0, 1) -> [-1, +1] (zero trig calls in SRAM) */
static inline __attribute__((always_inline)) float op6_tri(float ph)
{
    float t = ph * 4.0f;
    if (t < 1.0f)
        return t;
    if (t < 3.0f)
        return 2.0f - t;
    return t - 4.0f;
}

/* -------------------------------------------------------- SRAM audio loop --- */
/* Marked PLAT_RAM_CODE: runs directly from on-chip SRAM with zero XIP cache misses
 * and zero calls to any non-inline / flash function (verified by tools/ramcode.py). */
static PLAT_RAM_CODE void opera6_dsp_loop(int32_t *lr, const op6_block_t *b)
{
    uint32_t i, v;
    uint32_t n = b->n;
    uint32_t rng = rng_state;
    uint32_t wr = chor_wr;
    float gnow = gain_now;
    float gtgt = b->master_tgt;
    float cph1 = chor_ph1, cph2 = chor_ph2, cph3 = chor_ph3;
    float ob_gain = b->osc_b_gain;
    float nz_gain = b->noise_gain;
    uint8_t wa = b->osc_a_wave;
    uint8_t wb = b->osc_b_wave;
    uint8_t egm = b->eg_mode;
    uint8_t cmode = b->chorus_mode;

    for (i = 0; i < n; i++) {
        float mix_l = 0.0f;
        float mix_r = 0.0f;
        float nz = 0.0f;

        if (nz_gain > 0.0f) {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            nz = ((float)((int32_t)rng) * (1.0f / 2147483648.0f)) * nz_gain;
        }

        for (v = 0; v < OPERA6_VOICES; v++) {
            op6_voice_t *vc = &voices[v];
            float osc = 0.0f;
            float env, vca, g, g2, g3, g4, k, S, u, dv, y;

            if (!vc->active)
                continue;

            /* SSM2056 exponential ADSR envelope */
            env = vc->env;
            if (vc->env_stage == ENV_ATK) {
                env += (1.18f - env) * vc->env_atk_c;
                if (env >= 1.0f) {
                    env = 1.0f;
                    vc->env_stage = ENV_DEC;
                }
            } else if (vc->env_stage == ENV_DEC) {
                env += (vc->env_sus - env) * vc->env_dec_c;
                if (env <= vc->env_sus + 0.0005f) {
                    env = vc->env_sus;
                    vc->env_stage = ENV_SUS;
                }
            } else if (vc->env_stage == ENV_SUS) {
                env += (vc->env_sus - env) * 0.002f;
            } else if (vc->env_stage == ENV_REL) {
                env -= env * vc->env_rel_c;
                if (env < 0.00025f) {
                    env = 0.0f;
                    vc->env_stage = ENV_IDLE;
                }
            }
            vc->env = env;

            /* VCA envelope: either shared ADSR (Opera 6 default) or fast gate + release */
            if (egm == OP6_EG_VCF_GATE) {
                float vg = vc->vca_gate;
                if (vc->gate)
                    vg += (1.0f - vg) * 0.018f;     /* ~1.2 ms clickless gate open */
                else
                    vg -= vg * vc->env_rel_c;
                if (vg < 0.00025f && !vc->gate)
                    vg = 0.0f;
                vc->vca_gate = vg;
                vca = vg;
            } else {
                vca = env;
            }

            if (vca <= 0.0f && vc->env_stage == ENV_IDLE && !vc->gate) {
                vc->active = 0u;
                continue;
            }

            /* OSC A (DCO 1): PolyBLEP Ramp / Pulse / Both */
            if (wa != OP6_WAVE_OFF) {
                float ph = vc->ph_a + vc->inc_a;
                float dt = vc->inc_a;
                float oa = 0.0f;
                if (ph >= 1.0f)
                    ph -= 1.0f;
                vc->ph_a = ph;

                if (wa == OP6_WAVE_RAMP || wa == OP6_WAVE_BOTH) {
                    float saw = 2.0f * ph - 1.0f - op6_blep(ph, dt);
                    oa += saw;
                }
                if (wa == OP6_WAVE_PULSE || wa == OP6_WAVE_BOTH) {
                    float pw = vc->pw;
                    float ph2 = ph - pw;
                    float pls;
                    if (ph2 < 0.0f)
                        ph2 += 1.0f;
                    pls = (ph < pw ? 1.0f : -1.0f) + op6_blep(ph, dt) - op6_blep(ph2, dt);
                    /* DC compensation for asymmetric pulse widths */
                    pls -= (2.0f * pw - 1.0f);
                    oa += pls;
                }
                if (wa == OP6_WAVE_BOTH)
                    oa *= 0.62f;
                osc += oa;
            }

            /* OSC B (DCO 2): PolyBLEP Ramp / Pulse / Both with OFF / HALF / FULL switch */
            if (wb != OP6_WAVE_OFF && ob_gain > 0.0f) {
                float ph = vc->ph_b + vc->inc_b;
                float dt = vc->inc_b;
                float ob = 0.0f;
                if (ph >= 1.0f)
                    ph -= 1.0f;
                vc->ph_b = ph;

                if (wb == OP6_WAVE_RAMP || wb == OP6_WAVE_BOTH) {
                    float saw = 2.0f * ph - 1.0f - op6_blep(ph, dt);
                    ob += saw;
                }
                if (wb == OP6_WAVE_PULSE || wb == OP6_WAVE_BOTH) {
                    float pw = vc->pw;
                    float ph2 = ph - pw;
                    float pls;
                    if (ph2 < 0.0f)
                        ph2 += 1.0f;
                    pls = (ph < pw ? 1.0f : -1.0f) + op6_blep(ph, dt) - op6_blep(ph2, dt);
                    pls -= (2.0f * pw - 1.0f);
                    ob += pls;
                }
                if (wb == OP6_WAVE_BOTH)
                    ob *= 0.62f;
                osc += ob * ob_gain;
            }

            /* Pre-filter mix (tiny thermal bias allows clean self-oscillation even with oscs off) */
            osc = osc * 0.42f + nz * 0.48f + 1.0e-5f;

            /* SSM2044 4-pole 24dB/oct ZDF/TPT resonant low-pass filter */
            g = vc->g;
            k = vc->k;
            g2 = g * g;
            g3 = g2 * g;
            g4 = g2 * g2;

            S = g3 * vc->s0 + g2 * vc->s1 + g * vc->s2 + vc->s3;
            /* Soft OTA nonlinearity in input and resonance feedback stabilizes self-oscillation */
            u = (op6_tanh(osc * 1.15f) - k * op6_tanh(S * 0.92f)) / (1.0f + k * g4);

            /* 4 cascaded TPT 1-pole stages */
            dv = (u - vc->s0) * g;
            y = dv + vc->s0;
            vc->s0 = y + dv;

            dv = (y - vc->s1) * g;
            y = dv + vc->s1;
            vc->s1 = y + dv;

            dv = (y - vc->s2) * g;
            y = dv + vc->s2;
            vc->s2 = y + dv;

            dv = (y - vc->s3) * g;
            y = dv + vc->s3;
            vc->s3 = op6_tanh((y + dv) * 0.95f) * (1.0f / 0.95f);

            /* Slight passband gain compensation for SSM2044 resonance dip */
            y *= (1.0f + 0.22f * k) * vca * vc->vca_scale;

            mix_l += y * vc->pan_l;
            mix_r += y * vc->pan_r;
        }

        /* Vintage stereo BBD Chorus / Italian Ensemble */
        if (cmode != OP6_CHOR_OFF) {
            float wet_l = 0.0f, wet_r = 0.0f;
            float d1, d2;
            chor_l[wr] = mix_l;
            chor_r[wr] = mix_r;

            cph1 += b->chor_inc1;
            if (cph1 >= 1.0f)
                cph1 -= 1.0f;
            cph2 += b->chor_inc2;
            if (cph2 >= 1.0f)
                cph2 -= 1.0f;

            d1 = 220.0f + b->chor_depth * op6_tri(cph1);
            d2 = 240.0f - b->chor_depth * op6_tri(cph2);

            {
                int32_t i1 = (int32_t)d1;
                float f1 = d1 - (float)i1;
                uint32_t r1a = (wr - (uint32_t)i1) & OP6_CHOR_MASK;
                uint32_t r1b = (r1a - 1u) & OP6_CHOR_MASK;
                wet_l = chor_l[r1a] + (chor_l[r1b] - chor_l[r1a]) * f1;

                int32_t i2 = (int32_t)d2;
                float f2 = d2 - (float)i2;
                uint32_t r2a = (wr - (uint32_t)i2) & OP6_CHOR_MASK;
                uint32_t r2b = (r2a - 1u) & OP6_CHOR_MASK;
                wet_r = chor_r[r2a] + (chor_r[r2b] - chor_r[r2a]) * f2;
            }

            if (cmode == OP6_CHOR_ENS) {
                /* 3rd faster BBD modulation tap for lush Italian string-ensemble shimmer */
                float d3, w3;
                int32_t i3;
                float f3;
                uint32_t r3a, r3b;
                cph3 += b->chor_inc3;
                if (cph3 >= 1.0f)
                    cph3 -= 1.0f;
                d3 = 310.0f + (b->chor_depth * 0.45f) * op6_tri(cph3);
                i3 = (int32_t)d3;
                f3 = d3 - (float)i3;
                r3a = (wr - (uint32_t)i3) & OP6_CHOR_MASK;
                r3b = (r3a - 1u) & OP6_CHOR_MASK;
                w3 = (chor_l[r3a] + chor_r[r3a]) * 0.5f;
                w3 += (((chor_l[r3b] + chor_r[r3b]) * 0.5f) - w3) * f3;
                wet_l = wet_l * 0.65f + w3 * 0.45f;
                wet_r = wet_r * 0.65f - w3 * 0.45f;
            }

            mix_l = mix_l * (1.0f - b->chor_wet * 0.45f) + wet_l * b->chor_wet;
            mix_r = mix_r * (1.0f - b->chor_wet * 0.45f) + wet_r * b->chor_wet;
            wr = (wr + 1u) & OP6_CHOR_MASK;
        }

        /* Warm analog master soft limiter + smoothed MASTER knob */
        gnow += (gtgt - gnow) * 0.004f;
        mix_l = op6_tanh(mix_l * 0.72f) * gnow;
        mix_r = op6_tanh(mix_r * 0.72f) * gnow;

        lr[2u * i]      = (int32_t)mix_l;
        lr[2u * i + 1u] = (int32_t)mix_r;
    }

    rng_state = rng;
    chor_wr = wr;
    chor_ph1 = cph1;
    chor_ph2 = cph2;
    chor_ph3 = cph3;
    gain_now = gnow;
}

/* ----------------------------------------------------- control-rate helpers --- */

static float op6_curve_vel(uint8_t vel)
{
    float v = (float)vel * (1.0f / 127.0f);
    if (cfg_vel_curve == 0u)            /* SOFT: easier to hit bright/loud */
        return fm_sqrtf(v);
    if (cfg_vel_curve == 2u)            /* HARD: expressive wide range */
        return v * v;
    return v;
}

/* Convert 0..100 time knob to per-sample exponential rate (2 ms .. 6.5 s) */
static float op6_env_coeff(uint8_t val, float speed_mult)
{
    float sec;
    if (val == 0u)
        sec = 0.002f;
    else
        sec = 0.0025f * fm_exp2f((float)val * 0.1135f);     /* ~2.5 ms .. 6.5 s */
    sec /= speed_mult;
    if (sec < 0.0012f)
        sec = 0.0012f;
    return 1.0f - fm_expf(-1.0f / (sec * OP6_SR));
}

/* Convert 0..100 LFO rate to Hz (0.08 Hz .. 18 Hz) */
static float op6_lfo_hz(uint8_t val)
{
    return 0.08f * fm_exp2f((float)val * 0.0782f);
}

static uint32_t op6_find_voice(int32_t note)
{
    uint32_t i, best = 0u, oldest_age = 0xFFFFFFFFu;

    /* 1. Re-use a voice already playing this exact note */
    for (i = 0; i < OPERA6_VOICES; i++)
        if (voices[i].active && voices[i].note == note)
            return i;

    /* 2. Prefer completely idle voice */
    for (i = 0; i < OPERA6_VOICES; i++)
        if (!voices[i].active)
            return i;

    /* 3. Prefer oldest releasing voice */
    for (i = 0; i < OPERA6_VOICES; i++) {
        if (!voices[i].gate && voices[i].age < oldest_age) {
            oldest_age = voices[i].age;
            best = i;
        }
    }
    if (oldest_age != 0xFFFFFFFFu)
        return best;

    /* 4. Steal oldest active voice */
    for (i = 0; i < OPERA6_VOICES; i++) {
        if (voices[i].age < oldest_age) {
            oldest_age = voices[i].age;
            best = i;
        }
    }
    return best;
}

static void op6_trigger_voice(uint32_t idx, int32_t note, uint8_t vel, int legato)
{
    op6_voice_t *vc = &voices[idx];
    vc->note = note;
    vc->age = voice_clock++;
    vc->gate = 1u;
    vc->held = 1u;
    vc->vel = vel ? vel : 1u;
    vc->vel_f = op6_curve_vel(vc->vel);
    vc->prs = 0u;
    vc->pitch_tgt = (float)note;
    if (!vc->active || !legato) {
        vc->pitch_cur = (float)note;
        vc->env_stage = ENV_ATK;
        if (!vc->active) {
            vc->env = 0.0f;
            vc->vca_gate = 0.0f;
            vc->s0 = vc->s1 = vc->s2 = vc->s3 = 0.0f;
        }
    }
    vc->active = 1u;
}

/* Built-in 80s Italian synth audition demo (chord progression + lead melody) */
static void op6_demo_release_all(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        if (demo_held[i] >= 0) {
            opera6_dsp_note_off(demo_held[i]);
            demo_held[i] = -1;
        }
    }
}

static void op6_demo_step(uint32_t n)
{
    /* Classic warm 1983 Italian synth chord progression (Am7 - Fmaj7 - Dm7 - E7sus4/E) */
    static const int8_t CHORDS[8][4] = {
        { 57, 60, 64, 67 },     /* Am7 */
        { 57, 60, 64, 72 },     /* Am (high C) */
        { 53, 57, 60, 64 },     /* Fmaj7 */
        { 53, 57, 60, 69 },     /* F (high A) */
        { 50, 53, 57, 60 },     /* Dm7 */
        { 50, 57, 62, 65 },     /* Dm */
        { 52, 57, 59, 64 },     /* Esus4 */
        { 52, 56, 59, 64 },     /* E */
    };
    static const uint8_t VELS[8] = { 96, 72, 104, 80, 92, 114, 88, 108 };
    const uint32_t step_len = (uint32_t)(OP6_SR * 0.55f);    /* ~109 BPM half-note feel */
    const uint32_t gate_len = (uint32_t)(OP6_SR * 0.44f);
    uint32_t i;

    if (!demo_on)
        return;

    if (demo_samples == 0u) {
        uint32_t s = demo_step & 7u;
        uint8_t vel = VELS[s];
        if (cur_patch.voice_mode == OP6_MODE_POLY6) {
            for (i = 0; i < 4u; i++) {
                demo_held[i] = CHORDS[s][i];
                opera6_dsp_note_on(demo_held[i], vel);
            }
        } else {
            /* Mono / Unison: play melodic arpeggio line */
            int8_t note = CHORDS[s][(demo_step >> 1) & 3u];
            if (cur_patch.osc_a_foot == OP6_FOOT_16)
                note -= 12;
            demo_held[0] = note;
            opera6_dsp_note_on(note, vel);
        }
    }

    demo_samples += n;
    if (demo_samples >= gate_len && demo_held[0] >= 0)
        op6_demo_release_all();
    if (demo_samples >= step_len) {
        demo_samples = 0u;
        demo_step++;
    }
}

/* --------------------------------------------------------------- public API --- */

void opera6_dsp_init(void)
{
    uint32_t i;
    for (i = 0; i < OPERA6_VOICES; i++) {
        voices[i].note = -1;
        voices[i].active = 0u;
        voices[i].gate = 0u;
        voices[i].held = 0u;
        voices[i].env_stage = ENV_IDLE;
        voices[i].env = 0.0f;
        voices[i].vca_gate = 0.0f;
        voices[i].s0 = voices[i].s1 = voices[i].s2 = voices[i].s3 = 0.0f;
        voices[i].ph_a = (float)i * 0.167f;
        voices[i].ph_b = (float)i * 0.271f;
    }
    for (i = 0; i <= OP6_CHOR_MASK; i++) {
        chor_l[i] = 0.0f;
        chor_r[i] = 0.0f;
    }
    gain_now = 0.0f;
    ctrl_bend = 0.0f;
    ctrl_mod = 0.0f;
    ctrl_cprs = 0.0f;
    ctrl_sustain = 0u;
    demo_on = 0u;
    demo_samples = 0u;
    demo_step = 0u;
}

void opera6_dsp_set_patch(const opera6_patch_t *p)
{
    cur_patch = *p;
}

void opera6_dsp_set_global(uint8_t bend_range, uint8_t analog_drift, uint8_t vel_curve)
{
    cfg_bend_range = bend_range > 12u ? 12u : bend_range;
    cfg_drift = analog_drift > 100u ? 100u : analog_drift;
    cfg_vel_curve = vel_curve > 2u ? 1u : vel_curve;
}

void opera6_dsp_note_on(int32_t note, uint8_t vel)
{
    uint32_t i;
    if (note < 0 || note > 127)
        return;
    if (vel == 0u) {
        opera6_dsp_note_off(note);
        return;
    }

    if (cur_patch.voice_mode == OP6_MODE_UNISON) {
        int leg = (mono_last_note >= 0 && voices[0].gate);
        mono_last_note = note;
        for (i = 0; i < OPERA6_VOICES; i++)
            op6_trigger_voice(i, note, vel, leg);
    } else if (cur_patch.voice_mode == OP6_MODE_MONO) {
        int leg = (mono_last_note >= 0 && voices[0].gate);
        mono_last_note = note;
        for (i = 1; i < OPERA6_VOICES; i++) {
            voices[i].gate = 0u;
            voices[i].held = 0u;
            if (voices[i].active)
                voices[i].env_stage = ENV_REL;
        }
        op6_trigger_voice(0u, note, vel, leg);
    } else {
        uint32_t idx = op6_find_voice(note);
        op6_trigger_voice(idx, note, vel, 0);
    }
}

void opera6_dsp_note_off(int32_t note)
{
    uint32_t i;
    if (cur_patch.voice_mode == OP6_MODE_UNISON || cur_patch.voice_mode == OP6_MODE_MONO) {
        if (note != mono_last_note)
            return;
        mono_last_note = -1;
        for (i = 0; i < OPERA6_VOICES; i++) {
            voices[i].held = 0u;
            if (!ctrl_sustain && voices[i].gate) {
                voices[i].gate = 0u;
                voices[i].env_stage = ENV_REL;
            }
        }
        return;
    }
    for (i = 0; i < OPERA6_VOICES; i++) {
        if (voices[i].active && voices[i].note == note && voices[i].held) {
            voices[i].held = 0u;
            if (!ctrl_sustain) {
                voices[i].gate = 0u;
                voices[i].env_stage = ENV_REL;
            }
        }
    }
}

void opera6_dsp_poly_pressure(int32_t note, uint8_t prs)
{
    uint32_t i;
    for (i = 0; i < OPERA6_VOICES; i++)
        if (voices[i].active && voices[i].note == note)
            voices[i].prs = prs;
}

void opera6_dsp_channel_pressure(uint8_t prs)
{
    ctrl_cprs = (float)prs * (1.0f / 127.0f);
}

void opera6_dsp_pitch_bend(int32_t bend14)
{
    ctrl_bend = fm_clampf((float)bend14 * (1.0f / 8192.0f), -1.0f, 1.0f);
}

void opera6_dsp_mod_wheel(uint8_t val)
{
    ctrl_mod = (float)(val & 0x7Fu) * (1.0f / 127.0f);
}

void opera6_dsp_sustain(uint8_t down)
{
    uint32_t i;
    ctrl_sustain = down ? 1u : 0u;
    if (!ctrl_sustain) {
        for (i = 0; i < OPERA6_VOICES; i++) {
            if (voices[i].active && voices[i].gate && !voices[i].held) {
                voices[i].gate = 0u;
                voices[i].env_stage = ENV_REL;
            }
        }
    }
}

void opera6_dsp_all_notes_off(void)
{
    uint32_t i;
    ctrl_sustain = 0u;
    mono_last_note = -1;
    for (i = 0; i < OPERA6_VOICES; i++) {
        voices[i].gate = 0u;
        voices[i].held = 0u;
        if (voices[i].active)
            voices[i].env_stage = ENV_REL;
    }
}

void opera6_dsp_panic(void)
{
    uint32_t i;
    demo_on = 0u;
    ctrl_sustain = 0u;
    mono_last_note = -1;
    for (i = 0; i < OPERA6_VOICES; i++) {
        voices[i].active = 0u;
        voices[i].gate = 0u;
        voices[i].held = 0u;
        voices[i].env = 0.0f;
        voices[i].vca_gate = 0.0f;
        voices[i].env_stage = ENV_IDLE;
        voices[i].s0 = voices[i].s1 = voices[i].s2 = voices[i].s3 = 0.0f;
    }
    gain_now = 0.0f;
}

void opera6_dsp_demo_toggle(int on)
{
    if (on && !demo_on) {
        demo_on = 1u;
        demo_samples = 0u;
        demo_step = 0u;
    } else if (!on && demo_on) {
        demo_on = 0u;
        op6_demo_release_all();
    }
}

int opera6_dsp_demo_running(void) { return (int)demo_on; }

void opera6_dsp_get_meter(opera6_meter_t *m)
{
    *m = meter;
}

void opera6_dsp_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    op6_block_t blk;
    float dt_blk = (float)n * OP6_INV_SR;
    float lfo1_val, lfo2_val, lfo3_val;
    float drift_amt = (float)cfg_drift * 0.01f;
    float spread_amt = (float)cur_patch.spread * 0.01f;
    float foot_a = (cur_patch.osc_a_foot == OP6_FOOT_16) ? -12.0f
                 : (cur_patch.osc_a_foot == OP6_FOOT_4)  ?  12.0f : 0.0f;
    float foot_b = (cur_patch.osc_b_foot == OP6_FOOT_16) ? -12.0f
                 : (cur_patch.osc_b_foot == OP6_FOOT_4)  ?  12.0f : 0.0f;
    float osc_b_off = foot_b + (float)cur_patch.osc_b_semi + (float)cur_patch.osc_b_detune * 0.01f;
    float bend_semi = ctrl_bend * (float)cfg_bend_range;
    float base_pw = 0.05f + (float)cur_patch.osc_a_pw * 0.009f;
    float base_cut_oct = 4.5f + (float)cur_patch.vcf_cutoff * 0.095f; /* ~22 Hz .. 16.5 kHz */
    float reso_k;
    float dec_c = op6_env_coeff(cur_patch.eg_decay, 1.0f);
    float rel_c = op6_env_coeff(cur_patch.eg_release, 1.0f);
    float sus_v = (float)cur_patch.eg_sustain * 0.01f;
    float glide_c;
    uint32_t v, active_cnt = 0u;

    /* Advance built-in demo sequence if active */
    if (demo_on)
        op6_demo_step(n);

    /* Advance triple LFOs at block rate (~172 Hz update: ultra-smooth, negligible CPU) */
    {
        float p1 = lfo1_ph + op6_lfo_hz(cur_patch.lfo1_rate) * dt_blk;
        if (p1 >= 1.0f) {
            p1 -= fm_floorf(p1);
            /* New Sample & Hold value on cycle wrap */
            rng_state ^= rng_state << 13;
            rng_state ^= rng_state >> 17;
            rng_state ^= rng_state << 5;
            lfo1_sh = (float)((int32_t)rng_state) * (1.0f / 2147483648.0f);
        }
        lfo1_ph = p1;
        if (cur_patch.lfo1_wave == OP6_LFO_SQR)
            lfo1_val = p1 < 0.5f ? 1.0f : -1.0f;
        else if (cur_patch.lfo1_wave == OP6_LFO_SH)
            lfo1_val = lfo1_sh;
        else
            lfo1_val = op6_tri(p1);

        lfo2_ph += op6_lfo_hz(cur_patch.lfo2_rate) * dt_blk;
        if (lfo2_ph >= 1.0f)
            lfo2_ph -= fm_floorf(lfo2_ph);
        lfo2_val = fm_sin_turns(lfo2_ph);

        lfo3_ph += op6_lfo_hz(cur_patch.lfo3_rate) * dt_blk;
        if (lfo3_ph >= 1.0f)
            lfo3_ph -= fm_floorf(lfo3_ph);
        lfo3_val = op6_tri(lfo3_ph);
    }

    /* SSM2044 resonance curve: musical Q up to 80, clean sine self-oscillation >= 82 (k > 4.0) */
    {
        float r = (float)cur_patch.vcf_reso * 0.01f;
        reso_k = r * r * 5.85f;
        if (cur_patch.vcf_reso >= 82u)
            reso_k = 4.08f + (float)(cur_patch.vcf_reso - 82u) * (0.72f / 18.0f);
    }

    /* Portamento smoothing coefficient per block */
    if (cur_patch.voice_mode == OP6_MODE_POLY6 || cur_patch.glide == 0u)
        glide_c = 1.0f;
    else
        glide_c = 1.0f - fm_expf(-dt_blk / (0.006f + (float)cur_patch.glide * 0.0055f));

    /* Compute control-rate DSP parameters for each active voice */
    for (v = 0; v < OPERA6_VOICES; v++) {
        op6_voice_t *vc = &voices[v];
        float note_f, uni_det, p_mod, mod_a, mod_b;
        float prs_f, atk_mult, cut_oct, fc, tan_w, vca_vel, pan;

        /* Flush filter states once per block to prevent denormals */
        vc->s0 = fm_flush(vc->s0);
        vc->s1 = fm_flush(vc->s1);
        vc->s2 = fm_flush(vc->s2);
        vc->s3 = fm_flush(vc->s3);

        if (!vc->active) {
            meter.active[v] = 0u;
            meter.note[v] = -1;
            continue;
        }
        active_cnt++;

        /* Glide pitch */
        vc->pitch_cur += (vc->pitch_tgt - vc->pitch_cur) * glide_c;
        note_f = vc->pitch_cur + bend_semi + VOICE_PITCH_TOL[v] * drift_amt;

        /* Unison detune spread (reuses glide knob as unison detune width in UNISON mode) */
        if (cur_patch.voice_mode == OP6_MODE_UNISON) {
            float uwidth = 0.08f + (float)cur_patch.glide * 0.0045f; /* 8..53 cents */
            uni_det = UNISON_DET[v] * uwidth;
            note_f += uni_det;
        }

        /* Aftertouch pressure (poly or channel) adds expressive vibrato + filter lift */
        prs_f = fm_maxf((float)vc->prs * (1.0f / 127.0f), ctrl_cprs);

        /* LFO 1 pitch modulation (+ mod wheel + pressure vibrato) */
        p_mod = lfo1_val * (((float)cur_patch.lfo1_depth * 0.015f) + ctrl_mod * 0.65f + prs_f * 0.30f);
        mod_a = (cur_patch.lfo1_target != OP6_LFO1_B) ? p_mod : 0.0f;
        mod_b = (cur_patch.lfo1_target != OP6_LFO1_A) ? p_mod : 0.0f;

        vc->inc_a = fm_clampf(440.0f * fm_exp2f((note_f + foot_a + mod_a - 69.0f) * (1.0f / 12.0f)) * OP6_INV_SR,
                              0.0001f, 0.45f);
        vc->inc_b = fm_clampf(440.0f * fm_exp2f((note_f + osc_b_off + mod_b - 69.0f) * (1.0f / 12.0f)) * OP6_INV_SR,
                              0.0001f, 0.45f);

        /* LFO 3 dedicated PWM */
        vc->pw = fm_clampf(base_pw + lfo3_val * ((float)cur_patch.lfo3_depth * 0.0042f), 0.06f, 0.94f);

        /* SSM2056 envelope rates with Opera 6 Velocity -> Attack scaling */
        atk_mult = 1.0f + ((float)cur_patch.vel_atk * 0.055f) * vc->vel_f;
        vc->env_atk_c = op6_env_coeff(cur_patch.eg_attack, atk_mult);
        vc->env_dec_c = dec_c;
        vc->env_rel_c = rel_c;
        vc->env_sus   = sus_v;

        /* SSM2044 filter cutoff: base + envelope + keytracking + LFO2 + velocity + pressure */
        cut_oct = base_cut_oct;
        if (cur_patch.eg_mode != OP6_EG_VCA_ONLY)
            cut_oct += vc->env * ((float)cur_patch.vcf_env * 0.075f);
        /* 100% key tracking = exact 1V/oct tracking around C4 (MIDI 60) */
        cut_oct += ((note_f - 60.0f) * (1.0f / 12.0f)) * ((float)cur_patch.vcf_kbd * 0.01f);
        /* LFO 2 VCF sweep + Mod Wheel */
        cut_oct += lfo2_val * (((float)cur_patch.lfo2_depth * 0.042f) + ctrl_mod * 1.1f);
        /* Opera 6 Velocity -> VCF brightness + pressure lift */
        cut_oct += vc->vel_f * ((float)cur_patch.vel_vcf * 0.048f) + prs_f * 1.4f;

        fc = fm_exp2f(fm_clampf(cut_oct, 4.2f, 14.05f)) * (1.0f + (VOICE_CUT_TOL[v] - 1.0f) * drift_amt);
        fc = fm_clampf(fc, 18.0f, 16800.0f);
        tan_w = fm_tanf(FM_PI * fc * OP6_INV_SR);
        vc->g = tan_w / (1.0f + tan_w);
        vc->k = reso_k;

        /* Opera 6 Velocity -> VCA dynamics + unison gain normalization */
        vca_vel = (1.0f - (float)cur_patch.vel_vca * 0.0085f) + ((float)cur_patch.vel_vca * 0.0085f) * vc->vel_f;
        vc->vca_scale = vca_vel * (cur_patch.voice_mode == OP6_MODE_UNISON ? 0.52f : 0.85f);

        /* Stereo voice pan spread */
        pan = VOICE_PAN_POS[v] * spread_amt;
        vc->pan_l = 0.7071f * (1.0f - pan * 0.55f);
        vc->pan_r = 0.7071f * (1.0f + pan * 0.55f);

        /* UI live voice LED telemetry */
        {
            float lvl = (cur_patch.eg_mode == OP6_EG_VCF_GATE) ? vc->vca_gate : vc->env;
            int32_t lv = (int32_t)(lvl * 255.0f);
            meter.active[v] = (uint8_t)(lv < 0 ? 0 : lv > 255 ? 255 : lv);
            meter.note[v] = (int8_t)vc->note;
        }
    }
    meter.active_count = (uint8_t)active_cnt;

    /* Prepare SRAM block parameters */
    blk.n = n;
    blk.osc_a_wave = cur_patch.osc_a_wave;
    blk.osc_b_wave = cur_patch.osc_b_wave;
    blk.eg_mode = cur_patch.eg_mode;
    blk.chorus_mode = cur_patch.chorus;
    blk.osc_b_gain = (cur_patch.osc_b_lvl == OP6_OSCB_FULL) ? 1.0f
                   : (cur_patch.osc_b_lvl == OP6_OSCB_HALF) ? 0.5f : 0.0f;
    blk.noise_gain = (float)cur_patch.noise_lvl * 0.01f;
    blk.master_tgt = (float)master_q12 * (1.0f / 4096.0f) * 8150000.0f;

    if (cur_patch.chorus == OP6_CHOR_I) {
        blk.chor_inc1 = 0.42f * OP6_INV_SR;
        blk.chor_inc2 = 0.47f * OP6_INV_SR;
        blk.chor_inc3 = 0.0f;
        blk.chor_depth = 65.0f;
        blk.chor_wet = 0.42f;
    } else if (cur_patch.chorus == OP6_CHOR_II) {
        blk.chor_inc1 = 0.85f * OP6_INV_SR;
        blk.chor_inc2 = 0.93f * OP6_INV_SR;
        blk.chor_inc3 = 0.0f;
        blk.chor_depth = 125.0f;
        blk.chor_wet = 0.55f;
    } else {                            /* OP6_CHOR_ENS: Italian string-machine triple-phase */
        blk.chor_inc1 = 0.58f * OP6_INV_SR;
        blk.chor_inc2 = 0.67f * OP6_INV_SR;
        blk.chor_inc3 = 5.60f * OP6_INV_SR;
        blk.chor_depth = 110.0f;
        blk.chor_wet = 0.62f;
    }

    /* Call hot SRAM inner loop via PLAT_FAR (crosses XIP -> SRAM boundary safely) */
    PLAT_FAR(opera6_dsp_loop)(lr, &blk);
}
