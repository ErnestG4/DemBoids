// SPDX-License-Identifier: AGPL-3.0-or-later
// The tape echo follows the design of PocketDynamo's TapeEcho (Combust), restated in integers for a CPU without floats. One mono loop of
// "tape", running at a third of the output rate. The head glides to a new time, a slow wow moves it, and the feedback path darkens, thins and
// saturates, so repeats wear down. The reverb is a four-line feedback delay network with a Hadamard mix, at half the output rate, with one
// diffuser in front, as prototyped in tools/fxsketch.py. Its left and right are different mixes of the lines.
#include "dem_fx.h"

#ifndef DEM_DATA
#define DEM_DATA
#endif
#ifndef DEM_BUFFER
#define DEM_BUFFER
#endif

// Rounds to nearest. Plain shifts always round down, and in a feedback loop that leaves a small signal going round for ever instead of silence.
#define MUL15(a, b) (((a) * (b) + 16384) >> 15)

/* ---- the tape */
#define TAPE_LEN 22050u                 // 1.5 s at 14.7 kHz
#define DECIM 3u
#define GLIDE_SHIFT 10                  // about 70 ms
#define WOW_INC 160691u                 // 0.55 Hz, per tape step
#define WOW_DEPTH_Q8 1098               // about 0.1 % in pitch
#define LP_Q15 24576                    // about 3 kHz at the tape's rate
#define HP_Q15 1638                     // about 120 Hz
static int16_t tape[TAPE_LEN] DEM_BUFFER;
static struct {
    uint32_t write, sub, wow;
    int32_t time_q8, target_q8, feedback_amount, mix;
    int32_t acc, lp, hp, last, prev, feed;
    uint32_t quiet;
} e;

// A sine from a parabola: close enough for a wow nobody hears as a waveform.
DEM_HOT static inline int32_t wow_sine(uint32_t phase)
{
    int32_t x = (int32_t)phase >> 16, ax = x < 0 ? -x : x;
    return (x * (32768 - ax)) >> 13;
}

DEM_HOT static inline int32_t clamp16(int32_t x)
{
    return x > 32767 ? 32767 : x < -32768 ? -32768 : x;
}

DEM_HOT static void tape_step(void)
{
    int32_t delay, read, a, b, wet, f;
    uint32_t i;
    e.time_q8 += (e.target_q8 - e.time_q8) >> GLIDE_SHIFT;
    e.wow += WOW_INC;
    delay = e.time_q8 + ((WOW_DEPTH_Q8 * (32768 + wow_sine(e.wow))) >> 15);
    read = (int32_t)(e.write << 8) - delay;
    if (read < 0) read += (int32_t)(TAPE_LEN << 8);
    i = (uint32_t)read >> 8;
    a = tape[i];
    b = tape[i + 1u < TAPE_LEN ? i + 1u : 0u];
    wet = a + (((b - a) * (read & 255)) >> 8);
    e.lp += MUL15(wet - e.lp, LP_Q15);
    e.hp += MUL15(e.lp - e.hp, HP_Q15);
    f = MUL15(e.lp - e.hp, e.feedback_amount);
    f = f > 46340 ? 46340 : f < -46340 ? -46340 : f;     // the square below stays inside 32 bits
    f -= MUL15(MUL15(MUL15(f, f), f), 4855);      // saturates: f - 4/27 f^3
    e.feed = f;
    e.prev = e.last;
    e.last = wet;
}

/* ---- the reverb: at half rate, so 22.05 kHz */
#define R_LINES 4u
#define DIFF_LEN 193u
#define DAMP_Q15 6554                   // keeps 80 % of each pass's new sound, so the tail darkens
static const uint16_t R_LEN[R_LINES] DEM_DATA = {1409, 1777, 2137, 2609};
static int16_t r_line0[1409] DEM_BUFFER, r_line1[1777] DEM_BUFFER, r_line2[2137] DEM_BUFFER, r_line3[2609] DEM_BUFFER, r_diff[DIFF_LEN] DEM_BUFFER;
static const uint16_t R_GAIN[DEM_DECAYS][R_LINES] DEM_DATA = {
    {18872,16339,14191,11796},
    {22682,20605,18756,16582},
    {25641,24050,22590,20808},
    {27651,26451,25329,23928},
    {29343,28510,27717,26711},
    {30443,29864,29307,28594},
    {31199,30802,30418,29922},
    {31750,31490,31237,30909}
};
static struct {
    uint32_t pos[R_LINES], diff_pos, half, decay;
    int32_t damp[R_LINES], mix, acc, left, right, prev_left, prev_right;
    uint32_t quiet;
} r;

DEM_HOT static void reverb_step(int32_t in)
{
    static int16_t *const LINE[R_LINES] DEM_DATA = {r_line0, r_line1, r_line2, r_line3};
    int32_t y[R_LINES], m[R_LINES], d;
    uint32_t k;
    /* a Schroeder allpass smears the input first, so that its first echoes aren't heard as echoes */
    d = r_diff[r.diff_pos];
    {
        int32_t out = d - MUL15(in, 19661);                    // gain 0.6
        r_diff[r.diff_pos] = (int16_t)clamp16(in + MUL15(out, 19661));
        if (++r.diff_pos == DIFF_LEN) r.diff_pos = 0;
        in = out;
    }
    for (k = 0; k < R_LINES; k++) {
        int32_t v = LINE[k][r.pos[k]];
        r.damp[k] += MUL15(v - r.damp[k], 32768 - DAMP_Q15);
        y[k] = MUL15(r.damp[k], (int32_t)R_GAIN[r.decay][k]);
    }
    /* the Hadamard mix: 0.5 of each, so it loses no energy, and each line feeds all the others */
    m[0] = (y[0] + y[1] + y[2] + y[3] + 1) >> 1;
    m[1] = (y[0] - y[1] + y[2] - y[3] + 1) >> 1;
    m[2] = (y[0] + y[1] - y[2] - y[3] + 1) >> 1;
    m[3] = (y[0] - y[1] - y[2] + y[3] + 1) >> 1;
    for (k = 0; k < R_LINES; k++) {
        LINE[k][r.pos[k]] = (int16_t)clamp16(m[k] + (in >> 1));
        if (++r.pos[k] == R_LEN[k]) r.pos[k] = 0;
    }
    r.prev_left = r.left;
    r.prev_right = r.right;
    r.left = (y[0] + y[2] + 1) >> 1;
    r.right = (y[1] + y[3] + 1) >> 1;
}

/* ---- together */
static void clear16(int16_t *p, uint32_t n)
{
    while (n--) *p++ = 0;
}

void dem_fx_clear(void)
{
    clear16(tape, TAPE_LEN);
    clear16(r_line0, 1409); clear16(r_line1, 1777); clear16(r_line2, 2137); clear16(r_line3, 2609); clear16(r_diff, DIFF_LEN);
}

void dem_fx_echo(uint32_t frames, int32_t feedback, int32_t mix)
{
    uint32_t steps = frames / DECIM;
    if (steps < 64u) steps = 64u;
    if (steps > TAPE_LEN - 64u) steps = TAPE_LEN - 64u;
    e.target_q8 = (int32_t)(steps << 8);
    if (!e.time_q8) e.time_q8 = e.target_q8;                       // the first time: no glide from nothing
    e.feedback_amount = feedback;
    e.mix = mix;
}

void dem_fx_reverb(uint32_t decay, int32_t mix)
{
    r.decay = decay < DEM_DECAYS ? decay : DEM_DECAYS - 1u;
    r.mix = mix;
}

DEM_HOT void dem_fx_process(const int32_t *send, int32_t *out, uint32_t n)
{
    uint32_t i;
    int32_t echo_mix = e.mix, reverb_mix = r.mix;
    for (i = 0; i < n; i++) {
        int32_t x = send[i], wet, wl, wr;
        x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
        if (e.sub == 0) tape_step();
        e.acc += x;
        wet = e.prev + (((e.last - e.prev) * (int32_t)e.sub) / (int32_t)DECIM);
        if (++e.sub == DECIM) {
            e.sub = 0;
            tape[e.write] = (int16_t)clamp16(e.acc / (int32_t)DECIM + e.feed);
            if (++e.write == TAPE_LEN) e.write = 0;
            e.acc = 0;
        }
        wet = MUL15(wet, echo_mix);
        r.acc += x;
        if (r.half == 0) reverb_step(r.acc >> 1);
        if (r.half == 0) r.acc = 0;
        wl = r.half ? r.left : (r.prev_left + r.left) >> 1;
        wr = r.half ? r.right : (r.prev_right + r.right) >> 1;
        r.half ^= 1u;
        out[2u * i] += wet + MUL15(wl, reverb_mix);
        out[2u * i + 1u] += wet + MUL15(wr, reverb_mix);
    }
}
