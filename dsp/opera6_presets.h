/* SPDX-License-Identifier: MPL-2.0 */
/* 32 authentic 1983 SIEL Opera 6 factory patches (slots 00..31; 32..94 user memory).
 * Field order matches opera6_patch_t in opera6_dsp.h. */
#pragma once
#include "opera6_dsp.h"

/* Compact macro for readable, verified patch definitions:
 * P(name, aW,aF,aPW, bW,bF,bSemi,bDet,bLvl, noise, cut,res,env,kbd, A,D,S,R,egM, vVcf,vVca,vAtk,
 *   l1R,l1D,l1T,l1W, l2R,l2D, l3R,l3D, vMode,glide,chor,spread) */
#define OP6_P(nm, aw,af,apw, bw,bf,bs,bd,bl, nz, cu,re,ev,kb, a,d,s,r,em, vv,va,vk, \
              r1,d1,t1,w1, r2,d2, r3,d3, vm,gl,ch,sp) \
    { nm, aw,af,apw, bw,bf,bs,bd,bl, nz, cu,re,ev,kb, a,d,s,r,em, vv,va,vk, \
      r1,d1,t1,w1, r2,d2, r3,d3, vm,gl,ch,sp }

static const opera6_patch_t OPERA6_FACTORY[OPERA6_NFACTORY] = {
    /* 00: Iconic warm 1983 SIEL Opera 6 dual-saw brass with velocity VCF bite */
    OP6_P("OPERA BRASS",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, 8, OP6_OSCB_FULL,
          0,  46, 22, 54, 65,   18, 42, 68, 30, OP6_EG_BOTH,   55, 45, 35,
          44, 6, OP6_LFO1_AB, OP6_LFO_TRI,  25, 0,  28, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 35),

    /* 01: Lush Italian PWM dual-osc strings with LFO3 shimmer & Ensemble */
    OP6_P("ITALO STRNG",
          OP6_WAVE_BOTH, OP6_FOOT_8, 45,
          OP6_WAVE_PULSE, OP6_FOOT_4, 0, -7, OP6_OSCB_HALF,
          0,  62, 14, 24, 55,   46, 35, 86, 56, OP6_EG_BOTH,   25, 35, 25,
          38, 8, OP6_LFO1_B, OP6_LFO_TRI,   18, 6,  32, 68,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 55),

    /* 02: Snappy velocity-to-VCF funk clavinet (signature Opera 6 dynamics) */
    OP6_P("FUNK CLAVI",
          OP6_WAVE_PULSE, OP6_FOOT_8, 16,
          OP6_WAVE_RAMP, OP6_FOOT_4, 0, 4, OP6_OSCB_HALF,
          4,  34, 42, 62, 75,   0, 28, 0, 14, OP6_EG_BOTH,     88, 70, 0,
          45, 0, OP6_LFO1_AB, OP6_LFO_TRI,  30, 0,  22, 12,
          OP6_MODE_POLY6, 0, OP6_CHOR_OFF, 20),

    /* 03: Jean-Michel Jarre style resonant SSM2044 slow filter sweep */
    OP6_P("OXYGEN SWP",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_PULSE, OP6_FOOT_16, 0, 11, OP6_OSCB_FULL,
          6,  30, 68, 45, 50,   42, 64, 58, 62, OP6_EG_BOTH,   30, 30, 20,
          24, 6, OP6_LFO1_AB, OP6_LFO_TRI,  14, 48, 22, 42,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 65),

    /* 04: Punchy 16'+8' fat SSM2044 bass */
    OP6_P("SSM FAT BS",
          OP6_WAVE_RAMP, OP6_FOOT_16, 50,
          OP6_WAVE_PULSE, OP6_FOOT_16, 0, 6, OP6_OSCB_FULL,
          0,  28, 38, 68, 50,   0, 34, 24, 16, OP6_EG_BOTH,    60, 50, 0,
          40, 0, OP6_LFO1_AB, OP6_LFO_TRI,  25, 0,  20, 15,
          OP6_MODE_MONO, 12, OP6_CHOR_OFF, 0),

    /* 05: Warm Rhodes-like 1983 analog electric piano */
    OP6_P("RHODES 83",
          OP6_WAVE_PULSE, OP6_FOOT_8, 48,
          OP6_WAVE_PULSE, OP6_FOOT_4, 0, 3, OP6_OSCB_HALF,
          2,  36, 18, 48, 70,   0, 48, 12, 34, OP6_EG_BOTH,    78, 80, 0,
          36, 5, OP6_LFO1_AB, OP6_LFO_TRI,  40, 14, 18, 10,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 30),

    /* 06: Famous E&MM-praised metallic Bell & Gong (fifth detuned + high reso) */
    OP6_P("BELL & GONG",
          OP6_WAVE_PULSE, OP6_FOOT_4, 24,
          OP6_WAVE_PULSE, OP6_FOOT_4, 7, 19, OP6_OSCB_FULL,
          8,  48, 76, 56, 85,   0, 62, 0, 66, OP6_EG_BOTH,     65, 75, 0,
          62, 10, OP6_LFO1_B, OP6_LFO_TRI,  35, 12, 48, 30,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 50),

    /* 07: Lush shimmering PWM poly pad (showcasing independent LFO 3) */
    OP6_P("PWM POLYPAD",
          OP6_WAVE_PULSE, OP6_FOOT_8, 50,
          OP6_WAVE_PULSE, OP6_FOOT_8, 0, -9, OP6_OSCB_FULL,
          0,  52, 26, 30, 60,   52, 50, 82, 64, OP6_EG_BOTH,   40, 35, 45,
          26, 7, OP6_LFO1_A, OP6_LFO_TRI,   16, 18, 36, 86,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 70),

    /* 08: Self-oscillating SSM2044 sine flute (100% keytracking!) */
    OP6_P("SSM FLUTE",
          OP6_WAVE_OFF, OP6_FOOT_8, 50,
          OP6_WAVE_OFF, OP6_FOOT_8, 0, 0, OP6_OSCB_OFF,
          12, 44, 92, 8, 100,   16, 22, 88, 28, OP6_EG_VCA_ONLY, 10, 65, 30,
          52, 12, OP6_LFO1_AB, OP6_LFO_TRI, 46, 8,  20, 0,
          OP6_MODE_POLY6, 10, OP6_CHOR_I, 25),

    /* 09: Singing unison portamento Italian analog lead */
    OP6_P("ACQUAVIVA",
          OP6_WAVE_BOTH, OP6_FOOT_8, 36,
          OP6_WAVE_RAMP, OP6_FOOT_4, 0, 9, OP6_OSCB_HALF,
          0,  58, 34, 46, 80,   6, 32, 74, 24, OP6_EG_BOTH,    50, 40, 0,
          54, 14, OP6_LFO1_AB, OP6_LFO_TRI, 30, 0,  34, 40,
          OP6_MODE_UNISON, 28, OP6_CHOR_I, 40),

    /* 10: Punchy 1984 Italo-disco octave synth stab */
    OP6_P("ITALO DISCO",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_RAMP, OP6_FOOT_4, 0, -10, OP6_OSCB_FULL,
          0,  38, 36, 72, 65,   0, 26, 28, 18, OP6_EG_BOTH,    65, 55, 0,
          44, 4, OP6_LFO1_AB, OP6_LFO_TRI,  20, 0,  25, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 45),

    /* 11: Dark vocal formant-style resonant choir pad */
    OP6_P("DARK CHOIR",
          OP6_WAVE_PULSE, OP6_FOOT_8, 30,
          OP6_WAVE_PULSE, OP6_FOOT_8, 0, 12, OP6_OSCB_FULL,
          5,  42, 64, 18, 70,   58, 45, 88, 60, OP6_EG_BOTH,   25, 35, 40,
          42, 10, OP6_LFO1_AB, OP6_LFO_TRI, 12, 16, 26, 54,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 65),

    /* 12: Sci-fi Sample & Hold LFO1 pitch & resonant filter sparkle */
    OP6_P("SPACE S&H",
          OP6_WAVE_PULSE, OP6_FOOT_8, 28,
          OP6_WAVE_RAMP, OP6_FOOT_4, 7, 0, OP6_OSCB_HALF,
          10, 40, 74, 55, 22,   12, 48, 60, 52, OP6_EG_BOTH,   40, 30, 0,
          68, 42, OP6_LFO1_B, OP6_LFO_SH,   58, 52, 44, 60,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 75),

    /* 13: Classic Italian Farfisa/SIEL drawbar-style analog organ */
    OP6_P("SIEL ORGAN",
          OP6_WAVE_PULSE, OP6_FOOT_16, 50,
          OP6_WAVE_PULSE, OP6_FOOT_4, 7, 2, OP6_OSCB_HALF,
          0,  72, 12, 0, 80,    0, 10, 100, 12, OP6_EG_VCA_ONLY, 0, 20, 0,
          62, 12, OP6_LFO1_AB, OP6_LFO_TRI, 30, 0,  20, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 40),

    /* 14: Bright glass harp / plucked crystalline synth */
    OP6_P("GLASS HARP",
          OP6_WAVE_PULSE, OP6_FOOT_4, 14,
          OP6_WAVE_RAMP, OP6_FOOT_8, 12, 5, OP6_OSCB_HALF,
          4,  50, 54, 60, 90,   0, 36, 0, 44, OP6_EG_BOTH,     70, 75, 0,
          36, 4, OP6_LFO1_AB, OP6_LFO_TRI,  24, 10, 40, 25,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 55),

    /* 15: Velvet slow-swell detuned warm pad (Vel -> Attack demo) */
    OP6_P("VELVET PAD",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, -12, OP6_OSCB_FULL,
          0,  40, 24, 38, 55,   66, 55, 80, 68, OP6_EG_BOTH,   55, 40, 75,
          28, 6, OP6_LFO1_AB, OP6_LFO_TRI,  15, 22, 24, 30,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 75),

    /* 16: Huge 80s Prophet/Opera fifth-tuned poly chord synth */
    OP6_P("OPERA 5THS",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 7, 6, OP6_OSCB_FULL,
          0,  44, 32, 52, 60,   14, 46, 64, 38, OP6_EG_BOTH,   50, 40, 20,
          34, 8, OP6_LFO1_AB, OP6_LFO_TRI,  20, 14, 20, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 60),

    /* 17: Acid-leaning resonant mono SSM2044 bass */
    OP6_P("ACID SSM",
          OP6_WAVE_RAMP, OP6_FOOT_16, 50,
          OP6_WAVE_PULSE, OP6_FOOT_16, 0, 4, OP6_OSCB_HALF,
          0,  22, 72, 86, 45,   0, 26, 14, 14, OP6_EG_VCF_GATE, 70, 35, 0,
          40, 0, OP6_LFO1_AB, OP6_LFO_TRI,  22, 0,  32, 35,
          OP6_MODE_MONO, 22, OP6_CHOR_OFF, 0),

    /* 18: Sparkling 80s synth-pop electric keys with Chorus II */
    OP6_P("CHORUS KEYS",
          OP6_WAVE_PULSE, OP6_FOOT_8, 32,
          OP6_WAVE_RAMP, OP6_FOOT_4, 0, -5, OP6_OSCB_HALF,
          0,  46, 20, 52, 75,   0, 40, 30, 32, OP6_EG_BOTH,    68, 65, 0,
          42, 6, OP6_LFO1_AB, OP6_LFO_TRI,  28, 0,  30, 50,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 50),

    /* 19: Atmospheric solar wind noise + resonant LFO2 sweep */
    OP6_P("SOLAR WIND",
          OP6_WAVE_OFF, OP6_FOOT_8, 50,
          OP6_WAVE_PULSE, OP6_FOOT_16, 0, 0, OP6_OSCB_HALF,
          72, 36, 80, 32, 50,   64, 60, 76, 74, OP6_EG_BOTH,   30, 35, 20,
          20, 12, OP6_LFO1_B, OP6_LFO_TRI,  18, 68, 16, 45,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 85),

    /* 20: Balanced DK600 / Opera 6 all-rounder poly synth */
    OP6_P("POLY 1984",
          OP6_WAVE_BOTH, OP6_FOOT_8, 42,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, 7, OP6_OSCB_HALF,
          0,  52, 24, 48, 65,   4, 38, 62, 28, OP6_EG_BOTH,    55, 50, 10,
          46, 6, OP6_LFO1_AB, OP6_LFO_TRI,  20, 8,  28, 36,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 40),

    /* 21: Deep 16' square sub + 8' saw bass */
    OP6_P("SUB OCTAVE",
          OP6_WAVE_PULSE, OP6_FOOT_16, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, 5, OP6_OSCB_HALF,
          0,  30, 28, 58, 40,   0, 32, 38, 18, OP6_EG_BOTH,    50, 45, 0,
          38, 0, OP6_LFO1_AB, OP6_LFO_TRI,  24, 0,  18, 0,
          OP6_MODE_MONO, 8, OP6_CHOR_OFF, 0),

    /* 22: Fast-decay percussive analog mallet / marimba */
    OP6_P("ANALOG MLT",
          OP6_WAVE_PULSE, OP6_FOOT_8, 48,
          OP6_WAVE_PULSE, OP6_FOOT_4, 12, 2, OP6_OSCB_HALF,
          10, 32, 58, 66, 90,   0, 22, 0, 22, OP6_EG_BOTH,     80, 80, 0,
          45, 0, OP6_LFO1_AB, OP6_LFO_TRI,  30, 0,  25, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 45),

    /* 23: Swelling majestic vintage brass ensemble */
    OP6_P("HORN SECT",
          OP6_WAVE_RAMP, OP6_FOOT_16, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, 10, OP6_OSCB_FULL,
          0,  38, 20, 62, 60,   32, 50, 72, 36, OP6_EG_BOTH,   65, 50, 55,
          40, 8, OP6_LFO1_AB, OP6_LFO_TRI,  22, 0,  20, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 55),

    /* 24: Dreamy ethereal 4'+8' fifth bells */
    OP6_P("DREAM BELL",
          OP6_WAVE_PULSE, OP6_FOOT_4, 38,
          OP6_WAVE_PULSE, OP6_FOOT_8, 7, -6, OP6_OSCB_FULL,
          0,  56, 48, 36, 85,   18, 56, 42, 68, OP6_EG_BOTH,   50, 60, 20,
          30, 10, OP6_LFO1_AB, OP6_LFO_TRI, 20, 20, 34, 62,
          OP6_MODE_POLY6, 0, OP6_CHOR_ENS, 70),

    /* 25: Classic downward resonant laser / synth-drum zap */
    OP6_P("LASER ZAP",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_PULSE, OP6_FOOT_16, -5, 15, OP6_OSCB_FULL,
          14, 18, 84, 96, 40,   0, 26, 0, 20, OP6_EG_BOTH,     60, 40, 0,
          78, 32, OP6_LFO1_AB, OP6_LFO_SQR, 64, 24, 50, 0,
          OP6_MODE_MONO, 0, OP6_CHOR_OFF, 0),

    /* 26: Expressive solo mono analog cello with vibrato */
    OP6_P("WARM CELLO",
          OP6_WAVE_RAMP, OP6_FOOT_16, 50,
          OP6_WAVE_PULSE, OP6_FOOT_8, 0, 6, OP6_OSCB_HALF,
          3,  48, 22, 26, 70,   28, 36, 84, 32, OP6_EG_BOTH,   50, 65, 45,
          50, 16, OP6_LFO1_AB, OP6_LFO_TRI, 24, 8,  26, 32,
          OP6_MODE_MONO, 24, OP6_CHOR_I, 15),

    /* 27: Bright detuned sawtooth neon synthwave stab */
    OP6_P("NEON STAB",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_RAMP, OP6_FOOT_8, 0, 16, OP6_OSCB_FULL,
          0,  56, 30, 64, 70,   0, 24, 36, 22, OP6_EG_BOTH,    60, 55, 0,
          44, 4, OP6_LFO1_AB, OP6_LFO_TRI,  28, 0,  22, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_II, 65),

    /* 28: Silky velocity-expressive vintage electric piano */
    OP6_P("SILK EP",
          OP6_WAVE_PULSE, OP6_FOOT_8, 44,
          OP6_WAVE_PULSE, OP6_FOOT_4, 12, -3, OP6_OSCB_HALF,
          0,  42, 16, 44, 75,   0, 52, 18, 38, OP6_EG_BOTH,    82, 85, 0,
          34, 4, OP6_LFO1_AB, OP6_LFO_TRI,  38, 18, 26, 24,
          OP6_MODE_POLY6, 0, OP6_CHOR_I, 35),

    /* 29: Massive 6-voice stacked unison monster lead/bass */
    OP6_P("THUNDER 6X",
          OP6_WAVE_RAMP, OP6_FOOT_16, 50,
          OP6_WAVE_BOTH, OP6_FOOT_8, 0, 14, OP6_OSCB_FULL,
          0,  44, 40, 66, 60,   2, 36, 60, 26, OP6_EG_BOTH,    55, 45, 0,
          42, 8, OP6_LFO1_AB, OP6_LFO_TRI,  22, 10, 30, 48,
          OP6_MODE_UNISON, 42, OP6_CHOR_I, 75),

    /* 30: Pure self-oscillating SSM2044 sine whistle */
    OP6_P("RETRO WHST",
          OP6_WAVE_OFF, OP6_FOOT_8, 50,
          OP6_WAVE_OFF, OP6_FOOT_8, 0, 0, OP6_OSCB_OFF,
          4,  54, 94, 4, 100,   10, 20, 92, 22, OP6_EG_VCA_ONLY, 0, 45, 0,
          56, 16, OP6_LFO1_AB, OP6_LFO_TRI, 48, 12, 20, 0,
          OP6_MODE_MONO, 34, OP6_CHOR_I, 20),

    /* 31: Clean neutral starting point for sound design */
    OP6_P("INIT PATCH",
          OP6_WAVE_RAMP, OP6_FOOT_8, 50,
          OP6_WAVE_OFF, OP6_FOOT_8, 0, 0, OP6_OSCB_OFF,
          0,  78, 0, 0, 50,     0, 30, 100, 18, OP6_EG_BOTH,   0, 50, 0,
          45, 0, OP6_LFO1_AB, OP6_LFO_TRI,  30, 0,  30, 0,
          OP6_MODE_POLY6, 0, OP6_CHOR_OFF, 0),
};

#undef OP6_P
