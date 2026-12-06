/* pad_pulse_stretch: pulse length, gaps, queueing, holds, re-samples. */
#include "pad_pulse_stretch.h"
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

#define REL 0xFFFFu
#define SQ  0x7FFFu   /* Square (bit 15) pressed */
#define CI  0xDFFFu   /* Circle (bit 13) pressed */
#define IS_SQ(w) (((w) & 0x8000u) == 0)

static uint64_t f;
static uint16_t run(int slot, uint16_t raw) { return pad_pulse_apply(slot, f++, raw); }

int main(void) {
    /* Off: exact pass-through. */
    pad_pulse_set_frames(0);
    CHECK(pad_pulse_apply(0, 1, SQ) == SQ);
    CHECK(pad_pulse_apply(0, 2, REL) == REL);

    pad_pulse_set_frames(9);
    CHECK(pad_pulse_frames() == PAD_PULSE_MAX_FRAMES);
    pad_pulse_set_frames(2);
    CHECK(pad_pulse_frames() == 2);

    /* A one-frame tap becomes a two-frame pulse, without delay. */
    f = 100;
    CHECK(run(0, REL) == REL);
    CHECK(run(0, SQ) == SQ);
    CHECK(run(0, REL) == SQ);
    CHECK(run(0, REL) == REL);
    CHECK(run(0, REL) == REL);

    /* A tap seen only by a re-sample of the same frame still counts. */
    {
        const uint64_t g = f++;
        CHECK(pad_pulse_apply(0, g, REL) == REL);
        CHECK(pad_pulse_apply(0, g, SQ) == SQ);
        CHECK(run(0, REL) == SQ);
        CHECK(run(0, REL) == REL);
        CHECK(run(0, REL) == REL);
    }

    /* Re-sampling one frame never advances the state twice. */
    {
        const uint64_t g = f++;
        for (int i = 0; i < 5; i++) CHECK(pad_pulse_apply(0, g, SQ) == SQ);
        CHECK(run(0, REL) == SQ);
        CHECK(run(0, REL) == REL);
        CHECK(run(0, REL) == REL);
    }

    /* Tap, release, tap on consecutive frames: second press waits for the
     * two-frame gap, then arrives as its own pulse. */
    {
        const uint16_t in[]  = { SQ, REL, SQ, REL, REL, REL, REL, REL };
        const int      out[] = { 1,  1,   0,  0,   1,   1,   0,   0   };
        for (int i = 0; i < 8; i++) CHECK(IS_SQ(run(0, in[i])) == out[i]);
    }

    /* Fast mashing at one-frame on/off: every press is delivered, 2 on/2 off. */
    {
        int pulses = 0, prev = 0;
        for (int i = 0; i < 40; i++) {
            const int on = IS_SQ(run(0, (i & 1) ? REL : SQ));
            if (on && !prev) pulses++;
            prev = on;
        }
        /* 20 presses, queue capped at 3: 10 delivered in 40 frames, rest queued. */
        CHECK(pulses == 10);
        for (int i = 0; i < 40; i++) {
            const int on = IS_SQ(run(0, REL));
            if (on && !prev) pulses++;
            prev = on;
        }
        CHECK(pulses == 13);    /* the 3 queued presses follow, then nothing */
    }

    /* A hold stays a hold. */
    for (int i = 0; i < 6; i++) run(0, REL);
    for (int i = 0; i < 30; i++) CHECK(run(0, SQ) == SQ);
    CHECK(run(0, REL) == REL);

    /* Long press: released as soon as the button is up. */
    for (int i = 0; i < 4; i++) run(0, REL);
    for (int i = 0; i < 3; i++) CHECK(run(0, SQ) == SQ);
    CHECK(run(0, REL) == REL);

    /* Buttons are independent: Square and Circle alternating every frame. */
    for (int i = 0; i < 4; i++) run(0, REL);
    {
        const uint16_t a = run(0, SQ), b = run(0, CI), c = run(0, REL);
        CHECK(a == SQ);
        CHECK(b == (SQ & CI));
        CHECK(c == CI);
        CHECK(run(0, REL) == REL);
    }

    /* Slots are independent. */
    for (int i = 0; i < 4; i++) run(0, REL);
    CHECK(pad_pulse_apply(1, f, SQ) == SQ);
    CHECK(pad_pulse_apply(0, f, REL) == REL);
    f++;
    CHECK(pad_pulse_apply(1, f, REL) == SQ);
    CHECK(pad_pulse_apply(0, f, REL) == REL);
    f++;

    /* Pulses already long enough are untouched (3 on / 3 off). */
    pad_pulse_set_frames(2);
    for (int i = 0; i < 60; i++) {
        const uint16_t raw = ((i / 3) & 1) ? REL : SQ;
        CHECK(run(0, raw) == raw);
    }

    /* N = 1: sub-frame taps still give one frame, otherwise raw. */
    pad_pulse_set_frames(1);
    CHECK(run(0, REL) == REL);
    for (int i = 0; i < 20; i++) {
        const uint16_t raw = (i & 1) ? REL : SQ;
        CHECK(run(0, raw) == raw);
    }

    puts("pad_pulse_stretch_test: OK");
    return 0;
}
