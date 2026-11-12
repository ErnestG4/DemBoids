// SPDX-License-Identifier: AGPL-3.0-or-later
// DemBoids voice: plays one crushed bird event as a synth note. No floating point, no allocation, no dependencies.
#ifndef DEM_VOICE_H
#define DEM_VOICE_H
#include <stdint.h>

#ifndef DEM_HOT
#define DEM_HOT                 // a firmware can place the audio code in RAM, away from the flash cache's misses
#endif

enum { DEM_SPEED = 0, DEM_STRETCHED = 1, DEM_CYCLES = 2, DEM_SLICE = 3 };

typedef struct {
    uint16_t rate;              // stored samples a second
    uint8_t mode;               // how it plays by default
    uint32_t samples;           // how many
    uint32_t loop_a, loop_b;    // the part a held key stays in, in samples
    const uint8_t *adpcm;       // IMA ADPCM, a nibble a sample, low nibble first
    uint32_t marks;             // cycle marks; 0 for anything not DEM_CYCLES
    const uint16_t *mark_gaps;  // distance from the last mark in eighths of a sample; the top bit says this is a real cycle
    uint32_t mark_loop_a, mark_loop_b;
} dem_event;

// An event's decoded samples, shared by every voice playing it. ADPCM decodes only forwards, and stretching has to jump.
typedef struct {
    const dem_event *event;
    int16_t *pcm;               // room for event->samples
    uint32_t decoded;
    int32_t predicted;
    int32_t index;
} dem_stream;

typedef struct {
    uint32_t read;              // Q16 stored samples
    uint32_t read_step;         // Q16 per output frame
    uint32_t window;            // Q16 position in the window table
    uint32_t window_step;
    uint8_t on;
} dem_grain;

typedef struct {
    dem_stream *stream;
    const dem_event *event;     // the stream's, kept here so that the render loops don't load through two pointers
    const int16_t *pcm;
    uint8_t mode;
    uint8_t held;
    uint8_t active;
    int32_t level;              // Q15
    uint32_t pitch;             // Q16 ratio to the event's own note
    uint32_t to_stored;         // Q16 stored samples per output frame
    uint32_t position;          // Q16 stored samples, through the event: room for 65535 samples, over 4 s at the highest rate
    uint32_t from_stored;       // Q8 output frames per stored sample
    uint32_t inverse_pitch;     // Q16
    int32_t direction;
    uint32_t clock;             // output frames until the next grain; slices: the frames left
    uint32_t mark;              // the current mark
    uint32_t mark_at;           // Q3 stored samples
    int32_t fade;               // slices: Q15, rising then falling, so a cut doesn't click
    dem_grain grain[2];
    uint8_t next_grain;
} dem_voice;

void dem_stream_start(dem_stream *s, const dem_event *event, int16_t *pcm);
// Start a note. pitch is a Q16 ratio. mode may differ from the event's: a rough call can use DEM_SPEED to save CPU.
void dem_start(dem_voice *v, dem_stream *s, uint32_t pitch, int32_t level, uint32_t output_rate, uint8_t mode);
// Start a cut: frames of sound from a stored sample, read at its own speed, backwards if asked.
void dem_start_slice(dem_voice *v, dem_stream *s, uint32_t start, uint32_t frames, int reverse, int32_t level, uint32_t output_rate);
void dem_release(dem_voice *v);
// Adds frames of sound to out. Returns 0 once the note has finished.
DEM_HOT int dem_render(dem_voice *v, int32_t *out, int frames);
#endif
