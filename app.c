/* SPDX-License-Identifier: MPL-2.0 */
/* SIEL Opera 6 emulation for M-VAVE FM-1 (built on fm1-base).
 *
 * Authentic 1983 Italian 6-voice analog polysynth UI & control layer:
 *   - 95 programmable patch slots (00..94) persisted across Bank A & Bank B in flash
 *   - Direct section access via FM-1 buttons (HOME, EDIT, SEL, ENV, LFO, FX, GLO)
 *   - Iconic 1983 SIEL Opera 6 navy/blue pinstripe look + red 7-segment program LEDs
 *   - Full USB-MIDI, TRS MIDI IN, and BLE-MIDI (own stack) with velocity, aftertouch,
 *     pitch bend, mod wheel, sustain, program change, and synth CC control
 *   - Built-in 80s Italian synth audition demo (PLAY) & A/B patch compare (ARP) */

#include "fastmath.h"
#include "opera6_dsp.h"
#include "opera6_presets.h"

/* ----------------------------------------------------------- SIEL palette --- */
#define OP_BG       RGB(8, 16, 36)       /* deep Italian navy chassis */
#define OP_CARD     RGB(15, 29, 60)      /* module panel fill */
#define OP_CARD_HI  RGB(22, 46, 92)      /* active module highlight */
#define OP_STRIPE   RGB(30, 62, 114)     /* classic Opera 6 pinstripe */
#define OP_BLUE     RGB(54, 140, 232)    /* SIEL front-panel blue */
#define OP_CYAN     RGB(118, 218, 255)   /* bright value cyan */
#define OP_LED_BG   RGB(32, 8, 10)       /* 7-segment LED recess */
#define OP_LED_RED  RGB(255, 76, 48)     /* twin red 7-segment display */
#define OP_AMBER    RGB(255, 192, 66)    /* accent / self-osc / dirty */
#define OP_GREEN    RGB(76, 232, 134)    /* voice LED / demo active */
#define OP_GRAY     RGB(152, 174, 204)   /* cool silver-gray label */
#define OP_DIM      RGB(66, 86, 122)     /* inactive ticks */

/* -------------------------------------------------------- flash persistence --- */
#define SET_MAGIC   0x4F503631u          /* "OP61" */
#define BANK_MAGIC  0x4F504231u          /* "OPB1" */
#define BANK_A_CNT  48u                  /* patches 00..47 */
#define BANK_B_CNT  47u                  /* patches 48..94 */

typedef struct {
    uint32_t magic;
    int8_t   octave;                     /* -2 .. +2 */
    uint8_t  patch_idx;                  /* 0 .. 94 */
    uint8_t  midi_ch;                    /* 0 = OMNI, 1..16 */
    uint8_t  vel_curve;                  /* 0=SOFT, 1=NORM, 2=HARD */
    uint8_t  bend_range;                 /* 1..12 semitones */
    uint8_t  analog_drift;               /* 0..100 */
    uint8_t  ble_off;                    /* 0=ON, 1=OFF */
    uint8_t  rsv;
} op6_settings_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t rsv;
    opera6_patch_t p[BANK_A_CNT];
} op6_bank_a_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t rsv;
    opera6_patch_t p[BANK_B_CNT];
} op6_bank_b_t;

_Static_assert(sizeof(op6_bank_a_t) <= PLAT_STORE_MAX, "bank A fits in store object");
_Static_assert(sizeof(op6_bank_b_t) <= PLAT_STORE_MAX, "bank B fits in store object");

static op6_settings_t set;
static op6_bank_a_t bank_a PLAT_POOL;
static op6_bank_b_t bank_b PLAT_POOL;

static opera6_patch_t edit_patch;        /* active working patch */
static opera6_patch_t saved_copy;        /* backup for A/B compare */
static uint8_t patch_dirty;              /* unsaved edit on current patch */
static uint8_t comparing;                /* 1 while A/B comparing original */
static uint8_t save_confirm;             /* 1 while choosing save destination */
static uint8_t save_slot;                /* destination slot 00..94 */

/* ----------------------------------------------------------- UI pages & state */
enum {
    PG_HOME = 0,
    PG_OSCA,
    PG_OSCB,
    PG_VCF,
    PG_EG,
    PG_DYN,
    PG_LFO12,
    PG_LFO3,
    PG_FX,
    PG_GLO,
    PG_COUNT
};

static const char *const PG_TITLE[PG_COUNT] = {
    "PERF", "OSC A 1/2", "OSC B 2/2", "VCF 2044", "EG 2056 1/2",
    "DYNAMICS 2/2", "LFO 1+2 1/2", "LFO 3 2/2", "VOICE / FX", "GLOBAL"
};

static const char *const WAVE_STR[4]   = { "OFF", "RAMP", "PULSE", "BOTH" };
static const char *const FOOT_STR[3]   = { "16'", "8'", "4'" };
static const char *const OSCB_STR[3]   = { "OFF", "HALF", "FULL" };
static const char *const EGM_STR[3]    = { "BOTH", "VCF+G", "VCA" };
static const char *const L1T_STR[3]    = { "A+B", "OSC A", "OSC B" };
static const char *const L1W_STR[3]    = { "TRI", "SQR", "S&H" };
static const char *const VMODE_STR[3]  = { "POLY6", "UNI6", "MONO" };
static const char *const CHOR_STR[4]   = { "OFF", "CHOR I", "CHOR II", "ENSEM" };
static const char *const VCURVE_STR[3] = { "SOFT", "NORM", "HARD" };

static struct {
    uint8_t  page;
    uint8_t  redraw;
    uint32_t keys, btn;
    uint8_t  vel[NKEYS], prs[NKEYS];
    int32_t  key_note[NKEYS];            /* note emitted by each held key (octave-safe) */
    int32_t  last_key;
    uint32_t rec_t;
    uint32_t turned_at[4];               /* highlight K1..K4 briefly when turned */
    char     msg[2][24];
    uint32_t msg_until;
    uint32_t cpu_peak_pct;
} ui;

/* Lock-free MIDI telemetry */
static volatile uint32_t midi_rx_cnt;
static volatile uint8_t  midi_pc_pending;
static volatile uint8_t  midi_pc_val;
static volatile uint8_t  midi_cc_dirty;

/* --------------------------------------------------------- string helpers --- */
static void s_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void s_int(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void s_signed(int32_t v, char *b)
{
    if (v > 0) {
        *b++ = '+';
        s_int(v, b);
    } else {
        s_int(v, b);
    }
}

static void s_two(uint32_t v, char *b)
{
    b[0] = (char)('0' + (v / 10u) % 10u);
    b[1] = (char)('0' + v % 10u);
    b[2] = 0;
}

/* ----------------------------------------------------- patch bank helpers --- */
static opera6_patch_t *bank_ptr(uint32_t idx)
{
    if (idx < BANK_A_CNT)
        return &bank_a.p[idx];
    return &bank_b.p[(idx - BANK_A_CNT) % BANK_B_CNT];
}

static void bank_init_defaults(void)
{
    uint32_t i;
    bank_a.magic = BANK_MAGIC;
    bank_a.version = 1u;
    bank_a.count = BANK_A_CNT;
    bank_a.rsv = 0u;
    bank_b.magic = BANK_MAGIC;
    bank_b.version = 1u;
    bank_b.count = BANK_B_CNT;
    bank_b.rsv = 0u;

    for (i = 0; i < OPERA6_NPATCHES; i++) {
        opera6_patch_t *dst = bank_ptr(i);
        if (i < OPERA6_NFACTORY) {
            *dst = OPERA6_FACTORY[i];
        } else {
            /* User slots 32..94 pre-populated with clean INIT PATCH named USER XX */
            *dst = OPERA6_FACTORY[OPERA6_NFACTORY - 1u];
            dst->name[0] = 'U'; dst->name[1] = 'S'; dst->name[2] = 'E'; dst->name[3] = 'R';
            dst->name[4] = ' ';
            dst->name[5] = (char)('0' + (i / 10u) % 10u);
            dst->name[6] = (char)('0' + i % 10u);
            dst->name[7] = 0;
        }
    }
}

static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.octave = 0;
    set.patch_idx = 0u;
    set.midi_ch = 0u;                    /* OMNI */
    set.vel_curve = 1u;                  /* NORM */
    set.bend_range = 2u;                 /* +-2 semitones */
    set.analog_drift = 35u;
    set.ble_off = 0u;
    set.rsv = 0u;
}

static void sanitize_patch(opera6_patch_t *p)
{
    p->name[11] = 0;
    if (p->osc_a_wave > 3u) p->osc_a_wave = OP6_WAVE_RAMP;
    if (p->osc_a_foot > 2u) p->osc_a_foot = OP6_FOOT_8;
    if (p->osc_a_pw > 100u) p->osc_a_pw = 50u;
    if (p->osc_b_wave > 3u) p->osc_b_wave = OP6_WAVE_OFF;
    if (p->osc_b_foot > 2u) p->osc_b_foot = OP6_FOOT_8;
    if (p->osc_b_semi < -12) p->osc_b_semi = -12;
    if (p->osc_b_semi > 12)  p->osc_b_semi = 12;
    if (p->osc_b_detune < -50) p->osc_b_detune = -50;
    if (p->osc_b_detune > 50)  p->osc_b_detune = 50;
    if (p->osc_b_lvl > 2u) p->osc_b_lvl = OP6_OSCB_FULL;
    if (p->noise_lvl > 100u) p->noise_lvl = 0u;
    if (p->vcf_cutoff > 100u) p->vcf_cutoff = 60u;
    if (p->vcf_reso > 100u) p->vcf_reso = 0u;
    if (p->vcf_env < -100) p->vcf_env = -100;
    if (p->vcf_env > 100)  p->vcf_env = 100;
    if (p->vcf_kbd > 100u) p->vcf_kbd = 50u;
    if (p->eg_attack > 100u) p->eg_attack = 0u;
    if (p->eg_decay > 100u) p->eg_decay = 30u;
    if (p->eg_sustain > 100u) p->eg_sustain = 80u;
    if (p->eg_release > 100u) p->eg_release = 25u;
    if (p->eg_mode > 2u) p->eg_mode = OP6_EG_BOTH;
    if (p->vel_vcf > 100u) p->vel_vcf = 50u;
    if (p->vel_vca > 100u) p->vel_vca = 50u;
    if (p->vel_atk > 100u) p->vel_atk = 0u;
    if (p->lfo1_rate > 100u) p->lfo1_rate = 40u;
    if (p->lfo1_depth > 100u) p->lfo1_depth = 0u;
    if (p->lfo1_target > 2u) p->lfo1_target = OP6_LFO1_AB;
    if (p->lfo1_wave > 2u) p->lfo1_wave = OP6_LFO_TRI;
    if (p->lfo2_rate > 100u) p->lfo2_rate = 30u;
    if (p->lfo2_depth > 100u) p->lfo2_depth = 0u;
    if (p->lfo3_rate > 100u) p->lfo3_rate = 30u;
    if (p->lfo3_depth > 100u) p->lfo3_depth = 0u;
    if (p->voice_mode > 2u) p->voice_mode = OP6_MODE_POLY6;
    if (p->glide > 100u) p->glide = 0u;
    if (p->chorus > 3u) p->chorus = OP6_CHOR_OFF;
    if (p->spread > 100u) p->spread = 30u;
}

static void load_patch(uint32_t idx)
{
    if (idx >= OPERA6_NPATCHES)
        idx = 0u;
    set.patch_idx = (uint8_t)idx;
    edit_patch = *bank_ptr(idx);
    sanitize_patch(&edit_patch);
    saved_copy = edit_patch;
    patch_dirty = 0u;
    comparing = 0u;
    save_confirm = 0u;
    opera6_dsp_set_patch(&edit_patch);
    ui.redraw = 1u;
}

static void store_load_all(void)
{
    uint32_t i;
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC
        || set.octave < -2 || set.octave > 2 || set.patch_idx >= OPERA6_NPATCHES || set.midi_ch > 16u
        || set.vel_curve > 2u || set.bend_range < 1u || set.bend_range > 12u || set.analog_drift > 100u
        || set.ble_off > 1u) {
        settings_defaults();
    }

    bank_init_defaults();
    if (plat_store_load(OBJ_BANK_A, &bank_a, sizeof bank_a) != (int)sizeof bank_a
        || bank_a.magic != BANK_MAGIC || bank_a.count != BANK_A_CNT) {
        for (i = 0; i < BANK_A_CNT; i++)
            *bank_ptr(i) = (i < OPERA6_NFACTORY) ? OPERA6_FACTORY[i] : OPERA6_FACTORY[OPERA6_NFACTORY - 1u];
        bank_a.magic = BANK_MAGIC;
        bank_a.version = 1u;
        bank_a.count = BANK_A_CNT;
    }
    if (plat_store_load(OBJ_BANK_B, &bank_b, sizeof bank_b) != (int)sizeof bank_b
        || bank_b.magic != BANK_MAGIC || bank_b.count != BANK_B_CNT) {
        for (i = BANK_A_CNT; i < OPERA6_NPATCHES; i++) {
            opera6_patch_t *dst = bank_ptr(i);
            *dst = OPERA6_FACTORY[OPERA6_NFACTORY - 1u];
            dst->name[0] = 'U'; dst->name[1] = 'S'; dst->name[2] = 'E'; dst->name[3] = 'R';
            dst->name[4] = ' ';
            dst->name[5] = (char)('0' + (i / 10u) % 10u);
            dst->name[6] = (char)('0' + i % 10u);
            dst->name[7] = 0;
        }
        bank_b.magic = BANK_MAGIC;
        bank_b.version = 1u;
        bank_b.count = BANK_B_CNT;
    }
}

int opera6_ble_off(void) { return set.ble_off; }

/* ------------------------------------------------------------- MIDI input --- */
static void midi_in_poll(void)
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        uint32_t cmd = st & 0xF0u;
        uint32_t ch = (st & 0x0Fu) + 1u;
        (void)port;

        if (st >= 0xF8u)
            continue;
        if (set.midi_ch != 0u && ch != set.midi_ch)
            continue;

        midi_rx_cnt++;

        if (cmd == 0x90u && d2 > 0u) {
            opera6_dsp_note_on((int32_t)d1, (uint8_t)d2);
        } else if (cmd == 0x80u || (cmd == 0x90u && d2 == 0u)) {
            opera6_dsp_note_off((int32_t)d1);
        } else if (cmd == 0xA0u) {
            opera6_dsp_poly_pressure((int32_t)d1, (uint8_t)d2);
        } else if (cmd == 0xD0u) {
            opera6_dsp_channel_pressure((uint8_t)d1);
        } else if (cmd == 0xE0u) {
            int32_t bend = ((int32_t)d1 | ((int32_t)d2 << 7)) - 8192;
            opera6_dsp_pitch_bend(bend);
        } else if (cmd == 0xC0u) {
            if (d1 < OPERA6_NPATCHES) {
                midi_pc_val = (uint8_t)d1;
                midi_pc_pending = 1u;
            }
        } else if (cmd == 0xB0u) {
            uint8_t pct = (uint8_t)((d2 * 100u + 63u) / 127u);
            if (d1 == 1u) {
                opera6_dsp_mod_wheel((uint8_t)d2);
            } else if (d1 == 64u) {
                opera6_dsp_sustain(d2 >= 64u ? 1u : 0u);
            } else if (d1 == 120u || d1 == 123u) {
                opera6_dsp_all_notes_off();
            } else if (d1 == 74u) {
                edit_patch.vcf_cutoff = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 71u) {
                edit_patch.vcf_reso = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 73u) {
                edit_patch.eg_attack = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 75u) {
                edit_patch.eg_decay = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 72u) {
                edit_patch.eg_release = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 70u) {
                edit_patch.osc_a_pw = pct;
                midi_cc_dirty = 1u;
            } else if (d1 == 93u) {
                edit_patch.chorus = (uint8_t)(d2 >> 5);
                midi_cc_dirty = 1u;
            }
            if (midi_cc_dirty)
                opera6_dsp_set_patch(&edit_patch);
        }
    }
}

/* ------------------------------------------------------- platform audio --- */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in_poll();
    opera6_dsp_render(lr, n, master_q12);
}

void app_panic(void)
{
    opera6_dsp_panic();
}

void app_init(void)
{
    uint32_t i;
    for (i = 0; i < NKEYS; i++)
        ui.key_note[i] = -1;
    opera6_dsp_init();
    store_load_all();
    opera6_dsp_set_global(set.bend_range, set.analog_drift, set.vel_curve);
    load_patch(set.patch_idx);
}

/* ----------------------------------------------------------- app_say / TTS --- */
void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1200u;
    ui.redraw = 1u;
    if (ann_on()) {
        t[0] = 0;
        s_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            s_cat(t, " ");
            s_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void speak(void)
{
    if (ann_on() && ann_where()) {
        char t[96], n[4];
        s_two(set.patch_idx, n);
        t[0] = 0;
        s_cat(t, "OPERA-6 ");
        s_cat(t, n);
        s_cat(t, " ");
        s_cat(t, edit_patch.name);
        s_cat(t, ". ");
        s_cat(t, PG_TITLE[ui.page]);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

/* --------------------------------------------------- parameter adjustment --- */
static void apply_edit(const char *lbl, const char *val)
{
    if (comparing) {
        comparing = 0u;
        saved_copy = *bank_ptr(set.patch_idx);
    }
    patch_dirty = 1u;
    opera6_dsp_set_patch(&edit_patch);
    app_say(lbl, val);
}

static int32_t adj_u8(uint8_t *p, int32_t d, int32_t lo, int32_t hi)
{
    int32_t v = clamp((int32_t)*p + d, lo, hi);
    *p = (uint8_t)v;
    return v;
}

static int32_t adj_i8(int8_t *p, int32_t d, int32_t lo, int32_t hi)
{
    int32_t v = clamp((int32_t)*p + d, lo, hi);
    *p = (int8_t)v;
    return v;
}

static void turn_knob(uint32_t k, int32_t d)
{
    char b[16];
    int32_t v;
    int32_t step = (d > 1 || d < -1) ? d * 2 : d;

    ui.turned_at[k] = plat_ms();
    save_confirm = 0u;

    switch (ui.page) {
    case PG_HOME:
        if (k == 0u) {
            v = adj_u8(&edit_patch.vcf_cutoff, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("CUTOFF", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.vcf_reso, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("RESO", b);
        } else if (k == 2u) {
            v = adj_i8(&edit_patch.vcf_env, step * 2, -100, 100);
            s_signed(v, b);
            apply_edit("VCF ENV", b);
        } else {
            v = adj_u8(&edit_patch.lfo3_depth, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("LFO3 PWM", b);
        }
        break;

    case PG_OSCA:
        if (k == 0u) {
            v = adj_u8(&edit_patch.osc_a_wave, d, 0, 3);
            apply_edit("OSC A", WAVE_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.osc_a_foot, d, 0, 2);
            apply_edit("A FOOT", FOOT_STR[v]);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.osc_a_pw, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("PULSE W", b);
        } else {
            v = adj_u8(&edit_patch.noise_lvl, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("NOISE", b);
        }
        break;

    case PG_OSCB:
        if (k == 0u) {
            v = adj_u8(&edit_patch.osc_b_wave, d, 0, 3);
            apply_edit("OSC B", WAVE_STR[v]);
        } else if (k == 1u) {
            v = adj_i8(&edit_patch.osc_b_semi, d, -12, 12);
            s_signed(v, b);
            apply_edit("B SEMI", b);
        } else if (k == 2u) {
            v = adj_i8(&edit_patch.osc_b_detune, step, -50, 50);
            s_signed(v, b);
            apply_edit("B DETUNE", b);
        } else {
            v = adj_u8(&edit_patch.osc_b_lvl, d, 0, 2);
            apply_edit("B LEVEL", OSCB_STR[v]);
        }
        break;

    case PG_VCF:
        if (k == 0u) {
            v = adj_u8(&edit_patch.vcf_cutoff, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("CUTOFF", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.vcf_reso, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("RESO", b);
        } else if (k == 2u) {
            v = adj_i8(&edit_patch.vcf_env, step * 2, -100, 100);
            s_signed(v, b);
            apply_edit("ENV AMT", b);
        } else {
            v = adj_u8(&edit_patch.vcf_kbd, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("KEY TRK", b);
        }
        break;

    case PG_EG:
        if (k == 0u) {
            v = adj_u8(&edit_patch.eg_attack, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("ATTACK", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.eg_decay, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("DECAY", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.eg_sustain, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("SUSTAIN", b);
        } else {
            v = adj_u8(&edit_patch.eg_release, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("RELEASE", b);
        }
        break;

    case PG_DYN:
        if (k == 0u) {
            v = adj_u8(&edit_patch.eg_mode, d, 0, 2);
            apply_edit("EG MODE", EGM_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.vel_vcf, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("VEL VCF", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.vel_vca, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("VEL VCA", b);
        } else {
            v = adj_u8(&edit_patch.vel_atk, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("VEL ATK", b);
        }
        break;

    case PG_LFO12:
        if (k == 0u) {
            v = adj_u8(&edit_patch.lfo1_rate, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("LFO1 RT", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.lfo1_depth, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("LFO1 DP", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.lfo2_rate, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("LFO2 RT", b);
        } else {
            v = adj_u8(&edit_patch.lfo2_depth, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("LFO2 DP", b);
        }
        break;

    case PG_LFO3:
        if (k == 0u) {
            v = adj_u8(&edit_patch.lfo3_rate, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("PWM RT", b);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.lfo3_depth, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("PWM DP", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.lfo1_target, d, 0, 2);
            apply_edit("L1 TGT", L1T_STR[v]);
        } else {
            v = adj_u8(&edit_patch.lfo1_wave, d, 0, 2);
            apply_edit("L1 WAVE", L1W_STR[v]);
        }
        break;

    case PG_FX:
        if (k == 0u) {
            v = adj_u8(&edit_patch.voice_mode, d, 0, 2);
            opera6_dsp_all_notes_off();
            apply_edit("VOICE", VMODE_STR[v]);
        } else if (k == 1u) {
            v = adj_u8(&edit_patch.glide, step * 2, 0, 100);
            s_int(v, b);
            apply_edit(edit_patch.voice_mode == OP6_MODE_UNISON ? "UNI DET" : "GLIDE", b);
        } else if (k == 2u) {
            v = adj_u8(&edit_patch.chorus, d, 0, 3);
            apply_edit("CHORUS", CHOR_STR[v]);
        } else {
            v = adj_u8(&edit_patch.spread, step * 2, 0, 100);
            s_int(v, b);
            apply_edit("SPREAD", b);
        }
        break;

    case PG_GLO:
        if (k == 0u) {
            v = adj_u8(&set.midi_ch, d, 0, 16);
            if (v == 0) {
                app_say("MIDI CH", "OMNI");
            } else {
                s_int(v, b);
                app_say("MIDI CH", b);
            }
        } else if (k == 1u) {
            v = adj_u8(&set.vel_curve, d, 0, 2);
            opera6_dsp_set_global(set.bend_range, set.analog_drift, set.vel_curve);
            app_say("VEL CRV", VCURVE_STR[v]);
        } else if (k == 2u) {
            v = adj_u8(&set.bend_range, d, 1, 12);
            opera6_dsp_set_global(set.bend_range, set.analog_drift, set.vel_curve);
            s_int(v, b);
            app_say("BEND", b);
        } else {
            v = adj_u8(&set.analog_drift, step * 2, 0, 100);
            opera6_dsp_set_global(set.bend_range, set.analog_drift, set.vel_curve);
            s_int(v, b);
            app_say("DRIFT", b);
        }
        break;

    default:
        break;
    }
}

static void save_now(void)
{
    int rc_p, rc_s;
    char b[8];
    *bank_ptr(save_slot) = edit_patch;
    set.patch_idx = save_slot;
    saved_copy = edit_patch;
    comparing = 0u;
    save_confirm = 0u;

    /* Silence audio briefly during flash erase/write */
    opera6_dsp_all_notes_off();
    if (save_slot < BANK_A_CNT)
        rc_p = plat_store_save(OBJ_BANK_A, &bank_a, sizeof bank_a);
    else
        rc_p = plat_store_save(OBJ_BANK_B, &bank_b, sizeof bank_b);
    rc_s = plat_store_save(OBJ_SETTINGS, &set, sizeof set);

    s_two(save_slot, b);
    if (rc_p == 0 && rc_s == 0) {
        patch_dirty = 0u;
        app_say("SAVED", b);
    } else {
        app_say("SAVE", "FAILED");
    }
}

/* ----------------------------------------------------------- input handler --- */
static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;

    /* Handle pending MIDI Program Change from audio ISR */
    if (midi_pc_pending) {
        uint8_t pc = midi_pc_val;
        midi_pc_pending = 0u;
        load_patch(pc);
        {
            char n[4];
            s_two(pc, n);
            app_say(n, edit_patch.name);
        }
    }
    if (midi_cc_dirty) {
        midi_cc_dirty = 0u;
        patch_dirty = 1u;
        ui.redraw = 1u;
    }

    /* Sensed keys with velocity & per-key pressure (aftertouch) */
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t v = touch_vel(k);
            int32_t note = 53 + (int32_t)k + 12 * set.octave;
            ui.vel[k] = (uint8_t)v;
            ui.prs[k] = 0u;
            ui.key_note[k] = note;
            ui.last_key = (int32_t)k;
            opera6_dsp_note_on(note, (uint8_t)v);
            plat_midi_send(0x09u | (0x90u << 8) | ((uint32_t)note << 16) | (v << 24), TO_USB | TO_BLE);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            int32_t note = ui.key_note[k];
            ui.prs[k] = 0u;
            ui.key_note[k] = -1;
            if (note >= 0) {
                opera6_dsp_note_off(note);
                plat_midi_send(0x08u | (0x80u << 8) | ((uint32_t)note << 16), TO_USB | TO_BLE);
            }
        } else if ((keys & bit) && touch_pressure(k) != ui.prs[k]) {
            int32_t note = ui.key_note[k];
            ui.prs[k] = touch_pressure(k);
            if (note >= 0) {
                opera6_dsp_poly_pressure(note, ui.prs[k]);
                plat_midi_send(0x0Au | (0xA0u << 8) | ((uint32_t)note << 16) | ((uint32_t)ui.prs[k] << 24),
                               TO_USB | TO_BLE);
            }
            ui.redraw = 1u;
        }
    }

    /* Buttons */
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;

        if (k != B_SAVE && save_confirm) {
            save_confirm = 0u;
            app_say("SAVE", "CANCEL");
            if (k == B_HOME) {
                ui.page = PG_HOME;
                continue;
            }
        }

        if (k == B_HOME) {
            ui.page = PG_HOME;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_EDIT) {
            ui.page = (ui.page == PG_OSCA) ? PG_OSCB : PG_OSCA;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_SEL) {
            ui.page = PG_VCF;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_ENV) {
            ui.page = (ui.page == PG_EG) ? PG_DYN : PG_EG;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_LFO) {
            ui.page = (ui.page == PG_LFO12) ? PG_LFO3 : PG_LFO12;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_FX) {
            ui.page = PG_FX;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_GLO) {
            ui.page = PG_GLO;
            ui.msg_until = 0u;
            ui.redraw = 1u;
        } else if (k == B_OCTDN || k == B_OCTUP) {
            int32_t o = clamp(set.octave + (k == B_OCTUP ? 1 : -1), -2, 2);
            if (o != set.octave) {
                char b[4];
                set.octave = (int8_t)o;
                s_signed(o, b);
                app_say("OCTAVE", b);
            }
        } else if (k == B_PLAY) {
            int on = !opera6_dsp_demo_running();
            opera6_dsp_demo_toggle(on);
            app_say("DEMO", on ? "PLAY" : "STOP");
        } else if (k == B_ARP) {
            /* A/B Compare original saved patch vs edits */
            opera6_patch_t tmp = edit_patch;
            edit_patch = saved_copy;
            saved_copy = tmp;
            comparing = (uint8_t)!comparing;
            opera6_dsp_set_patch(&edit_patch);
            app_say("COMPARE", comparing ? "SAVED" : "EDITED");
        } else if (k == B_SEQ) {
            /* Quick-cycle voice mode POLY6 -> UNI6 -> MONO */
            edit_patch.voice_mode = (uint8_t)((edit_patch.voice_mode + 1u) % 3u);
            opera6_dsp_all_notes_off();
            apply_edit("VOICE", VMODE_STR[edit_patch.voice_mode]);
        } else if (k == B_SAVE) {
            if (!save_confirm) {
                char b[16];
                save_confirm = 1u;
                save_slot = set.patch_idx;
                s_two(save_slot, b);
                s_cat(b, " ?");
                app_say("SAVE SLOT", b);
            } else {
                save_now();
            }
        } else if (k == B_REC && FM1B_BLE) {
            ui.rec_t = plat_ms();
        }
    }

    /* REC held 1 second: toggle Bluetooth MIDI ON/OFF */
    if (FM1B_BLE && ui.rec_t) {
        if ((btn >> B_REC) & 1u) {
            if (plat_ms() - ui.rec_t >= 1000u) {
                ui.rec_t = 0u;
                set.ble_off = (uint8_t)!set.ble_off;
                plat_ble_enable(!set.ble_off);
                plat_store_save(OBJ_SETTINGS, &set, sizeof set);
                app_say("BLUETOOTH", set.ble_off ? "OFF" : "ON");
            }
        } else {
            ui.rec_t = 0u;
            /* Short tap REC: panic / all notes off */
            opera6_dsp_all_notes_off();
            app_say("ALL NOTES", "OFF");
        }
    }

    /* Encoders */
    if ((e = plat_enc(EN_PRESET)) != 0) {
        if (save_confirm) {
            char b[16];
            int32_t s = (int32_t)save_slot + e;
            while (s < 0) s += (int32_t)OPERA6_NPATCHES;
            while (s >= (int32_t)OPERA6_NPATCHES) s -= (int32_t)OPERA6_NPATCHES;
            save_slot = (uint8_t)s;
            s_two(save_slot, b);
            s_cat(b, " ?");
            app_say("SAVE SLOT", b);
        } else {
            int32_t idx = (int32_t)set.patch_idx + e;
            while (idx < 0) idx += (int32_t)OPERA6_NPATCHES;
            while (idx >= (int32_t)OPERA6_NPATCHES) idx -= (int32_t)OPERA6_NPATCHES;
            load_patch((uint32_t)idx);
            {
                char n[4];
                s_two((uint32_t)idx, n);
                app_say(n, edit_patch.name);
            }
        }
    }

    if ((e = plat_enc(EN_SELECT)) != 0) {
        int32_t pg = (int32_t)ui.page + e;
        while (pg < 0) pg += PG_COUNT;
        while (pg >= PG_COUNT) pg -= PG_COUNT;
        ui.page = (uint8_t)pg;
        save_confirm = 0u;
        ui.redraw = 1u;
    }

    if ((e = plat_enc(EN_ALGO)) != 0) {
        /* Context-smart ALGO encoder: OSC B foot on OSCB page, Chorus elsewhere */
        if (ui.page == PG_OSCB) {
            int32_t v = adj_u8(&edit_patch.osc_b_foot, e, 0, 2);
            apply_edit("B FOOT", FOOT_STR[v]);
        } else {
            int32_t v = adj_u8(&edit_patch.chorus, e, 0, 3);
            apply_edit("CHORUS", CHOR_STR[v]);
        }
    }

    for (k = 0; k < 4u; k++) {
        if ((e = plat_enc((int)(EN_K1 + k))) != 0)
            turn_knob(k, e);
    }

    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1u;
    ui.keys = keys;
    ui.btn = btn;

    /* Panel LEDs: light active section button, green PLAY while demo runs, SAVE while dirty */
    {
        uint32_t bleds = 0u;
        if (ui.page == PG_HOME) bleds |= 1u << B_HOME;
        else if (ui.page == PG_OSCA || ui.page == PG_OSCB) bleds |= 1u << B_EDIT;
        else if (ui.page == PG_VCF) bleds |= 1u << B_SEL;
        else if (ui.page == PG_EG || ui.page == PG_DYN) bleds |= 1u << B_ENV;
        else if (ui.page == PG_LFO12 || ui.page == PG_LFO3) bleds |= 1u << B_LFO;
        else if (ui.page == PG_FX) bleds |= 1u << B_FX;
        else if (ui.page == PG_GLO) bleds |= 1u << B_GLO;
        if (patch_dirty || save_confirm) bleds |= 1u << B_SAVE;
        if (comparing) bleds |= 1u << B_ARP;
        if (opera6_dsp_demo_running()) bleds |= 1u << B_PLAY;
        plat_play_red(0);
        plat_glow(1);
        plat_leds(bleds | btn, keys);
    }
}

void app_input_only(void) { input(); }

/* ----------------------------------------------------------- UI drawing --- */

/* Draw a classic Opera 6 blue-framed parameter card with horizontal slider bar */
static void draw_card(int32_t x, int32_t y, int32_t w, int32_t h,
                      const char *ktag, const char *label, const char *val,
                      int32_t pct, int lit, uint16_t bar_col)
{
    uint16_t bg = lit ? OP_CARD_HI : OP_CARD;
    uint16_t frame = lit ? OP_CYAN : OP_STRIPE;
    int32_t bw = w - 12;
    int32_t fill;

    cv_rect(x, y, w, h, frame);
    cv_rect(x + 1, y + 1, w - 2, h - 2, bg);
    /* Top pinstripe header bar (1983 SIEL Opera 6 look) */
    cv_rect(x + 1, y + 1, w - 2, 15, lit ? OP_BLUE : OP_STRIPE);
    cv_text(x + 5, y + 2, &FONT_XS, ktag, C_WHITE);
    cv_text(x + 26, y + 2, &FONT_XS, label, lit ? C_WHITE : OP_CYAN);

    /* Large crisp parameter value */
    cv_text(x + (w - text_w(&FONT_B, val)) / 2, y + 21, &FONT_B, val, C_WHITE);

    /* Analog bar meter */
    cv_rect(x + 6, y + h - 10, bw, 5, OP_BG);
    if (pct < 0) {
        /* Bipolar bar (-100..+100) from center */
        int32_t mid = x + 6 + bw / 2;
        int32_t len = (-pct * (bw / 2)) / 100;
        cv_rect(mid - len, y + h - 10, len, 5, OP_AMBER);
        cv_rect(mid, y + h - 11, 1, 7, OP_GRAY);
    } else {
        fill = (clamp(pct, 0, 100) * bw) / 100;
        if (fill > 0)
            cv_rect(x + 6, y + h - 10, fill, 5, bar_col);
    }
}

/* Draw glowing 7-segment-style LED digit (0..9) in Opera 6 program box */
static void draw_7seg(int32_t x, int32_t y, uint32_t d, uint16_t on_c, uint16_t off_c)
{
    static const uint8_t SEG[10] = {
        0x3Fu, 0x06u, 0x5Bu, 0x4Fu, 0x66u, 0x6Du, 0x7Du, 0x07u, 0x7Fu, 0x6Fu
    };
    uint8_t m = SEG[d % 10u];
    cv_rect(x + 3,  y,      14, 3, (m & 0x01u) ? on_c : off_c);     /* a: top */
    cv_rect(x + 17, y + 3,   3, 13, (m & 0x02u) ? on_c : off_c);    /* b: upper right */
    cv_rect(x + 17, y + 19,  3, 13, (m & 0x04u) ? on_c : off_c);    /* c: lower right */
    cv_rect(x + 3,  y + 32, 14, 3, (m & 0x08u) ? on_c : off_c);     /* d: bottom */
    cv_rect(x,      y + 19,  3, 13, (m & 0x10u) ? on_c : off_c);    /* e: lower left */
    cv_rect(x,      y + 3,   3, 13, (m & 0x20u) ? on_c : off_c);    /* f: upper left */
    cv_rect(x + 3,  y + 16, 14, 3, (m & 0x40u) ? on_c : off_c);     /* g: middle */
}

/* Mini SSM2044 filter response curve visualizer */
static void draw_vcf_graph(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t cx = x + 6 + ((int32_t)edit_patch.vcf_cutoff * (w - 18)) / 100;
    int32_t top = y + 4;
    int32_t bot = y + h - 4;
    int32_t base_y = y + (h * 55) / 100;
    int32_t peak_y = base_y - ((int32_t)edit_patch.vcf_reso * (base_y - top)) / 100;
    uint16_t c = edit_patch.vcf_reso >= 82u ? OP_AMBER : OP_CYAN;

    cv_rect(x, y, w, h, OP_BG);
    cv_rect(x, y, w, 1, OP_STRIPE);
    cv_rect(x, y + h - 1, w, 1, OP_STRIPE);

    /* Flat passband -> resonance peak -> steep 24dB/oct rolloff */
    cv_line(x + 3, base_y, cx - 5, base_y, c);
    cv_line(cx - 5, base_y, cx, peak_y, c);
    cv_line(cx, peak_y, cx + 10, bot, c);
    cv_line(cx + 10, bot, x + w - 3, bot, OP_DIM);
    /* Cutoff marker */
    cv_rect(cx, top, 1, h - 8, OP_STRIPE);
}

/* Mini SSM2056 ADSR envelope curve visualizer */
static void draw_adsr_graph(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t x0 = x + 4;
    int32_t bot = y + h - 4;
    int32_t top = y + 4;
    int32_t span = w - 10;
    int32_t ax = x0 + 3 + ((int32_t)edit_patch.eg_attack * span) / 360;
    int32_t dx = ax + 3 + ((int32_t)edit_patch.eg_decay * span) / 360;
    int32_t sx = dx + span / 5;
    int32_t rx = sx + 3 + ((int32_t)edit_patch.eg_release * span) / 360;
    int32_t sy = bot - ((int32_t)edit_patch.eg_sustain * (bot - top)) / 100;
    if (rx > x + w - 4) rx = x + w - 4;

    cv_rect(x, y, w, h, OP_BG);
    cv_rect(x, y, w, 1, OP_STRIPE);
    cv_rect(x, y + h - 1, w, 1, OP_STRIPE);

    cv_line(x0, bot, ax, top, OP_CYAN);
    cv_line(ax, top, dx, sy, OP_CYAN);
    cv_line(dx, sy, sx, sy, OP_BLUE);
    cv_line(sx, sy, rx, bot, OP_AMBER);
}

static void draw(void)
{
    opera6_meter_t m;
    uint32_t i, now = plat_ms();
    char b0[16], b1[16], b2[16], b3[16];
    int lit[4];

    opera6_dsp_get_meter(&m);
    for (i = 0; i < 4u; i++)
        lit[i] = (ui.turned_at[i] && now - ui.turned_at[i] < 450u) ? 1 : 0;

    /* ===== TOP HEADER (240 x 34): Iconic SIEL Opera 6 blue pinstripe bar ===== */
    cv_begin(240, 34, OP_BG);
    cv_rect(0, 0, 240, 32, OP_CARD);
    cv_rect(0, 31, 240, 2, OP_BLUE);
    cv_rect(0, 0, 240, 2, OP_STRIPE);

    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 7, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 7, &FONT_B, ui.msg[1], OP_AMBER);
    } else {
        int32_t x = cv_text(8, 7, &FONT_B, "OPERA-6", OP_CYAN);
        if (patch_dirty)
            x = cv_text(x + 3, 7, &FONT_B, "*", OP_AMBER);
        if (opera6_dsp_demo_running())
            cv_text(x + 8, 9, &FONT_XS, "DEMO", OP_GREEN);
        else if (comparing)
            cv_text(x + 8, 9, &FONT_XS, "CMP", OP_AMBER);
        else if (FM1B_BLE)
            cv_text(x + 8, 9, &FONT_XS, "BLE", plat_ble_connected() ? OP_CYAN : OP_DIM);

        /* Right-aligned active section badge */
        {
            const char *pt = PG_TITLE[ui.page];
            int32_t pw = text_w(&FONT_XS, pt) + 10;
            cv_rect(234 - pw, 6, pw, 19, OP_STRIPE);
            cv_text(234 - pw + 5, 8, &FONT_XS, pt, C_WHITE);
        }
    }
    cv_blit(0, 0);

    /* ===== MAIN AREA (240 x 144) ===== */
    cv_begin(240, 144, OP_BG);
    /* Subtle Opera 6 horizontal pinstripe background accents */
    cv_rect(0, 0, 240, 1, OP_STRIPE);

    if (ui.page == PG_HOME) {
        uint32_t shown = save_confirm ? save_slot : set.patch_idx;

        /* Left: Iconic Opera 6 red 7-segment LED program display (00..94) */
        cv_rect(6, 5, 58, 48, OP_STRIPE);
        cv_rect(7, 6, 56, 46, OP_LED_BG);
        draw_7seg(13, 12, shown / 10u, OP_LED_RED, RGB(60, 16, 16));
        draw_7seg(38, 12, shown % 10u, OP_LED_RED, RGB(60, 16, 16));

        /* Right of LED: Patch Name + Voice Mode + Chorus + 6 Voice LEDs */
        cv_text(70, 5, &FONT_B, save_confirm ? "SAVE TARGET" : edit_patch.name, C_WHITE);
        cv_text(70, 24, &FONT_XS, VMODE_STR[edit_patch.voice_mode], OP_CYAN);
        cv_text(118, 24, &FONT_XS, CHOR_STR[edit_patch.chorus], OP_GRAY);
        cv_text(176, 24, &FONT_XS, EGM_STR[edit_patch.eg_mode], OP_AMBER);

        /* 6 Individual Voice Activity LEDs (V1 .. V6) */
        for (i = 0; i < OPERA6_VOICES; i++) {
            int32_t vx = 70 + (int32_t)i * 27;
            uint8_t lv = m.active[i];
            uint16_t vc = lv > 140u ? OP_GREEN : lv > 20u ? OP_CYAN : OP_CARD;
            cv_rect(vx, 40, 23, 13, OP_STRIPE);
            cv_rect(vx + 1, 41, 21, 11, vc);
            b0[0] = 'V'; b0[1] = (char)('1' + i); b0[2] = 0;
            cv_text(vx + 5, 40, &FONT_T, b0, lv > 20u ? C_BLACK : OP_GRAY);
        }

        /* Middle strip: Live SSM2044 VCF graph + SSM2056 ADSR graph */
        draw_vcf_graph(6, 58, 112, 26);
        draw_adsr_graph(122, 58, 112, 26);

        /* Bottom 4 live macro cards (K1..K4) */
        s_int(edit_patch.vcf_cutoff, b0);
        s_int(edit_patch.vcf_reso, b1);
        s_signed(edit_patch.vcf_env, b2);
        s_int(edit_patch.lfo3_depth, b3);
        draw_card(6,   89, 54, 52, "1", "CUT", b0, edit_patch.vcf_cutoff, lit[0], OP_CYAN);
        draw_card(64,  89, 54, 52, "2", "RES", b1, edit_patch.vcf_reso, lit[1],
                  edit_patch.vcf_reso >= 82u ? OP_AMBER : OP_CYAN);
        draw_card(122, 89, 54, 52, "3", "ENV", b2, edit_patch.vcf_env, lit[2], OP_CYAN);
        draw_card(180, 89, 54, 52, "4", "PWM", b3, edit_patch.lfo3_depth, lit[3], OP_BLUE);
    } else if (ui.page == PG_OSCA) {
        s_int(edit_patch.osc_a_pw, b2);
        s_int(edit_patch.noise_lvl, b3);
        draw_card(6,   6, 112, 64, "K1", "OSC A WAVE", WAVE_STR[edit_patch.osc_a_wave],
                  (int32_t)edit_patch.osc_a_wave * 33, lit[0], OP_CYAN);
        draw_card(122, 6, 112, 64, "K2", "FOOTAGE", FOOT_STR[edit_patch.osc_a_foot],
                  (int32_t)edit_patch.osc_a_foot * 50, lit[1], OP_CYAN);
        draw_card(6,   76, 112, 64, "K3", "PULSE WIDTH", b2, edit_patch.osc_a_pw, lit[2], OP_BLUE);
        draw_card(122, 76, 112, 64, "K4", "WHITE NOISE", b3, edit_patch.noise_lvl, lit[3], OP_AMBER);
    } else if (ui.page == PG_OSCB) {
        s_signed(edit_patch.osc_b_semi, b1);
        s_signed(edit_patch.osc_b_detune, b2);
        s_cat(b2, "c");
        draw_card(6,   6, 112, 64, "K1", "OSC B WAVE", WAVE_STR[edit_patch.osc_b_wave],
                  (int32_t)edit_patch.osc_b_wave * 33, lit[0], OP_CYAN);
        draw_card(122, 6, 112, 64, "K2", "COARSE SEMI", b1,
                  ((int32_t)edit_patch.osc_b_semi * 100) / 12, lit[1], OP_CYAN);
        draw_card(6,   76, 112, 64, "K3", "FINE DETUNE", b2,
                  (int32_t)edit_patch.osc_b_detune * 2, lit[2], OP_BLUE);
        draw_card(122, 76, 112, 64, "K4", "OSC B LVL", OSCB_STR[edit_patch.osc_b_lvl],
                  (int32_t)edit_patch.osc_b_lvl * 50, lit[3], OP_AMBER);
    } else if (ui.page == PG_VCF) {
        draw_vcf_graph(6, 4, 228, 30);
        s_int(edit_patch.vcf_cutoff, b0);
        s_int(edit_patch.vcf_reso, b1);
        s_signed(edit_patch.vcf_env, b2);
        s_int(edit_patch.vcf_kbd, b3);
        s_cat(b3, "%");
        draw_card(6,   38, 112, 50, "K1", "CUTOFF", b0, edit_patch.vcf_cutoff, lit[0], OP_CYAN);
        draw_card(122, 38, 112, 50, "K2", "RESONANCE", b1, edit_patch.vcf_reso, lit[1],
                  edit_patch.vcf_reso >= 82u ? OP_AMBER : OP_CYAN);
        draw_card(6,   92, 112, 50, "K3", "EG DEPTH", b2, edit_patch.vcf_env, lit[2], OP_BLUE);
        draw_card(122, 92, 112, 50, "K4", "KEY TRACK", b3, edit_patch.vcf_kbd, lit[3], OP_GREEN);
    } else if (ui.page == PG_EG) {
        draw_adsr_graph(6, 4, 228, 30);
        s_int(edit_patch.eg_attack, b0);
        s_int(edit_patch.eg_decay, b1);
        s_int(edit_patch.eg_sustain, b2);
        s_int(edit_patch.eg_release, b3);
        draw_card(6,   38, 112, 50, "K1", "ATTACK", b0, edit_patch.eg_attack, lit[0], OP_CYAN);
        draw_card(122, 38, 112, 50, "K2", "DECAY", b1, edit_patch.eg_decay, lit[1], OP_CYAN);
        draw_card(6,   92, 112, 50, "K3", "SUSTAIN", b2, edit_patch.eg_sustain, lit[2], OP_BLUE);
        draw_card(122, 92, 112, 50, "K4", "RELEASE", b3, edit_patch.eg_release, lit[3], OP_AMBER);
    } else if (ui.page == PG_DYN) {
        s_int(edit_patch.vel_vcf, b1);
        s_int(edit_patch.vel_vca, b2);
        s_int(edit_patch.vel_atk, b3);
        draw_card(6,   6, 112, 64, "K1", "EG ROUTE", EGM_STR[edit_patch.eg_mode],
                  (int32_t)edit_patch.eg_mode * 50, lit[0], OP_AMBER);
        draw_card(122, 6, 112, 64, "K2", "VEL -> VCF", b1, edit_patch.vel_vcf, lit[1], OP_CYAN);
        draw_card(6,   76, 112, 64, "K3", "VEL -> VCA", b2, edit_patch.vel_vca, lit[2], OP_BLUE);
        draw_card(122, 76, 112, 64, "K4", "VEL -> ATK", b3, edit_patch.vel_atk, lit[3], OP_GREEN);
    } else if (ui.page == PG_LFO12) {
        s_int(edit_patch.lfo1_rate, b0);
        s_int(edit_patch.lfo1_depth, b1);
        s_int(edit_patch.lfo2_rate, b2);
        s_int(edit_patch.lfo2_depth, b3);
        draw_card(6,   6, 112, 64, "K1", "LFO1 RATE", b0, edit_patch.lfo1_rate, lit[0], OP_CYAN);
        draw_card(122, 6, 112, 64, "K2", "LFO1 PITCH", b1, edit_patch.lfo1_depth, lit[1], OP_CYAN);
        draw_card(6,   76, 112, 64, "K3", "LFO2 RATE", b2, edit_patch.lfo2_rate, lit[2], OP_AMBER);
        draw_card(122, 76, 112, 64, "K4", "LFO2 VCF", b3, edit_patch.lfo2_depth, lit[3], OP_AMBER);
    } else if (ui.page == PG_LFO3) {
        s_int(edit_patch.lfo3_rate, b0);
        s_int(edit_patch.lfo3_depth, b1);
        draw_card(6,   6, 112, 64, "K1", "LFO3 RATE", b0, edit_patch.lfo3_rate, lit[0], OP_BLUE);
        draw_card(122, 6, 112, 64, "K2", "LFO3 PWM", b1, edit_patch.lfo3_depth, lit[1], OP_BLUE);
        draw_card(6,   76, 112, 64, "K3", "LFO1 TGT", L1T_STR[edit_patch.lfo1_target],
                  (int32_t)edit_patch.lfo1_target * 50, lit[2], OP_CYAN);
        draw_card(122, 76, 112, 64, "K4", "LFO1 WAVE", L1W_STR[edit_patch.lfo1_wave],
                  (int32_t)edit_patch.lfo1_wave * 50, lit[3], OP_AMBER);
    } else if (ui.page == PG_FX) {
        s_int(edit_patch.glide, b1);
        s_int(edit_patch.spread, b3);
        draw_card(6,   6, 112, 64, "K1", "VOICE MODE", VMODE_STR[edit_patch.voice_mode],
                  (int32_t)edit_patch.voice_mode * 50, lit[0], OP_CYAN);
        draw_card(122, 6, 112, 64, "K2", edit_patch.voice_mode == OP6_MODE_UNISON ? "UNI DETUNE" : "GLIDE",
                  b1, edit_patch.glide, lit[1], OP_BLUE);
        draw_card(6,   76, 112, 64, "K3", "CHORUS/ENS", CHOR_STR[edit_patch.chorus],
                  (int32_t)edit_patch.chorus * 33, lit[2], OP_GREEN);
        draw_card(122, 76, 112, 64, "K4", "PAN SPREAD", b3, edit_patch.spread, lit[3], OP_AMBER);
    } else {                             /* PG_GLO */
        if (set.midi_ch == 0u) {
            b0[0] = 'O'; b0[1] = 'M'; b0[2] = 'N'; b0[3] = 'I'; b0[4] = 0;
        } else {
            s_int(set.midi_ch, b0);
        }
        s_int(set.bend_range, b2);
        s_cat(b2, " ST");
        s_int(set.analog_drift, b3);
        s_cat(b3, "%");
        draw_card(6,   6, 112, 64, "K1", "MIDI CH", b0, (int32_t)set.midi_ch * 6, lit[0], OP_CYAN);
        draw_card(122, 6, 112, 64, "K2", "VEL CURVE", VCURVE_STR[set.vel_curve],
                  (int32_t)set.vel_curve * 50, lit[1], OP_BLUE);
        draw_card(6,   76, 112, 64, "K3", "PITCH BEND", b2, (int32_t)set.bend_range * 8, lit[2], OP_AMBER);
        draw_card(122, 76, 112, 64, "K4", "ANLG DRIFT", b3, set.analog_drift, lit[3], OP_GREEN);
    }
    cv_blit(0, 34);

    /* ===== BOTTOM FOOTER (240 x 62): Live mini-keyboard + Status bar ===== */
    cv_begin(240, 62, OP_BG);
    cv_rect(0, 0, 240, 2, OP_STRIPE);
    {
        static const uint8_t WK[16] = PLAT_WHITE_KEYS;
        static const uint8_t BK[11] = PLAT_BLACK_KEYS;
        static const uint8_t AT[11] = { 0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14 };
        for (i = 0; i < 16u; i++) {
            uint32_t k = WK[i];
            int on = (ui.keys >> k) & 1u;
            cv_rect(8 + (int32_t)i * 14, 18, 12, 18, on ? OP_CYAN : OP_CARD);
            if (on) {
                int32_t vh = ((int32_t)ui.vel[k] * 18 + 126) / 127;
                cv_rect(8 + (int32_t)i * 14, 36 - vh, 12, vh, OP_AMBER);
            }
        }
        for (i = 0; i < 11u; i++) {
            uint32_t k = BK[i];
            int on = (ui.keys >> k) & 1u;
            cv_rect(8 + (int32_t)AT[i] * 14 + 8, 6, 10, 14, on ? OP_AMBER : OP_STRIPE);
        }
    }

    /* Bottom telemetry strip: OCT, OSC B Foot hint, VOL%, CPU% */
    cv_text(6, 43, &FONT_XS, "OCT", OP_GRAY);
    s_signed(set.octave, b0);
    cv_text(32, 43, &FONT_XS, b0, OP_CYAN);

    if (ui.page == PG_OSCB) {
        cv_text(62, 43, &FONT_XS, "ALGO:B FOOT", OP_GRAY);
        cv_text(138, 43, &FONT_XS, FOOT_STR[edit_patch.osc_b_foot], OP_AMBER);
    } else {
        cv_text(62, 43, &FONT_XS, "CPU", OP_GRAY);
        s_int((int32_t)ui.cpu_peak_pct, b1);
        s_cat(b1, "%");
        cv_text(88, 43, &FONT_XS, b1, ui.cpu_peak_pct > 75u ? OP_AMBER : OP_GREEN);
    }

    cv_text(168, 43, &FONT_XS, "VOL", OP_GRAY);
    s_int((int32_t)(plat_master() * 100u / 4096u), b2);
    s_cat(b2, "%");
    cv_text(196, 43, &FONT_XS, b2, C_WHITE);
    cv_blit(0, 178);
}

void app_ui_init(void)
{
    touch_on(1);
    lcd_fill(0, 0, 240, 240, OP_BG);
    ui.redraw = 1u;
}

void app_frame(void)
{
    static uint32_t last_pct, last_ble, last_midi, last_meter_t;
    uint32_t i, now = plat_ms(), pct = plat_master() * 100u / 4096u;
    uint32_t ble_st = (uint32_t)plat_ble_connected();

    input();
    speak();

    /* Turn off knob highlight after 450 ms */
    for (i = 0; i < 4u; i++) {
        if (ui.turned_at[i] && now - ui.turned_at[i] >= 450u) {
            ui.turned_at[i] = 0u;
            ui.redraw = 1u;
        }
    }

    /* Refresh voice LEDs & CPU meter ~15 Hz while notes/demo play */
    if (now - last_meter_t >= 66u) {
        opera6_meter_t m;
        last_meter_t = now;
        ui.cpu_peak_pct = plat_cpu_pct();
        opera6_dsp_get_meter(&m);
        if (m.active_count > 0u || opera6_dsp_demo_running())
            ui.redraw = 1u;
    }

    if (midi_rx_cnt != last_midi || pct != last_pct || ble_st != last_ble
        || (ui.msg_until && now >= ui.msg_until)) {
        last_midi = midi_rx_cnt;
        last_pct = pct;
        last_ble = ble_st;
        if (now >= ui.msg_until)
            ui.msg_until = 0u;
        ui.redraw = 1u;
    }

    if (ui.redraw) {
        ui.redraw = 0u;
        draw();
    }
}

/* ----------------------------------------------------------- companion --- */
int app_file_busy(void) { return opera6_dsp_demo_running(); }

void app_file_changed(uint32_t obj)
{
    if (obj == OBJ_SETTINGS || obj == OBJ_BANK_A || obj == OBJ_BANK_B) {
        store_load_all();
        opera6_dsp_set_global(set.bend_range, set.analog_drift, set.vel_curve);
        load_patch(set.patch_idx);
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    opera6_meter_t m;
    opera6_dsp_get_meter(&m);
    if (!strcmp(what, "patch"))
        *got = (int)set.patch_idx;
    else if (!strcmp(what, "page"))
        *got = (int)ui.page;
    else if (!strcmp(what, "voices"))
        *got = (int)m.active_count;
    else if (!strcmp(what, "cutoff"))
        *got = (int)edit_patch.vcf_cutoff;
    else if (!strcmp(what, "reso"))
        *got = (int)edit_patch.vcf_reso;
    else if (!strcmp(what, "dirty"))
        *got = (int)patch_dirty;
    else if (!strcmp(what, "demo"))
        *got = opera6_dsp_demo_running();
    else if (!strcmp(what, "octave"))
        *got = (int)set.octave;
    else if (!strcmp(what, "chorus"))
        *got = (int)edit_patch.chorus;
    else
        return 0;
    return 1;
}
#endif
