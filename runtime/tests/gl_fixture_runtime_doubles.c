/* Test doubles for the standalone GL fixtures (run_gl_*.py): runtime hooks
 * the renderer calls on its present path whose real homes (psx_capture.c,
 * gpu.c, latency_ring.c, psx_cycles.c, presentation_scene.c) pull in the
 * whole machine. Weak, so a fixture that needs its own behaviour (e.g.
 * test_gl_readback_region.c's latency frame) defines a strong one instead.
 * Neutral values: no capture, no widescreen, no extra presentation slot,
 * no latency replay, cycle count 0. */
#include <stdint.h>
#include "presentation_scene.h"

#define GL_FIXTURE_WEAK __attribute__((weak))

GL_FIXTURE_WEAK int psx_capture_active(void) { return 0; }
GL_FIXTURE_WEAK int psx_capture_wants_readback(void) { return 0; }
GL_FIXTURE_WEAK void psx_capture_store_frame(const uint8_t *rgb, int w, int h) {
    (void)rgb; (void)w; (void)h;
}
GL_FIXTURE_WEAK int gpu_ws_display_width(void) { return 0; }
GL_FIXTURE_WEAK void latency_ring_replay_frame(uint64_t frame) { (void)frame; }
GL_FIXTURE_WEAK uint64_t latency_ring_current_frame(void) { return 0; }
GL_FIXTURE_WEAK uint64_t psx_get_cycle_count(void) { return 0; }
GL_FIXTURE_WEAK int psx_presentation_extra_slot(uint64_t midpoint_ns, uint64_t native_ns,
        uint64_t display_interval_ns, unsigned slot_index, PsxPresentationSlot *slot) {
    (void)midpoint_ns; (void)native_ns; (void)display_interval_ns; (void)slot_index; (void)slot;
    return 0;
}
