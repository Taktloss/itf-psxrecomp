/* The .pfx input `game` on a real, hidden OpenGL context: the game image at
 * render resolution (display size x internal scale), before any upscale to
 * the window. Checks, with and without the render thread:
 *  - no chain reads `game`: its texture is never built;
 *  - a chain reading `game` sees a texture of display size x scale;
 *  - a copy of `game` onto a window of the same size is byte-identical to the
 *    frame without a chain, and guest VRAM is untouched;
 *  - after a live change to scale 1, game is the native image;
 *  - the built-in chains builtin:fsr, fsr_balanced, fsr_performance and
 *    sharpen load and run. */
#define GL_PRESENT_TEST_HOOK(gen) game_capture_hook(gen)
#include <stdint.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif
static uint64_t pfx_fixture_clock(void);
#define PFX_NOW_TICKS() pfx_fixture_clock()
static void game_capture_hook(int gen);
#define main scale_fixture_main
#include "test_gl_scale_invariance.c"
#undef main
static uint64_t s_pfx_test_clock;
static uint64_t pfx_fixture_clock(void) {
    return s_pfx_test_clock ? s_pfx_test_clock : SDL_GetPerformanceCounter();
}
void gpu_hd_textures_begin_upload(int x,int y,int w,int h){(void)x;(void)y;(void)w;(void)h;}
void gpu_hd_textures_track_upload(int x,int y,int w,int h,const uint16_t* p){(void)x;(void)y;(void)w;(void)h;(void)p;}
void gpu_hd_textures_invalidate(int x,int y,int w,int h){(void)x;(void)y;(void)w;(void)h;}
void gpu_hd_textures_begin_copy(int sx,int sy,int x,int y,int w,int h){(void)sx;(void)sy;(void)x;(void)y;(void)w;(void)h;}
void gpu_hd_textures_end_copy(void){}
#ifndef PSX_NO_DEBUG_TOOLS
int present_image_ring_accepting(void){return 0;}
int present_image_ring_thumb_w(int w,int h){(void)w;(void)h;return 0;}
void present_image_ring_push(uint32_t f,const uint8_t* p,int w,int pitch,int flip){(void)f;(void)p;(void)w;(void)pitch;(void)flip;}
void present_image_ring_push_argb(uint32_t f,const uint32_t* p,int w,int h,int pitch){(void)f;(void)p;(void)w;(void)h;(void)pitch;}
#endif
void present_shot_done(int ok) { (void)ok; }
int host_osd_needs_present(void) { return 0; }
int psx_present_vsync_owns_cadence(void) { return 0; }
void latency_ring_mark(LatencyStage stage) { (void)stage; }
void psx_host_sleep_ms(unsigned ms) { SDL_Delay(ms); }
void psx_host_sleep_micros(unsigned us) { SDL_Delay((us + 999u) / 1000u); }
int present_shot_take(char* out,int n) { (void)out; (void)n; return 0; }
int host_osd_image(const uint32_t** p,int* w,int* h) { (void)p; (void)w; (void)h; return 0; }
int host_osd_volume_image(const uint32_t** p,int* w,int* h) { return host_osd_image(p,w,h); }
void host_osd_present_done(void) {}
int psx_rewind_overlay_image(const uint32_t** p,int* w,int* h) { return host_osd_image(p,w,h); }
float psx_rewind_slide(void) { return 0; }
int psx_savestate_menu_overlay_image(const uint32_t** p,int* w,int* h) { return host_osd_image(p,w,h); }

static uint8_t *s_cap; static int s_cap_w, s_cap_h, s_cap_n;
static void game_capture_hook(int gen) {
    (void)gen;
    SDL_GL_GetDrawableSize(s_win, &s_cap_w, &s_cap_h);
    free(s_cap);
    s_cap = (uint8_t *)malloc((size_t)s_cap_w * s_cap_h * 3);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, s_cap_w, s_cap_h, GL_RGB, GL_UNSIGNED_BYTE, s_cap);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    s_cap_n++;
}

/* A dark ground, a white triangle and two panels, presented to the
 * window; returns the window pixels (RGB, bottom-up) and the VRAM hash. */
static uint8_t *frame(uint64_t *vram_hash) {
    glb_set_draw_area(0, 0, FRAME_W - 1, FRAME_H - 1); glb_set_draw_offset(0, 0);
    glb_set_mask_bits(0, 0); glb_set_semi_transparency(0, 0);
    glb_fill_rect(0, 0, FRAME_W, FRAME_H, 0x0842);
    glb_draw_flat_triangle(120, 150, 200, 150, 160, 80, 0x7fff);
    glb_draw_flat_rect(204, 100, 40, 40, 0x4210);
    glb_draw_flat_rect(150, 110, 30, 20, 0x001f);
    gl_renderer_sync_cpu();
    check(gl_renderer_fbo_peek(0, 0, FRAME_W, FRAME_H, peek), "vram readback");
    *vram_hash = fnv(peek, FRAME_W * FRAME_H * 2, 0xcbf29ce484222325ull);
    const int n0 = s_cap_n;
    if (s_rth_on) gl_renderer_render_thread_frame_boundary();
    gl_renderer_present_vram(0, 0, FRAME_W, FRAME_H, 0, 0);
    if (s_rth_on) {
        gl_renderer_render_thread_frame_boundary();
        gl_renderer_render_thread_sync("game-capture");
    }
    check(s_cap_n == n0 + 1 && s_cap, "present captured");
    uint8_t *c = (uint8_t *)malloc((size_t)s_cap_w * s_cap_h * 3);
    memcpy(c, s_cap, (size_t)s_cap_w * s_cap_h * 3);
    return c;
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    check(f != NULL, "open fixture file");
    if (f) { fputs(text, f); fclose(f); }
}

int main(int argc, char **argv) {
    /* --gles DUMP: the same checks on an OpenGL ES 3.0 context; the built-in
     * chains' images are written to DUMP for the parent run to compare. */
    const char *gles_dump = argc > 2 && !strcmp(argv[1], "--gles") ? argv[2] : NULL;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SKIP no video\n"); return 77; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gles_dump ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        gles_dump ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
#if defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_Window *win = SDL_CreateWindow("pfx game input test", 0, 0, 640, 480,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!win) { fprintf(stderr, "SKIP no window\n"); return 77; }
    glb_init(vram); glb_set_scale(2); gl_renderer_set_swap_interval(0);
    if (!gl_renderer_init_context(win)) { fprintf(stderr, "SKIP no GL context\n"); return 77; }

    write_file("pfx_game_copy.glsl",
        "void main(){ ivec2 p = ivec2(gl_FragCoord.xy) - u_org;\n"
        "  o = vec4(texelFetch(u_game, clamp(p, ivec2(0), textureSize(u_game, 0) - 1), 0).rgb, 1.0); }\n");
    write_file("pfx_game_copy.pfx",
        "pfx 1\npass copy\n  shader pfx_game_copy.glsl\n  input u_game game\n");
    write_file("pfx_game_size.glsl",
        "void main(){ ivec2 s = textureSize(u_game, 0);\n"
        "  o = vec4(float(s.x & 255), float(s.y & 255), float((s.x >> 8) + (s.y >> 8) * 16), 255.0) / 255.0; }\n");
    write_file("pfx_game_size.pfx",
        "pfx 1\npass size\n  shader pfx_game_size.glsl\n  input u_game game\n");

    uint64_t h_off = 0, h = 0;
    uint8_t *off = frame(&h_off);
    const size_t bytes = (size_t)s_cap_w * s_cap_h * 3;
    const size_t center = ((size_t)(s_cap_h / 2) * s_cap_w + s_cap_w / 2) * 3;
    printf("drawable=%dx%d\n", s_cap_w, s_cap_h);
    check(s_cap_w == FRAME_W * 2 && s_cap_h == FRAME_H * 2, "window is display x 2");

    write_file("pfx_nogame.pfx", "pfx 1\npass x\n  shader builtin:blur\n  input u_tex source\n  uniform u_dir 0 0\n");
    gl_renderer_set_post_shader("pfx_nogame.pfx");
    free(frame(&h));
    check(s_game_tex == 0, "a chain without game never builds the game image");

    for (int pass = 0; pass < 2; pass++) {   /* 0: this thread, 1: render thread */
        if (pass == 1) {
            check(gl_renderer_render_thread_start(2) == 1, "render thread started");
            gl_renderer_render_thread_frame_boundary();
        }
        gl_renderer_set_post_shader("pfx_game_size.pfx");
        check(gl_renderer_post_shader_loaded(), "game size chain loads");
        uint8_t *sz = frame(&h);
        const int gw = sz[center] + (sz[center + 2] & 15) * 256;
        const int gh = sz[center + 1] + (sz[center + 2] >> 4) * 256;
        printf("%s game texture %dx%d\n", pass ? "rt" : "st", gw, gh);
        check(gw == FRAME_W * 2 && gh == FRAME_H * 2, "game is display x scale");
        free(sz);

        gl_renderer_set_post_shader("pfx_game_copy.pfx");
        check(gl_renderer_post_shader_loaded(), "game copy chain loads");
        uint8_t *cp = frame(&h);
        long bad = 0;
        for (size_t i = 0; i < bytes; i++) bad += cp[i] != off[i];
        printf("%s game copy: mismatches=%ld\n", pass ? "rt" : "st", bad);
        check(bad == 0, "a copy of game equals the stock frame");
        check(h == h_off, "the game input leaves guest VRAM alone");
        free(cp);
        gl_renderer_set_post_shader("");
        uint8_t *back = frame(&h);
        check(memcmp(back, off, bytes) == 0, "no chain: byte-identical again");
        free(back);
    }
    gl_renderer_render_thread_stop();

    /* Internal scale 1 in the same window: game is the native image, half
     * the window, while the window still gets the full-size frame. */
    check(gl_renderer_set_internal_scale_live(1) == 1, "live scale 1");
    gl_renderer_set_post_shader("pfx_game_size.pfx");
    uint8_t *small = frame(&h);
    const int sw = small[center] + (small[center + 2] & 15) * 256;
    const int sh = small[center + 1] + (small[center + 2] >> 4) * 256;
    printf("scale 1: drawable=%dx%d game texture %dx%d\n", s_cap_w, s_cap_h, sw, sh);
    check(s_cap_w == FRAME_W * 2 && s_cap_h == FRAME_H * 2, "window unchanged");
    check(sw == FRAME_W && sh == FRAME_H, "game follows the internal scale, not the window");
    free(small);

    uint8_t *imgs = NULL;
    /* The built-in chains, in image order after "plain". */
    enum { NIMG = 5 };
    static const char *const chains[NIMG - 1] = {
        "builtin:fsr", "builtin:sharpen", "builtin:fsr_balanced", "builtin:fsr_performance"};
    /* The built-in chains at scale 1: FSR upscales game 2x into the window,
     * sharpen works on the finished picture. Both load, change the image,
     * keep the picture (no black frame) and leave guest VRAM alone. */
    {
        gl_renderer_set_post_shader("");
        uint64_t hp = 0;
        uint8_t *plain = frame(&hp);
        /* plain and every chain: compared between OpenGL and OpenGL ES */
        imgs = (uint8_t *)malloc(bytes * NIMG);
        memcpy(imgs, plain, bytes);
        for (int c = 0; c < NIMG - 1; c++) {
            gl_renderer_set_post_shader(chains[c]);
            check(gl_renderer_post_shader_loaded(), "built-in chain loads");
            uint8_t *img = frame(&h);
            long diff = 0, far = 0;
            for (size_t i = 0; i < bytes; i++) {
                const int d = abs((int)img[i] - (int)plain[i]);
                diff += d != 0; far += d > 96;
            }
            printf("%s: changed=%ld far=%ld of %zu\n", chains[c], diff, far, bytes);
            check(diff > 0, "built-in chain changes the image");
            check(far < (long)(bytes / 50), "built-in chain keeps the picture");
            check(h == hp, "built-in chain leaves guest VRAM alone");
            memcpy(imgs + bytes * (size_t)(c + 1), img, bytes);
            free(img);
        }
        free(plain);
    }
    gl_renderer_set_post_shader("");
    free(off);
    check(glGetError() == GL_NO_ERROR, "GL errors");
    gl_renderer_shutdown(); SDL_DestroyWindow(win); SDL_Quit();
    if (gles_dump) {
        FILE *f = fopen(gles_dump, "wb");
        check(f && fwrite(imgs, 1, bytes * NIMG, f) == bytes * NIMG, "write the GLES images");
        if (f) fclose(f);
    }
#ifndef _WIN32
    else {
        /* The same scene on OpenGL ES 3.0 (Android's path, gles_shader_source)
         * must give the same pixels; a host without ES contexts skips this. */
        char cmd[4096];
        snprintf(cmd, sizeof cmd, "'%s' --gles pfx_game_gles.rgb", argv[0]);
        const int st = system(cmd);
        const int code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (code == 77) printf("GLES: skipped (no OpenGL ES context)\n");
        else {
            check(code == 0, "GLES run passes its own checks");
            uint8_t *es = (uint8_t *)malloc(bytes * NIMG);
            FILE *f = fopen("pfx_game_gles.rgb", "rb");
            const int got = f && es && fread(es, 1, bytes * NIMG, f) == bytes * NIMG;
            if (f) fclose(f);
            check(got, "read the GLES images");
            for (int k = 0; got && k < NIMG; k++) {
                long n = 0; int mx = 0;
                for (size_t i = 0; i < bytes; i++) {
                    const int d = abs((int)es[bytes * k + i] - (int)imgs[bytes * k + i]);
                    n += d != 0; if (d > mx) mx = d;
                }
                printf("GLES vs GL %s: differing=%ld max=%d\n", k ? chains[k - 1] : "plain", n, mx);
                check(mx <= 1, "OpenGL ES gives the same picture as OpenGL");
            }
            free(es);
        }
    }
#endif
    free(imgs);
    printf("checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
