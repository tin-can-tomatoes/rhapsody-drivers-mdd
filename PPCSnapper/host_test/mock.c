/*
 * Mock hardware and kernel for the host-side test of snapper_hw.c.
 * Built 32-bit (gcc -m32) so the driver's pointer<->unsigned casts hold.
 *
 * Models just enough of KeyLargo (FCR1/FCR3, GPIO bytes), the I2S0 cell,
 * the output DBDMA channel, the KeyWest I2C controller with a TAS3004 at
 * 0x6a, and the Open Firmware device tree of the Power Mac G4 MDD (values
 * from its ioreg dump).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "mock.h"

/* ---------------- kernel stand-ins ---------------- */
unsigned int powermac_info[8] = { 9 };
void *kernel_map = (void *)0x1234;
unsigned int page_size = 4096;
int mock_quiet = 0;

void IOLog(const char *fmt, ...)
{
    va_list ap;
    if (mock_quiet) return;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
static unsigned int now_us;
void IODelay(unsigned int us) { now_us += us; }
void IOSleep(unsigned int ms) { now_us += ms * 1000; mock.frames += ms * 44; }
int splhigh(void) { return 7; }
void splx(int s) { (void)s; }
void flush_cache_v(unsigned int va, unsigned int len) { (void)va; (void)len; }
int kmem_alloc_wired(void *map, unsigned int *addr, unsigned int size)
{
    void *p;
    (void)map;
    if (posix_memalign(&p, 4096, size)) return 1;
    *addr = (unsigned int)p;
    return 0;
}
void *IOVmTaskSelf(void) { return (void *)1; }
int IOPhysicalFromVirtual(void *task, unsigned int va, unsigned int *pa)
{
    (void)task;
    *pa = va ^ 0x40000000;          /* distinct from va, same page offset */
    return 0;
}

/* ---------------- hardware model ---------------- */
struct mock_state mock;

#define KL   0x80000000u
#define I2S  0x80010000u
#define DMA  0x80008000u
#define KW   0x80018000u

void mock_reset(void)
{
    memset(&mock, 0, sizeof(mock));
    mock.fcr1 = 0x01800000;         /* EIDE bits on, I2S off */
    mock.fcr3 = 0x00000700;
    mock.codecPresent = 1;
    mock.gpioIn[0x67 - 0x50] = 0x02;    /* headphone-detect high = no phones */
    mock.gpioIn[0x66 - 0x50] = 0x02;    /* line-out-detect high = nothing */
    mock.gpioIn[0x68 - 0x50] = 0x00;
}

static void kw_irq(unsigned int bits) { mock.kwIsr |= bits; }

unsigned int mock_rd32le(unsigned int a)
{
    if (a < 0x80000000u)
        return *(unsigned int *)a;          /* RAM: x86 is little-endian */
    if (a == KL + 0x3c) return mock.fcr1;
    if (a == KL + 0x44) return mock.fcr3;
    if (a == I2S + 0x00) return mock.i2sIntr;
    if (a == I2S + 0x10) return (mock.fcr1 & 0x400) ? mock.i2sSF : 0;
    if (a == I2S + 0x60) return (mock.fcr1 & 0x400) ? mock.i2sDWS : 0;
    if (a == I2S + 0x40) return mock.frames;
    if (a == DMA + 0x04) return mock.dbStatus;
    if (a == DMA + 0x0c) return mock.dbCmdptr;
    mock.badAccess++;
    printf("MOCK: unexpected rd32 %08x\n", a);
    return 0xffffffff;
}

void mock_wr32le(unsigned int a, unsigned int v)
{
    unsigned int m, old;
    if (a < 0x80000000u) { *(unsigned int *)a = v; return; }
    if (a == KL + 0x3c) {
        old = mock.fcr1;
        mock.fcr1 = v;
        if ((old & 0x1000) && !(v & 0x1000))
            mock.i2sIntr |= 0x01000000;     /* clocks stopped */
        mock.fcrWrites++;
        return;
    }
    if (a == KL + 0x44) { mock.fcr3 = v; mock.fcrWrites++; return; }
    if (a == I2S + 0x00) { mock.i2sIntr &= ~v; return; }
    if (a == I2S + 0x10) { mock.i2sSF = v; return; }
    if (a == I2S + 0x60) { mock.i2sDWS = v; return; }
    if (a == DMA + 0x00) {
        m = v >> 16;
        mock.dbControl = (mock.dbControl & ~m) | (v & m & 0xffff);
        mock.dbStatus = (mock.dbStatus & ~0xf0ff) | (mock.dbControl & 0xf0ff);
        if (mock.dbControl & 0x8000) mock.dbStatus |= 0x0400; else mock.dbStatus &= ~0x0400;
        return;
    }
    if (a == DMA + 0x08) return;
    if (a == DMA + 0x0c) { mock.dbCmdptr = v; return; }
    mock.badAccess++;
    printf("MOCK: unexpected wr32 %08x = %08x\n", a, v);
}

unsigned int mock_rd8(unsigned int a)
{
    if (a >= KL + 0x50 && a < KL + 0x80) {
        int i = a - (KL + 0x50);
        return (mock.gpioOut[i] & 0x05) | (mock.gpioIn[i] & 0x02);
    }
    if (a >= KW && a < KW + 0x80 && (a & 0xf) == 0) {
        switch ((a - KW) >> 4) {
        case 0: return mock.kwMode;
        case 1: return mock.kwCtl;
        case 2: return mock.kwStatus;
        case 3: return mock.kwIsr;
        case 4: return mock.kwIer;
        case 5: return mock.kwAddr;
        case 6: return mock.kwSub;
        case 7: return 0;
        }
    }
    mock.badAccess++;
    printf("MOCK: unexpected rd8 %08x\n", a);
    return 0xff;
}

void mock_wr8(unsigned int a, unsigned int v)
{
    if (a >= KL + 0x50 && a < KL + 0x80) {
        int i = a - (KL + 0x50);
        mock.gpioOut[i] = v;
        mock.gpioWrites[i]++;
        /* codec reset line (gpio11, 0x75, active low) */
        if (a == KL + 0x75) {
            if ((v & 0x05) == 0x04) mock.codecInReset = 1;
            else if (mock.codecInReset) { mock.codecInReset = 0; mock.codecResets++; }
        }
        return;
    }
    if (a >= KW && a < KW + 0x80 && (a & 0xf) == 0) {
        switch ((a - KW) >> 4) {
        case 0: mock.kwMode = v; return;
        case 1:
            mock.kwCtl = v;
            if (v & 0x02) {                 /* XADDR: address (+subaddress) phase */
                mock.curLen = 0;
                mock.curSub = mock.kwSub;
                if (mock.codecPresent && !mock.codecInReset && (mock.kwAddr & 0xfe) == 0x6a &&
                    (mock.fcr1 & 0x1000)) {
                    mock.kwStatus |= 0x02;
                } else {
                    mock.kwStatus &= ~0x02;
                    mock.nakPending = 1;
                }
                kw_irq(0x02);
            }
            if (v & 0x04) {                 /* STOP: sent once the pending irq is acked */
                if (mock.curSub < 256 && mock.curLen) {
                    memcpy(mock.tas[mock.curSub], mock.cur, mock.curLen);
                    mock.tasLen[mock.curSub] = mock.curLen;
                    mock.tasWrites++;
                }
                if (mock.kwIsr & 0x03) mock.pendingIrq = 0x04; else kw_irq(0x04);
            }
            return;
        case 2: mock.kwStatus = v; return;
        case 3:
            mock.kwIsr &= ~v;
            if ((v & 0x02) && mock.nakPending) { mock.nakPending = 0; kw_irq(0x04); }
            if ((v & 0x03) && mock.pendingIrq) { kw_irq(mock.pendingIrq); mock.pendingIrq = 0; }
            return;
        case 4: mock.kwIer = v; return;
        case 5: mock.kwAddr = v; return;
        case 6: mock.kwSub = v; return;
        case 7:
            if (mock.curLen < 16) mock.cur[mock.curLen++] = v;
            if (mock.dataNakAfter && mock.curLen >= mock.dataNakAfter) mock.kwStatus &= ~0x02;
            else mock.kwStatus |= 0x02;
            /* the byte goes out once the previous irq is acknowledged */
            if (mock.kwIsr & 0x03) mock.pendingIrq = 0x01; else kw_irq(0x01);
            return;
        }
    }
    mock.badAccess++;
    printf("MOCK: unexpected wr8 %08x = %02x\n", a, v);
}

/* ---------------- device tree ---------------- */
struct prop { const char *name; const void *data; int len; };
struct node { const char *nm; struct prop p[16]; int np; struct node *kid[32]; int nk; };

static struct node *nn(struct node *parent, const char *name)
{
    struct node *n = calloc(1, sizeof(*n));
    n->nm = name;
    n->p[n->np].name = "name"; n->p[n->np].data = name; n->p[n->np].len = strlen(name) + 1; n->np++;
    if (parent) parent->kid[parent->nk++] = n;
    return n;
}
static void ps(struct node *n, const char *name, const char *v)
{
    n->p[n->np].name = name; n->p[n->np].data = v; n->p[n->np].len = strlen(v) + 1; n->np++;
}
static void pu(struct node *n, const char *name, int cnt, ...)
{
    unsigned int *d = malloc(cnt * 4);
    va_list ap; int i;
    va_start(ap, cnt);
    for (i = 0; i < cnt; i++) d[i] = va_arg(ap, unsigned int);
    va_end(ap);
    n->p[n->np].name = name; n->p[n->np].data = d; n->p[n->np].len = cnt * 4; n->np++;
}

static struct node *root;

void mock_build_dt(int variant)
{
    struct node *pci, *macio, *gpio, *g, *i2s, *i2sa, *snd, *i2c, *deq, *uni, *ui2c;
    root = nn(NULL, "device-tree");
    ps(root, "model", "PowerMac3,1");
    /* uni-n keywest first, so a naive "first keywest" search would pick it */
    uni = nn(root, "uni-n");
    ui2c = nn(uni, "i2c");
    ps(ui2c, "compatible", "keywest-i2c");
    pu(ui2c, "AAPL,address", 1, 0xf8001000);
    pu(ui2c, "reg", 2, 0xf8001000, 0x1000);
    nn(ui2c, "i2c-hwclock");
    pci = nn(root, "pci");
    macio = nn(pci, "mac-io");
    gpio = nn(macio, "gpio");
    pu(gpio, "reg", 2, 0x50, 0x30);
#define GP(nm, ag, addr, act) g = nn(gpio, nm); ps(g, "audio-gpio", ag); \
        pu(g, "AAPL,address", 1, addr); pu(g, "audio-gpio-active-state", 1, act); pu(g, "reg", 1, (addr) & 0xff)
    GP("gpio5", "headphone-mute", 0x8000006f, 1);
    GP("extint-gpio15", "headphone-detect", 0x80000067, 0);
    if (variant != 2) { GP("gpio6", "amp-mute", 0x80000070, 0); }
    GP("extint-gpio16", "speaker-detect", 0x80000068, 1);
    GP("extint-gpio14", "line-output-detect", 0x80000066, 0);
    GP("gpio12", "master-mute", 0x80000076, 1);
    if (variant == 3) { GP("gpio11", "audio-hw-reset", 0x80000077, 0); }
    else { GP("gpio11", "audio-hw-reset", 0x80000075, 0); }
    i2s = nn(macio, "i2s");
    pu(i2s, "reg", 10, 0x10000, 0x1000, 0x8000, 0x100, 0x8100, 0x100, 0x8200, 0x100, 0x8300, 0x100);
    ps(i2s, "device_type", "i2s");
    i2sa = nn(i2s, "i2s-a");
    ps(i2sa, "compatible", "i2sbus");
    pu(i2sa, "reg", 6, 0x10000, 0x1000, 0x8000, 0x100, 0x8100, 0x100);
    snd = nn(i2sa, "sound");
    ps(snd, "compatible", variant == 1 ? "tumbler" : "snapper");
    pu(snd, "sample-rates", 3, 2, 44100u << 16, 48000u << 16);
    pu(snd, "mclk-sample-rate-ratio", 1, 0x100);
    i2c = nn(macio, "i2c");
    ps(i2c, "compatible", "keywest-i2c");
    pu(i2c, "AAPL,address", 1, 0x80018000);
    pu(i2c, "reg", 2, 0x18000, 0x1000);
    pu(i2c, "AAPL,address-step", 1, 0x10);
    pu(i2c, "AAPL,i2c-rate", 1, 100);
    nn(i2c, "cereal");
    deq = nn(i2c, "deq");
    pu(deq, "i2c-address", 1, 0x6a);
}

int DTLookupEntry(void *sp, const char *path, void **found)
{
    (void)sp;
    if (strcmp(path, "/")) return -1;
    *found = root;
    return 1;
}
int DTGetProperty(void *e, const char *name, void **val, int *size)
{
    struct node *n = e; int i;
    for (i = 0; i < n->np; i++)
        if (!strcmp(n->p[i].name, name)) { *val = (void *)n->p[i].data; *size = n->p[i].len; return 1; }
    return -1;
}
struct iter { struct node *n; int i; };
int DTCreateEntryIterator(void *e, void **it)
{
    struct iter *x = malloc(sizeof(*x)); x->n = e ? e : root; x->i = 0; *it = x; return 1;
}
int DTDisposeEntryIterator(void *it) { free(it); return 1; }
int DTIterateEntries(void *it, void **next)
{
    struct iter *x = it;
    if (x->i >= x->n->nk) { *next = 0; return 0; }
    *next = x->n->kid[x->i++];
    return 1;
}
