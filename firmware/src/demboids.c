/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* DemBoids: birds as a synth. Real calls, crushed to 4-bit ADPCM, played from the keys and sequenced into a beat.
 * Built on Dinghy's platform (platform.c and below: GPL-3.0-only, with the notices they carry). The scat machine that grew here is
 * its own firmware now, PhonemeTaylor.
 *
 *   keys       play the bird chosen, up to 12 voices with the beat. A held key sustains; let go, the call finishes
 *   PRESETS    the recording
 *   KNOB 1     the call within it
 *   KNOB 2     how it plays: AUTO (what suits it), STRETCH (keeps its length), SPEED (costs least)
 *   KNOB 3     tuning, in semitones
 *   KNOB 4     the beat's tempo
 *   PLAY       the beat, on and off
 *   HOME       the call as recorded
 *   FX         the knobs become: KNOB 1 echo time (in sixteenths of the beat), 2 echo feedback, 3 echo level, 4 reverb level; ALGORITHM reverb decay.
 *   OCT- OCT+  the octave
 *   MASTER     the volume (platform.c)
 *   MIDI in    notes play the bird; START and STOP run the beat
 *
 * The audio interrupt owns all the voices: the main loop only posts it requests. Everything is kept in flash when
 * silent (a flash erase stalls the sound). The screen shows the load on the audio deadline. */
#define APP_NAME "DEMBOIDS"
#define STORE_MAGIC 0x44424F49u                 /* "DBOI" */
static void app_idle(void);
#define LCD_IDLE app_idle
#include "platform.c"
#include "../voice/dem_voice.h"
#include "../voice/dem_fx.h"
#include "demboids_kit.h"

#define NV 12u                                  /* voices */
#define CACHE_BYTES (224u * 1024u)              /* decoded calls, shared by the voices playing them */
#define DEADLINE_TICKS (HALF_FRAMES * 544u)     /* one half buffer, at 24 MHz */
#define OUTPUT_RATE 44100u
enum { MODE_AUTO, MODE_STRETCH, MODE_SPEED, MODE_N };

/* dem_render is in RAM, out of a direct branch's reach from flash */
static int (*volatile render_fn)(dem_voice *, int32_t *, int) = dem_render;
static void (*volatile fx_fn)(const int32_t *, int32_t *, uint32_t) = dem_fx_process;

/* ---- the audio interrupt's own: no flash writes, no screen */
static dem_voice voice[NV];
static struct { uint8_t on, note, keyed, send; uint16_t event; uint32_t age; uint32_t delay; } vs[NV];   /* send: Q8, how much goes to the effects */
static dem_stream stream[KIT_N];
static uint8_t cached[KIT_N];
static uint8_t cache[CACHE_BYTES] __attribute__((section(".pool"), aligned(4)));
static uint32_t cache_head, ages;
static int32_t mono[HALF_FRAMES], send_bus[HALF_FRAMES], one[HALF_FRAMES];

static dem_stream *stream_for(uint32_t e)
{
    uint32_t bytes = KIT_EVENTS[e].samples * 2u, k, v;
    if (cached[e]) return &stream[e];
    if (cache_head + bytes > CACHE_BYTES) cache_head = 0;
    for (k = 0; k < KIT_N; k++) {               /* whatever overlaps goes; a voice still playing it stops */
        uint32_t at, end;
        if (!cached[k]) continue;
        at = (uint32_t)((uint8_t *)stream[k].pcm - cache);
        end = at + KIT_EVENTS[k].samples * 2u;
        if (at < cache_head + bytes && cache_head < end) {
            cached[k] = 0;
            for (v = 0; v < NV; v++)
                if (vs[v].on && vs[v].event == k) vs[v].on = 0;
        }
    }
    dem_stream_start(&stream[e], &KIT_EVENTS[e], (int16_t *)(cache + cache_head));
    cache_head += bytes;
    cached[e] = 1;
    return &stream[e];
}

static uint32_t voice_pick(void)                /* a free one, else the oldest */
{
    uint32_t v, pick = 0, best = 0;
    for (v = 0; v < NV; v++) {
        uint32_t age;
        if (!vs[v].on) return v;
        age = ages - vs[v].age;
        if (age >= best) { best = age; pick = v; }
    }
    return pick;
}

/* 2^(n/12) and 2^(n/192), Q16: a pitch is a semitone and a sixteenth of one, shifted by octaves */
static const uint32_t SEMI[12] = {65536, 69433, 73562, 77936, 82570, 87480, 92682, 98193, 104032, 110218, 116772, 123715};
static const uint32_t FINE[16] = {65536, 65773, 66011, 66250, 66489, 66730, 66971, 67213, 67456, 67700, 67945, 68191, 68438, 68685, 68933, 69183};
static uint32_t ratio_q16(int32_t d16)
{
    int32_t oct = 0;
    uint32_t r;
    if (d16 > 48 * 16) d16 = 48 * 16;
    if (d16 < -48 * 16) d16 = -48 * 16;
    while (d16 < 0) { d16 += 192; oct--; }
    while (d16 >= 192) { d16 -= 192; oct++; }
    r = (uint32_t)(((uint64_t)SEMI[d16 / 16] * FINE[d16 % 16]) >> 16);
    return oct >= 0 ? r << oct : r >> -oct;
}

static void note_on(uint32_t e, uint32_t note, uint32_t pitch, int32_t level, uint32_t mode, uint32_t keyed, uint32_t delay, uint32_t send)
{
    uint32_t v;
    dem_stream *s = stream_for(e);
    v = voice_pick();
    dem_start(&voice[v], s, pitch, level, OUTPUT_RATE, (uint8_t)mode);
    vs[v].on = 1; vs[v].note = (uint8_t)note; vs[v].keyed = (uint8_t)keyed; vs[v].event = (uint16_t)e; vs[v].age = ++ages; vs[v].delay = delay; vs[v].send = (uint8_t)send;
}

/* ---- requests from the main loop, one way, first in first out */
enum { REQ_ON, REQ_OFF, REQ_RECORDED };
static struct { uint8_t type, note, vel; uint8_t mode; uint16_t event; int16_t d16; } req[32];
static volatile uint32_t req_in, req_out;
static void request(uint32_t type, uint32_t note, uint32_t vel, uint32_t event, int32_t d16, uint32_t mode)
{
    uint32_t at = req_in;
    if (at - req_out >= 32u) return;            /* (full: the note is dropped, the sound goes on) */
    req[at & 31u].type = (uint8_t)type; req[at & 31u].note = (uint8_t)note; req[at & 31u].vel = (uint8_t)vel; req[at & 31u].mode = (uint8_t)mode;
    req[at & 31u].event = (uint16_t)event; req[at & 31u].d16 = (int16_t)d16;
    req_in = at + 1u;
}

/* ---- the beat: a 32nd grid, in output frames with a Q8 fraction, so that any tempo stays exact */
static volatile uint32_t beat_on, beat_bpm = 120u;
static uint32_t beat_running, beat_at, beat_tick, beat_frac;
static void beat_hit(uint32_t k, uint32_t delay, uint32_t tick_q8)
{
    uint32_t e = KIT_BEAT[k].event;
    int32_t level = (int32_t)KIT_BEAT[k].level * 110;   /* full level is near full scale: what would clip is rounded off below */
    if (KIT_BEAT[k].mode == DEM_SLICE) {
        dem_stream *s = stream_for(e);
        uint32_t v = voice_pick();
        uint32_t frames = (uint32_t)(((uint64_t)tick_q8 * 2u * KIT_BEAT[k].length) >> 16);   /* length: Q8 sixteenths */
        dem_start_slice(&voice[v], s, KIT_BEAT[k].start, frames, KIT_BEAT[k].reverse, level, OUTPUT_RATE);
        vs[v].on = 1; vs[v].note = 255; vs[v].keyed = 0; vs[v].event = (uint16_t)e; vs[v].age = ++ages; vs[v].delay = delay; vs[v].send = KIT_BEAT[k].send;
    } else {
        note_on(e, 255, ratio_q16((int32_t)KIT_BEAT[k].semis * 16), level, KIT_BEAT[k].mode, 0, delay, KIT_BEAT[k].send);
        {
            uint32_t v, newest = 0;
            for (v = 0; v < NV; v++)
                if (vs[v].on && vs[v].age == ages) newest = v;
            dem_release(&voice[newest]);        /* the sequencer's notes play out */
        }
    }
}
static void beat_run(uint32_t n)
{
    uint32_t tick_q8, left = n, done = 0;
    if (!beat_on) { beat_running = 0; return; }
    tick_q8 = (OUTPUT_RATE * 60u * 32u) / beat_bpm;   /* frames a 32nd, Q8: 256 * 44100 * 60 / (bpm * 8) */
    if (!beat_running) { beat_running = 1; beat_tick = 0; beat_at = 0; beat_frac = 0; }
    while (left) {
        uint32_t until = beat_frac >> 8;
        if (until >= left) { beat_frac -= left << 8; break; }
        left -= until; done += until; beat_frac -= until << 8;
        while (beat_at < KIT_BEAT_N && KIT_BEAT[beat_at].tick == beat_tick)
            beat_hit(beat_at++, done, tick_q8);
        beat_tick++;
        if (beat_tick >= KIT_BARS * 32u) { beat_tick = 0; beat_at = 0; }
        beat_frac += tick_q8;
    }
}

static volatile uint32_t load_now, load_peak, load_most;   /* load_most: the worst since power-on, for the tests */
static void app_audio(int32_t *out, uint32_t n)
{
    uint32_t t0 = fm1_ticks(), v, i;
    while (req_out != req_in) {
        uint32_t at = req_out & 31u;
        if (req[at].type == REQ_OFF) {
            for (v = 0; v < NV; v++)
                if (vs[v].on && vs[v].keyed && vs[v].note == req[at].note) { dem_release(&voice[v]); vs[v].keyed = 0; }
        } else {
            note_on(req[at].event, req[at].note, ratio_q16(req[at].d16), (int32_t)req[at].vel * 150, req[at].mode, 1, 0, 128u);
            if (req[at].type == REQ_RECORDED) {
                for (v = 0; v < NV; v++)
                    if (vs[v].on && vs[v].age == ages) { dem_release(&voice[v]); vs[v].keyed = 0; }
            }
        }
        req_out++;
    }
    beat_run(n);
    for (i = 0; i < n; i++) { mono[i] = 0; send_bus[i] = 0; }
    for (v = 0; v < NV; v++) {
        uint32_t skip, send;
        if (!vs[v].on) continue;
        skip = vs[v].delay < n ? vs[v].delay : n;
        vs[v].delay = 0;
        send = vs[v].send;
        if (!send) {                            /* (dry: no second pass) */
            if (!render_fn(&voice[v], mono + skip, (int)(n - skip))) vs[v].on = 0;
            continue;
        }
        for (i = 0; i < n; i++) one[i] = 0;
        if (!render_fn(&voice[v], one + skip, (int)(n - skip))) vs[v].on = 0;
        for (i = skip; i < n; i++) {
            mono[i] += one[i];
            send_bus[i] += (one[i] * (int32_t)send) >> 8;
        }
    }
    for (i = 0; i < n; i++) {                   /* gently round off what would clip */
        int32_t x = mono[i];
        if (x > 20000) x = 20000 + ((x - 20000) >> 1);
        else if (x < -20000) x = -20000 + ((x + 20000) >> 1);
        out[2u * i] = x;
        out[2u * i + 1u] = x;
    }
    fx_fn(send_bus, out, n);
    {
        uint32_t d = fm1_ticks() - t0;
        load_now = d;
        if (d > load_peak) load_peak = d;
        if (d > load_most) load_most = d;
    }
}

/* ---- what survives a power-off */
#define ECHO_MAX_STEPS 16u
#define FX_MAX 20u                              /* a knob's steps for the amounts */
static struct { uint8_t group, call, mode, oct; int8_t tune; uint8_t bpm, echo_steps, echo_feed, echo_mix, verb_mix, verb_decay; } set =
    {0, 0, MODE_AUTO, 0, 0, 120, 3, 8, 5, 5, 3};

static void fx_apply(void)
{
    uint32_t sixteenth = (OUTPUT_RATE * 15u) / set.bpm;     /* frames a sixteenth */
    dem_fx_echo(sixteenth * set.echo_steps, (int32_t)set.echo_feed * 1500, (int32_t)set.echo_mix * 1638);
    dem_fx_reverb(set.verb_decay, (int32_t)set.verb_mix * 1638);
}
static uint32_t current_event(void)
{
    return (uint32_t)KIT_GROUP[set.group].first + set.call;
}
static uint32_t mode_for(uint32_t e)
{
    if (set.mode == MODE_SPEED) return DEM_SPEED;
    if (set.mode == MODE_STRETCH) return DEM_STRETCHED;
    return KIT_EVENTS[e].mode;
}
static void play(uint32_t note, uint32_t vel)
{
    uint32_t e = current_event();
    request(REQ_ON, note, vel, e, (int32_t)note * 16 + (int32_t)set.tune * 16 - KIT_INFO[e].home16, mode_for(e));
}
static void stop(uint32_t note)
{
    request(REQ_OFF, note, 0, 0, 0, 0);
}

/* ---- the screen */
#define C_ACC RGB(255, 170, 60)                 /* a redwing's shoulder */
#define C_KEY RGB(210, 210, 210)
#define C_SOFT RGB(120, 120, 120)
#define KEY0 53u                                /* key 0 = F3 */
static int black(uint32_t note) { return (0x54Au >> (note % 12u)) & 1u; }
static char *put_text(char *p, const char *a) { while (*a) *p++ = *a++; return p; }
static char *put_int(char *p, int32_t v)
{
    char t[10];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = t[--n];
    return p;
}
static void draw_keys(uint32_t lit)
{
    uint32_t k, w = 0;
    cv_begin(240, 48, C_BLACK);
    for (k = 0; k < 27u; k++)
        if (!black(KEY0 + k)) {
            cv_rect(8 + (int32_t)w * 14, 0, 13, 48, lit >> k & 1u ? C_ACC : C_KEY);
            w++;
        }
    for (k = 0, w = 0; k < 27u; k++)
        if (black(KEY0 + k))
            cv_rect(8 + (int32_t)w * 14 - 5, 0, 9, 28, lit >> k & 1u ? C_ACC : C_BLACK);
        else
            w++;
    cv_blit(0, 150);
}
static void draw_sound(void)
{
    static const char *const MODE_NAME[MODE_N] = {"AUTO", "STRETCH", "SPEED"};
    static const char *const PLAYS[3] = {"SPEED", "STRETCH", "CYCLES"};
    char s[40], *p = s;
    uint32_t e = current_event();
    draw_text_box(0, 42, 240, &FONT_S, KIT_GROUP[set.group].name, C_ACC, 1);
    p = put_text(p, "CALL ");
    p = put_int(p, (int32_t)set.call + 1);
    p = put_text(p, " OF ");
    p = put_int(p, KIT_GROUP[set.group].count);
    *p = 0;
    draw_text_box(0, 64, 240, &FONT_S, s, C_WHITE, 1);
    p = put_text(s, MODE_NAME[set.mode]);
    if (set.mode == MODE_AUTO) { p = put_text(p, ": "); p = put_text(p, PLAYS[mode_for(e) & 3u]); }
    *p = 0;
    draw_text_box(0, 84, 240, &FONT_S, s, C_SOFT, 1);
    p = put_text(s, "TUNE ");
    if (set.tune >= 0) *p++ = '+';
    p = put_int(p, set.tune);
    p = put_text(p, "  OCT ");
    if ((int8_t)set.oct >= 0) *p++ = '+';
    p = put_int(p, (int8_t)set.oct);
    *p = 0;
    draw_text_box(0, 104, 240, &FONT_S, s, C_SOFT, 1);
}
static void draw_fx(void)
{
    char s[40], *p = put_text(s, "ECHO ");
    p = put_int(p, set.echo_steps);
    p = put_text(p, "/16 FB ");
    p = put_int(p, set.echo_feed);
    p = put_text(p, " LVL ");
    p = put_int(p, set.echo_mix);
    *p = 0;
    draw_text_box(0, 84, 240, &FONT_S, s, C_ACC, 1);
    p = put_text(s, "VERB LVL ");
    p = put_int(p, set.verb_mix);
    p = put_text(p, " DECAY ");
    p = put_int(p, (int32_t)set.verb_decay + 1);
    *p = 0;
    draw_text_box(0, 104, 240, &FONT_S, s, C_ACC, 1);
}
static void draw_beat(uint32_t on)
{
    char s[24], *p = put_text(s, on ? "BEAT ON  " : "BEAT OFF  ");
    p = put_int(p, set.bpm);
    p = put_text(p, " BPM");
    *p = 0;
    draw_text_box(0, 124, 240, &FONT_S, s, on ? C_ACC : C_SOFT, 1);
}
static void draw_load(uint32_t now, uint32_t peak, uint32_t sounding)
{
    char s[32], *p = put_text(s, "CPU ");
    p = put_int(p, (int32_t)(now * 100u / DEADLINE_TICKS));
    p = put_text(p, "%  PEAK ");
    p = put_int(p, (int32_t)(peak * 100u / DEADLINE_TICKS));
    p = put_text(p, "%  V");
    p = put_int(p, (int32_t)sounding);
    *p = 0;
    draw_text_box(0, 212, 240, &FONT_S, s, C_SOFT, 1);
}

/* ---- MIDI in */
static uint32_t idle_ok;
static void midi_in(void)
{
    uint8_t st, d1, d2;
    while (midi_get(&st, &d1, &d2)) {
        uint32_t ty = st & 0xF0u;
        if (st == 0xFAu) { beat_on = 1; continue; }
        if (st == 0xFCu) { beat_on = 0; continue; }
        if (st >= 0xF0u) continue;
        if (ty == 0x90u && d2) play(d1, d2);
        else if (ty == 0x80u || ty == 0x90u) stop(d1);
    }
}
static void app_idle(void)
{
    if (idle_ok) midi_in();
}

static int quiet(void)
{
    uint32_t v;
    if (beat_on) return 0;
    for (v = 0; v < NV; v++)
        if (vs[v].on) return 0;
    return 1;
}

static int32_t wrap(int32_t v, int32_t n) { v %= n; return v < 0 ? v + n : v; }

static void app_main(void)
{
    uint32_t prev = 0, k, t_change = 0, dirty = 0, sound_drawn = 1, lit_drawn = ~0u, beat_drawn = ~0u, load_at = 0, fx_page = 0;
    uint8_t held[27] = {0};
    if (settings_load(&set, sizeof set) || set.group >= KIT_GROUPS || set.call >= KIT_GROUP[set.group].count || set.mode >= MODE_N ||
        (int8_t)set.oct < -2 || (int8_t)set.oct > 2 || set.tune < -24 || set.tune > 24 || set.bpm < 60u || set.bpm > 200u ||
        !set.echo_steps || set.echo_steps > ECHO_MAX_STEPS || set.echo_feed > FX_MAX || set.echo_mix > FX_MAX || set.verb_mix > FX_MAX || set.verb_decay >= DEM_DECAYS) {
        set.group = 0; set.call = 0; set.mode = MODE_AUTO; set.oct = 0; set.tune = 0; set.bpm = 120;
        set.echo_steps = 3; set.echo_feed = 8; set.echo_mix = 5; set.verb_mix = 5; set.verb_decay = 3;
    }
    beat_bpm = set.bpm;
    dem_fx_clear();
    fx_apply();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_text_box(0, 6, 240, &FONT_L, "DEMBOIDS", C_ACC, 1);

    for (;;) {
        uint32_t keys, down, up, b, rel, lit = 0, base;
        int32_t e;
        platform_poll();
        base = (uint32_t)((int32_t)KEY0 + 12 * (int8_t)set.oct);
        keys = fm1_in.notes;
        down = keys & ~prev;
        up = prev & ~keys;
        prev = keys;
        for (k = 0; k < 27u; k++) {
            if (down >> k & 1u) { held[k] = (uint8_t)(base + k); play(held[k], 100); midi_send(0x90u, held[k], 100); }
            if (up >> k & 1u) { stop(held[k]); midi_send(0x80u, held[k], 0); }
        }
        b = fm1_input_edges(&rel);
        if (b & (1u << BTN_OCT_DOWN) && (int8_t)set.oct > -2) { set.oct = (uint8_t)((int8_t)set.oct - 1); dirty = 1; sound_drawn = 1; t_change = fm1_ms; }
        if (b & (1u << BTN_OCT_UP) && (int8_t)set.oct < 2) { set.oct = (uint8_t)((int8_t)set.oct + 1); dirty = 1; sound_drawn = 1; t_change = fm1_ms; }
        if (b & (1u << BTN_PLAY)) beat_on = !beat_on;
        if (b & (1u << BTN_HOME)) {
            uint32_t c = current_event();
            request(REQ_RECORDED, 255, 100, c, 0, DEM_SPEED);
        }
        if ((e = fm1_enc_take(ENC_PRESETS)) != 0) {
            set.group = (uint8_t)wrap((int32_t)set.group + e, KIT_GROUPS);
            set.call = 0;
            dirty = 1; sound_drawn = 1; t_change = fm1_ms;
        }
        if (b & (1u << BTN_FX)) { fx_page = !fx_page; sound_drawn = 1; }
        if (fx_page) {
            int32_t t;
            uint32_t changed = 0;
            if ((e = fm1_enc_take(ENC_KNOB1)) != 0) { t = (int32_t)set.echo_steps + e; set.echo_steps = (uint8_t)(t < 1 ? 1 : t > (int32_t)ECHO_MAX_STEPS ? ECHO_MAX_STEPS : t); changed = 1; }
            if ((e = fm1_enc_take(ENC_KNOB2)) != 0) { t = (int32_t)set.echo_feed + e; set.echo_feed = (uint8_t)(t < 0 ? 0 : t > (int32_t)FX_MAX ? FX_MAX : t); changed = 1; }
            if ((e = fm1_enc_take(ENC_KNOB3)) != 0) { t = (int32_t)set.echo_mix + e; set.echo_mix = (uint8_t)(t < 0 ? 0 : t > (int32_t)FX_MAX ? FX_MAX : t); changed = 1; }
            if ((e = fm1_enc_take(ENC_KNOB4)) != 0) { t = (int32_t)set.verb_mix + e; set.verb_mix = (uint8_t)(t < 0 ? 0 : t > (int32_t)FX_MAX ? FX_MAX : t); changed = 1; }
            if ((e = fm1_enc_take(ENC_ALGORITHM)) != 0) { t = (int32_t)set.verb_decay + e; set.verb_decay = (uint8_t)(t < 0 ? 0 : t >= (int32_t)DEM_DECAYS ? DEM_DECAYS - 1u : (uint32_t)t); changed = 1; }
            if (changed) { fx_apply(); dirty = 1; sound_drawn = 1; t_change = fm1_ms; }
        } else {
            if ((e = fm1_enc_take(ENC_KNOB1)) != 0) {
                set.call = (uint8_t)wrap((int32_t)set.call + e, KIT_GROUP[set.group].count);
                dirty = 1; sound_drawn = 1; t_change = fm1_ms;
            }
            if ((e = fm1_enc_take(ENC_KNOB2)) != 0) {
                set.mode = (uint8_t)wrap((int32_t)set.mode + e, MODE_N);
                dirty = 1; sound_drawn = 1; t_change = fm1_ms;
            }
            if ((e = fm1_enc_take(ENC_KNOB3)) != 0) {
                int32_t t = (int32_t)set.tune + e;
                set.tune = (int8_t)(t < -24 ? -24 : t > 24 ? 24 : t);
                dirty = 1; sound_drawn = 1; t_change = fm1_ms;
            }
            if ((e = fm1_enc_take(ENC_KNOB4)) != 0) {
                int32_t t = (int32_t)set.bpm + e;
                set.bpm = (uint8_t)(t < 60 ? 60 : t > 200 ? 200 : t);
                beat_bpm = set.bpm;
                fx_apply();                     /* the echo keeps to the tempo */
                beat_drawn = ~0u;
                dirty = 1; t_change = fm1_ms;
            }
        }
        midi_in();

        for (k = 0; k < 27u; k++) {
            if (prev >> k & 1u) lit |= 1u << k;
            fm1_led_key(KEY_LED(k), prev >> k & 1u);
        }
        fm1_led_key(BTN_OCT_DOWN, (int8_t)set.oct < 0);
        fm1_led_key(BTN_OCT_UP, (int8_t)set.oct > 0);
        fm1_led_key(BTN_PLAY, beat_on != 0);
        fm1_led_key(BTN_FX, fx_page != 0);

        idle_ok = 1;
        if (sound_drawn) {
            sound_drawn = 0;
            draw_sound();
            if (fx_page) draw_fx();
        }
        if (lit != lit_drawn) { lit_drawn = lit; draw_keys(lit); }
        if (beat_on != beat_drawn) { beat_drawn = beat_on; draw_beat(beat_on); }
        if (fm1_ms - load_at > 500u) {
            uint32_t v, sounding = 0, peak = load_peak;
            load_at = fm1_ms;
            load_peak = 0;
            for (v = 0; v < NV; v++)
                sounding += vs[v].on;
            draw_load(load_now, peak, sounding);
        }
        idle_ok = 0;

        if (dirty && quiet() && fm1_ms - t_change > 2000u) {   /* an erase stalls the sound, so only when silent */
            settings_save(&set, sizeof set);
            dirty = 0;
        }
    }
}
