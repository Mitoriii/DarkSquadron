/* Star Wars: Dark Squadron - hand-written guest functions. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "recomp/gen/recomp_types.h"
#include "ds_game.h"

/* pow(): the CRT's special-value table (0x006B7FA4) enters 0x004634F0, one
 * `fstp st(0)` ahead of the entry the disassembler found. Returns 0.0. */
extern void sub_004634F2(void);
void ds_sub_004634F0(void)
{
    g_fp_top = (g_fp_top + 1) & 7;      /* fstp st(0) */
    sub_004634F2();                     /* fstp st(0); fldz; ret */
}

/* Where a skipped indirect call came from, and what lies at its target. */
void ds_describe_bad_call(uint32_t va)
{
    int k;
    fprintf(stderr, "[ICALL]   return address %08X; target holds", MEM32(g_esp));
    for (k = 0; k < 8 && va > 0x10000u && va < 0x08000000u; k++)
        fprintf(stderr, " %08X", MEM32((va & ~3u) + 4u * k));
    fprintf(stderr, "\n");
}

/* The level loader's worker (sub_003CEFE0) takes the pack lock
 * ([0xA02FF0 + 0x121C]) and then, in sub_00095F70, the message lock
 * ([0x9A37BC]); the main thread (sub_00097EE0) takes the two in the other
 * order. On the console the worker's higher priority on the one CPU keeps the
 * two from interleaving; on a PC they do, and the load hangs. The worker
 * takes the message lock first here, so both threads use one order. The locks
 * are events, not mutants, so the worker's own later acquire and release of
 * the message lock are skipped while it holds it from here (ds_msg_held).
 * The generated definitions are renamed *_orig (recomp_0110.c and the file
 * that holds sub_00020950). */
extern void sub_003CEFE0_orig(void);
extern void sub_00020950_orig(void);    /* lock(ecx)   */
extern void sub_00020980_orig(void);    /* unlock(ecx) */
static RECOMP_TLS int ds_msg_held;

void sub_00020950(void)
{
    if (ds_msg_held && g_ecx && g_ecx == MEM32(0x9A37BC)) {
        g_esp += 4;
        return;
    }
    sub_00020950_orig();
}

void sub_00020980(void)
{
    if (ds_msg_held && g_ecx && g_ecx == MEM32(0x9A37BC)) {
        g_esp += 4;
        return;
    }
    sub_00020980_orig();
}

void sub_003CEFE0(void)
{
    uint32_t a = g_eax, c = g_ecx, d = g_edx, lock = MEM32(0x9A37BC);

    static int off = -1;

    if (off < 0)
        off = getenv("DS_NO_LOCK_ORDER") != NULL;   /* to compare with and without */
    if (!lock || ds_msg_held || off) {
        sub_003CEFE0_orig();
        return;
    }
    g_ecx = lock;
    PUSH32(g_esp, 0);
    sub_00020950_orig();
    ds_msg_held = 1;
    g_eax = a; g_ecx = c; g_edx = d;
    sub_003CEFE0_orig();
    ds_msg_held = 0;
    a = g_eax; d = g_edx;
    g_ecx = lock;
    PUSH32(g_esp, 0);
    sub_00020980_orig();
    g_eax = a; g_edx = d;
}

/* gsysSendMsgQueue (sub_00020A50: ecx = queue, edx = message, one stack
 * argument, the flags; returns al = 0 when the queue is full). The loader's
 * threads post to queues the main thread drains, without waiting, and assert
 * when the post fails ("!gsysSendMsgQueue(msgQueue, NULL, GSYS_MSGFLG_NONE)",
 * dataManager_Stream.cpp line 309, and others). On the console the reader's
 * priority on the one CPU keeps the queues from filling; on a PC the reader
 * can be late, the post fails and the title stops before its first frame. A
 * failed post is tried again here for up to two seconds, giving the reader
 * the time the console's scheduler guaranteed it. DS_NO_SEND_RETRY=1 turns
 * this off. */
extern void sub_00020A50_orig(void);
__declspec(dllimport) void __stdcall Sleep(unsigned long ms);

void sub_00020A50(void)
{
    uint32_t q = g_ecx, m = g_edx, sp = g_esp, ret = MEM32(g_esp), flags = MEM32(g_esp + 4);
    static int off = -1;
    static long told;
    int tries;

    if (off < 0)
        off = getenv("DS_NO_SEND_RETRY") != NULL;
    for (tries = 0;; tries++) {
        sub_00020A50_orig();
        if ((g_eax & 0xFF) || off || tries >= 2000)
            break;
        Sleep(1);
        g_esp = sp;
        MEM32(sp) = ret;
        MEM32(sp + 4) = flags;
        g_ecx = q;
        g_edx = m;
    }
    if (tries && told < 20) {
        told++;
        fprintf(stderr, "[DS] message queue %08X was full: post %s after %d ms (caller %08X)\n",
                q, (g_eax & 0xFF) ? "went through" : "FAILED", tries, ret);
        fflush(stderr);
    }
}

/* Stream read-ahead (sub_00099020: ecx = stream; dataManager_Stream.cpp).
 * It issues the next block read, then counts it: pending reads at +0x38 and
 * writeIdx at +0x34. The read's completion (sub_00098D90, on the I/O thread)
 * takes the stream's lock, MEM32(stream), and does its own accounting and
 * the next read-ahead. The calls made when a stream is opened or resumed do
 * not take that lock. On the console the disc read takes milliseconds, so
 * the caller has always finished counting before the completion runs; on a
 * PC the read is done at once, the completion runs while the opener is still
 * between the read and the count, both threads update the same counters and
 * the title stops on "(writeIdx - readIdx) < numBuffers" (line 332) before
 * its first frame. Those unlocked calls take the stream's lock here, so the
 * completion waits for the count as it did on the console.
 * DS_NO_STREAM_LOCK=1 turns this off. */
extern void sub_00099020_orig(void);

void sub_00099020(void)
{
    uint32_t stream = g_ecx, ret = MEM32(g_esp), lock, a;
    static int off = -1;

    if (off < 0)
        off = getenv("DS_NO_STREAM_LOCK") != NULL;
    /* 0x98DC0 (completion) and 0x99223 (consumer) already hold the lock. */
    lock = (off || ret == 0x00098DC0u || ret == 0x00099223u) ? 0 : MEM32(stream);
    if (!lock) {
        sub_00099020_orig();
        return;
    }
    g_ecx = lock;
    PUSH32(g_esp, 0);
    sub_00020950();
    g_ecx = stream;
    sub_00099020_orig();
    a = g_eax;
    g_ecx = lock;
    PUSH32(g_esp, 0);
    sub_00020980();
    g_eax = a;
}

/* Thread-local lookup for the guest registers.
 *
 * mingw-w64 GCC has no native thread-local storage: every access to a
 * __thread variable goes through libgcc's __emutls_get_address, which calls
 * GetLastError, TlsGetValue and SetLastError each time. The recompiled code
 * keeps the whole x86 register set in such variables and looks several of
 * them up on every function entry, so that helper was a large share of the
 * game thread's time. This definition replaces libgcc's (same contract):
 * the common case reads the thread's slot array straight from the TEB and
 * makes no API call. DS_EMUTLS_COUNT=1 logs how many objects exist. */
struct ds_emutls_object {
    size_t size, align;
    union { size_t offset; void *ptr; } loc;
    void *templ;
};
__declspec(dllimport) unsigned long __stdcall TlsAlloc(void);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
__declspec(dllimport) void *__stdcall TlsGetValue(unsigned long);
__declspec(dllimport) int __stdcall TlsSetValue(unsigned long, void *);
__declspec(dllimport) unsigned long __stdcall GetLastError(void);
__declspec(dllimport) void __stdcall SetLastError(unsigned long);
void *_aligned_malloc(size_t, size_t);

static volatile unsigned long ds_emutls_slot = 0xFFFFFFFFu;
static volatile long ds_emutls_lock;
static size_t ds_emutls_count;

static __attribute__((noinline)) void *ds_emutls_slow(struct ds_emutls_object *o)
{
    unsigned long err = GetLastError();
    void **arr;
    size_t off, cap;
    void *p;

    while (__sync_lock_test_and_set(&ds_emutls_lock, 1))
        Sleep(0);
    if (ds_emutls_slot == 0xFFFFFFFFu)
        ds_emutls_slot = TlsAlloc();
    if (!o->loc.offset)
        o->loc.offset = ++ds_emutls_count;
    __sync_lock_release(&ds_emutls_lock);
    off = o->loc.offset;

    arr = (void **)TlsGetValue(ds_emutls_slot);
    cap = arr ? (size_t)arr[0] : 0;
    if (off > cap) {
        size_t ncap = off + 64;
        void **n = (void **)calloc(ncap + 1, sizeof(void *));
        if (!n) abort();
        if (arr) memcpy(n + 1, arr + 1, cap * sizeof(void *));
        n[0] = (void *)ncap;
        TlsSetValue(ds_emutls_slot, n);
        free(arr);
        arr = n;
    }
    p = arr[off];
    if (!p) {
        size_t al = o->align < 16 ? 16 : o->align;
        p = _aligned_malloc(o->size ? o->size : 1, al);
        if (!p) abort();
        if (o->templ) memcpy(p, o->templ, o->size);
        else memset(p, 0, o->size);
        arr[off] = p;
    }
    SetLastError(err);
    return p;
}

void *__emutls_get_address(struct ds_emutls_object *o)
{
    unsigned long slot = ds_emutls_slot;
    size_t off = o->loc.offset;

    if (off && slot < 64) {
        void **arr;
        /* TEB.TlsSlots[slot] on x64 */
        __asm__("movq %%gs:0x1480(,%1,8), %0" : "=r"(arr) : "r"((size_t)slot));
        if (arr && off <= (size_t)arr[0] && arr[off])
            return arr[off];
    }
    return ds_emutls_slow(o);
}

/* The assert routine (sub_00013EE0: ecx = expression text, edx = file, one
 * stack argument, the line; it never returns).
 *
 * gx_DLCalls.cpp line 252, "No free DL-Callback infoblocks available!": the
 * renderer takes a block from a free list for every callback it puts in the
 * pushbuffer, and the block comes back when the GPU reaches that callback.
 * On the console the GPU is never far behind. Here the game can get ahead
 * of the GPU thread, empty the list and stop on this assert in the middle
 * of play. For that one assert, wait for the GPU to hand a block back (the
 * commands written so far are handed to the GPU and the guest CPU is
 * released meanwhile, so the interrupt that returns it can run) and carry on, as the code after the assert re-reads the list.
 * DS_NO_DLCALL_WAIT=1 turns this off. */
extern void sub_00013EE0_orig(void);
#define DS_GUEST_CPU_KERNEL 0   /* XBOX_GUEST_CPU_KERNEL in kernel.h */
extern int  xbox_GuestCpuRelease(int kind, uint32_t where);
extern void xbox_GuestCpuAcquire(void);
extern void sub_0046D610(void);         /* D3D's kick of the push buffer (ecx = device) */

void sub_00013EE0(void)
{
    static int off = -1;
    static long told;
    static int ds_dl_wait_ms = 5000;
    int t;

    if (off < 0 && getenv("DS_DLCALL_WAIT_MS"))
        ds_dl_wait_ms = atoi(getenv("DS_DLCALL_WAIT_MS"));
    if (off < 0)
        off = getenv("DS_NO_DLCALL_WAIT") != NULL;
    if (g_ecx != 0x520078u || off) {
        /* DS_ASSERT_CONTINUE=1: say what failed and carry on, as a release
         * build of the game would (asserts are compiled out there). */
        static int cont = -1;
        static long n;
        if (cont < 0)
            cont = getenv("DS_ASSERT_CONTINUE") != NULL;
        if (cont && g_ecx != 0x520078u) {
            if (__sync_add_and_fetch(&n, 1) <= 200) {
                extern long long xbox_GetMemoryOffset(void);
                const char *m = (const char *)xbox_GetMemoryOffset();
                fprintf(stderr, "[DS] assert ignored: %.160s (%.120s line %u)\n",
                        m + g_ecx, m + g_edx, MEM32(g_esp + 4));
                fflush(stderr);
            }
            g_esp += 8;
            return;
        }
        sub_00013EE0_orig();
        return;
    }
    for (t = 0; t < ds_dl_wait_ms && !MEM32(0x6CA0A8); t++) {
        int held;
        /* The callbacks may sit in commands D3D has not handed to the GPU
         * yet: hand them over (D3D's own kick, sub_0046D610, ecx = device). */
        if (MEM32(0x48D4D8)) {
            g_ecx = MEM32(0x48D4D8);
            PUSH32(g_esp, 0);
            sub_0046D610();
        }
        if (t == 1000) {
            uint32_t dev = MEM32(0x48D4D8), ch = dev ? MEM32(dev + 0x1C20) : 0;
            uint32_t put = ch ? MEM32(ch + 0x40) : 0, get = ch ? MEM32(ch + 0x44) : 0, b, n = 0, a, hits = 0;
            fprintf(stderr, "[DS] waiting 1 s: PUT %08X GET %08X d3d put %08X gx ptr %08X head %08X\n", put, get, dev ? MEM32(dev) : 0, MEM32(0x6CA080), MEM32(0x6F20B0));
            fprintf(stderr, "[DS]  at GET: %08X %08X %08X %08X %08X %08X\n", MEM32(0x80000000u | get), MEM32((0x80000000u | get) + 4), MEM32((0x80000000u | get) + 8), MEM32((0x80000000u | get) + 12), MEM32((0x80000000u | get) + 16), MEM32((0x80000000u | get) + 20));
            for (b = MEM32(0x6F20B0); b && n < 100000; b = MEM32(b), n++) {
                if (n < 6 || MEM32(b + 4) == (0x80000000u | get) || MEM32(b + 0xC) == (0x80000000u | get))
                    fprintf(stderr, "[DS]  block %u %08X: [%08X] = %08X, [%08X] = %08X\n", n, b, MEM32(b + 4), MEM32(b + 8), MEM32(b + 0xC), MEM32(b + 0x10));
            }
            fprintf(stderr, "[DS]  chain length %u\n", n);
            {
                uint32_t tgt = 0x80000000u | get, k, found = 0;
                for (k = 0; k < 8192; k++) {
                    b = 0x6CA0B0 + k * 20;
                    if (MEM32(b + 4) == tgt || MEM32(b + 0xC) == tgt) {
                        fprintf(stderr, "[DS]  pool block %08X patches GET: next %08X [%08X] = %08X, [%08X] = %08X\n", b, MEM32(b), MEM32(b + 4), MEM32(b + 8), MEM32(b + 0xC), MEM32(b + 0x10));
                        found = b;
                    }
                }
                for (a = 0x80010000u; a < 0x87F00000u; a += 4)
                    if (MEM32(a) == 0x81D8C && MEM32(a + 4) == 0x3FCB0 && MEM32(a + 12) == 0x40100 && MEM32(a + 16) == 6) {
                        uint32_t c, m = 0, has = 0;
                        for (c = MEM32(a + 8); c >= 0x6CA0B0 && c < 0x6F20B0 && m < 9000; c = MEM32(c), m++)
                            if (c == found) has = 1;
                        if (has) fprintf(stderr, "[DS]  its callback command is at %08X (chain of %u)\n", a, m);
                    }
            }
            for (a = 0x80000000u | (get & ~3u); a != (0x80000000u | put) && hits < 4 && a < (0x80000000u | get) + 0x400000; a += 4)
                if (MEM32(a) == 0x81D8C && MEM32(a + 4) == 0x3FCB0) { fprintf(stderr, "[DS]  callback command at %08X context %08X\n", a, MEM32(a + 8)); hits++; }
            fflush(stderr);
        }
        held = xbox_GuestCpuRelease(DS_GUEST_CPU_KERNEL, 0);
        Sleep(1);
        if (held)
            xbox_GuestCpuAcquire();
    }
    if (told < 10) {
        told++;
        fprintf(stderr, "[DS] callback blocks ran out: %s after %d ms\n",
                MEM32(0x6CA0A8) ? "one came back" : "NONE came back", t);
        fflush(stderr);
    }
    if (!MEM32(0x6CA0A8)) {
        uint32_t dev = MEM32(0x48D4D8);
        uint32_t ch = dev ? MEM32(dev + 0x1C20) : 0;
        fprintf(stderr, "[DS] stuck: PUT %08X GET %08X d3d put %08X gx ptr %08X pmc intr %08X en %08X pgraph intr %08X en %08X pic %02X %02X\n",
                ch ? MEM32(ch + 0x40) : 0, ch ? MEM32(ch + 0x44) : 0, dev ? MEM32(dev) : 0, MEM32(0x6CA080),
                MEM32(0xFD000100), MEM32(0xFD000140), MEM32(0xFD400100), MEM32(0xFD400140),
                xbox_PortIn(0x21u, 1) & 0xFF, xbox_PortIn(0xA1u, 1) & 0xFF);
        fflush(stderr);
        sub_00013EE0_orig();
        return;
    }
    g_esp += 8;         /* return address and the line argument */
}

/* The title's interrupt mask (sub_00022D00 masks every line at the interrupt
 * controller and returns the old mask, sub_00022D20 writes it back). The
 * renderer's lists of display-list callbacks are shared between the main
 * thread, inside such a masked section, and the handler D3D calls from its
 * interrupt when the GPU reaches a callback (sub_0003FCB0). On the console
 * the mask keeps the handler out; here the handler runs on a host thread
 * beside the main thread, the two edited the lists at once, blocks were
 * freed twice or lost, and the title stopped ("No free DL-Callback
 * infoblocks available!") or the GPU waited for good on a jump nobody
 * patched. One host lock stands for the mask: held from the mask to its
 * restore, and around the handler. DS_NO_PIC_LOCK=1 turns it off. */
extern void sub_00022D00_orig(void);
extern void sub_00022D20_orig(void);
static volatile long ds_pic_owner;
static int ds_pic_depth;                /* the owner's */
static RECOMP_TLS int ds_pic_masked;    /* this thread masked and has not restored */

static int ds_pic_lock_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("DS_NO_PIC_LOCK") == NULL;
    return on;
}

static void ds_pic_enter(void)
{
    long me = (long)GetCurrentThreadId();

    if (ds_pic_owner != me) {
        int spins = 0;
        while (__sync_val_compare_and_swap(&ds_pic_owner, 0, me) != 0)
            Sleep(++spins < 200 ? 0 : 1);
    }
    ds_pic_depth++;
}

static void ds_pic_leave(void)
{
    if (ds_pic_owner == (long)GetCurrentThreadId() && --ds_pic_depth == 0)
        __sync_lock_release(&ds_pic_owner);
}

void sub_00022D00(void)
{
    if (ds_pic_lock_on() && !ds_pic_masked) {
        ds_pic_masked = 1;
        ds_pic_enter();
    }
    sub_00022D00_orig();
}

void sub_00022D20(void)
{
    int unmask = ((g_ecx >> 8) & 0xFFu) != 0xFFu;   /* the mask it writes back to port 0x21 */

    sub_00022D20_orig();
    if (ds_pic_masked && unmask) {
        ds_pic_masked = 0;
        ds_pic_leave();
    }
}

/* DSDBG: the DL-callback handler (sub_0003FCB0, one stack argument: the chain
 * of blocks to patch and free). DS_DLSTATS=1 logs the pool's state. */
extern void sub_0003FCB0_orig(void);
void sub_0003FCB0(void)
{
    static int on = -1;
    static unsigned calls, freed;
    static unsigned long long last;

    if (on < 0)
        on = getenv("DS_DLSTATS") != NULL;
    if (on) {
        uint32_t b, n = 0;
        unsigned long long now = __builtin_ia32_rdtsc();
        {
            static int said2;
            extern unsigned long xbox_DispatchGateOwner(void);
            unsigned m = xbox_PortIn(0x21u, 1) & 0xFF;
            if ((m == 0xFF || xbox_DispatchGateOwner() != GetCurrentThreadId()) && said2 < 6) {
                said2++;
                fprintf(stderr, "[DSDBG] handler runs with PIC mask %02X, gate owner %lu, this thread %lu\n", m, xbox_DispatchGateOwner(), (unsigned long)GetCurrentThreadId());
                fflush(stderr);
            }
        }
        for (b = MEM32(g_esp + 4); b && n < 9000; b = MEM32(b))
            n++;
        calls++; freed += n;
        {
            static unsigned char mark[8192];
            static int said;
            uint32_t f, m = 0, bad = 0;
            memset(mark, 0, sizeof mark);
            for (f = MEM32(0x6CA0A8); f >= 0x6CA0B0 && f < 0x6F20B0 && m < 9000; f = MEM32(f), m++)
                mark[(f - 0x6CA0B0) / 20] = 1;
            for (b = MEM32(g_esp + 4), m = 0; b && m < 9000; b = MEM32(b), m++) {
                if (b < 0x6CA0B0 || b >= 0x6F20B0) { bad = b; break; }
                if (mark[(b - 0x6CA0B0) / 20]) { bad = b; break; }
                mark[(b - 0x6CA0B0) / 20] = 1;
            }
            {
                static uint32_t ring[16]; static unsigned rn;
                extern volatile uint32_t g_dsdbg_trap_ctx[16];
                extern volatile long g_dsdbg_trap_n;
                ring[rn++ & 15] = MEM32(g_esp + 4);
                if (bad && said < 8) {
                    unsigned i;
                    fprintf(stderr, "[DS]  handler saw:");
                    for (i = 0; i < 10; i++) fprintf(stderr, " %06X", ring[(rn - 10 + i) & 15]);
                    fprintf(stderr, "\n[DS]  GPU trapped:");
                    for (i = 0; i < 10; i++) fprintf(stderr, " %06X", g_dsdbg_trap_ctx[(g_dsdbg_trap_n - 9 + i) & 15]);
                    fprintf(stderr, "  (reg 40186C now %06X)\n", MEM32(0xFD40186C));
                }
            }
            if (bad && said < 8) {
                said++;
                fprintf(stderr, "[DS] DOUBLE FREE: callback context %08X, block %08X is already free or repeated (chain %u, thread %lu, pending head %08X)\n",
                        MEM32(g_esp + 4), bad, n, (unsigned long)GetCurrentThreadId(), MEM32(0x6F20B0));
                fflush(stderr);
            }
        }
        if (now - last > 4000000000ull) {
            uint32_t fr = 0, dev = MEM32(0x48D4D8), ch = dev ? MEM32(dev + 0x1C20) : 0;
            for (b = MEM32(0x6CA0A8); b && fr < 9000; b = MEM32(b))
                fr++;
            fprintf(stderr, "[DS] dl stats: %u callbacks freed %u blocks, %u free now, PUT %08X GET %08X\n",
                    calls, freed, fr, ch ? MEM32(ch + 0x40) : 0, ch ? MEM32(ch + 0x44) : 0);
            fflush(stderr);
            last = now; calls = 0; freed = 0;
        }
    }
    if (ds_pic_lock_on()) {
        ds_pic_enter();
        sub_0003FCB0_orig();
        ds_pic_leave();
    } else {
        sub_0003FCB0_orig();
    }
}

/* gx_FrameBufferVisibility: the game's list of pending "can this point be
 * seen" tests (lens flares, engine glows), linked through +0xC from 0x6F76EC.
 * Of a test: +5 answered, +6 pending (a bit per viewport), +7 drawn.
 *
 * sub_000546A0 links a test in when its pending byte is zero. The frame's
 * walker (sub_000548D0) clears that byte and only then masks interrupts and
 * unlinks the test (sub_00054620); the handler D3D calls when the GPU reaches
 * a callback unlinks answered tests too. On the console nothing gets between
 * the clearing and the unlinking. Here the threads really run side by side:
 * a test asked for again in that gap was linked a second time, the list
 * closed on itself, and the walker and the unlinking then went round it for
 * ever, the second one holding the lock that stands for the interrupt mask.
 * The game froze with its sound still playing, about once in ten missions.
 *
 * Under the same lock: a test still listed is unlinked before it is linked
 * again; the walker and the "vis" callback (sub_000547B0, which D3D calls
 * when the GPU has the answers) leave alone a test that was asked for again
 * after they decided to drop it; that callback runs as a whole; and a list
 * that closes on itself is emptied instead of walked. */
extern void sub_000546A0_orig(void);
extern void sub_00054620_orig(void);
extern void sub_000547B0_orig(void);
#define DS_VIS_HEAD 0x6F76ECu

void sub_000546A0(void)
{
    uint32_t node = g_ecx, p, prev = 0;
    int n = 0;
    static long said;

    if (!ds_pic_lock_on()) { sub_000546A0_orig(); return; }
    ds_pic_enter();
    if (MEM8(node + 6) == 0) {
        for (p = MEM32(DS_VIS_HEAD); p && p != node && n < 65536; prev = p, p = MEM32(p + 0xC))
            n++;
        if (p == node) {
            if (prev) MEM32(prev + 0xC) = MEM32(node + 0xC);
            else MEM32(DS_VIS_HEAD) = MEM32(node + 0xC);
            if (__sync_add_and_fetch(&said, 1) <= 12) {
                fprintf(stderr, "[DS] visibility test %08X asked for again while still listed (thread %lu, from %08X): unlinked first\n",
                        node, (unsigned long)GetCurrentThreadId(), MEM32(g_esp));
                fflush(stderr);
            }
        }
    }
    sub_000546A0_orig();
    ds_pic_leave();
}

void sub_00054620(void)
{
    uint32_t node = g_ecx, from = MEM32(g_esp), p, q;
    int n = 0;
    static long said, said2;

    if (!ds_pic_lock_on()) { sub_00054620_orig(); return; }
    ds_pic_enter();
    if ((from == 0x00054CF8u || from == 0x0005486Au) && MEM8(node + 6) != 0) {
        /* the walker's call or the callback's, for a test that is pending again: it stays */
        if (__sync_add_and_fetch(&said, 1) <= 12) {
            fprintf(stderr, "[DS] visibility test %08X is pending again: %s leaves it listed (thread %lu)\n",
                    node, from == 0x00054CF8u ? "the frame's walker" : "the callback", (unsigned long)GetCurrentThreadId());
            fflush(stderr);
        }
        ds_pic_leave();
        g_esp += 4;             /* the return address: this function takes no stack argument */
        return;
    }
    for (p = MEM32(DS_VIS_HEAD); p && n < 65536; p = MEM32(p + 0xC))
        n++;
    if (p) {
        /* closed on itself: let every test go, each can be asked for again */
        for (p = MEM32(DS_VIS_HEAD), n = 0; p && n < 65536; p = q, n++) {
            q = MEM32(p + 0xC);
            MEM32(p + 0xC) = 0;
            MEM8(p + 6) = 0;
        }
        MEM32(DS_VIS_HEAD) = 0;
        if (__sync_add_and_fetch(&said2, 1) <= 12) {
            fprintf(stderr, "[DS] the list of visibility tests closed on itself: emptied (%d tests, thread %lu, from %08X)\n",
                    n, (unsigned long)GetCurrentThreadId(), from);
            fflush(stderr);
        }
    }
    sub_00054620_orig();
    ds_pic_leave();
}

void sub_000547B0(void)
{
    if (!ds_pic_lock_on()) { sub_000547B0_orig(); return; }
    ds_pic_enter();
    sub_000547B0_orig();
    ds_pic_leave();
}

static int ds_animlog(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("DS_ANIMLOG") != NULL;
    return on;
}

/* DS_ANIMLOG=1: every animation track request (sub_001450C0: ecx = group
 * entry, stack: animation id, a pointer), with who asked and the answer. */
extern void sub_001450C0_orig(void);
void sub_001450C0(void)
{
    static int on = -1;
    static long n;
    uint32_t entry = g_ecx, anim = MEM32(g_esp + 4), ret = MEM32(g_esp);
    if (on < 0)
        on = ds_animlog();
    sub_001450C0_orig();
    if (on && ret == 0x00146989u) {
        extern void ds_anim_note_track(uint32_t);
        ds_anim_note_track(g_eax);
    }
    if (on && __sync_add_and_fetch(&n, 1) <= 400) {
        fprintf(stderr, "[DS] anim track: entry %08X anim %08X from %08X -> %08X\n", entry, anim, ret, g_eax);
        fflush(stderr);
    }
}

/* DS_ANIMLOG: the animation update (sub_00146FA0, ecx = handler). Every 60th
 * call, the first words of the tracks handed out so far, to see what moves. */
extern void sub_00146FA0_orig(void);
static uint32_t ds_anim_tracks[8];
static int ds_anim_ntracks;
void ds_anim_note_track(uint32_t t)
{
    if (t && ds_anim_ntracks < 8)
        ds_anim_tracks[ds_anim_ntracks++] = t;
}
void sub_00146FA0(void)
{
    static long n;
    uint32_t h = g_ecx, a0 = MEM32(g_esp + 4), a1 = MEM32(g_esp + 8);
    if (ds_animlog()) {
        long k = __sync_add_and_fetch(&n, 1);
        if (k % 60 == 0 && k < 60 * 40) {
            int i, j;
            fprintf(stderr, "[DS] anim update #%ld handler %08X args %08X %08X from %08X\n", k, h, a0, a1, MEM32(g_esp));
            for (i = 0; i < ds_anim_ntracks; i++) {
                fprintf(stderr, "[DS]  track %08X:", ds_anim_tracks[i]);
                { unsigned t = ds_anim_tracks[i], sc = MEM32(t + 4), k;
                  fprintf(stderr, " time %.3f end %.3f elapsed %.3f weight %.3f rate %.3f pc %04X done %d%d script %08X:",
                        MEMF(t + 0x30), MEMF(t + 0x2C), MEMF(t + 0x78), MEMF(t + 0x84), MEMF(t + 0x9C), MEM16(t + 0x4C), MEM8(t + 0x4E), MEM8(t + 0x4F), sc);
                  if (sc > 0x10000) for (k = 0; k < 96; k++) fprintf(stderr, " %02X", MEM8(sc + k)); }
                fprintf(stderr, "\n");
            }
            fflush(stderr);
        }
    }
    sub_00146FA0_orig();
}

/* DS_ANIMLOG: who starts and who stops animation tracks. */
#define DS_ANIM_WRAP(fn, label) \
extern void fn##_orig(void); \
void fn(void) \
{ \
    static long n; \
    if (ds_animlog() && __sync_add_and_fetch(&n, 1) <= 300) { \
        fprintf(stderr, "[DS] anim " label ": this %08X args %08X %08X %08X %08X %08X %08X %08X from %08X\n", g_ecx, \
                MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16), MEM32(g_esp + 20), MEM32(g_esp + 24), MEM32(g_esp + 28), MEM32(g_esp)); \
        fflush(stderr); \
    } \
    fn##_orig(); \
}
DS_ANIM_WRAP(sub_00147130, "play")
DS_ANIM_WRAP(sub_001465C0, "remove")
DS_ANIM_WRAP(sub_00146510, "stop")

/* DS_ANIMLOG: play request, with the code addresses found on the stack. */
extern void sub_00147210_orig(void);
void sub_00147210(void)
{
    static long n;
    if (ds_animlog() && __sync_add_and_fetch(&n, 1) <= 300) {
        int k;
        fprintf(stderr, "[DS] anim play: this %08X args %08X %08X %08X %08X %08X %08X, stack:", g_ecx,
                MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16), MEM32(g_esp + 20), MEM32(g_esp + 24));
        for (k = 0; k < 160; k++) {
            uint32_t v = MEM32(g_esp + k * 4);
            if (v >= 0x00011000u && v < 0x00470000u) fprintf(stderr, " %08X", v);
        }
        fprintf(stderr, "\n");
        fflush(stderr);
    }
    sub_00147210_orig();
}

extern void sub_0027BD50_orig(void);
uint32_t ds_atst;                       /* the AT-ST the player walks */
void sub_0027BD50(void)
{
    static long n;
    ds_atst = g_ecx;
    if (ds_animlog() && __sync_add_and_fetch(&n, 1) <= 300)
        fprintf(stderr, "[DS] anim atst set state: this %08X args %08X %08X %08X from %08X\n", g_ecx,
                MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp));
    sub_0027BD50_orig();
}
DS_ANIM_WRAP(sub_0027BE30, "atst event")

extern void sub_00145840_orig(void);
void sub_00145840(void)
{
    static long n;
    uint32_t t = g_ecx, ret = MEM32(g_esp); float dt = MEMF(g_esp + 4), t0 = MEMF(t + 0x30);
    int log = ds_animlog() && __sync_add_and_fetch(&n, 1) <= 6000 && (t >> 16) == 0x0302;
    {   /* the walker's legs, going backward: the same step, the other way */
        extern uint32_t ds_walk_track(void);
        int back = t && t == ds_walk_track();
        sub_00145840_orig();
        if (back) {
            float len = MEMF(t + 0xC) - MEMF(t + 8), d = MEMF(t + 0x30) - t0;
            if (d < 0) d += len;
            if (len > 0 && d < len) { t0 -= d; if (t0 < MEMF(t + 8)) t0 += len; MEMF(t + 0x30) = t0; }
        }
    }
    if (log) {
        fprintf(stderr, "[DS] anim advance: track %08X dt %.4f time %.3f -> %.3f (range %.3f..%.3f, end %.3f, rate %.3f, scale %.3f) pc %04X returns %d from %08X; fader %.3f %.3f %.3f %.3f %.3f %.3f %.3f fn %08X, w84 %.3f wA0 %.3f flags60 %02X\n",
                t, dt, t0, MEMF(t + 0x30), MEMF(t + 8), MEMF(t + 0xC), MEMF(t + 0x2C), MEMF(t + 0x9C), MEMF(0x54E088), MEM16(t + 0x4C), g_eax & 0xFF, ret, MEMF(t+0x7C), MEMF(t+0x80), MEMF(t+0x84), MEMF(t+0x88), MEMF(t+0x8C), MEMF(t+0x90), MEMF(t+0x94), MEM32(t+0x98), MEMF(t+0x84), MEMF(t+0xA0), MEM8(t+0x60));
        fflush(stderr);
    }
}

extern void sub_000B5280_orig(void);
void sub_000B5280(void)
{
    static long n;
    uint32_t h = g_ecx, idx = g_edx; float tm = MEMF(g_esp + 4);
    sub_000B5280_orig();
    if (ds_animlog() && (__sync_add_and_fetch(&n, 1) % 40) == 1 && n < 20000) {
        fprintf(stderr, "[DS] anim set time: object handle %08X track %u time %.3f -> %u\n", h, idx, tm, g_eax & 0xFF);
        fflush(stderr);
    }
}

extern void sub_00086BB0_orig(void);
void sub_00086BB0(void)
{
    static long n;
    uint32_t sk = g_ecx, idx = MEM8(g_esp + 4); float tm = MEMF(g_esp + 8);
    if (ds_animlog() && (__sync_add_and_fetch(&n, 1) % 40) == 1 && n < 20000) {
        uint32_t a = MEM32(sk + 0x16C), b = a ? MEM32(a) : 0, e = sk + idx * 0x2C;
        fprintf(stderr, "[DS] anim sample: skeleton %08X track %u time %.3f mask %02X, decoder %08X (anim %08X: +30 %08X +38 %08X +64 %08X), track words %08X %08X %08X %08X %08X %08X weight %.3f\n",
                sk, idx, tm, MEM8(sk + 0x1E7), b ? MEM32(b + 4) : 0, b, b ? MEM32(b + 0x30) : 0, b ? MEM32(b + 0x38) : 0, b ? MEM32(b + 0x64) : 0,
                MEM32(e), MEM32(e + 4), MEM32(e + 8), MEM32(e + 12), MEM32(e + 16), MEM32(e + 0x24), MEMF(e + 0x28));
        fflush(stderr);
    }
    sub_00086BB0_orig();
}

/* DS_TIMELOG=1: the game's frame time (sub_0003A830 returns it in st0), with
 * the measured value it is derived from, every 120th call. */
extern void sub_0003A830_orig(void);
void sub_0003A830(void)
{
    static int on = -1; static long n;
    uint32_t o = MEM32(0x6C9FFC), ret = MEM32(g_esp);
    float a8 = o ? MEMF(o + 0xA8) : 0;
    if (on < 0) on = getenv("DS_TIMELOG") != NULL;
    {
        extern volatile long ds_frame_beat;     /* the freeze watchdog's (main.c) */
        static long freeze_at = -1;
        ds_frame_beat++;
        /* DS_TEST_FREEZE=<n>: stop for good at the n-th call, to see the watchdog work */
        if (freeze_at < 0) freeze_at = getenv("DS_TEST_FREEZE") ? atol(getenv("DS_TEST_FREEZE")) : 0;
        if (freeze_at > 0 && ds_frame_beat >= freeze_at)
            for (;;) Sleep(100);
    }
    sub_0003A830_orig();
    {   /* DS_PSCAN=1: where in the object heap is something at the player's place */
        static int ps = -1; static long c;
        if (ps < 0) ps = getenv("DS_PSCAN") != NULL;
        if (ps && (++c % 150) == 0) { fprintf(stderr, "[PSCAN] scan at call %ld\n", c);
            uint32_t p2;
            int pass;
            for (pass = 0; pass < 2; pass++)
            for (p2 = pass ? 0x80010000u : 0x00A60000u; p2 < (pass ? 0x87F00000u : 0x07F00000u); p2 += 4) {
                float x = MEMF(p2), y = MEMF(p2 + 0x10), z = MEMF(p2 + 0x20);
                if (!(x > 11400 && x < 11700)) continue;
                if (y > -260 && y < -225 && z > 5300 && z < 5700)
                    fprintf(stderr, "[PSCAN] call %ld: %08X holds %g %g %g (matrix)\n", c, p2, x, y, z);
                y = MEMF(p2 + 4); z = MEMF(p2 + 8);
                if (y > -260 && y < -225 && z > 5300 && z < 5700)
                    fprintf(stderr, "[PSCAN] call %ld: %08X holds %g %g %g (vector)\n", c, p2, x, y, z);
            }
            fflush(stderr);
        }
    }
    {
        extern uint32_t ds_lod_ptr; static long m; static float far_scale = -1, base[4];
        if (far_scale < 0) { const char *e = getenv("DS_TERRAIN_FAR"); far_scale = e ? (float)atof(e) : 0; }
        /* DS_TERRAIN_FAR=<factor>: the landscape's four level-of-detail
         * distances (333, 666, 1332, 2800 in the AT-ST level), multiplied. */
        if (ds_lod_ptr && far_scale > 0 && MEMF(ds_lod_ptr + 48) > 0) {
            int i;
            if (base[3] == 0) for (i = 0; i < 4; i++) base[i] = MEMF(ds_lod_ptr + 36 + i * 4);
            for (i = 0; i < 4; i++) MEMF(ds_lod_ptr + 36 + i * 4) = base[i] * far_scale;
        }
        if (ds_lod_ptr && getenv("DS_TUNELOG") && ++m == 900) {
            int i; fprintf(stderr, "[DS] landscape settings later:");
            for (i = -8; i < 40; i++) fprintf(stderr, " %g", MEMF(ds_lod_ptr + i * 4));
            fprintf(stderr, "\n"); fflush(stderr);
        }
    }
    if (on && (__sync_add_and_fetch(&n, 1) % 120) == 1) {
        fprintf(stderr, "[DS] frame time %.5f (measure %.3f, skip %u, fixed %u %.5f, scale %.3f, fps %.2f) from %08X\n",
                (float)g_fp_stack[g_fp_top], a8, o ? MEM32(o + 0x5C) : 0, o ? MEM8(o + 0xCC) : 0, o ? MEMF(o + 0xD0) : 0,
                o ? MEMF(o + 0xB4) : 0, MEMF(0x6BA7E8), ret);
        fflush(stderr);
    }
}

/* The game's vertical blank callback (sub_0003A6E0, argument: D3DVBLANKDATA).
 * It works out the frame time from it: a blank with D3DVBLANK_SWAPDONE (bit 0
 * of Flags, +8) means the frame was on time, a blank without it is a missed
 * frame, and the rate of missed frames stretches the time step from 1/60 s up
 * to 1/30 s. Here D3D hands over blanks without the flag even when a frame was
 * shown, so the game always took the 1/30 s step and ran two to three times
 * too fast at 60 frames a second and more. The flag is set here from the
 * executor's own count of flips. DS_NO_VBLANK_FIX=1 leaves D3D's flag alone;
 * DS_TIMELOG=1 counts what both said. */
extern void sub_0003A6E0_orig(void);
extern uint32_t nv2a_pb_exec_flip_count(void);
extern void ds_mission_tick(void);
void sub_0003A6E0(void)
{
    ds_mission_tick();
    static int off = -1, logon; static uint32_t last_flips; static long n, d3d_done, our_done;
    uint32_t data = MEM32(g_esp + 4), flips = nv2a_pb_exec_flip_count();
    static uint32_t credit; int done;
    /* A flip can land just after one blank and the next just before the
     * following one: frames shown are carried over (two at most) rather than
     * matched blank by blank, or a steady 60 would read as every other frame
     * missed. */
    credit += flips - last_flips;
    if (credit > 2) credit = 2;
    done = credit > 0;
    if (done) credit--;
    if (off < 0) { off = getenv("DS_NO_VBLANK_FIX") != NULL; logon = getenv("DS_TIMELOG") != NULL; }
    last_flips = flips;
    if (data) {
        d3d_done += MEM8(data + 8) & 1; our_done += done;
        if (!off)
            MEM8(data + 8) = (uint8_t)((MEM8(data + 8) & ~1u) | (done ? 1u : 0u));
    }
    if (logon && (++n % 300) == 0) {
        fprintf(stderr, "[DS] 300 vertical blanks: D3D said frame shown %ld times, the executor %ld times (vblank %u swap %u flags %02X)\n",
                d3d_done, our_done, data ? MEM32(data) : 0, data ? MEM32(data + 4) : 0, data ? MEM8(data + 8) : 0);
        fflush(stderr); d3d_done = our_done = 0;
    }
    sub_0003A6E0_orig();
}

/* The debug menu's float settings (sub_00037D90: ecx = menu, name, pointer to
 * the float). DS_TUNELOG=1 lists each one as the game registers it.
 * DS_TUNE="Name=value,Other Name=value" sets settings by name at that moment
 * (every setting of that name). */
uint32_t ds_lod_ptr;
extern void sub_00037D90_orig(void);
void sub_00037D90(void)
{
    static int logon = -1; static const char *tune;
    uint32_t name = MEM32(g_esp + 4), ptr = MEM32(g_esp + 8);
    char nm[64]; int i;
    if (logon < 0) { logon = getenv("DS_TUNELOG") != NULL; tune = getenv("DS_TUNE"); }
    for (i = 0; i < 63 && name && MEM8(name + i); i++) nm[i] = (char)MEM8(name + i);
    nm[i] = 0;
    if (logon && ptr) { fprintf(stderr, "[DS] setting '%s' at %08X = %g (menu %08X)\n", nm, ptr, MEMF(ptr), g_ecx); fflush(stderr); }
    if (ptr && !strcmp(nm, "LOD Scale")) ds_lod_ptr = ptr;
    if (tune && ptr && i) {
        const char *t = tune;
        while (*t) {
            const char *e = strchr(t, '='), *c = strchr(t, ',');
            if (!e) break;
            if ((int)(e - t) == i && !strncmp(t, nm, (size_t)i)) {
                MEMF(ptr) = (float)atof(e + 1);
                fprintf(stderr, "[DS] setting '%s' set to %g\n", nm, MEMF(ptr)); fflush(stderr);
            }
            if (!c) break;
            t = c + 1;
        }
    }
    sub_00037D90_orig();
}

/* DS_TRACE=1: entry tracer put at the top of chosen generated functions. */
void ds_trace(unsigned fn)
{
    static int on = -1; static struct { unsigned fn, n; } t[256]; static unsigned nt, total;
    unsigned i;
    if (on < 0) on = getenv("DS_TRACE") != NULL;
    if (!on) return;
    for (i = 0; i < nt; i++) if (t[i].fn == fn) break;
    if (i == nt) { if (nt == 256) return; t[nt].fn = fn; t[nt].n = 0; nt++; }
    t[i].n++; total++;
    if (t[i].n <= 3 || (t[i].n % 5000) == 0) {
        float f[6]; unsigned j;
        for (j = 0; j < 6; j++) memcpy(&f[j], &MEM32(g_esp + 4 + j * 4), 4);
        fprintf(stderr, "[TRACE] %06X call %u from %08X ecx %08X args %08X %08X %08X %08X | %g %g %g %g %g %g\n", fn, t[i].n,
                MEM32(g_esp), g_ecx, MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16),
                f[0], f[1], f[2], f[3], f[4], f[5]);
    }
    if (total == 300000 || total == 3000000) {
        for (i = 0; i < nt; i++) fprintf(stderr, "[TRACE] count %06X %u\n", t[i].fn, t[i].n);
        fflush(stderr);
    }
}

extern void sub_0002F1B0_orig(void);
extern void sub_0002EE50_orig(void);
static void ds_hlog(const char *name, void (*orig)(void))
{
    static unsigned n;
    uint32_t sp = g_esp, ra = MEM32(sp), a2 = MEM32(sp + 12), a3 = MEM32(sp + 16);
    float x, z, o2[4] = {0}, o3[4] = {0};
    memcpy(&x, &MEM32(sp + 4), 4); memcpy(&z, &MEM32(sp + 8), 4);
    orig();
    if (getenv("DS_HLOG") && (n++ % 97) == 0) {
        unsigned j;
        for (j = 0; j < 4; j++) { if (a2 > 0x10000) memcpy(&o2[j], &MEM32(a2 + j * 4), 4); if (a3 > 0x10000) memcpy(&o3[j], &MEM32(a3 + j * 4), 4); }
        fprintf(stderr, "[HLOG] %s from %08X x %g z %g -> eax %08X st0 %g | out2 %g %g %g %g | out3 %g %g %g %g | esp moved %d\n", name, ra, x, z, g_eax,
                (double)g_fp_stack[g_fp_top & 7], o2[0], o2[1], o2[2], o2[3], o3[0], o3[1], o3[2], o3[3], (int)(g_esp - sp));
    }
}
extern void sub_0002EC20(void);
extern float ds_eye[3]; extern unsigned ds_eye_frame;
/* Terrain height at (x, z), from the game's own landscape collision. */
static float ds_ground_height(float x, float z)
{
    uint32_t sp = g_esp, ecx0 = g_ecx, edx0 = g_edx, eax0 = g_eax; float h;
    g_esp -= 16;                                /* room for the answer, clear of the frame below */
    MEMF(g_esp) = 0.0f;
    g_ecx = g_esp; g_edx = 0;
    PUSH32(g_esp, 0); memcpy(&MEM32(g_esp), &z, 4);
    PUSH32(g_esp, 0); memcpy(&MEM32(g_esp), &x, 4);
    PUSH32(g_esp, 0);                           /* return address */
    sub_0002EC20();
    h = MEMF(sp - 16);
    g_esp = sp; g_ecx = ecx0; g_edx = edx0; g_eax = eax0;
    return h;
}

extern int nv2a_object_footprint(float tx, float tz, float out[5]);
extern uint32_t ds_atst;
/* DS_BUILDING_COLLISION=1 (an addition): keep the AT-ST out of the footprint
 * of a placed object. The footprint is the extent of the object's drawn
 * vertices in its own x/z (from the renderer), a circle when the object is
 * round, widened by the walker's half width. */
static void ds_building_collide(uint32_t obj)
{
    static int lg = -1; static unsigned hits;
    float fp[5], t[2], r[2][2], p[2], l[2], c[2], hw[2], d[2] = { 0, 0 }, w[2];
    const float rad = 4.0f; uint32_t a = ds_atst; unsigned i;
    static const unsigned pos[3][2] = { { 0x8C0, 0x8E0 }, { 0x760, 0x768 }, { 0x848, 0x850 } };
    if (lg < 0) lg = getenv("DS_COLLOG") != NULL;
    if (!a || a == obj) return;
    t[0] = MEMF(obj + 0x100); t[1] = MEMF(obj + 0x120);
    p[0] = MEMF(a + 0x8C0) - t[0]; p[1] = MEMF(a + 0x8E0) - t[1];
    if (p[0] * p[0] + p[1] * p[1] > 250.0f * 250.0f) return;
    if (!nv2a_object_footprint(t[0], t[1], fp)) return;
    /* rows of the object's rotation: world = R * local + t */
    r[0][0] = MEMF(obj + 0xF4);  r[0][1] = MEMF(obj + 0xFC);
    r[1][0] = MEMF(obj + 0x114); r[1][1] = MEMF(obj + 0x11C);
    l[0] = r[0][0] * p[0] + r[1][0] * p[1];             /* R transposed */
    l[1] = r[0][1] * p[0] + r[1][1] * p[1];
    c[0] = (fp[0] + fp[2]) * 0.5f; c[1] = (fp[1] + fp[3]) * 0.5f;
    hw[0] = (fp[2] - fp[0]) * 0.5f; hw[1] = (fp[3] - fp[1]) * 0.5f;
    if (hw[0] < 2.0f || hw[1] < 2.0f || hw[0] > 400.0f || hw[1] > 400.0f) return;
    {
        float hm = hw[0] > hw[1] ? hw[0] : hw[1], x = l[0] - c[0], z = l[1] - c[1];
        if (fabsf(c[0]) < hm * 0.1f && fabsf(c[1]) < hm * 0.1f && fp[4] < hm * hm * 1.15f * 1.15f
            && fabsf(hw[0] - hw[1]) < hm * 0.15f) {
            float dist = sqrtf(x * x + z * z), need = hm + rad;     /* round */
            if (dist >= need) return;
            if (dist < 0.01f) { x = 1; z = 0; dist = 1; }
            d[0] = x / dist * (need - dist); d[1] = z / dist * (need - dist);
        } else {
            float px = hw[0] + rad - fabsf(x), pz = hw[1] + rad - fabsf(z);     /* box */
            if (px <= 0 || pz <= 0) return;
            if (px < pz) d[0] = x < 0 ? -px : px; else d[1] = z < 0 ? -pz : pz;
        }
    }
    w[0] = r[0][0] * d[0] + r[0][1] * d[1];
    w[1] = r[1][0] * d[0] + r[1][1] * d[1];
    for (i = 0; i < 3; i++) {
        MEMF(a + pos[i][0]) = MEMF(a + pos[i][0]) + w[0];
        MEMF(a + pos[i][1]) = MEMF(a + pos[i][1]) + w[1];
    }
    if (lg && (hits++ % 30) == 0)
        fprintf(stderr, "[DS] building %08X (half %g x %g, %s) pushes the walker by %g %g\n", obj, hw[0], hw[1],
                d[0] != 0 && d[1] != 0 ? "round" : "box", w[0], w[1]);
}

/* The per-frame height adjustment of a placed object (its caller adds the
 * answer to the object's height). DS_BUILDINGS_ON_GROUND=1 adds the drop
 * from the level's building plane to the ground under the object. */
void sub_0002F1B0(void)
{
    static int on = -1, lg = -1, col = -1; static unsigned n;
    uint32_t sp = g_esp, ra = MEM32(sp), obj = g_esi; float x, z, h, y = 0, g = 0, drop = 0;
    if (on < 0) { on = getenv("DS_BUILDINGS_ON_GROUND") != NULL; lg = getenv("DS_HLOG") != NULL; col = getenv("DS_BUILDING_COLLISION") != NULL; }
    if (col && ra == 0x000C7058u) ds_building_collide(obj);
    {   /* DS_FPLOG=1: each placed object's footprint, the first time it is drawn */
        static int fl = -1; static uint32_t seen[4096]; float fp[5];
        if (fl < 0) fl = getenv("DS_FPLOG") != NULL;
        if (fl && ra == 0x000C7058u && seen[(obj >> 4) & 4095] != obj && nv2a_object_footprint(MEMF(obj + 0x100), MEMF(obj + 0x120), fp)) {
            seen[(obj >> 4) & 4095] = obj;
            fprintf(stderr, "[FP] %.3f %.3f %.3f %.4f %.4f %.4f %.4f %.3f %.3f %.3f %.3f %.1f\n", MEMF(obj + 0x100), MEMF(obj + 0x110), MEMF(obj + 0x120),
                    MEMF(obj + 0xF4), MEMF(obj + 0xFC), MEMF(obj + 0x114), MEMF(obj + 0x11C), fp[0], fp[1], fp[2], fp[3], fp[4]);
        }
    }
    {   /* DS_TEST_GROUND="file,x0,z0,x1,z1,step": the terrain's heights, once */
        static int asked = -1; const char *q; char f[200]; float b[5], u, v;
        if (asked < 0) asked = getenv("DS_TEST_GROUND") != NULL;
        if (asked && MEM32(0x9A8F04) && (q = getenv("DS_TEST_GROUND")) != NULL && sscanf(q, "%199[^,],%f,%f,%f,%f,%f", f, b, b + 1, b + 2, b + 3, b + 4) == 6) {
            FILE *o = fopen(f, "w");
            asked = 0;
            if (o) {
                for (v = b[1]; v <= b[3]; v += b[4]) { for (u = b[0]; u <= b[2]; u += b[4]) fprintf(o, "%.1f ", ds_ground_height(u, v)); fprintf(o, "\n"); }
                fclose(o);
            }
        }
    }
    if ((!on && !lg) || ra != 0x000C7058u) { sub_0002F1B0_orig(); return; }
    memcpy(&x, &MEM32(sp + 4), 4); memcpy(&z, &MEM32(sp + 8), 4);
    y = MEMF(obj + 0x110);
    sub_0002F1B0_orig();
    h = (float)g_fp_stack[g_fp_top & 7];
    if (on && MEM32(0x9A8F04) && y > -236.517f && y < -100.0f) {      /* only what stands on the plane of the buildings */
        /* Placed objects do not move: one set of ground queries per object, asked
         * again as the camera comes nearer, because the land far from it is a coarse one
         * (a mission that opens on a cutscene elsewhere first sees all its houses so).
         * The lowest of the centre and four points around it, so that a
         * building on a slope is dug in instead of left hanging. */
        static struct { float x, z, g, far_; unsigned frame; } memo[4096];      /* by place: several houses can share an object */
        uint32_t a[2]; unsigned k, same; float away = hypotf(x - ds_eye[0], z - ds_eye[2]);
        memcpy(a, &MEM32(sp + 4), 8); k = (a[0] * 2654435761u ^ a[1] * 2246822519u) >> 20;
        same = memo[k].x == x && memo[k].z == z;
        if (!same || (ds_eye_frame - memo[k].frame > 30 && (away < 250 || away < 0.8f * memo[k].far_))) {
            static const float off[5][2] = { {0, 0}, {20, 0}, {-20, 0}, {0, 20}, {0, -20} };
            unsigned q; float lo = 1e30f;
            for (q = 0; q < 5; q++) {
                float t = ds_ground_height(x + off[q][0], z + off[q][1]);
                if (t < lo) lo = t;
            }
            memo[k].x = x; memo[k].z = z; 
            memo[k].frame = ds_eye_frame - (same ? 0 : k % 30);       /* not all in the same frame */
            memo[k].g = lo; memo[k].far_ = away;
        }
        g = memo[k].g;
        drop = g - (-236.517f);
        if (drop < 0.0f && drop > -400.0f && y > -236.517f && y < -100.0f)
            g_fp_stack[g_fp_top & 7] = (double)(h + drop);
        else drop = 0;
    }
    if (lg && (n++ % 499) == 0)
        fprintf(stderr, "[HLOG] query %u object %08X at %g %g %g -> %g, ground %g, drop %g\n", n, obj, x, y, z, h, g, drop);
}
void sub_0002EE50(void)
{
    static unsigned n;
    uint32_t ra = MEM32(g_esp);
    if (ra == 0x00217FE1u && getenv("DS_PLOG") && (n++ % 120) == 0) {
        uint32_t r[6] = { g_esi, g_edi, g_ebx, g_ebp, g_ecx, g_seh_ebp }; unsigned i, o; float x, z;
        memcpy(&x, &MEM32(g_esp + 4), 4); memcpy(&z, &MEM32(g_esp + 8), 4);
        fprintf(stderr, "[PLOG] x %g z %g esi %08X edi %08X ebx %08X ebp %08X ecx %08X\n", x, z, r[0], r[1], r[2], r[3], r[4]);
        for (i = 0; i < 3; i++)
            if (r[i] > 0x10000 && r[i] < 0x08000000)
                for (o = 0; o < 0x400; o += 4)
                    if (MEMF(r[i] + o) == x) fprintf(stderr, "[PLOG]   x found at reg %u + 0x%X (z at +0x20: %g, y at +0x10: %g)\n", i, o, MEMF(r[i] + o + 0x20), MEMF(r[i] + o + 0x10));
    }
    sub_0002EE50_orig();
}

/* The game's level loader (this + 0x69C = sub-level number). When the game
 * moves on to another level by itself (after a mission ends), loading it in
 * place leaves broken objects behind and freezes; DS_RESTART_ON_NEXT_LEVEL=1
 * starts the program over on that level instead, as the F1 menu does. */
extern void sub_000D4810_orig(void);
extern void nv2a_far_ground_allow(int on);
int ds_sublevel = -1;
extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
void sub_000D4810(void)
{
    static int on = -1, loads;
    uint32_t sub = MEM32(g_ecx + 0x69C);
    static const char *const names[8] = { "City and balloons", "AT-ST on the ground", "Empty level", "Sunset",
                                          "Night desert", "Shuttle (6)", "Shuttle (7)", "Shuttle (8)" };
    if (on < 0) on = getenv("DS_RESTART_ON_NEXT_LEVEL") != NULL;
    fprintf(stderr, "[DS] level load %d: sub-level %u\n", loads + 1, sub);
    ds_sublevel = (int)sub;
    nv2a_far_ground_allow(sub == 1);    /* the sheet of sand under the far buildings: only where the player walks */
    ds_campaign_level((int)sub, loads + 1);
    if (on && loads++ >= 1 && sub < 8) {
        char buf[32];
        if (sub) snprintf(buf, sizeof buf, "prototype01:%u", sub + 1); else buf[0] = 0;
        fprintf(stderr, "[DS] the game moves on to sub-level %u: starting over on it\n", sub);
        fflush(stderr);
        if (getenv("DS_MISSIONS")) {
            extern void xbox_FramebufferWindowOverlay(int, const char *, int, int, int, unsigned, int);
            __declspec(dllimport) void __stdcall Sleep(unsigned long);
            xbox_FramebufferWindowOverlay(0, "", 0, 0, 16, 0, 0);
            xbox_FramebufferWindowOverlay(1, "", 0, 0, 16, 0, 0);
            xbox_FramebufferWindowOverlay(3, "MISSION COMPLETE", 320, 170, 44, 0x7CFF6Au, 1);
            Sleep(5000);
        }
        xbox_FramebufferWindowRestart(buf, names[sub]);
    } else if (!on) loads++;
    /* DS_TEST_NEXT_LEVEL=1: exercise the restart on the first load (once: the
     * restarted program carries RECOMP_LOADING_TEXT). */
    if (getenv("DS_TEST_NEXT_LEVEL") && !getenv("RECOMP_LOADING_TEXT"))
        xbox_FramebufferWindowRestart("prototype01:2", names[1]);
    sub_000D4810_orig();
}


/* The game's accessor for player `ecx`: what it returns for player 0 leads
 * to that player's reference object (position at +0x260, +0x264, +0x268). */
extern void sub_00053480_orig(void);
uint32_t ds_player0;
void sub_00053480(void)
{
    uint32_t who = g_ecx;
    sub_00053480_orig();
    if (who == 0 && g_eax > 0x10000) ds_player0 = MEM32(g_eax + 4);
}

/* ---- Missions (an addition; DS_MISSIONS=1) -------------------------------
 * The prototype's levels have no goal. This gives them one, drawn over the
 * picture by the window presenter. Ticked from the game's vertical blank. */
extern void xbox_FramebufferWindowOverlay(int slot, const char *text, int x, int y, int px, unsigned rgb, int align);
extern uint32_t nv2a_pb_exec_flip_count(void);
extern int ds_sublevel;
extern uint32_t ds_player0;
__declspec(dllimport) unsigned long __stdcall GetTickCount(void);
__declspec(dllimport) void __stdcall Sleep(unsigned long);
extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
#define DS_YELLOW 0xFFD23Cu
#define DS_BLUE   0x9FD8FFu
#define DS_RED    0xFF5040u
#define DS_GREEN  0x7CFF6Au

/* side = dx * fz - dz * fx is positive on the left: the right of a heading
 * (fx, fz) is (-fz, fx) in this world (checked by steering both craft). */
#define DS_SIDE_POS "to your left"
#define DS_SIDE_NEG "to your right"
static void ds_mission_clear(void)
{
    int i;
    for (i = 0; i < 8; i++) xbox_FramebufferWindowOverlay(i, "", 0, 0, 16, 0, 0);
}

/* AT-ST level: a patrol through the city, checkpoint by checkpoint, then
 * hold the last one; against the clock. Positions are open ground between
 * the buildings of the level (world x, z). */
static void ds_mission_atst(unsigned long now)
{
    static const struct { float x, z; const char *title; } wp[4] = {
        { 11510, 5870, "ADVANCE ON THE CITY" },
        { 11240, 5980, "SWEEP THE WEST QUARTER" },
        { 11660, 6080, "SWEEP THE EAST QUARTER" },
        { 11540, 6680, "REACH THE NORTH GATE" } };
    static int stage = -1, test = -1; static unsigned long t0, hold_ms, last, end_at, stage_at;
    const unsigned long limit = 8 * 60 * 1000;
    uint32_t a = ds_atst; char buf[96]; float px, pz, dx, dz, dist; unsigned long left, dt;
    if (!a) return;
    px = MEMF(a + 0x8C0); pz = MEMF(a + 0x8E0);
    if (stage < 0) {
        if (MEMF(a + 0x8D0) > -200.0f) return;         /* not on the ground yet */
        stage = 0; t0 = now; last = now; stage_at = now;
        test = getenv("DS_MISSION_TEST") != NULL;     /* checkpoints pass by themselves */
    }
    dt = now - last; last = now;
    if (stage >= 6) {                                   /* over: message, then start a level */
        if (now >= end_at) {
            ds_mission_clear();
            if (stage == 6) xbox_FramebufferWindowRestart("prototype01:4", "Sunset");
            else            xbox_FramebufferWindowRestart("prototype01:2", "AT-ST on the ground");
            end_at = now + 60000;
        }
        return;
    }
    left = now - t0 >= limit ? 0 : limit - (now - t0);
    if (now - t0 < 6000) {
        xbox_FramebufferWindowOverlay(3, "IRON PATROL", 320, 190, 40, DS_YELLOW, 1);
        xbox_FramebufferWindowOverlay(4, "Secure the city on foot before the convoy arrives", 320, 238, 18, DS_BLUE, 1);
    } else {
        xbox_FramebufferWindowOverlay(3, "", 0, 0, 16, 0, 0);
        xbox_FramebufferWindowOverlay(4, "", 0, 0, 16, 0, 0);
    }
    if (!left) {
        stage = 7; end_at = now + 6000;
        ds_mission_clear();
        xbox_FramebufferWindowOverlay(3, "MISSION FAILED", 320, 170, 44, DS_RED, 1);
        xbox_FramebufferWindowOverlay(4, "The convoy arrived before the city was secure", 320, 222, 18, DS_BLUE, 1);
        return;
    }
    snprintf(buf, sizeof buf, "TIME %lu:%02lu", left / 60000, (left / 1000) % 60);
    xbox_FramebufferWindowOverlay(2, buf, 40, 100, 18, left < 60000 ? DS_RED : 0xFFFFFFu, 0);
    if (stage < 4) {
        float fx = MEMF(a + 0x8BC), fz = MEMF(a + 0x8DC), ahead, side; const char *dir;
        dx = wp[stage].x - px; dz = wp[stage].z - pz; dist = sqrtf(dx * dx + dz * dz);
        ahead = dx * fx + dz * fz; side = dx * fz - dz * fx;
        if (ahead > 0 && fabsf(side) < ahead * 0.27f) dir = "straight ahead";
        else if (ahead < 0 && fabsf(side) < -ahead * 0.27f) dir = "behind you";
        else dir = side > 0 ? DS_SIDE_POS : DS_SIDE_NEG;
        snprintf(buf, sizeof buf, "OBJECTIVE %d/5: %s", stage + 1, wp[stage].title);
        xbox_FramebufferWindowOverlay(0, buf, 40, 122, 22, DS_YELLOW, 0);
        snprintf(buf, sizeof buf, "Checkpoint %d m, %s", (int)dist, dir);
        xbox_FramebufferWindowOverlay(1, buf, 40, 148, 17, DS_BLUE, 0);
        if (dist < 30.0f || (test && now - stage_at > 4000)) {
            stage++; hold_ms = 0; stage_at = now;
            fprintf(stderr, "[MISSION] checkpoint %d reached after %lu s\n", stage, (now - t0) / 1000);
        }
    } else {
        dx = wp[3].x - px; dz = wp[3].z - pz; dist = sqrtf(dx * dx + dz * dz);
        xbox_FramebufferWindowOverlay(0, "OBJECTIVE 5/5: HOLD THE NORTH GATE", 40, 122, 22, DS_YELLOW, 0);
        if (dist < 60.0f || test) {
            hold_ms += test ? dt * 5 : dt;
            snprintf(buf, sizeof buf, "Hold position: %lu s", hold_ms >= 30000 ? 0 : (30000 - hold_ms + 999) / 1000);
            xbox_FramebufferWindowOverlay(1, buf, 40, 148, 17, DS_GREEN, 0);
        } else {
            snprintf(buf, sizeof buf, "Return to the gate: %d m", (int)dist);
            xbox_FramebufferWindowOverlay(1, buf, 40, 148, 17, DS_RED, 0);
        }
        if (hold_ms >= 30000) {
            stage = 6; end_at = now + 7000;
            ds_mission_clear();
            xbox_FramebufferWindowOverlay(3, "MISSION COMPLETE", 320, 170, 44, DS_GREEN, 1);
            snprintf(buf, sizeof buf, "City secured in %lu:%02lu", (now - t0) / 60000, ((now - t0) / 1000) % 60);
            xbox_FramebufferWindowOverlay(4, buf, 320, 222, 18, DS_BLUE, 1);
            fprintf(stderr, "[MISSION] complete after %lu s\n", (now - t0) / 1000);
        }
    }
}

/* Flight levels (sub-levels 3 to 7): a course of nav points laid out from
 * where the craft starts and the way it first flies (forward, right, in
 * world units; cruise speed is about 120 units a second), against the clock. */
static void ds_mission_flight(unsigned long now, int sub)
{
    static const struct { const char *name, *brief, *next, *next_label, *self, *self_label; int mirror; } lv[5] = {
        { "DUSK RECON",       "Fly the recon course before nightfall",   "prototype01:5", "Night desert", "prototype01:4", "Sunset", 0 },
        { "NIGHT RUN",        "Thread the nav points over the dunes",    "prototype01:6", "Shuttle (6)",  "prototype01:5", "Night desert", 1 },
        { "SHUTTLE TRIAL I",  "Take the shuttle around the test course", "prototype01:7", "Shuttle (7)",  "prototype01:6", "Shuttle (6)", 0 },
        { "SHUTTLE TRIAL II", "Same course, flown the other way",        "prototype01:8", "Shuttle (8)",  "prototype01:7", "Shuttle (7)", 1 },
        { "SHUTTLE TRIAL III", "Last run: a tighter clock",              "",              "City and balloons", "prototype01:8", "Shuttle (8)", 0 } };
    static const float course[6][2] = { { 2500, 0 }, { 4000, 1800 }, { 2500, 3600 }, { 0, 3600 }, { -1500, 1800 }, { 0, 0 } };
    static int stage = -2, test; static unsigned long t0, last, end_at, stage_at, head_at;
    static float sx, sz, fx, fz, lx, lz, hx, hz;
    uint32_t q = ds_player0; char buf[96]; float px, pz, dx, dz, dist, wx, wz;
    unsigned long limit = sub == 7 ? 150000 : 210000, left;
    const int k = sub - 3;
    if (!q || k < 0 || k > 4) return;
    px = MEMF(q + 0x260); pz = MEMF(q + 0x268);
    if (stage == -2) {
        if (nv2a_pb_exec_flip_count() < 90 || (px == 0 && pz == 0)) return;
        stage = -1; sx = px; sz = pz; head_at = now; test = getenv("DS_MISSION_TEST") != NULL;
        return;
    }
    if (stage == -1) {                                  /* which way it flies */
        dx = px - sx; dz = pz - sz; dist = sqrtf(dx * dx + dz * dz);
        if (now - head_at > 4000 && dist < 20.0f) { sx = px; sz = pz; head_at = now; return; }
        if (dist < 60.0f) return;
        fx = dx / dist; fz = dz / dist; hx = fx; hz = fz; lx = px; lz = pz;
        stage = 0; t0 = now; last = now; stage_at = now;
        return;
    }
    if (stage >= 6) {
        if (now >= end_at) {
            ds_mission_clear();
            if (stage == 6) xbox_FramebufferWindowRestart(lv[k].next, lv[k].next_label);
            else            xbox_FramebufferWindowRestart(lv[k].self, lv[k].self_label);
            end_at = now + 60000;
        }
        return;
    }
    if (now - last >= 250) {                            /* heading from the way it moved */
        dx = px - lx; dz = pz - lz; dist = sqrtf(dx * dx + dz * dz);
        if (dist > 5.0f) { hx = dx / dist; hz = dz / dist; }
        lx = px; lz = pz; last = now;
    }
    left = now - t0 >= limit ? 0 : limit - (now - t0);
    if (now - t0 < 6000) {
        xbox_FramebufferWindowOverlay(3, lv[k].name, 320, 190, 40, DS_YELLOW, 1);
        xbox_FramebufferWindowOverlay(4, lv[k].brief, 320, 238, 18, DS_BLUE, 1);
    } else {
        xbox_FramebufferWindowOverlay(3, "", 0, 0, 16, 0, 0);
        xbox_FramebufferWindowOverlay(4, "", 0, 0, 16, 0, 0);
    }
    if (!left) {
        stage = 7; end_at = now + 6000;
        ds_mission_clear();
        xbox_FramebufferWindowOverlay(3, "MISSION FAILED", 320, 170, 44, DS_RED, 1);
        xbox_FramebufferWindowOverlay(4, "Out of time", 320, 222, 18, DS_BLUE, 1);
        return;
    }
    snprintf(buf, sizeof buf, "TIME %lu:%02lu", left / 60000, (left / 1000) % 60);
    xbox_FramebufferWindowOverlay(2, buf, 40, 100, 18, left < 30000 ? DS_RED : 0xFFFFFFu, 0);
    {
        float cf = course[stage][0], cr = course[stage][1] * (lv[k].mirror ? -1.0f : 1.0f), ahead, side; const char *dir;
        wx = sx + fx * cf - fz * cr; wz = sz + fz * cf + fx * cr;     /* cr to the right */
        dx = wx - px; dz = wz - pz; dist = sqrtf(dx * dx + dz * dz);
        ahead = dx * hx + dz * hz; side = dx * hz - dz * hx;
        if (ahead > 0 && fabsf(side) < ahead * 0.27f) dir = "straight ahead";
        else if (ahead < 0 && fabsf(side) < -ahead * 0.27f) dir = "behind you";
        else dir = side > 0 ? DS_SIDE_POS : DS_SIDE_NEG;
        { static unsigned long lg_at; if (getenv("DS_MISSIONLOG") && now - lg_at >= 1000) { lg_at = now;
            fprintf(stderr, "[MISSION] nav %d: %d m, %s (heading %g %g)\n", stage + 1, (int)dist, dir, hx, hz); } }
        snprintf(buf, sizeof buf, "NAV POINT %d/6", stage + 1);
        xbox_FramebufferWindowOverlay(0, buf, 40, 122, 22, DS_YELLOW, 0);
        snprintf(buf, sizeof buf, "%d m, %s", (int)dist, dir);
        xbox_FramebufferWindowOverlay(1, buf, 40, 148, 17, DS_BLUE, 0);
        if (dist < 250.0f || (test && now - stage_at > 4000)) {
            stage++; stage_at = now;
            fprintf(stderr, "[MISSION] nav point %d reached after %lu s\n", stage, (now - t0) / 1000);
            if (stage == 6) {
                end_at = now + 7000;
                ds_mission_clear();
                xbox_FramebufferWindowOverlay(3, k == 4 ? "CAMPAIGN COMPLETE" : "MISSION COMPLETE", 320, 170, 44, DS_GREEN, 1);
                snprintf(buf, sizeof buf, "Course flown in %lu:%02lu", (now - t0) / 60000, ((now - t0) / 1000) % 60);
                xbox_FramebufferWindowOverlay(4, buf, 320, 222, 18, DS_BLUE, 1);
            }
        }
    }
}

void ds_mission_tick(void)
{
    static int on = -1, lg; static unsigned long last;
    unsigned long now;
    if (on < 0) { on = getenv("DS_MISSIONS") != NULL; lg = getenv("DS_MISSIONLOG") != NULL; }
    if (!on) return;
    now = GetTickCount();
    if (lg && ds_player0 && now - last >= 1000 && !ds_atst) {
        uint32_t q = ds_player0;
        last = now;
        fprintf(stderr, "[MISSION] t %lu flips %u player0 %08X pos %g %g %g\n", now, nv2a_pb_exec_flip_count(), q,
                MEMF(q + 0x260), MEMF(q + 0x264), MEMF(q + 0x268));
    }
    if (lg && ds_atst && ds_player0 && now - last >= 1000)
        fprintf(stderr, "[MISSION] player0 %08X pos %g %g %g\n", ds_player0, MEMF(ds_player0 + 0x260), MEMF(ds_player0 + 0x264), MEMF(ds_player0 + 0x268));
    if (lg && ds_atst && now - last >= 1000) {
        uint32_t a = ds_atst;
        last = now;
        fprintf(stderr, "[MISSION] t %lu flips %u pos %g %g %g fwd %g %g\n", now, nv2a_pb_exec_flip_count(),
                MEMF(a + 0x8C0), MEMF(a + 0x8D0), MEMF(a + 0x8E0), MEMF(a + 0x8BC), MEMF(a + 0x8DC));
    }
    if (ds_sublevel == 1) ds_mission_atst(now);
    else if (ds_sublevel >= 3 && ds_sublevel <= 7) ds_mission_flight(now, ds_sublevel);
    else if (ds_sublevel == 0 && nv2a_pb_exec_flip_count() > 30) {
        xbox_FramebufferWindowOverlay(0, "OBJECTIVE: DESTROY THE BALLOONS", 40, 122, 22, DS_YELLOW, 0);
        xbox_FramebufferWindowOverlay(1, "Shoot down every balloon over the city", 40, 148, 17, DS_BLUE, 0);
    }
}


/* ---- Player craft override (an addition; DS_CRAFT=<id>) -------------------
 * sub_002A9500(ecx = player, edx = craft id, stack: flag byte) stores the
 * craft a player will fly (table at 0x5D7128: 0 X-wing, 1 B-wing, 2 A-wing,
 * 5 Y-wing, 10 TIE, 11 interceptor, 12 bomber, 13 hunter, 14 TIE advanced,
 * 16 shuttle, 18 Slave I, 26 AT-ST, 27 AT-PT ...). DS_CRAFT replaces the id
 * for player 0 at the source, so every reader sees the same craft. */
extern void sub_002A9500_orig(void);
extern char *getenv(const char *);
extern int atoi(const char *);
extern int printf(const char *, ...);
int ds_craft_override = -2;
void sub_002A9500(void)
{
    if (ds_craft_override == -2) { const char *e = getenv("DS_CRAFT"); ds_craft_override = (e && *e) ? atoi(e) : -1; }
    if (ds_craft_override >= 0 && g_ecx == 0 && g_edx != 0x33) {
        printf("[DS] player craft id %u replaced by %d\n", g_edx, ds_craft_override);
        g_edx = (uint32_t)ds_craft_override;
    }
    sub_002A9500_orig();
}


/* ---- Lines of text drawn by the game's own text system (an addition) ------
 * DS_GAMETEXT=1. shading_Text.cpp: a tText is 0x6C bytes (constructor
 * sub_0006D870(this, -1, 1), destructor sub_0006EC80) and registers itself
 * with the text system, which draws it. The profile's "Prestige:%d" line
 * (playerProfile.cpp, object at 0x9EBB78, text at +0x1C) is made in
 * sub_002B0ED0, refreshed each frame in sub_002B0D10 and dropped in
 * sub_002B0FE0. The lines below are made, refreshed and dropped at the same
 * three places, in the same font (FranklinGotCdITC_24_400_N). */
#include <string.h>
extern void sub_002B0ED0_orig(void);
extern void sub_002B0FE0_orig(void);
extern void sub_002B0D10_orig(void);
extern void sub_0001AA00(void);     /* gsys malloc: ecx name, edx line, (size, flags) */
extern void sub_0001AAA0(void);     /* gsys free: ecx block */
extern void sub_0006D870(void);     /* tText constructor */
extern void sub_0006EC80(void);     /* tText destructor */
extern void sub_0006DD00(void);     /* position (x, y), 0..1 of the screen */
extern void sub_0006DE10(void);     /* justification */
extern void sub_0006DF90(void);     /* scale */
extern void sub_0006DFB0(void);     /* font */
extern void sub_0006EDD0(void);     /* text (const char *) */
extern void sub_000BE4B0(void);     /* font by name (ecx) */
extern void sub_0006DF40(void);     /* colour (index, r, g, b, a) */

#include "ds_game.h"
static uint32_t ds_line[DS_LINES];
char ds_line_text[DS_LINES][160];
static char ds_line_shown[DS_LINES][160];
static int ds_gametext = -1;
void (*ds_frame_hook)(void);

/* Call a game function: ecx, edx, then stack arguments (first one lowest). */
uint32_t ds_call(void (*fn)(void), uint32_t c, uint32_t d, int n, const uint32_t *a)
{
    uint32_t sp = g_esp, eax0 = g_eax, ecx0 = g_ecx, edx0 = g_edx, r; int i;
    for (i = n - 1; i >= 0; i--) PUSH32(g_esp, a[i]);
    PUSH32(g_esp, 0);                           /* return address */
    g_ecx = c; g_edx = d;
    fn();
    r = g_eax;
    g_esp = sp; g_eax = eax0; g_ecx = ecx0; g_edx = edx0;
    return r;
}
static uint32_t ds_fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

uint32_t ds_line_new(float x, float y, int justify, float scale)
{
    uint32_t a[5], p, t, font;
    a[0] = 0x70; a[1] = 0;
    p = ds_call(sub_0001AA00, 0x512768, 0xFFFFFFFFu, 2, a);
    if (p < 0x10000) return 0;
    MEM32(p) = 1; t = p + 4;
    a[0] = 0xFFFFFFFFu; a[1] = 1; ds_call(sub_0006D870, t, 0, 2, a);
    a[0] = ds_fbits(x); a[1] = ds_fbits(y); ds_call(sub_0006DD00, t, 0, 2, a);
    a[0] = (uint32_t)justify; ds_call(sub_0006DE10, t, 0, 1, a);
    MEM8(t + 1) = 0;                            /* hidden until it has text */
    a[0] = ds_fbits(scale); ds_call(sub_0006DF90, t, 0, 1, a);
    font = ds_call(sub_000BE4B0, 0x538424, 0, 0, a);
    a[0] = font; ds_call(sub_0006DFB0, t, 0, 1, a);
    return t;
}

void ds_line_set(uint32_t t, const char *s)
{
    uint32_t sp = g_esp, buf, a[1]; int i, n = (int)strlen(s);
    if (n > 150) n = 150;
    g_esp -= 0x100; buf = g_esp;
    for (i = 0; i < n; i++) MEM8(buf + i) = (uint8_t)s[i];
    MEM8(buf + n) = 0;
    a[0] = buf; ds_call(sub_0006EDD0, t, 0, 1, a);
    g_esp = sp;
}

void ds_line_free(uint32_t t)
{
    ds_call(sub_0006EC80, t, 0, 0, 0);
    ds_call(sub_0001AAA0, t - 4, 0, 0, 0);
}

void sub_002B0ED0(void)
{
    int i;
    sub_002B0ED0_orig();
    if (ds_gametext < 0) ds_gametext = (getenv("DS_GAMETEXT") || ds_campaign_on()) ? 1 : 0;
    if (!ds_gametext || ds_line[0]) return;
    {
        /* x, y, justification, scale for each line; DS_GAMETEXT_POS<n>="x,y,j,s" overrides */
        static float def[DS_LINES][4] = {
            {0.5f, 0.815f, 2, 0.6f},    /* 0: radio, first of two lines */
            {0.5f, 0.24f, 2, 0.85f},    /* 1: title */
            {0.5f, 0.32f, 2, 0.6f},     /* 2: under the title */
            {0.52f, 0.42f, 3, 0.6f}, {0.52f, 0.47f, 3, 0.6f}, {0.52f, 0.52f, 3, 0.6f},      /* 3..8: labels, right-justified */
            {0.52f, 0.57f, 3, 0.6f}, {0.52f, 0.62f, 3, 0.6f}, {0.52f, 0.67f, 3, 0.6f},
            {0.56f, 0.42f, 0, 0.6f}, {0.56f, 0.47f, 0, 0.6f}, {0.56f, 0.52f, 0, 0.6f},      /* 9..14: values */
            {0.56f, 0.57f, 0, 0.6f}, {0.56f, 0.62f, 0, 0.6f}, {0.56f, 0.67f, 0, 0.6f},
            {0.5f, 0.75f, 2, 0.8f},     /* 15: medal */
            {0.5f, 0.10f, 2, 0.6f},     /* 16: clock */
            {0.5f, 0.865f, 2, 0.6f} };  /* 17: radio, the line above "Prestige" */
        for (i = 0; i < DS_LINES; i++) {
            char key[32]; const char *e; unsigned c[4]; uint32_t a[5]; int k;
            sprintf(key, "DS_GAMETEXT_POS%d", i);
            e = getenv(key);
            if (e) sscanf(e, "%f,%f,%f,%f", &def[i][0], &def[i][1], &def[i][2], &def[i][3]);
            ds_line[i] = ds_line_new(def[i][0], def[i][1], (int)def[i][2], def[i][3]);
            ds_line_shown[i][0] = 0;
            sprintf(key, "DS_GAMETEXT_COL%d", i);
            e = getenv(key);
            if (e && ds_line[i] && sscanf(e, "%u,%u,%u,%u", &c[0], &c[1], &c[2], &c[3]) == 4)
                for (k = 0; k < 4; k++) { a[0] = k; a[1] = c[0]; a[2] = c[1]; a[3] = c[2]; a[4] = c[3]; ds_call(sub_0006DF40, ds_line[i], 0, 5, a); }
            if (getenv("DS_GAMETEXT_LOG")) fprintf(stderr, "[DS] game text line %d at %08X (%g, %g) justification %d scale %g\n", i, ds_line[i], def[i][0], def[i][1], (int)def[i][2], def[i][3]);
        }
        fflush(stderr);
    }
}

void ds_line_colour(int line, unsigned r, unsigned g, unsigned b)
{
    uint32_t a[5]; int k;
    if (line < 0 || line >= DS_LINES || !ds_line[line]) return;
    for (k = 0; k < 4; k++) { a[0] = k; a[1] = r; a[2] = g; a[3] = b; a[4] = 255; ds_call(sub_0006DF40, ds_line[line], 0, 5, a); }
}

/* The lines leave the screen until the next frame of play shows them again:
 * for the pause menu, which the game draws over a frozen picture. */
void ds_lines_hide(void)
{
    int i;
    for (i = 0; i < DS_LINES; i++) if (ds_line[i]) MEM8(ds_line[i] + 1) = 0;
}

void sub_002B0FE0(void)
{
    int i;
    for (i = 0; i < DS_LINES; i++) if (ds_line[i]) {
        ds_line_free(ds_line[i]);
        ds_line[i] = 0;
    }
    sub_002B0FE0_orig();
}

extern volatile int ds_cut_active;
void sub_002B0D10(void)
{
    uint32_t prof = g_ecx, pt; int i, vis;
    sub_002B0D10_orig();
    if (ds_frame_hook) ds_frame_hook();
    { extern void ds_balloon_tick(void); ds_balloon_tick(); }
    if (ds_gametext != 1 || !ds_line[0]) return;
    for (i = 0; i < DS_LINES; i++) {            /* DS_GAMETEXT_TEST<n>: a fixed line, for looking at the layout */
        char key[32]; const char *e;
        sprintf(key, "DS_GAMETEXT_TEST%d", i);
        e = getenv(key);
        if (e) { strncpy(ds_line_text[i], e, sizeof ds_line_text[i] - 1); ds_line_text[i][sizeof ds_line_text[i] - 1] = 0; }
    }
    {   /* DS_STATLOG=1: the game's own mission statistics, every 5 s of play */
        static int on = -1; static unsigned n;
        if (on < 0) on = getenv("DS_STATLOG") ? 1 : 0;
        if (on && (n++ % 300) == 0) {
            uint32_t st = MEM32(0x67FA68);
            if (st > 0x10000)
                fprintf(stderr, "[STAT] frame %u dt %g lives %u | shots %u+%u hits %u | enemies %u killed %u | friends %u lost %u | lives lost %u | time %.1f | frozen %u | prestige %d\n",
                        n, MEMF(0x6BA7E8), MEM32(0x9BCE00), MEM32(st + 4), MEM32(st + 8), MEM32(st + 0x10), MEM32(st + 0x14), MEM32(st + 0x18),
                        MEM32(st + 0x1C), MEM32(st + 0x20), MEM32(st + 0x24), MEMF(st + 0x28), MEM8(st), (int)MEM32(prof + 4));
            fflush(stderr);
        }
    }
    pt = MEM32(prof + 0x1C);
    vis = pt > 0x10000 ? MEM8(pt + 1) : 0;
    /* uiGamePause.cpp: START was pressed (byte 0x9ED572) or the pause menu is
     * up (0x9ED571). The game slows to a stop over a few frames before the
     * menu opens, and the picture it stops on stays behind the menu: the lines
     * go at once, so that they are not in it. */
    if (ds_cut_active) { if (pt > 0x10000) MEM8(pt + 1) = 0; vis = 1; }    /* a cutscene: the mission's lines, without "Prestige" */
    if (MEM8(0x9ED571) || MEM8(0x9ED572)) vis = 0;
    {   /* DS_HIDE_HUD=1: the game's own "no HUD" switch (sub_000C35A0 reads it), for clean pictures */
        static int hide = -1; if (hide < 0) hide = getenv("DS_HIDE_HUD") != 0;
        if (hide) { MEM8(0x9B494F) = 1; vis = 0; }
    }
    for (i = 0; i < DS_LINES; i++) {
        if (!ds_line[i]) continue;
        if (strcmp(ds_line_text[i], ds_line_shown[i])) {
            ds_line_set(ds_line[i], ds_line_text[i]);
            strcpy(ds_line_shown[i], ds_line_text[i]);
        }
        MEM8(ds_line[i] + 1) = (vis && ds_line_text[i][0]) ? 1 : 0;
    }
}

/* ---- What dies (an addition) ----------------------------------------------
 * sub_0024BD20(this = 0x67FA68, object, its level record, attacker) is the
 * game's own kill credit: it runs when something is destroyed, counts the
 * kill for the player who did it ([this + player*4] + 0x18) and adds the
 * record's prestige to the profile. The record is the object's entry in the
 * level's `dat` section: type at +0, serial number at +4. Team at
 * object + 0xD0, "already credited" is bit 0x400000 of object + 0x13C. */
extern void sub_0024BD20_orig(void);
unsigned ds_kill_count, ds_kill_by_player;
void (*ds_kill_hook)(uint32_t obj, uint32_t type, uint32_t serial, uint32_t team, int by_player);
void sub_0024BD20(void)
{
    static int logon = -1;
    uint32_t obj = MEM32(g_esp + 4), dat = MEM32(g_esp + 8), att = MEM32(g_esp + 12);
    uint32_t st0 = MEM32(0x67FA68), k0 = st0 > 0x10000 ? MEM32(st0 + 0x18) : 0, k1;
    uint32_t fl = obj > 0x10000 ? MEM32(obj + 0x13C) : 0, team = obj > 0x10000 ? MEM32(obj + 0xD0) : 0;
    uint32_t type = dat > 0x10000 ? MEM16(dat) : 0xFFFF, serial = dat > 0x10000 ? MEM32(dat + 4) : 0xFFFFFFFFu;
    int game_on = MEM32(0x9EB95C) != 0;
    sub_0024BD20_orig();
    k1 = st0 > 0x10000 ? MEM32(st0 + 0x18) : 0;
    if (logon < 0) logon = getenv("DS_KILLLOG") ? 1 : 0;
    if (logon) { fprintf(stderr, "[KILL] object %08X type %u serial %u team %u flags %08X attacker %08X by player %d%s\n",
                         obj, type, serial, team, fl, att, k1 != k0, (fl & 0x400000u) ? " (already credited)" : ""); fflush(stderr); }
    if (game_on && type == 70) { extern int ds_balloon_down; ds_balloon_down = 60 * 30; }
    if (!game_on || (fl & 0x400000u)) return;
    ds_kill_count++;
    if (k1 != k0) ds_kill_by_player++;
    if (ds_kill_hook) ds_kill_hook(obj, type, serial, team, k1 != k0);
}

/* ---- Damage (probe and test tool) ------------------------------------------
 * sub_0010A2E0(this = the object's damage handler, hit, bool *out): this+4 =
 * the WObject, this+8 = its level record; hit+4 = attacker's object id,
 * hit+0xC = kind of weapon, hit+0x14 = damage. Hit points at object+0xD4
 * (maximum at +0xD8), position at object+0x88. */
extern void sub_0010A2E0_orig(void);
void sub_0010A2E0(void)
{
    static int logon = -1; static unsigned n;
    uint32_t c = g_ecx, hit = MEM32(g_esp + 4);
    if (logon < 0) logon = getenv("DS_HITLOG") ? atoi(getenv("DS_HITLOG")) : 0;
    if (c > 0x10000 && MEM32(c + 4) > 0x10000) ds_note_handler(MEM32(c + 4), c);
    if (logon && n < (unsigned)logon && c > 0x10000 && hit > 0x10000) {
        uint32_t obj = MEM32(c + 4), dat = MEM32(c + 8), o; char back[128] = ""; int bl = 0;
        n++;
        for (o = 0; o < 0x400 && obj > 0x10000; o += 4) if (MEM32(obj + o) == c) bl += sprintf(back + bl, " +0x%X", o);
        for (o = 0; o < 0x400 && obj > 0x10000 && dat; o += 4) if (MEM32(obj + o) == dat) bl += sprintf(back + bl, " dat@+0x%X", o);
        fprintf(stderr, "[HIT] handler %08X vtbl %08X object %08X id %08X dat %08X type %u serial %u hp %d/%d team %u pos %.0f %.0f %.0f | hit: %08X %08X %08X kind %u %u dmg %d %08X | back:%s\n",
                c, MEM32(c), obj, obj > 0x10000 ? MEM32(obj + 4) : 0, dat, dat > 0x10000 ? MEM16(dat) : 0, dat > 0x10000 ? MEM32(dat + 4) : 0,
                obj > 0x10000 ? (int)MEM32(obj + 0xD4) : 0, obj > 0x10000 ? (int)MEM32(obj + 0xD8) : 0, obj > 0x10000 ? MEM32(obj + 0xD0) : 0,
                obj > 0x10000 ? MEMF(obj + 0x88) : 0, obj > 0x10000 ? MEMF(obj + 0x8C) : 0, obj > 0x10000 ? MEMF(obj + 0x90) : 0,
                MEM32(hit), MEM32(hit + 4), MEM32(hit + 8), MEM32(hit + 0xC), MEM32(hit + 0x10), (int)MEM32(hit + 0x14), MEM32(hit + 0x18), back);
        if (MEM32(hit + 4) != 0xFFFFFFFFu) {
            extern void sub_000C5EB0(void);
            uint32_t at = ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0);
            if (at > 0x10000) fprintf(stderr, "[HIT]   attacker object %08X vtable %08X team %u flags %08X hp %d\n", at, MEM32(at), MEM32(at + 0xD0), MEM32(at + 0x13C), (int)MEM32(at + 0xD4));
        }
        fflush(stderr);
    }
    {   /* DS_HITSTATS=<secs>: who hits whom, by object type (-1 = no record: the player's craft, a bolt's owner gone), every so often */
        static int on = -1; static float period, next; static struct { short a, v, kind; unsigned n; int dmg; } tab[256]; static int nt;
        if (on < 0) { const char *e = getenv("DS_HITSTATS"); on = e != 0; period = e ? (float)atof(e) : 0; if (period < 1) period = 20; }
        if (on && c > 0x10000 && hit > 0x10000) {
            extern void sub_000C5EB0(void);
            uint32_t obj = MEM32(c + 4), st = MEM32(0x67FA68), at = MEM32(hit + 4) != 0xFFFFFFFFu ? ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0) : 0;
            int ty = at > 0x10000 ? ((MEM32(at + 0x13C) & 0x4000u) ? 9999 : ds_object_type(at, 0)) : -2, tv = obj > 0x10000 ? ((MEM32(obj + 0x13C) & 0x4000u) ? 9999 : ds_object_type(obj, 0)) : -2, k;
            float now = st > 0x10000 ? MEMF(st + 0x28) : 0;
            for (k = 0; k < nt; k++) if (tab[k].a == ty && tab[k].v == tv && tab[k].kind == (short)MEM32(hit + 0xC)) break;
            if (k == nt && nt < 256) { tab[k].a = (short)ty; tab[k].v = (short)tv; tab[k].kind = (short)MEM32(hit + 0xC); tab[k].n = 0; tab[k].dmg = 0; nt++; }
            if (k < nt) { tab[k].n++; tab[k].dmg += (int)MEM32(hit + 0x14); }
            if (now >= next) {
                next = now + period;
                fprintf(stderr, "[HITSTATS] t %.0f (attacker>victim kind: hits/damage; 9999 = the player):", now);
                for (k = 0; k < nt; k++) fprintf(stderr, " %d>%d k%d:%u/%d", tab[k].a, tab[k].v, tab[k].kind, tab[k].n, tab[k].dmg);
                fprintf(stderr, "\n"); fflush(stderr);
            }
        }
    }
    {   /* DS_HITLOG_PLAYER=1: who hits player 0's craft */
        static int pl = -1; uint32_t obj = c > 0x10000 ? MEM32(c + 4) : 0;
        if (pl < 0) pl = getenv("DS_HITLOG_PLAYER") != 0;
        if (pl && hit > 0x10000 && obj > 0x10000 && (MEM32(obj + 0x13C) & 0x4000u)) {
            extern void sub_000C5EB0(void);
            uint32_t at = MEM32(hit + 4) != 0xFFFFFFFFu ? ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0) : 0, ser = 0; int ty = at > 0x10000 ? ds_object_type(at, &ser) : -1;
            fprintf(stderr, "[HITPLAYER] hp %d kind %u dmg %d from type %d serial %d team %u at %.0f %.0f %.0f (player at %.0f %.0f %.0f)\n", (int)MEM32(obj + 0xD4), MEM32(hit + 0xC), (int)MEM32(hit + 0x14), ty, (int)ser,
                    at > 0x10000 ? MEM32(at + 0xD0) : 0, at > 0x10000 ? MEMF(at + 0x88) : 0, at > 0x10000 ? MEMF(at + 0x8C) : 0, at > 0x10000 ? MEMF(at + 0x90) : 0, MEMF(obj + 0x88), MEMF(obj + 0x8C), MEMF(obj + 0x90));
            fflush(stderr);
        }
    }
    if (c > 0x10000 && hit > 0x10000 && !ds_campaign_hit(MEM32(c + 4), MEM32(c + 8), hit)) {
        uint32_t out = MEM32(g_esp + 8);        /* as when the game refuses friendly fire */
        if (out) MEM8(out) = 0;
        g_eax = 0xFFFFFFFFu; g_esp += 12;       /* ret 8 */
        return;
    }
    if (c > 0x10000 && hit > 0x10000) { extern uint32_t ds_campaign_hull(uint32_t); g_ecx = ds_campaign_hull(c); }
    sub_0010A2E0_orig();
}


/* ---- Hooks for the campaign (additions) -----------------------------------
 * level.cpp: sub_000D46D0(this = level, number, flag) is how a level's script
 * asks for another sub-level (the city does, once its balloons are down).
 * playerManager.cpp: sub_002A8AA0(ecx = a player's record) runs when that
 * player's craft is destroyed; it takes a life (sub_000D0480; lives at
 * 0x9BCE00 + 4 * player) and counts it in the statistics.
 * sub_00021F00(fmt, ...) prints a line with the debug font ("mem:..." and
 * the text of failed asserts); DS_HIDE_DEBUG_TEXT=1 keeps them off screen. */
extern void sub_000D46D0_orig(void);
extern void sub_002A8AA0_orig(void);
extern void sub_00021F00_orig(void);
void sub_000D46D0(void)
{
    int number = (int)MEM32(g_esp + 4);
    fprintf(stderr, "[DS] the level's script asks for sub-level %d\n", number); fflush(stderr);
    if (ds_campaign_script_goto(number)) { g_esp += 12; return; }      /* ret 8 */
    sub_000D46D0_orig();
}
void sub_002A8AA0(void)
{
    uint32_t rec = g_ecx, craft = rec > 0x10000 ? MEM32(rec + 0x14) : 0;
    uint32_t who = craft > 0x10000 ? MEM32(craft + 0x2C0) : 0;
    int lives = who < 2 ? (int)MEM32(0x9BCE00 + 4 * who) : -1;
    sub_002A8AA0_orig();
    fprintf(stderr, "[DS] player %u destroyed, lives before %d, now %d\n", who, lives, who < 2 ? (int)MEM32(0x9BCE00 + 4 * who) : -1); fflush(stderr);
    if (who == 0) ds_campaign_player_destroyed(lives);
}
void sub_00021F00(void)
{
    static int hide = -1;
    if (hide < 0) hide = (getenv("DS_HIDE_DEBUG_TEXT") || ds_campaign_on()) && !getenv("DS_SHOW_DEBUG_TEXT") ? 1 : 0;
    if (hide) { g_eax = 0; g_esp += 4; return; }                        /* cdecl: the caller drops the arguments */
    sub_00021F00_orig();
}


/* playerManager.cpp: sub_002AAF60(player) = the player's team (1 Rebel, 2
 * Imperial), read from the level's player start. The prototype's sunset
 * level puts the player on the Rebel side although its X-wings are named
 * "nme" and its TIEs "fnd"; DS_TEAM=<n> or a mission can say otherwise.
 * sub_00109E10(this = damage handler, record) sets an object up from its
 * record in the level (team, hit points...): a mission may change the record
 * first (ds_campaign_record). */
extern void sub_002AAF60_orig(void);
extern void sub_00109E10_orig(void);
int ds_team_override;
void sub_002AAF60(void)
{
    static int env = -1; uint32_t who = MEM32(g_esp + 4);
    if (env < 0) env = getenv("DS_TEAM") ? atoi(getenv("DS_TEAM")) : 0;
    if (who == 0 && (env > 0 || ds_team_override > 0)) { g_eax = (uint32_t)(env > 0 ? env : ds_team_override); g_esp += 8; return; }
    sub_002AAF60_orig();
}
void sub_00109E10(void)
{
    uint32_t dat = MEM32(g_esp + 4);
    if (dat > 0x10000) ds_campaign_record(dat);
    sub_00109E10_orig();
}


/* level.cpp: sub_000D4A10(this = level, success, stay) ends the level: the
 * player manager calls it with success = 0 when the last craft is lost. In a
 * campaign mission the results card comes first, then the mission restarts. */
extern void sub_000D4A10_orig(void);
void sub_000D4A10(void)
{
    int success = MEM8(g_esp + 4), stay = MEM8(g_esp + 8);
    fprintf(stderr, "[DS] the game ends the level: success %d, stay %d\n", success, stay); fflush(stderr);
    if (ds_campaign_level_end(success)) { g_esp += 12; return; }       /* ret 8 */
    sub_000D4A10_orig();
}


/* gameHub.cpp: sub_00014740(cl) = gamehubRequestEnd(): the game leaves the
 * level (after sub_000D4A10, or from its menus). When a campaign mission has
 * just taken over the end of the level, the game keeps running instead. */
extern void sub_00014740_orig(void);
void sub_00014740(void)
{
    fprintf(stderr, "[DS] the game asks to leave the level (flag %u)\n", g_ecx & 0xFF); fflush(stderr);
    if (ds_campaign_keep_running()) { g_esp += 4; return; }
    sub_00014740_orig();
}


/* playerManager.cpp: sub_002ACF30(this) creates the players the level asked
 * for (count at this + 0x4104) through sub_002AC510(this, player, craft),
 * which counts them at this + 0x40FC. DS_PLAYERLOG=1 logs both. */
extern void sub_002ACF30_orig(void);
extern void sub_002AC510_orig(void);
void sub_002ACF30(void)
{
    uint32_t pm = g_ecx, lv = MEM32(0x6B8E48);
    if (getenv("DS_PLAYERLOG")) { fprintf(stderr, "[DS] creating the players: wanted %u, there %u, level %08X flags %u %u %u, players of the level %u\n", MEM32(pm + 0x4104), MEM32(pm + 0x40FC),
        lv, lv ? MEM8(lv + 0x6A8) : 0, lv ? MEM8(lv + 0x6A9) : 0, lv ? MEM8(lv + 0x6AA) : 0, lv ? MEM32(lv + 0x110) : 0); fflush(stderr); }
    sub_002ACF30_orig();
    if (getenv("DS_PLAYERLOG")) { fprintf(stderr, "[DS] players created: %u\n", MEM32(pm + 0x40FC)); fflush(stderr); }
}
void sub_002AC510(void)
{
    uint32_t pm = g_ecx, who = MEM32(g_esp + 4), craft = MEM32(g_esp + 8);
    if (getenv("DS_PLAYERLOG")) { fprintf(stderr, "[DS] create player %u with craft %u (there: %u)\n", who, craft, MEM32(pm + 0x40FC)); fflush(stderr); }
    sub_002AC510_orig();
    if (getenv("DS_PLAYERLOG")) { fprintf(stderr, "[DS] player %u created, count %u, start record %08X\n", who, MEM32(pm + 0x40FC), who < 2 ? MEM32(pm + 4 + who * 0x207C + 0x2C) : 0); fflush(stderr); }
}


/* l3d.cpp: sub_000F2850() lists the records of the level that was just loaded
 * (the ones to create at once, the ones that wait). Nothing exists yet: this
 * is where a mission changes records and holds objects back for later. */
extern void sub_000F2850_orig(void);
void sub_000F2850(void)
{
    sub_000F2850_orig();
    ds_campaign_world();
}

/* sub_000C6800(this = object, amount, which) adds to an object's hit points
 * (which = 0) or to its shields. DS_HPLOG=1 logs every change to player 0's
 * craft with the address it was called from. */
extern void sub_000C6800_orig(void);
void sub_000C6800(void)
{
    static int on = -1; static uint32_t seen; static int last;
    if (on < 0) { const char *e = getenv("DS_HPLOG"); on = e ? atoi(e) : 0; }
    if (on) {
        uint32_t st = MEM32(0x67FA68), p = ds_player0; float now = st > 0x10000 ? MEMF(st + 0x28) : 0.0f;
        if (p > 0x10000 && (p != seen || (int)MEM32(p + 0xD4) != last)) {       /* the player's own count moved since the last call here */
            if (p == seen) fprintf(stderr, "[HP] t %.2f: player %08X went %d -> %d before this call\n", now, p, last, (int)MEM32(p + 0xD4));
            seen = p; last = (int)MEM32(p + 0xD4);
        }
        if (g_ecx > 0x10000 && (int)MEM32(g_esp + 4) < 0 && (on > 1 || (MEM32(g_ecx + 0x13C) & 0x4000u) || (p && g_ecx - p < 0x4000u))) {
            fprintf(stderr, "[HP] t %.2f: %+d %s to %08X (type %d, flags %08X, player %08X), called from %08X, had %d of %d\n", now, (int)MEM32(g_esp + 4),
                    MEM32(g_esp + 8) ? "shield" : "hit points", g_ecx, ds_object_type(g_ecx, 0), MEM32(g_ecx + 0x13C), p, MEM32(g_esp), (int)MEM32(g_ecx + 0xD4), (int)MEM32(g_ecx + 0xD8));
            fflush(stderr);
        }
    }
    sub_000C6800_orig();
    if (on && ds_player0 > 0x10000 && ds_player0 == seen && (int)MEM32(ds_player0 + 0xD4) != last) {
        fprintf(stderr, "[HP] player %08X went %d -> %d in this call (this = %08X, from %08X)\n", seen, last, (int)MEM32(seen + 0xD4), g_ecx, 0u); fflush(stderr);
        last = (int)MEM32(seen + 0xD4);
    }
}

/* sub_000C66C0(this = object, value, which) sets an object's hit points (or
 * shields), no higher than its maximum. DS_HPLOG=1 logs each loss of player
 * 0's craft with the address it was called from. */
extern void sub_000C66C0_orig(void);
void sub_000C66C0(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("DS_HPLOG"); on = e ? atoi(e) : 0; }
    if (on && g_ecx > 0x10000 && (MEM32(g_ecx + 0x13C) & 0x4000u) && !MEM32(g_esp + 8) && (int)MEM32(g_esp + 4) < (int)MEM32(g_ecx + 0xD4)) {
        uint32_t st = MEM32(0x67FA68);
        fprintf(stderr, "[HP] t %.2f: player's craft %08X set to %d from %d, called from %08X; stack %08X %08X %08X %08X %08X %08X\n", st > 0x10000 ? MEMF(st + 0x28) : 0.0f, g_ecx,
                (int)MEM32(g_esp + 4), (int)MEM32(g_ecx + 0xD4), MEM32(g_esp), MEM32(g_esp + 12), MEM32(g_esp + 16), MEM32(g_esp + 20), MEM32(g_esp + 24), MEM32(g_esp + 28), MEM32(g_esp + 32));
        fflush(stderr);
    }
    sub_000C66C0_orig();
}

/* sub_0024D2C0(this = a player's craft, hit, flags, x): the player's own way of
 * taking a hit (the hit has the same layout as for everything else: +4 the
 * attacker's id, +0xC kind, +0x14 damage). DS_HITLOG_PLAYER=1 logs who hits
 * player 0. */
extern void sub_0024D2C0_orig(void);
void sub_0024D2C0(void)
{
    static int pl = -1; uint32_t obj = g_ecx, hit = MEM32(g_esp + 4);
    if (pl < 0) pl = getenv("DS_HITLOG_PLAYER") != 0;
    if (pl && hit > 0x10000 && obj > 0x10000) {
        extern void sub_000C5EB0(void);
        uint32_t st = MEM32(0x67FA68), at = MEM32(hit + 4) != 0xFFFFFFFFu ? ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0) : 0, ser = 0; int ty = at > 0x10000 ? ds_object_type(at, &ser) : -1;
        extern uint32_t ds_player_body; uint32_t b = ds_player_body > 0x10000 ? ds_player_body : obj;
        fprintf(stderr, "[HITPLAYER] t %.1f hp %d kind %u dmg %d from type %d serial %d team %u at %.0f %.0f %.0f (player at %.0f %.0f %.0f)\n", st > 0x10000 ? MEMF(st + 0x28) : 0.0f,
                (int)MEM32(b + 0xD4), MEM32(hit + 0xC), (int)MEM32(hit + 0x14), ty, (int)ser,
                at > 0x10000 ? MEM32(at + 0xD0) : 0, at > 0x10000 ? MEMF(at + 0x88) : 0, at > 0x10000 ? MEMF(at + 0x8C) : 0, at > 0x10000 ? MEMF(at + 0x90) : 0, MEMF(b + 0x88), MEMF(b + 0x8C), MEMF(b + 0x90));
        fflush(stderr);
    }
    if (hit > 0x10000 && obj > 0x10000 && MEM32(hit + 4) != 0xFFFFFFFFu) {
        /* a mission may take the sting out of a hit (fire from the player's own side) */
        extern void sub_000C5EB0(void); extern int ds_campaign_player_dmg(uint32_t attacker, int kind, int dmg);
        uint32_t at = ds_call(sub_000C5EB0, MEM32(hit + 4), 0, 0, 0); int d = (int)MEM32(hit + 0x14), nd = ds_campaign_player_dmg(at, (int)MEM32(hit + 0xC), d);
        if (nd != d) {
            MEM32(hit + 0x14) = (uint32_t)nd;
            sub_0024D2C0_orig();
            MEM32(hit + 0x14) = (uint32_t)d;
            return;
        }
    }
    sub_0024D2C0_orig();
}

/* For the freeze watchdog (main.c): the state of what has frozen the game
 * before, in one line. Called from another thread while the game may be
 * running, so every walk is bounded and every pointer checked. */
int ds_state_line(char *buf, int size)
{
    uint32_t p, tests = 0, blocks = 0, dev = MEM32(0x48D4D8), ch;

    for (p = MEM32(DS_VIS_HEAD); p > 0x10000u && p < 0x08000000u && tests < 4096; p = MEM32(p + 0xC))
        tests++;
    for (p = MEM32(0x6CA0A8); p > 0x10000u && p < 0x08000000u && blocks < 9000; p = MEM32(p))
        blocks++;
    ch = (dev > 0x10000u && dev < 0x08000000u) || (dev >= 0x80000000u && dev < 0x88000000u) ? MEM32(dev + 0x1C20) : 0;
    return snprintf(buf, (size_t)size,
                    "Level %d. Mask lock: thread %ld, depth %d. Visibility tests listed: %u%s. "
                    "Free callback blocks: %u. Pushbuffer: PUT %08X GET %08X.",
                    ds_sublevel + 1, (long)ds_pic_owner, ds_pic_depth, tests,
                    tests >= 4096 ? " (the list does not end)" : "", blocks,
                    ch >= 0xFD000000u ? MEM32(ch + 0x40) : 0, ch >= 0xFD000000u ? MEM32(ch + 0x44) : 0);
}

/* The radar's draw (ui/uiGameRadar.cpp, sub_002CC8A0), once a frame. For
 * each player it draws only if the HUD's two alphas (0x9EC1C0, 0x9EC1C8) give
 * something, the byte at 0x9EC1D3 is clear and the radar's own switch (+0xF75)
 * is set. Its place on the screen is the HUD's origin (0x9EC3D8 x, 0x9EC3DC y,
 * in half screens from the centre) and its size the HUD's scale (0x9EC3E0,
 * 0x9EC3E4). */
extern void sub_002CC8A0_orig(void);
void sub_002CC8A0(void)
{
    static int log = -1; static unsigned n;
    if (log < 0) log = getenv("DS_RADARLOG") ? 1 : 0;
    if (log && n++ % 60 == 0) {
        uint32_t R = MEM32(0x9EC454);
        fprintf(stderr, "[RADARDRAW] alphas %g %g hidden %u switch %u | origin %g %g scale %g %g | %g %g\n", MEMF(0x9EC1C0), MEMF(0x9EC1C8), MEM8(0x9EC1D3),
                R > 0x10000 ? MEM8(R + 0xF75) : 99, MEMF(0x9EC3D8), MEMF(0x9EC3DC), MEMF(0x9EC3E0), MEMF(0x9EC3E4), MEMF(0x9EC3F8), MEMF(0x9EC358));
        {   /* the cockpit's display screens (sub_002C59E0, sub_0025A140) */
            uint32_t base = MEM32(0x9EB95C), craft = base > 0x10000 ? MEM32(base + 0x1C) : 0, ck = craft > 0x10000 ? MEM32(craft + 0x6EC) : 0;
            fprintf(stderr, "[RADARDRAW] craft %08X cockpit %08X", craft, ck);
            if (ck > 0x10000) {
                int i, j;
                fprintf(stderr, " displays %u idx %u %u %u %u", MEM8(ck + 0x279), MEM8(ck + 0x184), MEM8(ck + 0x185), MEM8(ck + 0x186), MEM8(ck + 0x187));
                for (i = 0; i < 2; i++) { fprintf(stderr, " | m%d", i); for (j = 0; j < 12; j++) fprintf(stderr, " %.3g", MEMF(ck + 0x188 + i * 0x30 + j * 4)); }
                fprintf(stderr, " | ck"); for (j = 0; j < 12; j++) fprintf(stderr, " %.3g", MEMF(ck + 0xF4 + j * 4));
            }
            fprintf(stderr, "\n");
        }
        fflush(stderr);
    }
    sub_002CC8A0_orig();
}

/* The radar's dots (sub_002CB850, ecx = the radar). The prototype draws each
 * one as a stem, as long as the object is above or below the player (+0x5F4,
 * one for each of its 127 dots), with the dot at its end: on the small disc
 * they read as cones, not dots. The stems are left out. DS_RADAR_STEMS=1: as
 * they were. */
extern void sub_002CB850_orig(void);
void sub_002CB850(void)
{
    static int stems = -1; uint32_t R = g_ecx; int i;
    if (stems < 0) stems = getenv("DS_RADAR_STEMS") != NULL;
    if (!stems && R > 0x10000) for (i = 0; i < 127; i++) MEMF(R + 0x5F4 + 4 * i) = 0;
    {   static int lg = -1; static unsigned n; if (lg < 0) lg = getenv("DS_RADARLOG") != NULL;
        if (lg && R > 0x10000 && n % 600 < 6) fprintf(stderr, "[RADARDOTS] call %u at %lu ms, ret %08X, %d dots, slot31 %.3f %.3f\n", n, GetTickCount(), MEM32(g_esp), (int)MEM32(R + 0x9FC), MEMF(R + 12 * 31), MEMF(R + 12 * 31 + 4));
        if (lg && R > 0x10000 && ++n % 600 == 0) { int c = (int)MEM32(R + 0x9FC);
            fprintf(stderr, "[RADARDOTS] %d dots, range %g\n", c, MEMF(0x683024));
            for (i = 0; i < c && i < 127; i++) { unsigned k = MEM8(R + 0x86F + i); fprintf(stderr, "[RADARDOTS] %d: slot %u flags %02X at %.3f %.3f %.3f\n", i, k, MEM8(R + 0x7F0 + k), MEMF(R + 12 * k), MEMF(R + 12 * k + 4), MEMF(R + 12 * k + 8)); }
            fflush(stderr); } }
    sub_002CB850_orig();
}

/* The game's free (gsys/gsysMalloc.cpp, sub_0001AAA0, pointer in ecx). A block
 * has a header of 0x80 bytes in front of it: +0 line, +4 file, +0x28 and
 * +0x2C its neighbours in the list, +0x34 its size, +0x38 its type, bit 4 of
 * +0x39 "fill with 0xDD when freed".
 * The renderer is told of every freed block that may have been a render
 * target, so that it does not write the old picture back over whatever takes
 * its place. It did in trials up to 36: the picture of the targeting computer
 * (allocated on entering the cockpit view, freed on leaving it) went over the
 * header of the next one, and the game crashed when it freed that.
 * A header whose size cannot be true is still caught here: it is written to
 * the log and the block is left alone (its links are not to be trusted). */
extern void xbox_GpuForgetRange(uint32_t va, uint32_t size);
extern void sub_0001AAA0_orig(void);
void sub_0001AAA0(void)
{
    uint32_t p = g_ecx;
    if (p >= 0x80000080u && p < 0x84000000u) {
        uint32_t h = p - 0x80, size = MEM32(h + 0x34), k;
        if (size > 0x04000000u || p + size > 0x84000000u) {
            fprintf(stderr, "[DS] heap: the header of block %08X is damaged, not freed:", p);
            for (k = 0; k < 0x80; k += 4) fprintf(stderr, " %08X", MEM32(h + k));
            fprintf(stderr, "\n"); fflush(stderr);
            g_esp += 4;                          /* ret */
            return;
        }
        if (size >= 0x2000u) xbox_GpuForgetRange(p, size);
    }
    sub_0001AAA0_orig();
}

/* gx_Rastport's "stencilGrab" (cgx/gx_Rastport.cpp, sub_0004D180, this in
 * ecx = the rastport, one argument = the texture to fill): draws, into a
 * temporary surface, one coloured rectangle for each of three stencil bits
 * where the bit is set, then copies that surface into the texture. The
 * targeting computer calls it once a frame in cockpit view. */
extern void sub_0004D180_orig(void);
static int tgt_green;
void sub_0004D180(void)
{
    static int log = -1, first = 1; static unsigned n;
    if (first) {
        /* The three colours (ABGR) have half alpha, and the screen draws the
         * picture at half alpha again: a quarter, nearly invisible on a PC
         * screen. Full alpha here, and the colours of the Rogue Squadron
         * games: pink, green, yellow (red, green, blue in the prototype). DS_TGT_BRIGHT=0: the
         * prototype's values. */
        const char *e = getenv("DS_TGT_BRIGHT"); first = 0;
        if (!e || atoi(e)) { MEM32(0x5221E0) = 0xFFC850F0u /* pink: the enemy */; MEM32(0x5221E4) = 0xFF28FF28u /* green: friends */; MEM32(0x5221E8) = 0xFF20D8FFu /* yellow: the objective */; tgt_green = 1; }
    }
    if (log < 0) log = getenv("DS_TGTLOG") ? 1 : 0;
    if (log && (n++ % 120) < 2) {
        uint32_t rp = g_ecx, tex = MEM32(g_esp + 4), k;
        fprintf(stderr, "[GRAB] call %u rastport %08X:", n, rp);
        for (k = 0; k < 0x58; k += 4) fprintf(stderr, " %08X", MEM32(rp + k));
        fprintf(stderr, " | +218 %08X | texture %08X:", MEM32(rp + 0x218), tex);
        for (k = 0; k < 0x40; k += 4) fprintf(stderr, " %08X", MEM32(tex + k));
        fprintf(stderr, "\n"); fflush(stderr);
    }
    sub_0004D180_orig();
}

/* ---- the sound engine's endless wait -----------------------------------------
 * The game's sound library stops a voice (sub_003FEAD0), then asks DirectSound
 * for its status until it is no longer "playing", with no limit. The answer
 * changes when DirectSound's interrupt routine (sub_0049B3C8) is told the
 * voice is idle. That routine leaves the voice lists alone while a counter,
 * DirectSound object + 0x84, is not zero: whoever works on the lists adds 1,
 * then takes it off. On the console's one processor plain additions were
 * enough. Here the deferred routine and the game's threads run on different
 * cores: two of them at once and one change is lost, the counter stays at 1,
 * no voice is ever reported idle again, and the next stop froze the game,
 * its sounds still playing.
 * Worse, both were then changing the lists themselves, which can tie them in a
 * knot: the interrupt thread goes round for ever and the picture stops.
 * tools/apply_gen_fixes.py sends the 16 changes here. Between the "+1" and the
 * "-1" the lists belong to one thread; the interrupt routine takes its turn
 * like the others. No wait is longer than a second.
 * The counter is not the library's only protection: it raises the processor's
 * interrupt level (sub_004922EC, back in sub_0049230E) around other changes of
 * the same lists, which on one processor keeps the deferred routine
 * (sub_0049B98E) out. Here it kept nobody out. A freeze seen once in First
 * Strike had the deferred routine going round one of those lists for ever, as it
 * would when a voice is taken off under its feet. All of it takes the same turn
 * now. Nothing waits at that level, so neither side
 * can hold the other up for long.
 * For tests: DS_SOUND_RACE=<microseconds> is the old way, with that long
 * between the read and the write (the freeze comes within seconds);
 * DS_SOUND_HOLD=<microseconds> keeps the lists that much longer, and counts
 * how often a thread had to wait for them. */
__declspec(dllimport) unsigned long __stdcall GetTickCount(void);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
__declspec(dllimport) int __stdcall SwitchToThread(void);
__declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *);
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *);
extern void mcpx_apu_voice_report(const uint16_t *h, int n);
static volatile long snd_owner, snd_waits, snd_late;
static int snd_depth, snd_race = -1, snd_hold;          /* snd_depth: only its owner touches it */
static void snd_spin(int us)
{
    long long f, a, b;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    do QueryPerformanceCounter(&b); while ((b - a) * 1000000 < us * f);
}
static void snd_take(void)
{
    long me = (long)GetCurrentThreadId();
    if (snd_owner != me && !__sync_bool_compare_and_swap(&snd_owner, 0, me)) {
        unsigned long t0 = GetTickCount();
        __sync_fetch_and_add(&snd_waits, 1);
        while (!__sync_bool_compare_and_swap(&snd_owner, 0, me)) {
            if (GetTickCount() - t0 >= 1000) { __sync_fetch_and_add(&snd_late, 1); return; }
            SwitchToThread();
        }
    }
    snd_depth++;
}
static void snd_leave(void)
{
    if (snd_owner == (long)GetCurrentThreadId() && --snd_depth <= 0) { snd_depth = 0; __sync_synchronize(); snd_owner = 0; }
}
void ds_sound_busy(volatile unsigned int *count, int step)
{
    if (snd_race < 0) {
        const char *e = getenv("DS_SOUND_HOLD"); snd_hold = e ? atoi(e) : 0;
        e = getenv("DS_SOUND_RACE"); snd_race = e ? atoi(e) : 0;
    }
    if (snd_race > 0) {
        unsigned int v = *count;
        snd_spin(snd_race);
        *count = v + step;
        return;
    }
    if (step > 0) {
        snd_take();
        __sync_fetch_and_add(count, step);
        if (snd_hold > 0) {
            static unsigned long said; unsigned long now = GetTickCount();
            snd_spin(snd_hold);
            if (now - said > 5000) { said = now; fprintf(stderr, "[DS] sound lists: %ld waits so far, %ld too long\n", snd_waits, snd_late); fflush(stderr); }
        }
    } else {
        __sync_fetch_and_add(count, step);
        snd_leave();
    }
}
extern void sub_0049B3C8_orig(void);
void sub_0049B3C8(void)
{
    if (snd_race > 0) { sub_0049B3C8_orig(); return; }
    snd_take();
    sub_0049B3C8_orig();
    snd_leave();
}

#define SND_MARK 0xA55Au                /* in the two unused bytes of the library's guard object */
extern void sub_004922EC_orig(void);    /* ecx = guard: raise the level, keep the old one */
extern void sub_0049230E_orig(void);    /* ecx = guard: back to it */
extern void sub_0049B98E_orig(void);    /* the deferred routine */
void sub_004922EC(void)
{
    uint32_t guard = g_ecx;
    if (snd_race <= 0) snd_take();
    sub_004922EC_orig();
    MEM16(guard + 2) = snd_race <= 0 ? SND_MARK : 0;
}
void sub_0049230E(void)
{
    uint32_t guard = g_ecx; int mine = MEM16(guard + 2) == SND_MARK;
    MEM16(guard + 2) = 0;
    sub_0049230E_orig();
    if (mine) snd_leave();
}
void sub_0049B98E(void)
{
    if (snd_race > 0) { sub_0049B98E_orig(); return; }
    snd_take();
    sub_0049B98E_orig();
    snd_leave();
}

/* A voice that has ended joins the waiting list (DirectSound object + 0x4A0, link
 * at voice + 0x54; the end of sub_0049DF01), which the deferred routine empties.
 * The library does not ask whether it is there already. Ended twice before that
 * routine runs, and the last in the list, a voice ends up leading to itself with
 * the list still leading to it: the routine takes it off for ever and the picture
 * stops (seen in Ground Assault, where dozens of guns fire at once). So it is
 * taken off first. DS_TEST_SOUND_TWICE=<n>: the n-th voice joins twice. */
uint32_t ds_sound_join(uint32_t ds, uint32_t v)
{
    static int said, twice = -1; uint32_t head = ds + 0x4A0, n, p;
    if (twice < 0) { const char *e = getenv("DS_TEST_SOUND_TWICE"); twice = e ? atoi(e) : 0; }
    if (twice > 0 && --twice == 0) {
        fprintf(stderr, "[TEST] voice %08X joins the waiting list twice\n", v); fflush(stderr);
        MEM32(v) = head; MEM32(v + 4) = MEM32(head + 4); MEM32(MEM32(v + 4)) = v; MEM32(head + 4) = v;
        if (getenv("DS_TEST_SOUND_OLD")) return v;  /* as the library does it */
    }
    n = MEM32(v); p = MEM32(v + 4);
    if (n != v && p != v && n > 0x10000 && p > 0x10000 && n < 0x84000000u && p < 0x84000000u && MEM32(n + 4) == v && MEM32(p) == v) {
        MEM32(n + 4) = p; MEM32(p) = n; MEM32(v) = MEM32(v + 4) = v;
        if (said++ < 20) { fprintf(stderr, "[DS] sound: voice %08X was already waiting, taken off first\n", v); fflush(stderr); }
    }
    return v;
}

/* A voice that is done away with (its destructor sub_0049F314, which stops it with
 * sub_0049F20D). Stopping puts it on the waiting list and asks for the deferred
 * routine; on the Xbox that one interrupts the program at once, so that the voice is
 * off the list before its memory goes. Here it runs in a thread of its own, some time
 * later: the voice was freed on the list, a new one was made in the same place, and
 * the list led to a voice that leads to itself. So: wait for the routine, 50 ms at
 * most, and see that the voice is off the list in the end. */
extern void sub_0049F20D_orig(void), sub_0049F314_orig(void);
static void snd_off(uint32_t link, int wait)
{
    static int said; unsigned long t0 = GetTickCount(); uint32_t n, p;
    if (snd_race > 0) return;
    if (snd_owner == (long)GetCurrentThreadId()) wait = 0;
    while (wait && *(volatile uint32_t *)&MEM32(link) != link && GetTickCount() - t0 < 50) SwitchToThread();
    if (MEM32(link) == link) return;
    snd_take();
    n = MEM32(link); p = MEM32(link + 4);
    if (n != link && n > 0x10000 && p > 0x10000 && n < 0x84000000u && p < 0x84000000u && MEM32(n + 4) == link && MEM32(p) == link) {
        MEM32(n + 4) = p; MEM32(p) = n; MEM32(link) = MEM32(link + 4) = link;
        if (said++ < 20) { fprintf(stderr, "[DS] sound: voice %08X goes, taken off the waiting list\n", link - 0x54); fflush(stderr); }
    }
    snd_leave();
}
void sub_0049F20D(void) { uint32_t v = g_ecx; sub_0049F20D_orig(); snd_off(v + 0x54, 1); }
void sub_0049F314(void) { uint32_t v = g_ecx; sub_0049F314_orig(); snd_off(v + 0x54, 0); }

/* The deferred routine's walk over the three lists of voices (sub_0049B29B,
 * heads at DirectSound object + 0x488, 0x490 and 0x498; a node is next, prev).
 * It ends when it is back at the head, and only then. Seen in First Strike
 * (once in trial 57's tests, once before trial 49): it never
 * was, with the lists' turn taken, so everything else waited for it and the
 * picture stopped. That is what a list gives whose head still leads to a voice
 * which has been taken off: such a voice leads to itself. What leaves it so has
 * not been found. So the walk is counted; when it goes on for longer than
 * there are voices, the list is made again from its links the other way, or
 * emptied when those are no better, and the walk ends.
 * DS_TEST_SOUND_KNOT=<n>: such a knot is made at the n-th walk that meets a voice. */
static int walk_steps, drain_steps;
void ds_sound_walk_begin(uint32_t head)
{
    static int knot = -1; uint32_t v = MEM32(head);
    walk_steps = drain_steps = 0;
    if (knot < 0) { const char *e = getenv("DS_TEST_SOUND_KNOT"); knot = e ? atoi(e) : 0; }
    if (knot > 0 && v != head && --knot == 0) {
        fprintf(stderr, "[TEST] sound list %08X: voice %08X tied to itself\n", head, v);
        MEM32(MEM32(v) + 4) = MEM32(v + 4);         /* the links back are right, the head's link on is not */
        MEM32(v) = MEM32(v + 4) = v;
    }
}
uint32_t ds_sound_walk(uint32_t ds, uint32_t head, uint32_t node)
{
    static int said; uint32_t last, p; int n;
    int astray = node != head && node >= ds + 0x480 && node < ds + 0x4B0;      /* on another list, at its head: not a voice */
    if (node == head || (!astray && ++walk_steps < 1024)) return node;
    if (!astray) {
        for (last = head, p = MEM32(head + 4), n = 0; p > 0x10000 && p != head && MEM32(p + 4) != p && n < 1024; n++) { last = p; p = MEM32(p + 4); }
        if (p == head) {                            /* a whole ring, the other way */
            for (last = head, p = MEM32(head + 4); p != head; p = MEM32(p + 4)) { MEM32(p) = last; last = p; }
            MEM32(head) = last;
        } else { n = 0; MEM32(head) = MEM32(head + 4) = head; }
    } else n = -1;
    if (said++ < 20) { fprintf(stderr, "[DS] sound: list %03X had no end at voice %08X, %s, %d voices kept\n", head - ds, node, astray ? "it leads to another list" : "made again", n); fflush(stderr); }
    return head;
}

/* The end of the deferred routine: it takes voices off the waiting list one by
 * one until there is none. More of them than there are voices: either the list
 * is a knot (its first voice leads to itself), and it is made again from the
 * links the other way, or emptied; or the voices come back as fast as they are
 * dealt with, and the rest is left for the next time, which has already been
 * asked for. Returns 1 to stop here. */
int ds_sound_drain(uint32_t ds)
{
    static int said; uint32_t head = ds + 0x4A0, v = MEM32(head), last, p; int n = -1, knot;
    if (v == head || ++drain_steps < 512) return 0;
    drain_steps = 0;
    knot = MEM32(v) == v;
    if (said++ < 20) fprintf(stderr, "[DS] sound: the waiting list does not end: first %08X (%08X %08X), list %08X %08X, voice flags %04X state %02X handles %02X, %s\n", v, MEM32(v), MEM32(v + 4), MEM32(head), MEM32(head + 4),
                             MEM16(v - 0x54 + 0x12), MEM8(v - 0x54 + 0x65), MEM8(v - 0x54 + 0x64), knot ? "a knot" : "they come back");
    if (knot) {
        for (last = head, p = MEM32(head + 4), n = 0; p > 0x10000 && p != head && MEM32(p + 4) != p && n < 1024; n++) { last = p; p = MEM32(p + 4); }
        if (p == head && n) { for (last = head, p = MEM32(head + 4); p != head; p = MEM32(p + 4)) { MEM32(p) = last; last = p; } MEM32(head) = last; }
        else MEM32(head) = MEM32(head + 4) = head;
    }
    fflush(stderr);
    return 1;
}

/* The status call. The wait above normally ends within 15 ms. A safety net,
 * should a voice still not answer: after half a second the state goes to the
 * log and a counter left behind is put right; after two the voice is called
 * stopped, so that the game goes on. */
extern void sub_00494C62_orig(void);
void sub_00494C62(void)
{
    uint32_t ret = MEM32(g_esp), buf = MEM32(g_esp + 4), st = MEM32(g_esp + 8);
    static unsigned long t0, idle; static int waiting, step, said;
    sub_00494C62_orig();
    if (ret != 0x3FEB25) return;
    if (!(MEM32(st) & 1)) {
        if (step) { fprintf(stderr, "[DS] sound: the voice stopped after %lu ms, the game goes on\n", GetTickCount() - t0); fflush(stderr); }
        waiting = 0;
        return;
    }
    if (!waiting) { waiting = 1; step = 0; t0 = idle = GetTickCount(); }
    {
        uint32_t voice = MEM32(buf + 4), busy = MEM32(voice + 8) + 0x84;
        unsigned long now = GetTickCount();
        if (!MEM32(busy)) idle = now;                   /* the last time the lists were free */
        if (!step && now - t0 > 500) {
            uint16_t h[8]; int i, n = MEM8(voice + 0x64);
            step = 1;
            if (said++ < 20) {
                for (i = 0; i < 8; i++) h[i] = MEM16(voice + 0xC + 2 * i);
                fprintf(stderr, "[DS] sound: a voice has not stopped after %lu ms (object %08X flags %04X, lists busy: %d, for %lu ms)\n",
                        now - t0, voice, MEM16(voice + 0x12), (int)MEM32(busy), now - idle);
                mcpx_apu_voice_report(h, n > 8 ? 8 : n);
            }
            if (now - idle > 400) MEM32(busy) = 0;
        } else if (step && now - t0 > 2000) {
            fprintf(stderr, "[DS] sound: still not stopped after %lu ms, given up on\n", now - t0); fflush(stderr);
            MEM32(st) = 0; waiting = 0;
        }
    }
}

/* ---- the targeting computer's green -------------------------------------------
 * In Rogue Leader and Rebel Strike the screen is green. The green came from a
 * colour table, and the prototype has no such table yet ("TODO: ...
 * Initializing palette data!", uiGameTargetingComputer.cpp), nor a green
 * picture anywhere on the disc: its screen stays black behind the marks. So
 * the picture is cleared to green instead of nothing before the marks are
 * added to it (the call at 0x4D289, in the stencil grab). The colour the
 * player sees was measured on pictures of Rogue Leader: 26, 65, 6; the screen
 * shows the picture at half strength, over a nearly black glass. The marks
 * replace the green instead of being added to it: red stays red. */
extern void sub_00022270_orig(void);
void sub_00022270(void)                                         /* blending: ecx operation, edx source factor, stack: target factor, one more */
{
    if (MEM32(g_esp) == 0x4D2CA && tgt_green) MEM32(g_esp + 4) = 0;
    sub_00022270_orig();
}
extern void sub_0004A5A0_orig(void);
void sub_0004A5A0(void)
{
    static const unsigned char green[4] = { 42, 117, 0, 255 };        /* red, green, blue, alpha */
    uint32_t sp = g_esp, ret = MEM32(sp), a[2]; int i;
    if (ret != 0x4D28E || !tgt_green) { sub_0004A5A0_orig(); return; }
    g_esp -= 16;
    for (i = 0; i < 4; i++) MEM8(g_esp + i) = green[i];
    a[0] = MEM32(sp + 4); a[1] = g_esp;
    ds_call(sub_0004A5A0_orig, g_ecx, g_edx, 2, a);
    g_esp = sp + 12;                                            /* ret 8 */
}

/* ---- the gamepad laid out as in Rogue Leader ----------------------------------
 * What the prototype does with its buttons in flight (tried one by one):
 *   A lasers, B secondary weapon, left trigger brake, right trigger boost,
 *   black + stick: roll on the spot, all the way round,
 *   right stick click: cockpit view on, off; X: cockpit view while held,
 *   right stick: look around in the cockpit; outside, up and down choose the
 *   near or the far camera, for good,
 *   Y, white, D-pad, left stick click: nothing.
 * The player's wish: both shoulder buttons roll, X (Square) switches the
 * cockpit view, Y (Triangle) shows the cockpit and its targeting computer
 * while held, except in the TIEs, whose computer is always there, and the
 * right stick turns the camera in the outside view as well: near and far go to
 * the D-pad there.
 * The AT-ST is laid out as in Rebel Strike, whose walkers fire with A and walk
 * with the right trigger, the stick aiming the head. The prototype fires with
 * the right trigger too, walks with the left stick, to where it points, and
 * aims with the right one. Here: right trigger forward, left trigger backward
 * (walk_back below; the prototype can only turn round), either stick aims, a
 * shoulder button keeps the head level. W A S D still walk as they did.
 * DS_PAD_LAYOUT=0: the prototype's own layout. */
extern void (*xbox_PadLayout)(int pad, uint8_t *report);
extern uint32_t ds_player_craft(void);
extern float ds_ground_under(float x, float z);
static volatile int cam_rx, cam_ry; static volatile int roll_held, brake_held; static int ds_feel = 1;
static volatile int stick_x;
int ds_rolling(void) { return roll_held && abs(stick_x) > 16000; }
#define SHUTTLE 16
static int craft_flies(void)
{
    uint32_t c = MEM32(0x9EB8B4);       /* the crafts of the table at 0x5D7128: fighters, shuttle, Slave I; not the gun port (17), not the walkers */
    return c <= 16 || c == 18;
}
#define ATST 26
static volatile int walk_back;          /* the walker goes backward: left trigger */
static volatile int walk_aim = 1 << 20;   /* the aiming stick, sideways; out of range: the prototype's own aiming */
static volatile float walk_mag;         /* how much it still walks: the game eases the stick in and out */
volatile int ds_pad_direct;             /* the test pilot drives the walker with the prototype's sticks */
__declspec(dllimport) short __stdcall GetAsyncKeyState(int);
static int wasd(void)      /* W A S D or keypad 8 4 2 6 held */
{
    static const unsigned char k[8] = { 'W', 'A', 'S', 'D', 0x68, 0x64, 0x62, 0x66 }; int i;
    for (i = 0; i < 8; i++) if (GetAsyncKeyState(k[i]) & 0x8000) return 1;
    return 0;
}
static void put16(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
/* The head turned right round while the legs stood still. A walker's neck only
 * goes so far: past LEGS_FOLLOW from the legs (body + 0x7C), the walker steps
 * round on the spot until it faces where the head looks (body + 0x8BC), as if
 * the stick were pushed a little; walk_spot takes the ground it covers away. */
#define LEGS_FOLLOW 0.70f       /* radians: 40 degrees */
#define LEGS_THERE  0.10f
#define LEGS_STICK  32767
#define LEGS_SPEED  1.5f        /* radians a second; the game would turn them in a quarter of a second */
extern uint32_t ds_player_craft(void);
static int walk_turn; static float walk_off;
static float walk_twist(void)                   /* how far the head is from the legs, radians, right is positive; 0 = no walker */
{
    uint32_t b = ds_player_craft(); float x, z, lx, lz;
    if (b < 0x10000 || MEM32(0x9EB8B4) != ATST) return 0;
    lx = MEMF(b + 0x7C); lz = MEMF(b + 0x84); x = MEMF(b + 0x8BC); z = MEMF(b + 0x8C4);
    if (x * x + z * z < 0.1f || lx * lx + lz * lz < 0.1f) return 0;
    return atan2f(lz * x - lx * z, lx * x + lz * z);
}
extern volatile int ds_cut_active;
static void walk_spot(void)                     /* once a frame, before the game moves the walker */
{
    static float yaw, px, pz; static int on; static unsigned long last; unsigned long now = GetTickCount();
    uint32_t b = ds_player_craft(); float dt = (now - last) * 0.001f, y, d, c, s, dx, dz; int i;
    last = now;
    if (b > 0x10000 && ds_cut_active && fabsf(d = walk_twist()) > 0.02f) {      /* a cutscene shows the walker from outside: looking where it stands */
        c = cosf(d); s = sinf(d);
        for (i = 0; i < 3; i++) { uint32_t r = b + 0x64 + 12 * i; float x = MEMF(r), z = MEMF(r + 8); MEMF(r) = x * c + z * s; MEMF(r + 8) = z * c - x * s; }
    }
    if (b < 0x10000 || !walk_turn) { on = 0; return; }
    y = atan2f(MEMF(b + 0x7C), MEMF(b + 0x84));
    if (!on || dt > 0.2f) { on = 1; yaw = y; px = MEMF(b + 0x88); pz = MEMF(b + 0x90); return; }
    d = y - yaw; if (d > 3.14159265f) d -= 6.2831853f; if (d < -3.14159265f) d += 6.2831853f;
    if (d > LEGS_SPEED * dt) d = LEGS_SPEED * dt; if (d < -LEGS_SPEED * dt) d = -LEGS_SPEED * dt;
    d = yaw + d - y; yaw = y + d;
    c = cosf(d); s = sinf(d);
    for (i = 0; i < 3; i++) {                   /* its three axes, about the vertical */
        uint32_t r = b + 0x64 + 12 * i; float x = MEMF(r), z = MEMF(r + 8);
        MEMF(r) = x * c + z * s; MEMF(r + 8) = z * c - x * s;
    }
    dx = px - MEMF(b + 0x88); dz = pz - MEMF(b + 0x90);
    if (dx * dx + dz * dz > 25) { px -= dx; pz -= dz; return; }      /* put somewhere else */
    MEMF(b + 0x88) = px; MEMF(b + 0x90) = pz;
}
/* The walker's cockpit view: 0x9ECC35 is the fighters' and stays 0. Its state (craft + 0x980) is 11 there, 3 outside. */
static int walker_cockpit(void)
{
    uint32_t pm = MEM32(0x9EB95C), c = pm > 0x10000 ? MEM32(pm + 0x18) : 0;
    return c > 0x10000 && (MEM32(c + 0x980) & 8) != 0;
}
#define COCKPIT_TURN 90         /* of the stick: the cockpit turned at 105 degrees a second, the outside view at 65 */
static void pad_walker(uint8_t *r)
{
    int lx = (int16_t)(r[12] | r[13] << 8), ly = (int16_t)(r[14] | r[15] << 8), rx = (int16_t)(r[16] | r[17] << 8), ry = (int16_t)(r[18] | r[19] << 8), w;
    int back = walk_back;
    walk_back = 0; walk_aim = 1 << 20;
    if (ds_pad_direct || wasd()) return;
    if (abs(rx) + abs(ry) < abs(lx) + abs(ly)) { rx = lx; ry = ly; }
    if (r[8] > 40 || r[9] > 40) ry = 0;
    r[8] = r[9] = 0;
    w = r[11] >= r[10] ? r[11] : r[10];
    walk_back = r[10] > r[11] && r[10] > 25;
    w = w > 25 ? 9000 + (32767 - 9000) * (w - 25) / 230 : 0;
    walk_off = walk_twist();
    if (w || walk_back || fabsf(walk_off) < LEGS_THERE) walk_turn = 0;
    else if (fabsf(walk_off) > LEGS_FOLLOW) walk_turn = 1;
    if (walk_turn) w = LEGS_STICK;
    if (walk_back != back && walk_mag > 0.05f) { walk_back = back; w = 0; }     /* comes to a stop before going the other way */
    r[10] = r[11] = 0;
    if (r[6] > 40) r[2] |= 0x80;                                /* Square / X: cockpit view on, off, as in the fighters (the game has it on the right stick's click) */
    r[6] = r[7]; r[7] = 0;                                      /* Triangle / Y held: the cockpit with its targeting computer (the game's X) */
    put16(r + 12, 0); put16(r + 14, w);
    if (!walker_cockpit()) { walk_aim = rx; rx = 0; }           /* outside view: walker_aim */
    else rx = rx * COCKPIT_TURN / 100;
    put16(r + 16, rx); put16(r + 18, ry);
}
extern volatile int ds_cut_active; volatile int ds_cut_skip;
/* DS_TEST_PAD="from,to,lx,ly,rx,ry,left,right,buttons;...": sticks (-1 to 1), triggers (0 to 1) and digital
 * buttons (128 = right stick click, 256 A, 512 B, 1024 X, 2048 Y) held between two moments, in seconds from the start of play. DS_PADLOG=1 logs
 * the walker's head and legs. */
static void test_pad(uint8_t *r)
{
    static const char *e; static int asked, lg, n; static unsigned long t0, said; float v[9], t; const char *q; int i;
    if (!asked) { asked = 1; e = getenv("DS_TEST_PAD"); lg = getenv("DS_PADLOG") != NULL; }
    if (!e || ds_cut_active || !ds_player_craft()) return;
    if (!t0) t0 = GetTickCount();
    t = (GetTickCount() - t0) * 0.001f;
    for (q = e; q; q = strchr(q, ';'), q = q ? q + 1 : 0)
        if (sscanf(q, "%f,%f,%f,%f,%f,%f,%f,%f,%f", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7, v + 8) == 9 && t >= v[0] && t < v[1]) {
            for (i = 0; i < 4; i++) put16(r + 12 + 2 * i, (int)(v[2 + i] * 32767));
            r[10] = (uint8_t)(v[6] * 255); r[11] = (uint8_t)(v[7] * 255); r[2] |= (uint8_t)v[8]; for (i = 0; i < 4; i++) if ((int)v[8] & (0x100 << i)) r[4 + i] = 255;     /* 256 A, 512 B, 1024 X, 2048 Y */
        }
    if (lg && GetTickCount() - said > 500) {
        uint32_t b = ds_player_craft(), pm = MEM32(0x9EB95C), c = pm > 0x10000 ? MEM32(pm + 0x18) : 0; said = GetTickCount(); n++;
        fprintf(stderr, "[PAD] %.1f s: cockpit %X, head %.0f, legs %.0f, reticle %.2f %.2f, at %.1f %.1f\n", t, c > 0x10000 ? MEM32(c + 0x980) : 0, 57.3f * atan2f(MEMF(b + 0x8BC), MEMF(b + 0x8C4)),
                57.3f * atan2f(MEMF(b + 0x7C), MEMF(b + 0x84)), c > 0x10000 ? MEMF(c + 0xB70) : 0, c > 0x10000 ? MEMF(c + 0xB74) : 0, MEMF(b + 0x88), MEMF(b + 0x90));
    }
}
static void pad_layout(int pad, uint8_t *r)
{
    uint8_t x, y;
    if (pad != 0) return;
    test_pad(r);
    {   /* a cutscene (ds_campaign.c): nothing reaches the game; START skips it, and is kept until it is released */
        static int up, tail; int start = r[2] & 0x10;
        if (ds_cut_active) {
            if (!tail) { tail = 1; up = 0; }
            if (!start) up = 1; else if (up) ds_cut_skip = 1;
        } else if (tail && !start) tail = 0;
        if (tail) { memset(r + 2, 0, 18); cam_rx = cam_ry = roll_held = brake_held = walk_back = 0; walk_aim = 1 << 20; return; }
    }
    if (MEM32(0x9EB8B4) == ATST && !MEM8(0x9ED572)) pad_walker(r); else walk_back = 0;
    cam_rx = (int16_t)(r[16] | r[17] << 8); cam_ry = (int16_t)(r[18] | r[19] << 8);
    if (!craft_flies() || MEM8(0x9ED572)) return;               /* the pause menu: buttons as they are */
    x = r[6]; y = r[7];
    if (r[9] > r[8]) r[8] = r[9];                               /* white = black: roll */
    r[9] = 0; roll_held = r[8] > 40; stick_x = (int16_t)(r[12] | r[13] << 8);
    brake_held = r[10];
    if (MEM32(0x9EB8B4) == SHUTTLE && ds_feel) r[10] = 0;       /* its brake is craft_feel's */
    if (x > 40) r[2] |= 0x80;                                   /* X = right stick click */
    r[6] = (MEM32(0x9EB8B4) >= 10 && MEM32(0x9EB8B4) <= 14) ? 0 : y;
    r[7] = 0;
    if (!MEM8(0x9ECC35)) {
        int v = r[2] & 1 ? 32767 : r[2] & 2 ? -32767 : 0;       /* D-pad up: near, down: far */
        r[16] = r[17] = 0; r[18] = (uint8_t)v; r[19] = (uint8_t)(v >> 8);
        r[2] &= 0xF0;
    }
}
/* The Game Over and victory screens (ds_gameover.c), which wait for A: START, Enter on the keyboard, does too. */
static void pad_page(int pad, uint8_t *r)
{
    extern int ds_gameover_pad(uint8_t *r);     /* on the Game Over screen the pad only picks "Retry" or "Abort" */
    if (pad == 0 && !ds_gameover_pad(r) && r[2] & 0x10) r[4] = 255;
}
void ds_pad_init(void)
{
    const char *e = getenv("DS_PAD_LAYOUT");
    extern int ds_bridge_on;                    /* nothing flies there: the pad as it is */
    if (getenv("DS_GAMEOVER") && atoi(getenv("DS_GAMEOVER"))) xbox_PadLayout = pad_page;
    else if ((!e || atoi(e)) && !ds_bridge_on) xbox_PadLayout = pad_layout;
}

/* The outside camera. sub_0003B380 gives the picture's camera its matrix (stack:
 * a copy, 3 rows of 4: axes 0 to 2 in the columns, then the place). With the
 * right stick off centre the whole is turned about the craft; the game's own
 * camera knows nothing of it and carries on behind the craft. */
static void turn(float *v, const float *k, float s, float c)
{
    float d = (v[0] * k[0] + v[1] * k[1] + v[2] * k[2]) * (1 - c), x = k[1] * v[2] - k[2] * v[1], y = k[2] * v[0] - k[0] * v[2], z = k[0] * v[1] - k[1] * v[0];
    v[0] = v[0] * c + x * s + k[0] * d; v[1] = v[1] * c + y * s + k[1] * d; v[2] = v[2] * c + z * s + k[2] * d;
}

/* The craft's settings (playerConfig.cpp; pointer at craft + 0x5BC): +0x14 top
 * speed, +0x18 cruise, +0x34 "slow down to cruise again", +0x4C roll speed,
 * +0x60 and +0x68 what the roll speed is multiplied by, +0x38 and +0x40 how
 * fast it turns and pitches, degrees a second (times +0x64 when it is pushed),
 * +0x58 and +0x5C seconds to full bank and full turn.
 *  - The TIEs turn half as fast again and pitch a third faster than in the
 *    prototype, whose values are Rebel Strike's to the digit, and lean and
 *    start to turn in half the time: the player's wish.
 *  - The switch at +0x34 was off: one pull of the boost and the craft kept its
 *    top speed for good, so that the trigger seemed to do nothing afterwards.
 *  - Speeds are the prototype's, which are Rebel Strike's (docs/PORT_NOTES.md).
 *  - With a shoulder button held, the roll goes round in ROLL_TIME seconds; the
 *    usual roll speed the rest of the time, for the lean in turns.
 *  - +0x28, how fast the craft comes back to cruise: at least CRUISE_BACK.
 *  - Shuttle: the game folds its wings up on the brake trigger, and then flies at
 *    top speed with both triggers dead, for good. The trigger is kept from the
 *    game and does here what it was for: wings up and speed down while it is
 *    held, wings down and back to cruise when it is released (shuttle_wings).
 * DS_CRAFT_FEEL=0: the prototype's own values. */
/* The wings: an object of class WINGbase at craft + 0x6F0, whose methods are
 * +0x0C put them down, +0x10 fold them up, +0x1C are they down, +0x20 are they
 * up (seen in sub_00262EB0). They move only from one end to the other. */
static void shuttle_wings(uint32_t craft)
{
    uint32_t w = MEM32(craft + 0x6F0), v = w ? MEM32(w) : 0; void (*fn)(void); int up = brake_held > 40;
    if (v < 0x10000 || (fn = recomp_lookup(MEM32(v + (up ? 0x1C : 0x20)))) == 0) return;
    if (ds_call(fn, w, 0, 0, 0) & 0xFF) {
        fn = recomp_lookup(MEM32(v + (up ? 0x10 : 0x0C)));
        if (fn) ds_call(fn, w, 0, 0, 0);
    }
}
/* The shuttle's speed (a thiscall, one argument). With the wings anywhere but
 * down the game asks for the top speed; the usual rules instead. */
extern void sub_00261E80_orig(void);
extern void sub_00255510(void);
void sub_00261E80(void)
{
    if (ds_feel && xbox_PadLayout) sub_00255510(); else sub_00261E80_orig();
}
#define ROLL_TIME 1.35f
#define CRUISE_BACK 50.0f
static void craft_feel(void)
{
    static uint32_t cfg, turned; static float top0, top1, roll0, roll1, idle0; static int on = -1;
    uint32_t pm = MEM32(0x9EB95C), craft = pm > 0x10000 ? MEM32(pm + 0x18) : 0, c = craft > 0x10000 ? MEM32(craft + 0x5BC) : 0; float m;
    if (on < 0) { const char *e = getenv("DS_CRAFT_FEEL"); on = ds_feel = !e || atoi(e); }
    if (!on || c < 0x10000) return;
    if (c != cfg && MEM8(c + 0x34)) { cfg = c; top1 = MEMF(c + 0x14); idle0 = MEMF(c + 0x18); roll1 = -1; }     /* done before */
    if (c != cfg || MEMF(c + 0x14) != top1) {                   /* a new craft, or its settings read again */
        cfg = c; top0 = MEMF(c + 0x14); top1 = top0; roll1 = -1;
        MEM8(c + 0x34) = 1; idle0 = MEMF(c + 0x18);
        if (MEMF(c + 0x28) < CRUISE_BACK) MEMF(c + 0x28) = CRUISE_BACK;
        fprintf(stderr, "[DS] craft settings: speed %.0f to %.0f, cruise %.0f, back to cruise at %.0f a second\n", MEMF(c + 0x10), top0, MEMF(c + 0x18), MEMF(c + 0x28));
    }
    if (MEM32(0x9EB8B4) >= 10 && MEM32(0x9EB8B4) <= 14 && (turned != c || MEMF(c + 0x38) < 50)) {       /* a TIE, not done yet */
        float w = MEMF(c + 0x40) * 1.35f;
        turned = c;
        if (MEMF(c + 0x38) < 50) {
            MEMF(c + 0x38) *= 1.55f; MEMF(c + 0x40) = w < 48 ? 48 : w;
            if (MEMF(c + 0x58) > 0.8f) MEMF(c + 0x58) = 0.8f;
            if (MEMF(c + 0x5C) > 0.8f) MEMF(c + 0x5C) = 0.8f;
            fprintf(stderr, "[DS] craft settings: turn %.0f, pitch %.0f\n", MEMF(c + 0x38), MEMF(c + 0x40));
        }
    }
    if (MEM32(0x9EB8B4) == SHUTTLE) shuttle_wings(craft);
    if (MEM32(0x9EB8B4) == SHUTTLE) MEMF(c + 0x18) = idle0 - (idle0 - MEMF(c + 0x10)) * brake_held / 255;
    if (MEMF(c + 0x4C) != roll1) roll0 = MEMF(c + 0x4C);
    m = MEMF(c + 0x60) * MEMF(c + 0x68);
    if (MEMF(c + 0x64) > 0.1f && MEMF(craft + 0x424) > 0.1f) m *= MEMF(craft + 0x424) / MEMF(c + 0x64);    /* agility now, against the setting: lower with the shuttle's wings down */
    roll1 = roll_held && m > 0.1f && roll0 > 0 ? 366 / ROLL_TIME / m : roll0;
    if (roll1 < roll0) roll1 = roll0;
    MEMF(c + 0x4C) = roll1;
}
extern void sub_0003B380_orig(void);
float ds_eye[3]; unsigned ds_eye_frame; static uint32_t ds_view;         /* where the camera is, and how many pictures it has made */
void sub_0003B380(void)
{
    static float yaw, pitch; static unsigned long last;
    uint32_t ret = MEM32(g_esp), m = MEM32(g_esp + 4), ecx = g_ecx, edx = g_edx, body; int i, k;
    if (ret == 0x21B273) { extern void ds_camera_frame(void); ds_camera_frame(); g_ecx = ecx; g_edx = edx; }
    if (ret == 0x21B273 && ds_cut_active) {
        /* The camera's axes as the game has them: to the left or right in column 0, up in 1, and along the view in 2. */
        extern int ds_cut_camera(float *eye, float *at);
        float eye[3], at[3], z[3], x[3], y[3], l; static float zs, xs;
        if (zs == 0 && (body = ds_player_craft()) != 0) {       /* which way columns 0 and 2 point: from the game's own picture of the craft */
            float d = 0, c0[3], c1[3], c2[3];
            for (k = 0; k < 3; k++) { c0[k] = MEMF(m + 16 * k); c1[k] = MEMF(m + 4 + 16 * k); c2[k] = MEMF(m + 8 + 16 * k); d += (MEMF(body + 0x88 + 4 * k) - MEMF(m + 12 + 16 * k)) * c2[k]; }
            zs = d < 0 ? -1.0f : 1.0f;
            xs = c0[0] * (c1[1] * c2[2] - c1[2] * c2[1]) + c0[1] * (c1[2] * c2[0] - c1[0] * c2[2]) + c0[2] * (c1[0] * c2[1] - c1[1] * c2[0]) < 0 ? -1.0f : 1.0f;
            fprintf(stderr, "[DS] camera axes: view %g, hand %g\n", zs, xs);
        }
        if (zs != 0 && ds_cut_camera(eye, at)) {
            for (l = 0, k = 0; k < 3; k++) { z[k] = (at[k] - eye[k]) * zs; l += z[k] * z[k]; }
            l = sqrtf(l); if (l < 0.01f) l = 0.01f;
            for (k = 0; k < 3; k++) z[k] /= l;
            x[0] = z[2]; x[1] = 0; x[2] = -z[0];                /* up (0, 1, 0) x z */
            l = sqrtf(x[0] * x[0] + x[2] * x[2]); if (l < 0.001f) { x[0] = 1; l = 1; }
            x[0] /= l; x[2] /= l;
            y[0] = z[1] * x[2] - z[2] * x[1]; y[1] = z[2] * x[0] - z[0] * x[2]; y[2] = z[0] * x[1] - z[1] * x[0];
            for (k = 0; k < 3; k++) { MEMF(m + 16 * k) = x[k] * xs; MEMF(m + 4 + 16 * k) = y[k]; MEMF(m + 8 + 16 * k) = z[k]; MEMF(m + 12 + 16 * k) = eye[k]; }
        }
        g_ecx = ecx; g_edx = edx;
    } else if (ret == 0x21B273 && xbox_PadLayout && craft_flies()) {
        unsigned long now = GetTickCount(); float dt = (now - last) * 0.001f, f, wx = cam_rx / 32767.0f, wy = cam_ry / 32767.0f;
        int cockpit = MEM8(0x9ECC35);
        if (dt > 0.1f) dt = 0.1f;
        last = now;
        wx = wx > 0.2f ? (wx - 0.2f) / 0.8f : wx < -0.2f ? (wx + 0.2f) / 0.8f : 0;
        wy = wy > 0.2f ? (wy - 0.2f) / 0.8f : wy < -0.2f ? (wy + 0.2f) / 0.8f : 0;
        if (cockpit || MEM8(0x9ED572)) wx = wy = 0;
        f = dt * 7; if (f > 1) f = 1;                           /* there in about a third of a second, and back as fast */
        yaw += (wx * 2.8f - yaw) * f; pitch += (wy * 1.1f - pitch) * f;
        if (cockpit) yaw = pitch = 0;
        craft_feel();
        if ((yaw > 0.004f || yaw < -0.004f || pitch > 0.004f || pitch < -0.004f) && (body = ds_player_craft()) != 0) {
            float a[4][3], p[3], u[3], r[3], g;
            for (k = 0; k < 3; k++) p[k] = MEMF(body + 0x88 + 4 * k);
            for (i = 0; i < 4; i++) for (k = 0; k < 3; k++) a[i][k] = MEMF(m + 4 * i + 16 * k) - (i == 3 ? p[k] : 0);
            memcpy(u, a[1], sizeof u);
            for (i = 0; i < 4; i++) turn(a[i], u, sinf(yaw), cosf(yaw));
            memcpy(r, a[0], sizeof r);
            for (i = 0; i < 4; i++) turn(a[i], r, sinf(pitch), cosf(pitch));
            for (k = 0; k < 3; k++) a[3][k] += p[k];
            g = ds_ground_under(a[3][0], a[3][2]) + 6;          /* never under the ground */
            if (a[3][1] < g) a[3][1] = g;
            for (i = 0; i < 4; i++) for (k = 0; k < 3; k++) MEMF(m + 4 * i + 16 * k) = a[i][k];
        }
        g_ecx = ecx; g_edx = edx;
    }
    if (ret == 0x21B273) { for (k = 0; k < 3; k++) ds_eye[k] = MEMF(m + 12 + 16 * k); ds_eye_frame++; ds_view = ecx; }
    sub_0003B380_orig();
}

/* The AT-ST walking backward. sub_0022FE80 turns the left stick into where to
 * walk; just after it, sub_0027CDA0 makes the wanted speed from how far the
 * stick is pushed (stick object at craft + 0x7A4, +0x20) and takes a negative
 * one as it should: same heading, the other way. The stick is read again every
 * frame. The legs: ds_walk_track, used by sub_00145840. */
/* Aiming sideways, outside view. The prototype moves the reticle with the stick
 * and leaves it there, and the view turns for as long as the reticle is off
 * centre, faster the further it is (sub_0027A890; reticle at craft + 0xB70, -1
 * to 1): once to the side, the walker went round and round. Here the reticle
 * follows the stick and comes back with it. */
#define AIM_SIDE 0.7f
static void walker_aim(uint32_t craft)
{
    static unsigned long last; unsigned long now = GetTickCount(); float dt = (now - last) * 0.001f, a = walk_aim / 32767.0f, x = MEMF(craft + 0xB70), f;
    last = now;
    if (walk_aim >= 1 << 20) return;
    if (dt > 0.1f) dt = 0.1f;
    a = a > 0.2f ? (a - 0.2f) / 0.8f : a < -0.2f ? (a + 0.2f) / 0.8f : 0;
    f = dt * 6; if (f > 1) f = 1;
    MEMF(craft + 0xB70) = x + (a * AIM_SIDE - x) * f;
}
/* Where the player's guns point, and the walker's head with them. The prototype
 * takes it from the picture's camera: in a cutscene, where the picture is taken
 * from somewhere else, the head turned to look the way the camera did. There
 * the aim gets the last camera of the game itself back while it is worked out. */
extern void sub_0027D390_orig(void);
void sub_0027D390(void)
{
    static uint8_t game[0x300], cut[0x300]; static uint32_t of;
    uint32_t craft = g_ecx, view = MEM32(0x9EB95C), ps;
    ps = view > 0x10000 ? MEM32(view + 0x18) : 0;
    view = ps > 0x10000 && ps == craft ? ds_view : 0;
    if (view > 0x10000 && !ds_cut_active) { memcpy(game, XBOX_PTR(view), sizeof game); of = view; }
    if (view > 0x10000 && ds_cut_active && of == view) {
        memcpy(cut, XBOX_PTR(view), sizeof cut); memcpy(XBOX_PTR(view), game, sizeof game);
        sub_0027D390_orig();
        memcpy(XBOX_PTR(view), cut, sizeof cut);
    } else if (ds_cut_active && !getenv("DS_HEAD_CUT")) g_esp += 8;      /* a mission that opens on a cutscene (Ground Assault): no camera of the game's yet, the head stays as it is */
    else sub_0027D390_orig();
}
static void walk_dump(void);
extern void sub_0022FE80_orig(void);
void sub_0022FE80(void)
{
    uint32_t pm = MEM32(0x9EB95C), craft = pm > 0x10000 ? MEM32(pm + 0x18) : 0, st = craft > 0x10000 ? MEM32(craft + 0x7A4) : 0;
    int mine = MEM32(g_esp) == 0x27CE30 && MEM32(0x9EB8B4) == ATST && st > 0x10000 && MEM32(craft + 0x7AC) == g_ecx;
    sub_0022FE80_orig();
    if (mine) walker_aim(craft), walk_spot(), walk_dump();
    if (mine) walk_mag = fabsf(MEMF(st + 0x20));
    if (mine && walk_back && MEMF(st + 0x20) > 0) MEMF(st + 0x20) = -MEMF(st + 0x20);
}
/* DS_WALKDUMP=secs: the whole craft and body, every so often, to compare. */
static void walk_dump(void)
{
    static int lg = -1; if (lg < 0) lg = getenv("DS_WALKLOG") != NULL;
    if (lg) { static unsigned n; uint32_t b = ds_player_craft(); if (n++ % 30 == 0 && b > 0x10000) fprintf(stderr, "[WALK] %lu head %.0f off the legs, turning %d, at %.1f %.1f\n", GetTickCount(), walk_off * 57.3f, walk_turn, MEMF(b + 0x88), MEMF(b + 0x90)); }

    static int on = -1; static unsigned long next; unsigned long now = GetTickCount(); uint32_t pm = MEM32(0x9EB95C), c = pm > 0x10000 ? MEM32(pm + 0x18) : 0, b = ds_player_craft(), i; static int k;
    if (on < 0) on = getenv("DS_WALKDUMP") ? (int)(atof(getenv("DS_WALKDUMP")) * 1000) : 0;
    if (!on || now < next || c < 0x10000 || b < 0x10000) return;
    next = now + on;
    fprintf(stderr, "[WD] %d craft", k++); for (i = 0; i < 0x1600; i += 4) fprintf(stderr, " %08X", MEM32(c + i));
    fprintf(stderr, "\n[WD] %d body", k - 1); for (i = 0; i < 0x1000; i += 4) fprintf(stderr, " %08X", MEM32(b + i)); fprintf(stderr, "\n");
}
uint32_t ds_walk_track(void)            /* the walking animation, while it must run backward */
{
    uint32_t pm = MEM32(0x9EB95C), craft = pm > 0x10000 ? MEM32(pm + 0x18) : 0, p;
    if (!walk_back || craft < 0x10000 || MEM32(0x9EB8B4) != ATST || MEM32(craft + 0xAD8) != 1) return 0;
    p = MEM32(craft + 0xA38);
    return p ? MEM32(p + 8) : 0;
}

/* ---- the synthesizer's clock --------------------------------------------------
 * Every sound but music is played by a small synthesizer that a 5 ms timer
 * drives (sub_003F0740). The timer could stop for good (see kernel_set_timer
 * in the runtime: a signal lost between two threads): the engines already
 * playing went on, and every later sound, lasers first, stayed mute until the
 * game was started again. Fixed there; should the clock ever stop again, the
 * log says so. DS_SNDLOG=1 writes how far it is every 4 seconds. */
extern void sub_003F0740_orig(void);
static volatile unsigned long snd_ticks;
void sub_003F0740(void) { snd_ticks++; sub_003F0740_orig(); }
void ds_sound_clock(void)                               /* once a frame of a mission */
{
    static unsigned long seen, since, said; static int log = -1, stopped; unsigned long now = GetTickCount();
    if (log < 0) log = getenv("DS_SNDLOG") != NULL;
    if (log && now - said >= 4000) { said = now; fprintf(stderr, "[DS] sound clock: %lu\n", snd_ticks); fflush(stderr); }
    if (snd_ticks != seen || !since) { seen = snd_ticks; since = now; stopped = 0; return; }
    if (seen && !stopped && now - since > 2000) { stopped = 1; fprintf(stderr, "[DS] sound clock stopped at %lu: new sounds will be mute\n", seen); fflush(stderr); }
}
