/*
 * psx_fiber.c — Win32-Fiber / POSIX-ucontext / ELF-assembly backends for
 * psx_fiber.h.
 *
 * Android's Bionic has no makecontext/swapcontext, so on Android (or with
 * -DPSX_FIBER_ASM, used by the host test) a small callee-saved-register
 * switch for AArch64 and x86-64 (SysV) replaces ucontext.
 */
#include "psx_fiber.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

psx_fiber_t psx_fiber_convert_thread(void)
{
    /* Attempt the conversion unconditionally and check the error code on
     * failure. The 0x1E00000000000000 TEB sentinel for "not yet a fiber"
     * is MSVC-internal and not guaranteed by MinGW's GetCurrentFiber()
     * implementation — reading it before ConvertThreadToFiber is called
     * can return an unspecified TEB value that isn't the sentinel, causing
     * the sentinel check to silently skip ConvertThreadToFiber, leaving
     * the thread as a non-fiber, and crashing the first SwitchToFiber. */
    void* fib = ConvertThreadToFiber(NULL);
    if (!fib && GetLastError() == ERROR_ALREADY_FIBER)
        fib = GetCurrentFiber();
    return (psx_fiber_t)fib;
}

psx_fiber_t psx_fiber_current(void)      { return (psx_fiber_t)GetCurrentFiber(); }

psx_fiber_t psx_fiber_create(size_t stack_size, psx_fiber_entry entry, void* arg)
{
    return (psx_fiber_t)CreateFiber((SIZE_T)stack_size,
                                    (LPFIBER_START_ROUTINE)entry, arg);
}

void psx_fiber_switch(psx_fiber_t target) { SwitchToFiber((LPVOID)target); }
void psx_fiber_destroy(psx_fiber_t fiber) { if (fiber) DeleteFiber((LPVOID)fiber); }

#elif (defined(__ANDROID__) || defined(PSX_FIBER_ASM)) && defined(__ELF__) && \
      (defined(__aarch64__) || defined(__x86_64__))

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* A suspended fiber is fully described by its stack pointer: the switch
 * pushes the callee-saved registers (and the FP control word) onto the
 * outgoing stack, stores sp, loads the incoming sp and pops the same frame.
 * Caller-saved registers need no saving because psx_fiber_asm_switch is an
 * ordinary call. */
typedef struct psx_fiber_impl {
    void*           sp;       /* saved stack pointer while suspended */
    void*           stack;    /* NULL for the thread-fiber */
    psx_fiber_entry entry;
    void*           arg;
} psx_fiber_impl;

static psx_fiber_impl* s_current = NULL;

void psx_fiber_asm_switch(void** save_sp, void* new_sp);
void psx_fiber_asm_start(void);

/* First code a new fiber runs (called from psx_fiber_asm_start). */
void psx_fiber_asm_entry(psx_fiber_impl* f)
{
    f->entry(f->arg);
    /* BIOS thread entries never return (see the ucontext trampoline). */
    abort();
}

#if defined(__aarch64__)
/* Frame (176 bytes): x19..x30 at 0..95, d8..d15 at 96..159, fpcr at 160. */
#define PSX_FIBER_FRAME 176
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".globl psx_fiber_asm_switch\n"
    ".hidden psx_fiber_asm_switch\n"
    ".type psx_fiber_asm_switch,%function\n"
    "psx_fiber_asm_switch:\n"
    "    sub  sp, sp, #176\n"
    "    stp  x19, x20, [sp, #0]\n"
    "    stp  x21, x22, [sp, #16]\n"
    "    stp  x23, x24, [sp, #32]\n"
    "    stp  x25, x26, [sp, #48]\n"
    "    stp  x27, x28, [sp, #64]\n"
    "    stp  x29, x30, [sp, #80]\n"
    "    stp  d8,  d9,  [sp, #96]\n"
    "    stp  d10, d11, [sp, #112]\n"
    "    stp  d12, d13, [sp, #128]\n"
    "    stp  d14, d15, [sp, #144]\n"
    "    mrs  x9, fpcr\n"
    "    str  x9, [sp, #160]\n"
    "    mov  x9, sp\n"
    "    str  x9, [x0]\n"
    "    mov  sp, x1\n"
    "    ldr  x9, [sp, #160]\n"
    "    msr  fpcr, x9\n"
    "    ldp  x19, x20, [sp, #0]\n"
    "    ldp  x21, x22, [sp, #16]\n"
    "    ldp  x23, x24, [sp, #32]\n"
    "    ldp  x25, x26, [sp, #48]\n"
    "    ldp  x27, x28, [sp, #64]\n"
    "    ldp  x29, x30, [sp, #80]\n"
    "    ldp  d8,  d9,  [sp, #96]\n"
    "    ldp  d10, d11, [sp, #112]\n"
    "    ldp  d12, d13, [sp, #128]\n"
    "    ldp  d14, d15, [sp, #144]\n"
    "    add  sp, sp, #176\n"
    "    ret\n"
    ".size psx_fiber_asm_switch, .-psx_fiber_asm_switch\n"
    ".p2align 2\n"
    ".globl psx_fiber_asm_start\n"
    ".hidden psx_fiber_asm_start\n"
    ".type psx_fiber_asm_start,%function\n"
    "psx_fiber_asm_start:\n"
    "    mov  x0, x19\n"
    "    mov  x29, xzr\n"
    "    bl   psx_fiber_asm_entry\n"
    "    brk  #0\n"
    ".size psx_fiber_asm_start, .-psx_fiber_asm_start\n"
);

static void* psx_fiber_initial_frame(uint8_t* top, psx_fiber_impl* f)
{
    uint64_t* fr = (uint64_t*)(top - PSX_FIBER_FRAME);
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    memset(fr, 0, PSX_FIBER_FRAME);
    fr[0]  = (uint64_t)(uintptr_t)f;                      /* x19 */
    fr[11] = (uint64_t)(uintptr_t)&psx_fiber_asm_start;   /* x30 */
    fr[20] = fpcr;
    return fr;
}

#else /* __x86_64__, SysV */
/* Frame (64 bytes): mxcsr+x87 cw at 0, r15 r14 r13 r12 rbx rbp, return. */
#define PSX_FIBER_FRAME 64
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl psx_fiber_asm_switch\n"
    ".hidden psx_fiber_asm_switch\n"
    ".type psx_fiber_asm_switch,@function\n"
    "psx_fiber_asm_switch:\n"
    "    pushq %rbp\n"
    "    pushq %rbx\n"
    "    pushq %r12\n"
    "    pushq %r13\n"
    "    pushq %r14\n"
    "    pushq %r15\n"
    "    subq  $8, %rsp\n"
    "    stmxcsr (%rsp)\n"
    "    fnstcw  4(%rsp)\n"
    "    movq  %rsp, (%rdi)\n"
    "    movq  %rsi, %rsp\n"
    "    ldmxcsr (%rsp)\n"
    "    fldcw   4(%rsp)\n"
    "    addq  $8, %rsp\n"
    "    popq  %r15\n"
    "    popq  %r14\n"
    "    popq  %r13\n"
    "    popq  %r12\n"
    "    popq  %rbx\n"
    "    popq  %rbp\n"
    "    ret\n"
    ".size psx_fiber_asm_switch, .-psx_fiber_asm_switch\n"
    ".p2align 4\n"
    ".globl psx_fiber_asm_start\n"
    ".hidden psx_fiber_asm_start\n"
    ".type psx_fiber_asm_start,@function\n"
    "psx_fiber_asm_start:\n"
    "    movq  %r12, %rdi\n"
    "    xorl  %ebp, %ebp\n"
    "    andq  $-16, %rsp\n"
    "    call  psx_fiber_asm_entry\n"
    "    ud2\n"
    ".size psx_fiber_asm_start, .-psx_fiber_asm_start\n"
);

static void* psx_fiber_initial_frame(uint8_t* top, psx_fiber_impl* f)
{
    /* top is 16-aligned; leave 8 bytes so the frame ends below it. */
    uint64_t* fr = (uint64_t*)(top - 8 - PSX_FIBER_FRAME);
    uint32_t mxcsr;
    uint16_t fpucw;
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr));
    __asm__ volatile("fnstcw %0" : "=m"(fpucw));
    memset(fr, 0, PSX_FIBER_FRAME);
    fr[0] = (uint64_t)mxcsr | ((uint64_t)fpucw << 32);
    fr[4] = (uint64_t)(uintptr_t)f;                       /* r12 */
    fr[7] = (uint64_t)(uintptr_t)&psx_fiber_asm_start;    /* return */
    return fr;
}
#endif

psx_fiber_t psx_fiber_convert_thread(void)
{
    if (!s_current) {
        psx_fiber_impl* f = (psx_fiber_impl*)calloc(1, sizeof(*f));
        if (!f) return NULL;
        s_current = f;         /* runs on the real thread stack */
    }
    return (psx_fiber_t)s_current;
}

psx_fiber_t psx_fiber_current(void) { return (psx_fiber_t)s_current; }

psx_fiber_t psx_fiber_create(size_t stack_size, psx_fiber_entry entry, void* arg)
{
    if (stack_size < 65536) stack_size = 65536;
    stack_size = (stack_size + 15) & ~(size_t)15;
    psx_fiber_impl* f = (psx_fiber_impl*)calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->stack = malloc(stack_size);
    if (!f->stack) { free(f); return NULL; }
    f->entry = entry;
    f->arg   = arg;
    uint8_t* top = (uint8_t*)(((uintptr_t)f->stack + stack_size) & ~(uintptr_t)15);
    f->sp = psx_fiber_initial_frame(top, f);
    return (psx_fiber_t)f;
}

void psx_fiber_switch(psx_fiber_t target)
{
    psx_fiber_impl* to   = (psx_fiber_impl*)target;
    psx_fiber_impl* from = s_current;
    if (!to || to == from) return;
    s_current = to;
    psx_fiber_asm_switch(&from->sp, to->sp);
}

void psx_fiber_destroy(psx_fiber_t fiber)
{
    psx_fiber_impl* f = (psx_fiber_impl*)fiber;
    if (!f) return;
    free(f->stack);
    free(f);
}

#else /* POSIX: ucontext */

#ifndef _XOPEN_SOURCE
#  define _XOPEN_SOURCE 700
#endif
#ifdef __APPLE__
#  define _DARWIN_C_SOURCE 1
#endif

#include <ucontext.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <signal.h>    /* SIGSTKSZ — minimum fiber stack floor */

/* glibc >= 2.34 no longer exposes SIGSTKSZ as a compile-time constant under
 * _XOPEN_SOURCE; provide a portable fallback (used only as a stack floor). */
#ifndef SIGSTKSZ
#  define SIGSTKSZ 16384
#endif

#if defined(__clang__) || defined(__GNUC__)
#  pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

typedef struct psx_fiber_impl {
    ucontext_t      ctx;
    void*           stack;    /* NULL for the thread-fiber */
    psx_fiber_entry entry;
    void*           arg;
} psx_fiber_impl;

/* Cooperative + single-threaded, so a plain static tracks who's running. */
static psx_fiber_impl* s_current = NULL;

/* makecontext only passes ints; split the fiber pointer across two. */
static void psx_fiber_trampoline(unsigned int hi, unsigned int lo)
{
    uintptr_t p = ((uintptr_t)hi << 32) | (uintptr_t)lo;
    psx_fiber_impl* f = (psx_fiber_impl*)p;
    f->entry(f->arg);
    /* The BIOS thread entry never returns normally (it switches back to its
     * scheduler target, or trap_crashes). Reaching here is a bug. */
    abort();
}

psx_fiber_t psx_fiber_convert_thread(void)
{
    if (!s_current) {
        psx_fiber_impl* f = (psx_fiber_impl*)calloc(1, sizeof(*f));
        f->stack = NULL;       /* runs on the real thread stack */
        s_current = f;
    }
    return (psx_fiber_t)s_current;
}

psx_fiber_t psx_fiber_current(void) { return (psx_fiber_t)s_current; }

psx_fiber_t psx_fiber_create(size_t stack_size, psx_fiber_entry entry, void* arg)
{
    if (stack_size < SIGSTKSZ) stack_size = SIGSTKSZ;
    psx_fiber_impl* f = (psx_fiber_impl*)calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->stack = malloc(stack_size);
    if (!f->stack) { free(f); return NULL; }
    f->entry = entry;
    f->arg   = arg;
    if (getcontext(&f->ctx) != 0) { free(f->stack); free(f); return NULL; }
    f->ctx.uc_stack.ss_sp   = f->stack;
    f->ctx.uc_stack.ss_size = stack_size;
    f->ctx.uc_link          = NULL;   /* entry never returns; see trampoline */
    uintptr_t p = (uintptr_t)f;
    makecontext(&f->ctx, (void (*)(void))psx_fiber_trampoline, 2,
                (unsigned int)(p >> 32), (unsigned int)(p & 0xFFFFFFFFu));
    return (psx_fiber_t)f;
}

void psx_fiber_switch(psx_fiber_t target)
{
    psx_fiber_impl* to   = (psx_fiber_impl*)target;
    psx_fiber_impl* from = s_current;
    if (!to || to == from) return;
    s_current = to;
    swapcontext(&from->ctx, &to->ctx);
    /* Resumed: s_current was set back to `from` by whoever switched here. */
}

void psx_fiber_destroy(psx_fiber_t fiber)
{
    psx_fiber_impl* f = (psx_fiber_impl*)fiber;
    if (!f) return;
    free(f->stack);
    free(f);
}

#endif /* _WIN32 */
