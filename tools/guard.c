/* LD_PRELOAD allocator that faults at the exact bad heap access.
 * Every block ends (within 15 bytes) at an unreadable page; the slack holds a canary checked on free.
 * Freed blocks stay unreadable until the ring recycles them, so use after free faults as well.
 * With GUARD_WAIT set, guarding starts at SIGUSR2 (a host's start-up makes too many blocks to guard).
 * A fault prints the call chain as module+offset.
 * Fresh memory is filled with 0xCB so uninitialised reads show up. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#define PG 4096UL
#define MAGIC 0x6775617264ULL
#define RING 6000
struct hdr { size_t magic, size, total; char *base; };
static struct { char *p; size_t n; } ring[RING];
static unsigned rpos;
static volatile int on = 1;
static char *pool; static size_t pleft; static int plock;
static void show(uintptr_t pc)
{
    Dl_info i; char s[300];
    int n = dladdr((void *)pc, &i) && i.dli_fname ? snprintf(s, sizeof s, "GUARD:   %s+0x%lx %s\n", i.dli_fname, (long)(pc - (uintptr_t)i.dli_fbase), i.dli_sname ? i.dli_sname : "") : snprintf(s, sizeof s, "GUARD:   0x%lx\n", (long)pc);
    (void)!write(2, s, n);
}
static void chain(uintptr_t fp)
{
    for (int k = 0; k < 14 && fp && !(fp & 7); k++) {
        uintptr_t v[2];
        struct { void *b; size_t l; } io[2] = { { v, 16 }, { (void *)fp, 16 } };
        if (syscall(SYS_process_vm_readv, getpid(), &io[0], 1, &io[1], 1, 0) != 16) break;
        show(v[1]);
        if (v[0] <= fp) break;
        fp = v[0];
    }
}
static void fault(int sig, siginfo_t *si, void *c)
{
    mcontext_t *m = &((ucontext_t *)c)->uc_mcontext; char s[100];
    int n = snprintf(s, sizeof s, "GUARD: signal %d at address %p\n", sig, si->si_addr);
    (void)!write(2, s, n);
    show(m->pc); show(m->regs[30]); chain(m->regs[29]);
    _exit(139);
}
static void go(int s) { (void)s; on = 1; }
__attribute__((constructor)) static void init(void)
{
    struct sigaction a = { .sa_sigaction = fault, .sa_flags = SA_SIGINFO };
    sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL);
    if (getenv("GUARD_WAIT")) { on = 0; signal(SIGUSR2, go); }
}
static void die(const char *m)
{
    (void)!write(2, m, strlen(m)); chain((uintptr_t)__builtin_frame_address(0)); _exit(139);
}
static void *early(size_t al, size_t n, int fill)      /* unguarded, never recycled */
{
    while (__sync_lock_test_and_set(&plock, 1)) ;
    size_t need = n + al + sizeof(struct hdr) + 16;
    if (need > pleft) {
        size_t c = need > (64UL << 20) ? need : (64UL << 20);
        char *q = mmap(NULL, c, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (q == MAP_FAILED) { __sync_lock_release(&plock); errno = ENOMEM; return NULL; }
        pool = q; pleft = c;
    }
    char *p = (char *)(((uintptr_t)pool + sizeof(struct hdr) + al - 1) & ~(al - 1));
    pleft -= p + n - pool; pool = p + n;
    size_t odd = (uintptr_t)pool & 15; if (odd) { pool += 16 - odd; pleft -= pleft < 16 - odd ? pleft : 16 - odd; }
    __sync_lock_release(&plock);
    struct hdr *h = (struct hdr *)p - 1; h->magic = MAGIC; h->size = n; h->total = 0; h->base = NULL;
    if (fill) memset(p, 0xCB, n);
    return p;
}
static void *get(size_t al, size_t n, int fill)
{
    if (al < 16) al = 16;
    if (n > (1UL << 40)) { errno = ENOMEM; return NULL; }
    if (!on) return early(al, n, fill);
    size_t body = (n + al - 1) & ~(al - 1), extra = al > PG ? al : 0;
    size_t total = ((sizeof(struct hdr) + body + extra + PG - 1) & ~(PG - 1)) + PG;
    if (al > 16 && !extra) total += PG;
    char *b = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (b == MAP_FAILED) { errno = ENOMEM; return NULL; }
    mprotect(b + total - PG, PG, PROT_NONE);
    char *p = (char *)(((uintptr_t)(b + total - PG) - body) & ~(al - 1));
    struct hdr *h = (struct hdr *)p - 1;
    h->magic = MAGIC; h->size = n; h->total = total; h->base = b;
    if (fill) memset(p, 0xCB, n);
    memset(p + n, 0xA5, body - n);
    return p;
}
void *malloc(size_t n) { return get(16, n, 1); }
void *calloc(size_t a, size_t b)
{
    size_t n;
    if (__builtin_mul_overflow(a, b, &n)) { errno = ENOMEM; return NULL; }
    return get(16, n, 0);
}
void free(void *q)
{
    if (!q) return;
    char *p = q; struct hdr *h = (struct hdr *)p - 1;
    if (h->magic != MAGIC) die("GUARD: bad free or write before a block\n");
    if (!h->base) return;
    size_t body = (h->size + 15) & ~15UL;
    for (size_t i = h->size; i < body; i++) if (p[i] != (char)0xA5) die("GUARD: write just past a block\n");
    char *b = h->base; size_t t = h->total;
    mprotect(b, t, PROT_NONE); madvise(b, t, MADV_DONTNEED);
    unsigned i = __sync_fetch_and_add(&rpos, 1) % RING;
    char *o = __atomic_exchange_n(&ring[i].p, NULL, __ATOMIC_ACQ_REL); size_t on = ring[i].n;
    if (o) munmap(o, on);
    ring[i].n = t; __atomic_store_n(&ring[i].p, b, __ATOMIC_RELEASE);
}
void *realloc(void *q, size_t n)
{
    if (!q) return malloc(n);
    if (!n) { free(q); return NULL; }
    size_t o = ((struct hdr *)q - 1)->size; void *r = malloc(n);
    if (r) { memcpy(r, q, o < n ? o : n); free(q); }
    return r;
}
void *memalign(size_t a, size_t n) { return get(a, n, 1); }
void *aligned_alloc(size_t a, size_t n) { return get(a, n, 1); }
int posix_memalign(void **r, size_t a, size_t n) { void *p = get(a, n, 1); if (!p) return ENOMEM; *r = p; return 0; }
void *valloc(size_t n) { return get(PG, n, 1); }
size_t malloc_usable_size(void *q) { return q ? ((struct hdr *)q - 1)->size : 0; }
