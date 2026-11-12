// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dem_voice.h"

#ifndef DEM_DATA
#define DEM_DATA
#endif

static const int16_t STEP[89] DEM_DATA = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t INDEX[8] DEM_DATA = {-1, -1, -1, -1, 2, 4, 6, 8};

// A raised cosine, Q15, 0 at the ends and full at the middle: 65 points, read with no interpolation.
static const int16_t WINDOW[65] DEM_DATA = {0, 79, 315, 705, 1247, 1935, 2761, 3719, 4799, 5990, 7281, 8660, 10114, 11628, 13187, 14778, 16384, 17989, 19580, 21139, 22653, 24107, 25486, 26777, 27968,
    29048, 30006, 30832, 31520, 32062, 32452, 32688, 32767, 32688, 32452, 32062, 31520, 30832, 30006, 29048, 27968, 26777, 25486, 24107, 22653, 21139, 19580, 17989, 16384, 14778, 13187, 11628,
    10114, 8660, 7281, 5990, 4799, 3719, 2761, 1935, 1247, 705, 315, 79, 0};

DEM_HOT static void decode_to(dem_stream *s, uint32_t upto)
{
    const dem_event *e = s->event;
    if (upto > e->samples)
        upto = e->samples;
    uint32_t i = s->decoded;
    int32_t predicted = s->predicted, index = s->index;
    while (i < upto) {
        uint32_t code = (e->adpcm[i >> 1] >> ((i & 1) * 4)) & 15;
        int32_t step = STEP[index];
        int32_t change = step >> 3;
        if (code & 4) change += step;
        if (code & 2) change += step >> 1;
        if (code & 1) change += step >> 2;
        predicted += (code & 8) ? -change : change;
        if (predicted > 32767) predicted = 32767;
        else if (predicted < -32768) predicted = -32768;
        index += INDEX[code & 7];
        if (index < 0) index = 0;
        else if (index > 88) index = 88;
        s->pcm[i++] = (int16_t)predicted;
    }
    s->decoded = i;
    s->predicted = predicted;
    s->index = index;
}

void dem_stream_start(dem_stream *s, const dem_event *event, int16_t *pcm)
{
    s->event = event;
    s->pcm = pcm;
    s->decoded = 0;
    s->predicted = 0;
    s->index = 0;
}

static void clear(dem_voice *v, dem_stream *s, int32_t level, uint32_t output_rate)
{
    const dem_event *e = s->event;
    v->stream = s;
    v->event = e;
    v->pcm = s->pcm;
    v->held = 1;
    v->active = 1;
    v->level = level;
    v->to_stored = ((uint32_t)e->rate << 16) / output_rate;
    v->from_stored = (output_rate << 8) / e->rate;
    v->position = 0;
    v->direction = 1;
    v->clock = 0;
    v->mark = 0;
    v->mark_at = e->marks ? e->mark_gaps[0] & 0x7FFF : 0;
    v->fade = 0;
    v->grain[0].on = v->grain[1].on = 0;
    v->next_grain = 0;
}

void dem_start(dem_voice *v, dem_stream *s, uint32_t pitch, int32_t level, uint32_t output_rate, uint8_t mode)
{
    clear(v, s, level, output_rate);
    v->mode = (mode == DEM_CYCLES && !s->event->marks) ? DEM_SPEED : mode;
    v->pitch = pitch;
    v->inverse_pitch = 0xFFFFFFFFu / pitch;
}

void dem_start_slice(dem_voice *v, dem_stream *s, uint32_t start, uint32_t frames, int reverse, int32_t level, uint32_t output_rate)
{
    clear(v, s, level, output_rate);
    v->mode = DEM_SLICE;
    v->pitch = 65536u;
    v->inverse_pitch = 65536u;
    v->held = 0;
    v->position = start << 16;
    v->direction = reverse ? -1 : 1;
    v->clock = frames;
}

void dem_release(dem_voice *v)
{
    v->held = 0;
    v->direction = 1;
}

DEM_HOT static void start_grain(dem_voice *v, uint32_t centre, uint32_t half, uint32_t read_step)
{
    dem_grain *g = &v->grain[v->next_grain];
    v->next_grain ^= 1;
    uint32_t back = half * read_step;     // half output frames, in Q16 stored samples
    g->read = centre > back ? centre - back : 0;
    g->read_step = read_step;
    g->window = 0;
    g->window_step = (64u << 16) / (2 * half);
    g->on = 1;
    decode_to(v->stream, ((g->read + 2 * back) >> 16) + 4);
}

DEM_HOT static inline int32_t grain_sample(const int16_t *pcm, dem_grain *g, uint32_t last)
{
    uint32_t i = g->read >> 16;
    int32_t y = pcm[i < last ? i : last];
    int32_t w = WINDOW[g->window >> 16];
    g->read += g->read_step;
    g->window += g->window_step;
    if (g->window >> 16 >= 64)
        g->on = 0;
    return (y * w) >> 15;
}

// Hold in the loud part, turning round at each end; otherwise run on to the end.
DEM_HOT static int advance(dem_voice *v, uint32_t moved)
{
    const dem_event *e = v->event;
    if (v->held && e->loop_b > e->loop_a) {
        if (v->direction > 0) {
            v->position += moved;
            if (v->position >= e->loop_b << 16) v->direction = -1;
        } else {
            v->position = v->position > moved ? v->position - moved : 0;
            if (v->position <= e->loop_a << 16) v->direction = 1;
        }
        return 1;
    }
    v->position += moved;
    return v->position < e->samples << 16;
}

DEM_HOT static int render_speed(dem_voice *v, int32_t *out, int frames)
{
    dem_stream *s = v->stream;
    const dem_event *e = v->event;
    uint32_t step = (uint32_t)(((uint64_t)v->to_stored * v->pitch) >> 16);
    for (int n = 0; n < frames; n++) {
        uint32_t i = v->position >> 16;
        if (i >= s->decoded) decode_to(s, i + 64);
        if (i >= e->samples) return 0;
        out[n] += ((int32_t)s->pcm[i] * v->level) >> 15;
        v->position += step;
        if (v->held && e->loop_b > e->loop_a && v->position >= e->loop_b << 16)
            v->position -= (e->loop_b - e->loop_a) << 16;
    }
    return 1;
}

#define STRETCH_HALF 960u     // 20 ms at 48 kHz

DEM_HOT static int render_stretched(dem_voice *v, int32_t *out, int frames)
{
    const dem_event *e = v->event;
    uint32_t last = e->samples - 1;
    const int16_t *pcm = v->pcm;
    uint32_t read_step = (uint32_t)(((uint64_t)v->to_stored * v->pitch) >> 16);
    for (int n = 0; n < frames; n++) {
        if (!v->active && !v->grain[0].on && !v->grain[1].on) return 0;
        if (v->active) {
            if (v->clock == 0) {
                start_grain(v, v->position, STRETCH_HALF, read_step);
                v->clock = STRETCH_HALF;
                if (!advance(v, STRETCH_HALF * v->to_stored)) v->active = 0;
            }
            v->clock--;
        }
        int32_t sum = 0;
        if (v->grain[0].on) sum += grain_sample(pcm, &v->grain[0], last);
        if (v->grain[1].on) sum += grain_sample(pcm, &v->grain[1], last);
        out[n] += (sum * v->level) >> 15;
    }
    return 1;
}

// clock is in 256ths of a frame here: at high notes, whole frames would put the note up to 35 cents out.
DEM_HOT static int render_cycles(dem_voice *v, int32_t *out, int frames)
{
    const dem_event *e = v->event;
    uint32_t last = e->samples - 1;
    const int16_t *pcm = v->pcm;
    for (int n = 0; n < frames; n++) {
        if (!v->active && !v->grain[0].on && !v->grain[1].on) return 0;
        if (v->active) {
            if (v->clock < 256) {
                uint32_t next = v->mark + 1 < e->marks ? v->mark + 1 : v->mark;
                uint32_t gap = e->mark_gaps[next] & 0x7FFF;                     // to the next mark, Q3 stored samples
                if (gap < 16) gap = 16;
                uint32_t pitch = (e->mark_gaps[v->mark] & 0x8000) ? v->pitch : 65536u;
                uint32_t gap_q8 = (gap * v->from_stored) >> 3;                  // output frames, Q8
                uint32_t spacing = pitch == 65536u ? gap_q8 : (uint32_t)(((uint64_t)gap_q8 * v->inverse_pitch) >> 16);
                uint32_t half = (pitch > 65536u ? spacing : gap_q8) >> 8;
                if (half < 2) half = 2;
                if (spacing < 256) spacing = 256;
                start_grain(v, v->mark_at << 13, half, v->to_stored);
                v->clock += spacing;
                // the same stretch of sound passes in real time, however many grains it takes
                v->position += (spacing >> 8) * v->to_stored + (((spacing & 255) * v->to_stored) >> 8);
                if (v->held && v->mark >= e->mark_loop_a && v->mark <= e->mark_loop_b) {
                    if (v->mark >= e->mark_loop_b) v->direction = -1;
                    else if (v->mark <= e->mark_loop_a) v->direction = 1;
                    if (v->direction > 0) { v->mark++; v->mark_at += e->mark_gaps[v->mark] & 0x7FFF; }
                    else { v->mark_at -= e->mark_gaps[v->mark] & 0x7FFF; v->mark--; }
                    v->position = v->mark_at << 13;
                } else {
                    while (v->mark + 1 < e->marks && v->mark_at << 13 < v->position) {
                        v->mark++;
                        v->mark_at += e->mark_gaps[v->mark] & 0x7FFF;
                    }
                    if (v->mark + 1 >= e->marks) v->active = 0;
                }
            }
            v->clock -= 256;
        }
        int32_t sum = 0;
        if (v->grain[0].on) sum += grain_sample(pcm, &v->grain[0], last);
        if (v->grain[1].on) sum += grain_sample(pcm, &v->grain[1], last);
        out[n] += (sum * v->level) >> 15;
    }
    return 1;
}

#define FADE_STEP 256      // about 3 ms from silence to full at 44.1 kHz

// A cut, read at its own speed: it fades in, and fades out as its frames run out, so that it doesn't click.
DEM_HOT static int render_slice(dem_voice *v, int32_t *out, int frames)
{
    dem_stream *s = v->stream;
    const dem_event *e = v->event;
    for (int n = 0; n < frames; n++) {
        uint32_t i = v->position >> 16;
        if (v->clock == 0 && v->fade == 0) return 0;
        if (v->clock) {
            v->clock--;
            if (v->fade < 32767 - FADE_STEP) v->fade += FADE_STEP; else v->fade = 32767;
        } else {
            v->fade = v->fade > FADE_STEP ? v->fade - FADE_STEP : 0;
        }
        if (i < e->samples) {                   // (reading backwards past the start wraps to a large value: silence)
            if (i >= s->decoded) decode_to(s, i + 64);
            out[n] += (((int32_t)s->pcm[i] * v->fade) >> 15) * v->level >> 15;
        }
        v->position += v->direction > 0 ? v->to_stored : (uint32_t)-(int32_t)v->to_stored;
    }
    return 1;
}

DEM_HOT int dem_render(dem_voice *v, int32_t *out, int frames)
{
    if (v->mode == DEM_STRETCHED) return render_stretched(v, out, frames);
    if (v->mode == DEM_CYCLES) return render_cycles(v, out, frames);
    if (v->mode == DEM_SLICE) return render_slice(v, out, frames);
    return render_speed(v, out, frames);
}
