/* SPDX-License-Identifier: MPL-2.0 */
/* SIEL Opera 6 DSP engine interface: 6-voice dual-oscillator analog polysynth
 * with SSM2044 24dB/oct self-oscillating low-pass filter, SSM2056 envelope with
 * velocity dynamics, triple LFOs (pitch, VCF, dedicated PWM), and stereo chorus. */
#pragma once
#include <stdint.h>

#define OPERA6_VOICES 6u
#define OPERA6_NPATCHES 95u     /* authentic Opera 6 memory: 00 .. 94 */
#define OPERA6_NFACTORY 32u     /* factory voiced patches in slots 00 .. 31 */

/* Oscillator waveform selections (matches Opera 6 Ramp / Pulse / Both switches) */
enum {
    OP6_WAVE_OFF = 0,
    OP6_WAVE_RAMP,
    OP6_WAVE_PULSE,
    OP6_WAVE_BOTH
};

/* Footage selections: 16', 8', 4' */
enum {
    OP6_FOOT_16 = 0,
    OP6_FOOT_8,
    OP6_FOOT_4
};

/* OSC B level switch: authentic Opera 6 OFF / HALF / FULL */
enum {
    OP6_OSCB_OFF = 0,
    OP6_OSCB_HALF,
    OP6_OSCB_FULL
};

/* SSM2056 Envelope routing modes */
enum {
    OP6_EG_BOTH = 0,        /* ADSR drives both VCF and VCA (classic Opera 6) */
    OP6_EG_VCF_GATE,        /* ADSR drives VCF; VCA uses fast gate + release */
    OP6_EG_VCA_ONLY         /* ADSR drives VCA; VCF static + LFO2 + velocity */
};

/* LFO 1 pitch modulation targets */
enum {
    OP6_LFO1_AB = 0,
    OP6_LFO1_A,
    OP6_LFO1_B
};

/* LFO 1 waveforms */
enum {
    OP6_LFO_TRI = 0,
    OP6_LFO_SQR,
    OP6_LFO_SH
};

/* Voice allocation modes */
enum {
    OP6_MODE_POLY6 = 0,     /* authentic 6-voice polyphonic */
    OP6_MODE_UNISON,        /* 6-voice stacked mono unison */
    OP6_MODE_MONO           /* single-voice legato mono with glide */
};

/* Chorus / Ensemble modes */
enum {
    OP6_CHOR_OFF = 0,       /* pure authentic dry Opera 6 */
    OP6_CHOR_I,             /* warm stereo BBD Chorus I */
    OP6_CHOR_II,            /* deep 80s stereo Chorus II */
    OP6_CHOR_ENS            /* lush Italian triple-phase Ensemble */
};

/* Patch record: exactly 40 bytes (48 patches = 1920 B -> fits cleanly in A/B store) */
typedef struct {
    char name[12];          /* 11 ASCII chars + NUL */
    /* OSC A (DCO 1) */
    uint8_t osc_a_wave;     /* OP6_WAVE_* (0..3) */
    uint8_t osc_a_foot;     /* OP6_FOOT_* (0..2) */
    uint8_t osc_a_pw;       /* 0..100 -> 5%..95% duty cycle */
    /* OSC B (DCO 2) */
    uint8_t osc_b_wave;     /* OP6_WAVE_* (0..3) */
    uint8_t osc_b_foot;     /* OP6_FOOT_* (0..2) */
    int8_t  osc_b_semi;     /* -12..+12 semitones */
    int8_t  osc_b_detune;   /* -50..+50 cents */
    uint8_t osc_b_lvl;      /* OP6_OSCB_* (0..2) */
    /* Noise */
    uint8_t noise_lvl;      /* 0..100 */
    /* VCF (SSM2044 4-pole 24dB/oct LPF) */
    uint8_t vcf_cutoff;     /* 0..100 */
    uint8_t vcf_reso;       /* 0..100 (>=82 self-oscillates cleanly) */
    int8_t  vcf_env;        /* -100..+100 */
    uint8_t vcf_kbd;        /* 0..100 key tracking */
    /* EG (SSM2056) */
    uint8_t eg_attack;      /* 0..100 */
    uint8_t eg_decay;       /* 0..100 */
    uint8_t eg_sustain;     /* 0..100 */
    uint8_t eg_release;     /* 0..100 */
    uint8_t eg_mode;        /* OP6_EG_* (0..2) */
    /* Dynamics (Opera 6 velocity sensitivity) */
    uint8_t vel_vcf;        /* 0..100 velocity -> VCF cutoff */
    uint8_t vel_vca;        /* 0..100 velocity -> VCA level */
    uint8_t vel_atk;        /* 0..100 velocity -> faster attack */
    /* Triple LFOs */
    uint8_t lfo1_rate;      /* 0..100 (Pitch LFO) */
    uint8_t lfo1_depth;     /* 0..100 */
    uint8_t lfo1_target;    /* OP6_LFO1_* (0..2) */
    uint8_t lfo1_wave;      /* OP6_LFO_* (0..2) */
    uint8_t lfo2_rate;      /* 0..100 (VCF LFO) */
    uint8_t lfo2_depth;     /* 0..100 */
    uint8_t lfo3_rate;      /* 0..100 (dedicated PWM LFO) */
    uint8_t lfo3_depth;     /* 0..100 */
    /* Voice & Chorus */
    uint8_t voice_mode;     /* OP6_MODE_* (0..2) */
    uint8_t glide;          /* 0..100 (portamento / unison detune) */
    uint8_t chorus;         /* OP6_CHOR_* (0..3) */
    uint8_t spread;         /* 0..100 stereo voice pan spread */
} opera6_patch_t;

_Static_assert(sizeof(opera6_patch_t) == 45u, "opera6_patch_t size check");

/* Voice telemetry exported to UI (lock-free, written in render, read in UI) */
typedef struct {
    uint8_t active[OPERA6_VOICES];      /* 0..255 voice envelope level for V1..V6 LEDs */
    int8_t  note[OPERA6_VOICES];        /* MIDI note or -1 */
    uint8_t active_count;               /* number of sounding voices (0..6) */
    uint8_t peak_pct;                   /* audio block peak % (0..100) */
} opera6_meter_t;

/* Real-time synth engine API (implemented in dsp/opera6_dsp.c, compiled at -O2) */
void opera6_dsp_init(void);
void opera6_dsp_set_patch(const opera6_patch_t *p);
void opera6_dsp_set_global(uint8_t bend_range, uint8_t analog_drift, uint8_t vel_curve);
void opera6_dsp_note_on(int32_t note, uint8_t vel);
void opera6_dsp_note_off(int32_t note);
void opera6_dsp_poly_pressure(int32_t note, uint8_t prs);
void opera6_dsp_channel_pressure(uint8_t prs);
void opera6_dsp_pitch_bend(int32_t bend14);     /* -8192 .. +8191 */
void opera6_dsp_mod_wheel(uint8_t val);         /* 0 .. 127 */
void opera6_dsp_sustain(uint8_t down);          /* 0 or 1 */
void opera6_dsp_all_notes_off(void);
void opera6_dsp_panic(void);
void opera6_dsp_demo_toggle(int on);
int  opera6_dsp_demo_running(void);
void opera6_dsp_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void opera6_dsp_get_meter(opera6_meter_t *m);
