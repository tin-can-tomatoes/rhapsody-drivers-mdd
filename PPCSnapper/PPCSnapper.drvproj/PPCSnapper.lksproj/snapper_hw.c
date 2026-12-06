/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * snapper_hw.c - hardware layer of the PPCSnapper sound driver
 * (TAS3004 "snapper" on KeyLargo I2S0, Power Mac G4 MDD, Rhapsody 5.6).
 *
 * Register facts used here (public sources: Linux sound/aoa/soundbus/i2sbus,
 * sound/aoa/codecs/tas.c, sound/ppc/tumbler.c, arch/powerpc/include/asm/
 * keylargo.h and dbdma.h, arch/powerpc/platforms/powermac/low_i2c.c; values
 * cross-checked against the MDD device tree):
 *
 *   KeyLargo FCR1 (base+0x3c): I2S0 cell enable 0x400, I2S0 clock enable
 *     0x1000, I2S0 enable 0x2000.  FCR3 (base+0x44): 45.1584 MHz clock
 *     enable 0x400.
 *   KeyLargo GPIO byte registers: bit0 output level, bit1 input level,
 *     bit2 output enable.
 *   I2S cell: 0x00 interrupt control, 0x10 serial format, 0x40 frame count,
 *     0x60 data word sizes.  44.1 kHz with MCLK = 256 fs and a 64 fs bit
 *     clock: 45.1584 MHz source, MCLK divider 4, SCLK divider 4, I2S 64x,
 *     clock master -> 0x41190000; 16-bit stereo in and out -> 0x02000200.
 *   DBDMA: control 0x00 (mask<<16|value), status 0x04, cmdptr 0x0c;
 *     16-byte little-endian descriptors.
 *   KeyWest I2C: 8 byte registers at a stride of AAPL,address-step (0x10):
 *     mode, control, status, isr, ier, addr, subaddr, data.
 *   TAS3004: MCS 0x01, DRC 0x02 (6 bytes), volume 0x04 (6 bytes, 8.16),
 *     treble 0x05, bass 0x06, mixer L/R 0x07/0x08 (9 bytes, 4.20),
 *     analog control 0x40, MCS2 0x43.
 */

#ifdef SN_HOST_TEST
#include "sn_host.h"            /* host-side unit test with mocked hardware */
#else
#include <driverkit/generalFuncs.h>
#endif
#include "snapper_hw.h"

/* ---------- kernel symbols with no header in the 1.0 developer tools ---------- */

typedef struct OpaqueDTEntry *DTEntry;
typedef struct OpaqueDTEntryIterator *DTEntryIterator;
#define kDTSuccess 1

extern int DTLookupEntry(DTEntry searchPoint, const char *path, DTEntry *found);
extern int DTGetProperty(DTEntry entry, const char *name, void **value, int *size);
extern int DTCreateEntryIterator(DTEntry start, DTEntryIterator *iter);
extern int DTDisposeEntryIterator(DTEntryIterator iter);
extern int DTIterateEntries(DTEntryIterator iter, DTEntry *next);

extern unsigned int powermac_info[];    /* word 0: machine class, 9 = Sawtooth */
extern void *kernel_map;
extern int  kmem_alloc_wired(void *map, unsigned int *addr, unsigned int size);
extern unsigned int page_size;
extern void flush_cache_v(unsigned int va, unsigned int length);
extern int  splhigh(void);
extern void splx(int s);
extern int  strcmp(const char *a, const char *b);
extern void bzero(void *p, unsigned int n);
/* from driverkit/kernelDriver.h, which cannot be included from C (uses id) */
extern void *IOVmTaskSelf(void);
extern int  IOPhysicalFromVirtual(void *task, unsigned int va, unsigned int *pa);

int snDebug = 1;
SnapperHW snHW;

/* ---------- register access ---------- */

#ifdef SN_HOST_TEST
#define rd32le mock_rd32le
#define wr32le mock_wr32le
#define rd8    mock_rd8
#define wr8    mock_wr8
#else
static __inline__ unsigned int rd32le(unsigned int addr)
{
    unsigned int v;
    __asm__ __volatile__ ("lwbrx %0,0,%1\n\teieio" : "=r" (v) : "r" (addr) : "memory");
    return v;
}

static __inline__ void wr32le(unsigned int addr, unsigned int v)
{
    __asm__ __volatile__ ("stwbrx %0,0,%1\n\teieio" : : "r" (v), "r" (addr) : "memory");
}

static __inline__ unsigned int rd8(unsigned int addr)
{
    unsigned int v;
    v = *(volatile unsigned char *)addr;
    __asm__ __volatile__ ("eieio" : : : "memory");
    return v;
}

static __inline__ void wr8(unsigned int addr, unsigned int v)
{
    *(volatile unsigned char *)addr = (unsigned char)v;
    __asm__ __volatile__ ("eieio" : : : "memory");
}
#endif

/* KeyLargo */
#define KL_FCR1                 0x3c
#define KL_FCR3                 0x44
#define KL1_I2S0_CELL_ENABLE    0x00000400
#define KL1_I2S0_CLK_ENABLE     0x00001000
#define KL1_I2S0_ENABLE         0x00002000
#define KL1_I2S0_BITS           (KL1_I2S0_CELL_ENABLE | KL1_I2S0_CLK_ENABLE | KL1_I2S0_ENABLE)
#define KL3_CLK45_ENABLE        0x00000400

/* I2S cell */
#define I2S_INTR_CTL            0x00
#define I2S_SERIAL_FORMAT       0x10
#define I2S_FRAME_COUNT         0x40
#define I2S_DATA_WORD_SIZES     0x60
#define I2S_PENDING_CLOCKS_STOPPED 0x01000000
#define I2S_SF_44K_256FS_64X    0x41190000  /* 45MHz src | mclk/4 | sclk/4 | master | I2S 64x */
#define I2S_DWS_16BIT_STEREO    0x02000200

/* DBDMA */
#define DB_CONTROL              0x00
#define DB_STATUS               0x04
#define DB_CMDPTR_HI            0x08
#define DB_CMDPTR               0x0c
#define DB_RUN                  0x8000
#define DB_PAUSE                0x4000
#define DB_FLUSH                0x2000
#define DB_WAKE                 0x1000
#define DB_DEAD                 0x0800
#define DB_ACTIVE               0x0400
#define DB_CMD_OUTPUT_MORE      0x0000
#define DB_CMD_NOP              0x6000
#define DB_CMD_STOP             0x7000
#define DB_BR_ALWAYS            0x000c

/* KeyWest I2C */
#define KW_MODE                 0
#define KW_CONTROL              1
#define KW_STATUS               2
#define KW_ISR                  3
#define KW_IER                  4
#define KW_ADDR                 5
#define KW_SUBADDR              6
#define KW_DATA                 7
#define KW_MODE_100KHZ          0x00
#define KW_MODE_50KHZ           0x01
#define KW_MODE_25KHZ           0x02
#define KW_MODE_STANDARDSUB     0x08
#define KW_CTL_AAK              0x01
#define KW_CTL_XADDR            0x02
#define KW_CTL_STOP             0x04
#define KW_STAT_BUSY            0x01
#define KW_STAT_LAST_AAK        0x02
#define KW_IRQ_DATA             0x01
#define KW_IRQ_ADDR             0x02
#define KW_IRQ_STOP             0x04
#define KW_IRQ_START            0x08
#define KW_IRQ_MASK             0x0f

/* TAS3004 */
#define TAS_REG_MCS             0x01
#define TAS_REG_DRC             0x02
#define TAS_REG_VOL             0x04
#define TAS_REG_TREBLE          0x05
#define TAS_REG_BASS            0x06
#define TAS_REG_LMIX            0x07
#define TAS_REG_RMIX            0x08
#define TAS_REG_ACR             0x40
#define TAS_REG_MCS2            0x43

/* ---------- small helpers ---------- */

static unsigned int i2s_rd(unsigned int off) { return rd32le(snHW.i2sPhys + off); }
static void i2s_wr(unsigned int off, unsigned int v) { wr32le(snHW.i2sPhys + off, v); }
static unsigned int db_rd(unsigned int off) { return rd32le(snHW.dmaOutPhys + off); }
static void db_wr(unsigned int off, unsigned int v) { wr32le(snHW.dmaOutPhys + off, v); }

unsigned int sn_i2s_read(unsigned int off)
{
    if (!snHW.hwUp || snHW.fake)
        return 0;
    return i2s_rd(off);
}

unsigned int sn_machine_class(void)
{
    return powermac_info[0];
}

/* ---------- device tree discovery ---------- */

static int dt_u32s(DTEntry e, const char *name, unsigned int *out, int max)
{
    void *p;
    int sz, i, n;

    if (e == 0 || DTGetProperty(e, name, &p, &sz) != kDTSuccess || sz < 4)
        return 0;
    n = sz / 4;
    if (n > max)
        n = max;
    for (i = 0; i < n; i++)
        out[i] = ((unsigned int *)p)[i];
    return n;
}

static const char *dt_str(DTEntry e, const char *name)
{
    void *p;
    int sz;

    if (e == 0 || DTGetProperty(e, name, &p, &sz) != kDTSuccess || sz < 1)
        return 0;
    if (((char *)p)[sz - 1] != 0)
        return 0;
    return (const char *)p;
}

static int dt_is(DTEntry e, const char *name, const char *value)
{
    const char *s = dt_str(e, name);
    return s != 0 && strcmp(s, value) == 0;
}

static struct {
    DTEntry sound, soundParent, i2c, deq;
    unsigned int gpioReg[SN_GP_COUNT];
    int nSnapper, nTumbler, nDeq;
} dtf;

static void dt_visit(DTEntry e, DTEntry parent)
{
    const char *ag;
    int i;
    unsigned int v;

    if (dt_is(e, "compatible", "snapper")) {
        dtf.nSnapper++;
        if (dtf.sound == 0) {
            dtf.sound = e;
            dtf.soundParent = parent;
        }
    }
    if (dt_is(e, "compatible", "tumbler"))
        dtf.nTumbler++;
    if (dt_is(e, "name", "deq")) {
        dtf.nDeq++;
        if (dtf.deq == 0) {
            dtf.deq = e;
            dtf.i2c = parent;
        }
    }
    ag = dt_str(e, "audio-gpio");
    if (ag != 0) {
        for (i = 0; i < SN_GP_COUNT; i++) {
            if (strcmp(ag, snHW.gp[i].name) != 0)
                continue;
            if (snHW.gp[i].addr != 0) {
                SNLOG(1, (SNP "DT: duplicate audio-gpio '%s', keeping the first\n", ag));
                break;
            }
            if (dt_u32s(e, "AAPL,address", &v, 1) == 1)
                snHW.gp[i].addr = v;
            if (dt_u32s(e, "audio-gpio-active-state", &v, 1) == 1)
                snHW.gp[i].active = v ? 1 : 0;
            else
                snHW.gp[i].active = -1;
            if (dt_u32s(e, "reg", &v, 1) == 1)
                dtf.gpioReg[i] = v;
            SNLOG(2, (SNP "DT: audio-gpio %-18s AAPL,address %08x active-state %d reg %x\n",
                      ag, snHW.gp[i].addr, snHW.gp[i].active, dtf.gpioReg[i]));
            break;
        }
    }
}

static void dt_walk(DTEntry e, DTEntry parent, int depth)
{
    DTEntryIterator it;
    DTEntry child;

    dt_visit(e, parent);
    if (depth >= 16)
        return;
    if (DTCreateEntryIterator(e, &it) != kDTSuccess)
        return;
    while (DTIterateEntries(it, &child) == kDTSuccess && child != 0)
        dt_walk(child, e, depth + 1);
    DTDisposeEntryIterator(it);
}

static int in_macio(unsigned int a, unsigned int len)
{
    return a >= snHW.macioBase && a + len <= snHW.macioBase + 0x80000 && a + len > a;
}

int sn_discover(int allowOther)
{
    DTEntry root;
    unsigned int v[8], kwReg, base2;
    int i, n, ok = 1, mismatch = 0;
    const char *s;

    bzero(&snHW, sizeof(snHW));
    bzero(&dtf, sizeof(dtf));
    snHW.gp[SN_GP_HP_MUTE].name     = "headphone-mute";    snHW.gp[SN_GP_HP_MUTE].expect     = 0x8000006f;
    snHW.gp[SN_GP_AMP_MUTE].name    = "amp-mute";          snHW.gp[SN_GP_AMP_MUTE].expect    = 0x80000070;
    snHW.gp[SN_GP_MASTER_MUTE].name = "master-mute";       snHW.gp[SN_GP_MASTER_MUTE].expect = 0x80000076;
    snHW.gp[SN_GP_RESET].name       = "audio-hw-reset";    snHW.gp[SN_GP_RESET].expect       = 0x80000075;
    snHW.gp[SN_GP_HP_DETECT].name   = "headphone-detect";  snHW.gp[SN_GP_HP_DETECT].expect   = 0x80000067;
    snHW.gp[SN_GP_LINE_DETECT].name = "line-output-detect"; snHW.gp[SN_GP_LINE_DETECT].expect = 0x80000066;
    snHW.gp[SN_GP_SPK_DETECT].name  = "speaker-detect";    snHW.gp[SN_GP_SPK_DETECT].expect  = 0x80000068;
    snHW.gp[SN_GP_AMP_MUTE].required = 1;
    snHW.gp[SN_GP_RESET].required = 1;
    for (i = 0; i < SN_GP_COUNT; i++)
        snHW.gp[i].active = -1;

    if (DTLookupEntry(0, "/", &root) != kDTSuccess) {
        IOLog(SNP "DT: cannot look up the device tree root\n");
        return 0;
    }
    s = dt_str(root, "model");
    SNLOG(1, (SNP "DT: root model '%s'\n", s ? s : "(none)"));
    dt_walk(root, 0, 0);

    SNLOG(1, (SNP "DT: %d snapper node(s), %d tumbler node(s), %d deq node(s)\n",
              dtf.nSnapper, dtf.nTumbler, dtf.nDeq));
    if (dtf.sound == 0) {
        if (dtf.nTumbler)
            IOLog(SNP "DT: this machine has a TAS3001 (tumbler), which this driver does not support\n");
        else
            IOLog(SNP "DT: no sound node with compatible \"snapper\" - not a TAS3004 machine\n");
        return 0;
    }
    if (dtf.nSnapper != 1) {
        IOLog(SNP "DT: more than one snapper node; refusing to guess\n");
        return 0;
    }

    /* The sound node's parent is i2s-a: three reg pairs (cell, out DMA, in DMA). */
    s = dt_str(dtf.soundParent, "name");
    n = dt_u32s(dtf.soundParent, "reg", snHW.i2sReg, 6);
    SNLOG(1, (SNP "DT: sound parent '%s' reg %x/%x %x/%x %x/%x (%d cells)\n", s ? s : "?",
              snHW.i2sReg[0], snHW.i2sReg[1], snHW.i2sReg[2], snHW.i2sReg[3],
              snHW.i2sReg[4], snHW.i2sReg[5], n));
    if (s == 0 || strcmp(s, "i2s-a") != 0 || n < 4) {
        IOLog(SNP "DT: sound node is not under an i2s-a node with cell and DMA ranges\n");
        return 0;
    }
    if (snHW.i2sReg[1] < 0x100 || snHW.i2sReg[3] < 0x100) {
        IOLog(SNP "DT: i2s-a ranges too small\n");
        return 0;
    }

    n = dt_u32s(dtf.sound, "sample-rates", v, 5);
    snHW.nSampleRates = 0;
    for (i = 1; i < n && snHW.nSampleRates < 4; i++)
        snHW.sampleRates[snHW.nSampleRates++] = v[i] >> 16;
    if (dt_u32s(dtf.sound, "mclk-sample-rate-ratio", v, 1) == 1)
        snHW.mclkRatio = v[0];
    SNLOG(1, (SNP "DT: sample-rates %d: %d %d, mclk ratio %d\n", snHW.nSampleRates,
              snHW.sampleRates[0], snHW.sampleRates[1], snHW.mclkRatio));
    for (i = 0; i < snHW.nSampleRates; i++)
        if (snHW.sampleRates[i] == 44100)
            break;
    if (i == snHW.nSampleRates) {
        IOLog(SNP "DT: 44100 Hz is not in sample-rates\n");
        ok = 0;
    }
    if (snHW.mclkRatio != 256) {
        IOLog(SNP "DT: mclk-sample-rate-ratio is %d, this driver only knows 256\n", snHW.mclkRatio);
        ok = 0;
    }

    /* Codec control port: the i2c node holding "deq". */
    if (dtf.deq == 0 || dtf.i2c == 0) {
        IOLog(SNP "DT: no deq node, cannot find the codec's I2C port\n");
        return 0;
    }
    if (dt_u32s(dtf.deq, "i2c-address", v, 1) != 1) {
        IOLog(SNP "DT: deq has no i2c-address\n");
        return 0;
    }
    snHW.codecAddr = v[0] & 0xff;
    if (snHW.codecAddr == 0x34 || snHW.codecAddr == 0x35)    /* 7-bit form */
        snHW.codecAddr <<= 1;
    if (!dt_is(dtf.i2c, "compatible", "keywest-i2c") && !dt_is(dtf.i2c, "compatible", "keywest")) {
        IOLog(SNP "DT: deq's parent is not a keywest I2C controller\n");
        return 0;
    }
    if (dt_u32s(dtf.i2c, "AAPL,address", v, 1) != 1 || dt_u32s(dtf.i2c, "reg", &kwReg, 1) != 1) {
        IOLog(SNP "DT: keywest node lacks AAPL,address or reg\n");
        return 0;
    }
    snHW.kwPhys = v[0];
    snHW.kwStep = 0x10;
    if (dt_u32s(dtf.i2c, "AAPL,address-step", v, 1) == 1)
        snHW.kwStep = v[0];
    snHW.kwRate = 25;
    if (dt_u32s(dtf.i2c, "AAPL,i2c-rate", v, 1) == 1)
        snHW.kwRate = v[0];
    snHW.macioBase = snHW.kwPhys - kwReg;
    SNLOG(1, (SNP "DT: keywest at %08x (reg %x, step %x, %d kHz), codec I2C address %02x\n",
              snHW.kwPhys, kwReg, snHW.kwStep, snHW.kwRate, snHW.codecAddr));

    for (i = 0; i < SN_GP_COUNT; i++) {
        if (snHW.gp[i].addr == 0) {
            IOLog(SNP "DT: audio-gpio '%s' not found%s\n", snHW.gp[i].name,
                  snHW.gp[i].required ? " (required)" : "");
            if (snHW.gp[i].required)
                ok = 0;
            continue;
        }
        if (snHW.gp[i].active < 0) {
            IOLog(SNP "DT: audio-gpio '%s' has no active-state\n", snHW.gp[i].name);
            ok = 0;
        }
        if (dtf.gpioReg[i] != 0) {
            base2 = snHW.gp[i].addr - dtf.gpioReg[i];
            if (base2 != snHW.macioBase) {
                IOLog(SNP "DT: '%s' implies mac-io base %08x, keywest implies %08x\n",
                      snHW.gp[i].name, base2, snHW.macioBase);
                ok = 0;
            }
        }
    }

    snHW.i2sPhys = snHW.macioBase + snHW.i2sReg[0];
    snHW.dmaOutPhys = snHW.macioBase + snHW.i2sReg[2];
    IOLog(SNP "DT: mac-io %08x, I2S cell %08x, output DBDMA %08x, keywest %08x\n",
          snHW.macioBase, snHW.i2sPhys, snHW.dmaOutPhys, snHW.kwPhys);

    /* Everything must sit inside the KeyLargo window covered by the kernel's
     * 0x80000000 segment mapping. */
    if (snHW.macioBase < 0x80000000 || snHW.macioBase > 0x8ff80000 || (snHW.macioBase & 0x7ffff)) {
        IOLog(SNP "DT: mac-io base %08x is outside the kernel's 0x80000000 I/O segment\n", snHW.macioBase);
        return 0;
    }
    if (!in_macio(snHW.i2sPhys, 0x100) || !in_macio(snHW.dmaOutPhys, 0x20) ||
        !in_macio(snHW.kwPhys, snHW.kwStep * 8)) {
        IOLog(SNP "DT: a register block lies outside mac-io\n");
        return 0;
    }
    for (i = 0; i < SN_GP_COUNT; i++)
        if (snHW.gp[i].addr != 0 && !in_macio(snHW.gp[i].addr, 1)) {
            IOLog(SNP "DT: gpio '%s' at %08x lies outside mac-io\n", snHW.gp[i].name, snHW.gp[i].addr);
            return 0;
        }

    /* Compare with what the MDD's device tree shows. */
    if (snHW.macioBase != 0x80000000 || snHW.i2sReg[0] != 0x10000 || snHW.i2sReg[2] != 0x8000 ||
        snHW.kwPhys != 0x80018000 || snHW.kwStep != 0x10 || snHW.codecAddr != 0x6a)
        mismatch = 1;
    for (i = 0; i < SN_GP_COUNT; i++)
        if (snHW.gp[i].addr != 0 && snHW.gp[i].addr != snHW.gp[i].expect)
            mismatch = 1;
    if (snHW.gp[SN_GP_HP_MUTE].active != 1 || snHW.gp[SN_GP_AMP_MUTE].active != 0 ||
        snHW.gp[SN_GP_RESET].active != 0)
        mismatch = 1;
    if (mismatch) {
        IOLog(SNP "DT: values differ from the Power Mac G4 MDD this driver was written for%s\n",
              allowOther ? " (continuing: Allow Other Machines = Yes)" : "");
        if (!allowOther)
            ok = 0;
    } else {
        SNLOG(1, (SNP "DT: all addresses match the MDD layout\n"));
    }
    return ok;
}

/* ---------- GPIOs ---------- */

/* assert = 1 drives the line to its active state (mute on / reset on). */
static void gpio_set(int idx, int assert)
{
    SnGpio *g = &snHW.gp[idx];
    int level;

    if (g->addr == 0 || g->active < 0)
        return;
    level = assert ? g->active : !g->active;
    wr8(g->addr, 0x04 | level);
    (void)rd8(g->addr);
}

/* 1 = asserted (jack inserted), 0 = not, -1 = no such gpio */
static int gpio_asserted(int idx)
{
    SnGpio *g = &snHW.gp[idx];
    int level;

    if (g->addr == 0 || g->active < 0)
        return -1;
    level = (rd8(g->addr) & 0x02) ? 1 : 0;
    return level == g->active;
}

static void amps_all_mute(void)
{
    gpio_set(SN_GP_AMP_MUTE, 1);
    gpio_set(SN_GP_HP_MUTE, 1);
    gpio_set(SN_GP_MASTER_MUTE, 1);
}

void sn_update_amps(int useDetect, int force)
{
    int hp = 0, line = 0, mute;

    if (!snHW.hwUp || snHW.fake)
        return;
    if (useDetect) {
        hp = gpio_asserted(SN_GP_HP_DETECT);
        line = gpio_asserted(SN_GP_LINE_DETECT);
        if (hp < 0) hp = 0;
        if (line < 0) line = 0;
    }
    mute = (hp || line) ? 1 : 0;
    if (!force && mute == snHW.speakerMuted && hp == snHW.lastHp && line == snHW.lastLine)
        return;
    gpio_set(SN_GP_MASTER_MUTE, 0);
    gpio_set(SN_GP_HP_MUTE, 0);
    gpio_set(SN_GP_AMP_MUTE, mute);
    snHW.speakerMuted = mute;
    snHW.lastHp = hp;
    snHW.lastLine = line;
    SNLOG(1, (SNP "outputs: headphones %s, line out %s -> speaker amp %s, headphone amp on%s\n",
              hp ? "in" : "out", line ? "in" : "out", mute ? "muted" : "on",
              useDetect ? "" : " (detection off)"));
    if (snDebug >= 2) {
        int i;
        for (i = 0; i < SN_GP_COUNT; i++)
            if (snHW.gp[i].addr)
                IOLog(SNP "  gpio %-18s @%08x = %02x\n", snHW.gp[i].name, snHW.gp[i].addr,
                      rd8(snHW.gp[i].addr));
    }
}

/* ---------- KeyWest I2C (polled, write only) ----------
 *
 * kw_wr() and kw_write() below are adapted from the Linux kernel's
 * arch/powerpc/platforms/powermac/low_i2c.c (__kw_write_reg, kw_i2c_xfer,
 * kw_i2c_handle_interrupt), Copyright (C) 2003-2005 Ben. Herrenschmidt
 * (benh@kernel.crashing.org), licensed GPL-2.0-or-later.
 */

static unsigned int kw_reg(int r) { return snHW.kwPhys + r * snHW.kwStep; }
static unsigned int kw_rd(int r) { return rd8(kw_reg(r)); }
static void kw_wr(int r, unsigned int v)
{
    wr8(kw_reg(r), v);
    (void)rd8(kw_reg(KW_SUBADDR));
}

static unsigned int kw_wait(void)
{
    unsigned int isr;
    int i;

    /* up to ~250 ms; the TAS parts are known to stretch the clock */
    for (i = 0; i < 12500; i++) {
        isr = kw_rd(KW_ISR) & KW_IRQ_MASK;
        if (isr)
            return isr;
        IODelay(20);
    }
    return 0;
}

enum { KWS_IDLE, KWS_ADDR, KWS_WRITE, KWS_STOP };
#define KW_OK           0
#define KW_ERR_NAK_ADDR (-1)
#define KW_ERR_NAK_DATA (-2)
#define KW_ERR_TIMEOUT  (-3)
#define KW_ERR_STATE    (-4)

static const char *kw_errstr(int e)
{
    switch (e) {
    case KW_OK: return "ok";
    case KW_ERR_NAK_ADDR: return "no ACK on address (codec absent, held in reset or unclocked?)";
    case KW_ERR_NAK_DATA: return "no ACK on data";
    case KW_ERR_TIMEOUT: return "timeout waiting for the controller";
    default: return "controller state error";
    }
}

static int kw_write(unsigned int sub, const unsigned char *data, int len)
{
    unsigned int isr, ack, mode;
    int state, result = KW_OK, pos = 0, guard;

    switch (snHW.kwRate) {
    case 100: mode = KW_MODE_100KHZ; break;
    case 50:  mode = KW_MODE_50KHZ; break;
    default:  mode = KW_MODE_25KHZ; break;
    }
    kw_wr(KW_IER, 0);
    isr = kw_rd(KW_ISR);
    kw_wr(KW_ISR, isr);
    kw_wr(KW_MODE, mode | KW_MODE_STANDARDSUB);     /* channel 0 */
    kw_wr(KW_STATUS, 0);
    kw_wr(KW_ADDR, snHW.codecAddr & 0xfe);
    kw_wr(KW_SUBADDR, sub);
    state = KWS_ADDR;
    kw_wr(KW_CONTROL, KW_CTL_XADDR);

    for (guard = 0; state != KWS_IDLE && guard < 200; guard++) {
        isr = kw_wait();
        if (isr == 0) {
            if (state != KWS_STOP) {
                kw_wr(KW_CONTROL, KW_CTL_STOP);
                state = KWS_STOP;
                result = KW_ERR_TIMEOUT;
                continue;
            }
            ack = kw_rd(KW_STATUS);
            if (ack & KW_STAT_BUSY)
                kw_wr(KW_STATUS, 0);
            if (result == KW_OK)
                result = KW_ERR_TIMEOUT;
            state = KWS_IDLE;
            break;
        }
        if (isr & KW_IRQ_ADDR) {
            ack = kw_rd(KW_STATUS);
            if (state != KWS_ADDR) {
                kw_wr(KW_CONTROL, KW_CTL_STOP);
                state = KWS_STOP;
                result = KW_ERR_STATE;
            } else if ((ack & KW_STAT_LAST_AAK) == 0) {
                result = KW_ERR_NAK_ADDR;
                state = KWS_STOP;       /* controller sends the stop itself */
            } else if (len == 0) {
                kw_wr(KW_CONTROL, KW_CTL_STOP);
                state = KWS_STOP;
            } else {
                state = KWS_WRITE;
                kw_wr(KW_DATA, data[pos++]);
            }
            kw_wr(KW_ISR, KW_IRQ_ADDR);
        }
        if (isr & KW_IRQ_DATA) {
            if (state == KWS_WRITE) {
                ack = kw_rd(KW_STATUS);
                if ((ack & KW_STAT_LAST_AAK) == 0) {
                    result = KW_ERR_NAK_DATA;
                    state = KWS_STOP;
                } else if (pos < len) {
                    kw_wr(KW_DATA, data[pos++]);
                } else {
                    kw_wr(KW_CONTROL, KW_CTL_STOP);
                    state = KWS_STOP;
                }
            } else if (state != KWS_STOP) {
                kw_wr(KW_CONTROL, KW_CTL_STOP);
                state = KWS_STOP;
                result = KW_ERR_STATE;
            }
            kw_wr(KW_ISR, KW_IRQ_DATA);
        }
        if (isr & KW_IRQ_STOP) {
            kw_wr(KW_ISR, KW_IRQ_STOP);
            if (state != KWS_STOP && result == KW_OK)
                result = KW_ERR_STATE;
            state = KWS_IDLE;
        }
        if (isr & KW_IRQ_START)
            kw_wr(KW_ISR, KW_IRQ_START);
    }
    if (state != KWS_IDLE && result == KW_OK)
        result = KW_ERR_STATE;
    kw_wr(KW_IER, 0);
    return result;
}

static int tas_write(unsigned int reg, const unsigned char *data, int len, const char *what)
{
    int r, tries;

    for (tries = 0; tries < 3; tries++) {
        r = kw_write(reg, data, len);
        if (r == KW_OK) {
            SNLOG(2, (SNP "i2c: wrote TAS reg %02x (%s), %d byte(s)%s\n", reg, what, len,
                      tries ? " after retry" : ""));
            return 1;
        }
        IOLog(SNP "i2c: TAS reg %02x (%s) attempt %d failed: %s (keywest status %02x isr %02x)\n",
              reg, what, tries + 1, kw_errstr(r), kw_rd(KW_STATUS), kw_rd(KW_ISR));
        IODelay(2000);
    }
    return 0;
}

/* ---------- TAS3004 ---------- */

/* 0 dB .. -5.5 dB in 0.5 dB steps, volume register format 8.16 */
static const unsigned int snVolTab[12] = {
    65536, 61870, 58409, 55142, 52057, 49145, 46396, 43801, 41350, 39037, 36854, 34792
};

static unsigned int vol_value(int db)
{
    int k;

    if (db >= 0)
        return 0x010000;
    if (db <= -80)
        return 0;
    k = -2 * db;
    return snVolTab[k % 12] >> (k / 12);
}

int sn_set_volume(int leftDb, int rightDb, int mute)
{
    unsigned char b[6];
    unsigned int l, r;

    if (!snHW.hwUp)
        return 0;
    l = mute ? 0 : vol_value(leftDb);
    r = mute ? 0 : vol_value(rightDb);
    b[0] = l >> 16; b[1] = l >> 8; b[2] = l;
    b[3] = r >> 16; b[4] = r >> 8; b[5] = r;
    SNLOG(1, (SNP "volume: left %d dB right %d dB%s -> %06x %06x\n", leftDb, rightDb,
              mute ? " muted" : "", l, r));
    if (snHW.fake)
        return 1;
    return tas_write(TAS_REG_VOL, b, 6, "volume");
}

static int tas_program(int volDb)
{
    unsigned char b[9];

    /* main control: SCLK = 64 fs, I2S, 16-bit words (as sound/ppc/tumbler.c) */
    b[0] = (1 << 6) | (2 << 4) | 0;
    if (!tas_write(TAS_REG_MCS, b, 1, "main control"))
        return 0;
    /* main control 2: all-pass (equaliser bypassed) */
    b[0] = 0x02;
    if (!tas_write(TAS_REG_MCS2, b, 1, "main control 2"))
        return 0;
    /* dynamic range compression off */
    b[0] = 0x51; b[1] = 0x02; b[2] = 0x77; b[3] = 0xb0; b[4] = 0x60; b[5] = 0xa0;
    if (!tas_write(TAS_REG_DRC, b, 6, "DRC off"))
        return 0;
    /* bass and treble flat (0x72 = 0 dB) */
    b[0] = 0x72;
    if (!tas_write(TAS_REG_TREBLE, b, 1, "treble 0 dB"))
        return 0;
    if (!tas_write(TAS_REG_BASS, b, 1, "bass 0 dB"))
        return 0;
    /* mixers: serial input 1 (the I2S data) at unity, input 2 and analog off */
    b[0] = 0x10; b[1] = 0x00; b[2] = 0x00;
    b[3] = b[4] = b[5] = b[6] = b[7] = b[8] = 0;
    if (!tas_write(TAS_REG_LMIX, b, 9, "left mixer"))
        return 0;
    if (!tas_write(TAS_REG_RMIX, b, 9, "right mixer"))
        return 0;
    /* analog control: input A, no de-emphasis, analog section powered */
    b[0] = 0x00;
    if (!tas_write(TAS_REG_ACR, b, 1, "analog control"))
        return 0;
    return sn_set_volume(volDb, volDb, 0);
}

static void codec_reset(void)
{
    /* sequence and timing from sound/ppc/tumbler.c (normal reset) */
    gpio_set(SN_GP_RESET, 0);
    IOSleep(50);
    gpio_set(SN_GP_RESET, 1);
    IOSleep(100);
    gpio_set(SN_GP_RESET, 0);
    IOSleep(100);
}

/* ---------- I2S cell ---------- */

static void fcr_set(unsigned int off, unsigned int set, unsigned int clr)
{
    int s;
    unsigned int v;

    s = splhigh();
    v = rd32le(snHW.macioBase + off);
    wr32le(snHW.macioBase + off, (v | set) & ~clr);
    (void)rd32le(snHW.macioBase + off);
    splx(s);
}

static void i2s_restore(void)
{
    /* put the I2S0 bits and the 45 MHz clock back as we found them */
    int s;
    unsigned int v;

    s = splhigh();
    v = rd32le(snHW.macioBase + KL_FCR1);
    v = (v & ~KL1_I2S0_BITS) | (snHW.fcr1Before & KL1_I2S0_BITS);
    wr32le(snHW.macioBase + KL_FCR1, v);
    v = rd32le(snHW.macioBase + KL_FCR3);
    v = (v & ~KL3_CLK45_ENABLE) | (snHW.fcr3Before & KL3_CLK45_ENABLE);
    wr32le(snHW.macioBase + KL_FCR3, v);
    splx(s);
}

static int i2s_setup(void)
{
    unsigned int sf, dws, fc1, fc2, ic;
    int i;

    snHW.fcr1Before = rd32le(snHW.macioBase + KL_FCR1);
    snHW.fcr3Before = rd32le(snHW.macioBase + KL_FCR3);
    IOLog(SNP "KeyLargo FCR1 %08x FCR3 %08x before setup\n", snHW.fcr1Before, snHW.fcr3Before);

    /* make sure the output DBDMA channel is idle before the cell changes */
    db_wr(DB_CONTROL, (DB_RUN | DB_PAUSE | DB_FLUSH | DB_WAKE) << 16);

    fcr_set(KL_FCR3, KL3_CLK45_ENABLE, 0);
    fcr_set(KL_FCR1, KL1_I2S0_CELL_ENABLE | KL1_I2S0_ENABLE, 0);
    IODelay(100);

    SNLOG(1, (SNP "I2S before: intr %08x format %08x wordsizes %08x frames %08x\n",
              i2s_rd(I2S_INTR_CTL), i2s_rd(I2S_SERIAL_FORMAT), i2s_rd(I2S_DATA_WORD_SIZES),
              i2s_rd(I2S_FRAME_COUNT)));

    /* stop the clock, wait for the cell to report it, then set the format */
    i2s_wr(I2S_INTR_CTL, I2S_PENDING_CLOCKS_STOPPED);
    if (snHW.fcr1Before & KL1_I2S0_CLK_ENABLE) {
        fcr_set(KL_FCR1, 0, KL1_I2S0_CLK_ENABLE);
        ic = 0;
        for (i = 0; i < 100; i++) {
            IOSleep(5);
            ic = i2s_rd(I2S_INTR_CTL);
            if (ic & I2S_PENDING_CLOCKS_STOPPED)
                break;
        }
        SNLOG(1, (SNP "I2S clock stop %s after %d ms (intr %08x)\n",
                  (i < 100) ? "seen" : "NOT seen", (i + 1) * 5, ic));
        i2s_wr(I2S_INTR_CTL, I2S_PENDING_CLOCKS_STOPPED);
    } else {
        SNLOG(1, (SNP "I2S0 clock was off; setting the format directly\n"));
    }

    i2s_wr(I2S_SERIAL_FORMAT, I2S_SF_44K_256FS_64X);
    i2s_wr(I2S_DATA_WORD_SIZES, I2S_DWS_16BIT_STEREO);
    fcr_set(KL_FCR1, KL1_I2S0_CELL_ENABLE | KL1_I2S0_ENABLE | KL1_I2S0_CLK_ENABLE, 0);
    IOSleep(10);

    sf = i2s_rd(I2S_SERIAL_FORMAT);
    dws = i2s_rd(I2S_DATA_WORD_SIZES);
    fc1 = i2s_rd(I2S_FRAME_COUNT);
    IOSleep(20);
    fc2 = i2s_rd(I2S_FRAME_COUNT);
    IOLog(SNP "I2S after: format %08x wordsizes %08x, frame count %08x -> %08x in 20 ms; FCR1 %08x FCR3 %08x\n",
          sf, dws, fc1, fc2, rd32le(snHW.macioBase + KL_FCR1), rd32le(snHW.macioBase + KL_FCR3));
    if (sf != I2S_SF_44K_256FS_64X || dws != I2S_DWS_16BIT_STEREO) {
        IOLog(SNP "I2S cell did not keep the format (wanted %08x %08x) - cell not enabled or wrong address\n",
              I2S_SF_44K_256FS_64X, I2S_DWS_16BIT_STEREO);
        return 0;
    }
    if (fc1 == fc2)
        IOLog(SNP "warning: I2S frame counter did not move; it may only count during DMA\n");
    return 1;
}

int sn_hw_init(int volDb)
{
    snHW.speakerMuted = 1;
    snHW.lastHp = snHW.lastLine = -1;

    if (snHW.fake) {
        snHW.hwUp = 1;
        IOLog(SNP "EMULATOR TEST MODE: hardware init skipped, no register is touched\n");
        return 1;
    }

    amps_all_mute();
    SNLOG(1, (SNP "amplifiers muted\n"));

    if (!i2s_setup()) {
        i2s_restore();
        IOLog(SNP "I2S setup failed; KeyLargo I2S0 bits restored to %08x\n",
              snHW.fcr1Before & KL1_I2S0_BITS);
        return 0;
    }
    snHW.hwUp = 1;

    codec_reset();
    SNLOG(1, (SNP "codec reset pulse done\n"));
    if (!tas_program(volDb)) {
        IOLog(SNP "codec programming failed; leaving amplifiers muted\n");
        codec_reset();
        snHW.hwUp = 0;
        i2s_restore();
        return 0;
    }
    IOLog(SNP "TAS3004 programmed: 16-bit I2S, EQ bypass, DRC off, volume %d dB\n", volDb);
    return 1;
}

/* Read-only snapshot for "Probe Only": KeyLargo FCRs and the audio GPIO
 * bytes.  Nothing is written; the I2S cell itself is not read because it
 * may be disabled. */
void sn_probe_report(void)
{
    int i;

    IOLog(SNP "read-only: KeyLargo FCR1 %08x (I2S0 bits %03x) FCR3 %08x (45 MHz clock %s)\n",
          rd32le(snHW.macioBase + KL_FCR1), rd32le(snHW.macioBase + KL_FCR1) & KL1_I2S0_BITS,
          rd32le(snHW.macioBase + KL_FCR3),
          (rd32le(snHW.macioBase + KL_FCR3) & KL3_CLK45_ENABLE) ? "on" : "off");
    for (i = 0; i < SN_GP_COUNT; i++)
        if (snHW.gp[i].addr)
            IOLog(SNP "read-only: gpio %-18s @%08x = %02x (active-state %d)\n", snHW.gp[i].name,
                  snHW.gp[i].addr, rd8(snHW.gp[i].addr), snHW.gp[i].active);
}

/* ---------- output DBDMA ring ---------- */

static void desc_set(int i, unsigned int cmd, unsigned int count, unsigned int addr, unsigned int dep)
{
    unsigned int a = (unsigned int)(snHW.ring + 4 * i);

    wr32le(a + 0, (cmd << 16) | (count & 0xffff));
    wr32le(a + 4, addr);
    wr32le(a + 8, dep);
    wr32le(a + 12, 0);
}

static unsigned int desc_status(int i)
{
    return rd32le((unsigned int)(snHW.ring + 4 * i) + 12) >> 16;
}

int sn_dma_alloc(void)
{
    unsigned int va = 0, pa = 0;
    int r;

    if (snHW.ring)
        return 1;
    if (page_size < SN_MAX_DESC * 16 + 32) {
        IOLog(SNP "page size %u too small for the descriptor ring\n", page_size);
        return 0;
    }
    r = kmem_alloc_wired(kernel_map, &va, page_size);
    if (r != 0 || va == 0) {
        IOLog(SNP "kmem_alloc_wired for the DBDMA ring failed (%d)\n", r);
        return 0;
    }
    if (IOPhysicalFromVirtual(IOVmTaskSelf(), va, &pa) != 0 || pa == 0 || (pa & 0xf)) {
        IOLog(SNP "no usable physical address for the DBDMA ring (va %08x pa %08x)\n", va, pa);
        return 0;
    }
    bzero((void *)va, page_size);
    snHW.ring = (volatile unsigned int *)va;
    snHW.ringPhys = pa;
    SNLOG(1, (SNP "DBDMA ring at va %08x pa %08x\n", va, pa));
    return 1;
}

int sn_dma_build(unsigned int vaddr, unsigned int total, unsigned int block)
{
    unsigned int off, rem, va, pa, chunk, pmask;
    int b, n = 0, nb;

    if (snHW.ring == 0)
        return 0;
    if (block == 0 || (block & 3) || total < 2 * block || (total % block) != 0) {
        IOLog(SNP "unusable buffer geometry: total %u block %u\n", total, block);
        return 0;
    }
    nb = total / block;
    if (nb > SN_MAX_BLOCKS) {
        IOLog(SNP "too many blocks (%d)\n", nb);
        return 0;
    }
    pmask = page_size - 1;
    for (b = 0; b < nb; b++) {
        off = b * block;
        rem = block;
        while (rem > 0) {
            va = vaddr + off;
            chunk = page_size - (va & pmask);
            if (chunk > rem)
                chunk = rem;
            pa = 0;
            if (IOPhysicalFromVirtual(IOVmTaskSelf(), va, &pa) != 0 || pa == 0) {
                IOLog(SNP "no physical address for buffer va %08x\n", va);
                return 0;
            }
            if ((pa & pmask) != (va & pmask)) {
                if ((pa & pmask) == 0)
                    pa += va & pmask;       /* got the page base */
                else {
                    IOLog(SNP "physical address %08x does not match va %08x\n", pa, va);
                    return 0;
                }
            }
            if (n >= SN_MAX_DESC) {
                IOLog(SNP "buffer needs more than %d descriptors\n", SN_MAX_DESC);
                return 0;
            }
            desc_set(n, DB_CMD_OUTPUT_MORE, chunk, pa, 0);
            snHW.blockOfDesc[n] = b;
            if (snDebug >= 3 || (snDebug >= 2 && n < 4))
                IOLog(SNP "desc %d: block %d va %08x pa %08x len %u\n", n, b, va, pa, chunk);
            n++;
            off += chunk;
            rem -= chunk;
        }
        snHW.lastDescOfBlock[b] = n - 1;
    }
    desc_set(n, DB_CMD_NOP | DB_BR_ALWAYS, 0, 0, snHW.ringPhys);
    snHW.blockOfDesc[n] = 0;
    snHW.nopIndex = n;
    desc_set(n + 1, DB_CMD_STOP, 0, 0, 0);
    flush_cache_v((unsigned int)snHW.ring, (n + 2) * 16);
    snHW.nDesc = n;
    snHW.nBlocks = nb;
    snHW.blockBytes = block;
    SNLOG(1, (SNP "ring: %d blocks of %u bytes, %d data descriptors + branch\n", nb, block, n));
    return 1;
}

void sn_dma_log_state(const char *why)
{
    unsigned int st, cp;
    int i;

    if (!snHW.hwUp)
        return;
    if (snHW.fake) {
        IOLog(SNP "dma %s (emulated): next block %d, done %u, polls %u\n", why,
              snHW.nextBlock, snHW.blocksDone, snHW.polls);
        return;
    }
    st = db_rd(DB_STATUS);
    cp = db_rd(DB_CMDPTR);
    IOLog(SNP "dma %s: status %04x cmdptr %08x (desc %d) frames %08x i2s intr %08x done %u polls %u\n",
          why, st & 0xffff, cp, (int)(cp - snHW.ringPhys) / 16, i2s_rd(I2S_FRAME_COUNT),
          i2s_rd(I2S_INTR_CTL), snHW.blocksDone, snHW.polls);
    if (snDebug >= 2)
        for (i = 0; i < snHW.nBlocks && i < 8; i++)
            IOLog(SNP "  block %d last desc %d xfer status %04x\n", i, snHW.lastDescOfBlock[i],
                  desc_status(snHW.lastDescOfBlock[i]));
}

int sn_dma_start(void)
{
    unsigned int st;
    int i;

    if (!snHW.hwUp || snHW.nDesc == 0)
        return 0;
    if (snHW.fake) {
        snHW.nextBlock = 0;
        snHW.blocksDone = 0;
        snHW.polls = 0;
        snHW.stalls = 0;
        snHW.fakeBytes = 0;
        snHW.running = 1;
        SNLOG(1, (SNP "dma start (emulated)\n"));
        return 1;
    }
    db_wr(DB_CONTROL, (DB_RUN | DB_PAUSE | DB_FLUSH | DB_WAKE | 0xff) << 16);
    for (i = 0; i < 100 && (db_rd(DB_STATUS) & DB_ACTIVE); i++)
        IODelay(100);
    db_wr(DB_CMDPTR_HI, 0);
    db_wr(DB_CMDPTR, snHW.ringPhys);
    snHW.nextBlock = 0;
    snHW.blocksDone = 0;
    snHW.polls = 0;
    snHW.stalls = 0;
    snHW.running = 1;
    db_wr(DB_CONTROL, (DB_RUN << 16) | DB_RUN);
    IODelay(50);
    st = db_rd(DB_STATUS);
    SNLOG(1, (SNP "dma start: ring pa %08x, status %04x\n", snHW.ringPhys, st & 0xffff));
    if (st & DB_DEAD) {
        IOLog(SNP "DBDMA channel is DEAD right after start (status %04x)\n", st & 0xffff);
        sn_dma_stop();
        return 0;
    }
    return 1;
}

void sn_dma_stop(void)
{
    int i;

    if (!snHW.hwUp)
        return;
    if (snHW.fake) {
        if (snHW.running)
            SNLOG(1, (SNP "dma stop (emulated): %u blocks played, %u polls\n",
                      snHW.blocksDone, snHW.polls));
        snHW.running = 0;
        snHW.fakeStall = 0;             /* only the first session stalls */
        return;
    }
    db_wr(DB_CONTROL, DB_RUN << 16);
    for (i = 0; i < 200 && (db_rd(DB_STATUS) & DB_ACTIVE); i++)
        IODelay(100);
    db_wr(DB_CONTROL, (DB_RUN | DB_PAUSE | DB_FLUSH | DB_WAKE) << 16);
    if (snHW.running)
        SNLOG(1, (SNP "dma stop: %u blocks played, %u polls, status %04x\n", snHW.blocksDone,
                  snHW.polls, db_rd(DB_STATUS) & 0xffff));
    snHW.running = 0;
}

int sn_dma_poll(void)
{
    unsigned int st, cp, idx;
    int cur, done;

    if (!snHW.running)
        return 0;
    snHW.polls++;
    if (snHW.fake) {
        /* 44100 Hz * 4 bytes = 176.4 bytes per ms */
        if (snHW.fakeStall) {
            snHW.stalls++;
            return 0;
        }
        snHW.fakeBytes += snHW.pollMs * 1764 / 10;
        done = snHW.fakeBytes / snHW.blockBytes;
        snHW.fakeBytes -= done * snHW.blockBytes;
        if (done > snHW.nBlocks - 1)
            done = snHW.nBlocks - 1;
        snHW.nextBlock = (snHW.nextBlock + done) % snHW.nBlocks;
        snHW.blocksDone += done;
        if (done && snHW.blocksDone - done < 3)
            sn_dma_log_state("progress");
        if (snDebug >= 3)
            IOLog(SNP "poll %u (emulated): done %d\n", snHW.polls, done);
        return done;
    }
    st = db_rd(DB_STATUS);
    cp = db_rd(DB_CMDPTR);
    if (st & DB_DEAD) {
        IOLog(SNP "DBDMA DEAD (status %04x); stopping\n", st & 0xffff);
        sn_dma_log_state("dead");
        sn_dma_stop();
        return 0;
    }
    if (cp < snHW.ringPhys || ((cp - snHW.ringPhys) & 0xf) ||
        (idx = (cp - snHW.ringPhys) / 16) > (unsigned int)snHW.nopIndex) {
        if (snHW.stalls++ < 3)
            sn_dma_log_state("cmdptr outside ring");
        return 0;
    }
    cur = (idx == (unsigned int)snHW.nopIndex) ? 0 : snHW.blockOfDesc[idx];
    done = (cur - snHW.nextBlock + snHW.nBlocks) % snHW.nBlocks;
    snHW.nextBlock = cur;
    if (done == 0) {
        snHW.stalls++;
        if (snHW.stalls == 50 || (snHW.stalls % 500) == 0)
            sn_dma_log_state("no progress");
    } else {
        snHW.stalls = 0;
        snHW.blocksDone += done;
        if (snHW.blocksDone - done < 3 && snDebug >= 1)
            sn_dma_log_state("progress");
    }
    if (snDebug >= 3)
        IOLog(SNP "poll %u: status %04x desc %u block %d done %d\n", snHW.polls, st & 0xffff, idx, cur, done);
    return done;
}
