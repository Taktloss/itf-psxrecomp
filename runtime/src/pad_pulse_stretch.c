/* Pad pulse stretch; see pad_pulse_stretch.h. */
#include "pad_pulse_stretch.h"
#include "sio.h"
#include <string.h>

typedef struct {
    uint16_t out;                /* stretched pressed bits (active high) */
    uint8_t  age[16];            /* frames in the current output state */
    uint8_t  pending[16];        /* queued presses */
} PulseState;

typedef struct {
    int        valid;
    uint64_t   frame;
    PulseState committed;        /* state at the end of the previous frame */
    PulseState current;          /* this frame, recomputed per sample */
    uint16_t   frame_presses;    /* rising edges seen during this frame */
    uint16_t   last_pressed;     /* pressed bits of the latest sample */
} PulseSlot;

static int s_frames;
static PulseSlot s_slots[PSX_MAX_PLAYERS];

void pad_pulse_reset(void) { memset(s_slots, 0, sizeof s_slots); }

void pad_pulse_set_frames(int frames) {
    if (frames < 0) frames = 0;
    if (frames > PAD_PULSE_MAX_FRAMES) frames = PAD_PULSE_MAX_FRAMES;
    if (frames != s_frames) pad_pulse_reset();
    s_frames = frames;
}

int pad_pulse_frames(void) { return s_frames; }

static void initial_state(PulseState *st) {
    memset(st, 0, sizeof *st);
    for (int b = 0; b < 16; b++) st->age[b] = (uint8_t)s_frames;
}

static void step(const PulseState *in, PulseState *st, uint16_t held, uint16_t presses) {
    const int n = s_frames;
    *st = *in;
    for (int b = 0; b < 16; b++) {
        const uint16_t bit = (uint16_t)(1u << b);
        uint8_t age = st->age[b], pend = st->pending[b];
        if ((presses & bit) && pend < PAD_PULSE_MAX_PENDING) pend++;
        if (st->out & bit) {
            /* Release once the pulse is long enough and the button is up,
             * or to open the gap before a queued press. */
            if (age >= n && (!(held & bit) || pend > 0)) { st->out &= (uint16_t)~bit; age = 1; }
            else if (age < 255) age++;
        } else {
            if (age >= n && pend > 0) { st->out |= bit; age = 1; pend--; }
            else if (age < 255) age++;
        }
        st->age[b] = age;
        st->pending[b] = pend;
    }
}

uint16_t pad_pulse_apply(int slot, uint64_t frame, uint16_t raw) {
    if (s_frames <= 0 || slot < 0 || slot >= PSX_MAX_PLAYERS) return raw;
    PulseSlot *p = &s_slots[slot];
    const uint16_t pressed = (uint16_t)~raw;
    if (!p->valid) {
        p->valid = 1;
        p->frame = frame;
        initial_state(&p->committed);
        p->current = p->committed;
        p->frame_presses = 0;
        p->last_pressed = 0;
    } else if (frame != p->frame) {
        p->committed = p->current;
        p->frame = frame;
        p->frame_presses = 0;
    }
    p->frame_presses |= (uint16_t)(pressed & ~p->last_pressed);
    p->last_pressed = pressed;
    step(&p->committed, &p->current, pressed, p->frame_presses);
    return (uint16_t)~p->current.out;
}
