#pragma once
/* Pad pulse stretch (player option, default off).
 *
 * Some titles read the pad slower than the host samples it (International
 * Track & Field reads every 2nd vblank). A fast tap shorter than the read
 * period can then fall between two reads and is lost, although the game
 * would count it on hardware with a slower thumb. With N > 0 every button
 * press is delivered as a pulse of at least N frames, followed by at least
 * N released frames before the next press; presses arriving meanwhile are
 * queued (at most PAD_PULSE_MAX_PENDING). Holds stay holds, and a press
 * that meets no gap is delivered in the same frame (no added latency).
 *
 * Presses are detected on every sample, so a tap seen only by the
 * low-latency re-sample of a frame still counts. The state advances once
 * per guest frame: repeated samples of the same frame recompute that frame
 * from the committed state. Host-side only: guest timing is untouched and
 * the state is not part of a save state. Not used in netplay.
 *
 * Pad words are active low (bit clear = pressed). */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PAD_PULSE_MAX_FRAMES  4
#define PAD_PULSE_MAX_PENDING 3

/* 0 disables (raw pass-through); clamped to 0..PAD_PULSE_MAX_FRAMES.
 * Changing the value resets all state. */
void     pad_pulse_set_frames(int frames);
int      pad_pulse_frames(void);
void     pad_pulse_reset(void);
/* Stretched word for `slot` in guest frame `frame` from the raw sample. */
uint16_t pad_pulse_apply(int slot, uint64_t frame, uint16_t raw);

#ifdef __cplusplus
}
#endif
