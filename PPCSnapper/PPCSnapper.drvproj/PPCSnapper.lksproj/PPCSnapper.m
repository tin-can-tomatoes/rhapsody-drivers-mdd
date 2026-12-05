/*
 * PPCSnapper.m - IOAudio glue for the TAS3004 driver (see PPCSnapper.h).
 *
 * Probe order (nothing below step 4 runs unless every earlier step passed):
 *   1. read the table keys, log the device description we were given
 *   2. walk the device tree for the snapper/i2s-a/deq/audio-gpio nodes and
 *      check them against the MDD layout                  (no hardware)
 *   3. require machine class 9 (Sawtooth, as the MDD is booted with the
 *      PowerMac3,1 identity), so the kernel's 0x80000000 I/O segment exists
 *   4. "Probe Only" = Yes stops here
 *   5. bring up I2S0 and the codec (plain C, snapper_hw.c)
 *   6. only then create the IOAudio instance
 * A failure at any step logs a line starting with "PPCSnapper:" and
 * declines; a failure in 5 restores the KeyLargo bits it changed.
 */

#import "PPCSnapper.h"
#import <driverkit/generalFuncs.h>
#import <driverkit/IODeviceDescription.h>
#import <driverkit/IOConfigTable.h>
#include "snapper_hw.h"

extern long strtol(const char *s, char **end, int base);
extern void bzero(void *p, unsigned int n);

/* Private IOAudio methods present in the 1.2v3 kernel (IOAudio(Private)).
 * Declared here only so the compiler knows their types; nothing is linked. */
@interface IOAudio (SnapperKernelPrivate)
- (void)_setTimeout:(unsigned int)milliseconds;
- (void)_interruptOccurred;
- (void)_setOutputAttenuationLeft:(int)attenuation;
- (void)_setOutputAttenuationRight:(int)attenuation;
@end

static BOOL snAttached = NO;
static BOOL snGaveUp = NO;          /* hardware bring-up failed once this boot */
static int  snInitialAtten = -24;   /* dB, IOAudio units (-84 .. 0) */
static int  snPollMs = 20;
static int  snUseDetect = 1;
#define SN_DETECT_EVERY_MS 250

static int table_int(IOConfigTable *t, const char *key, int def, int lo, int hi)
{
    const char *s;
    char *end;
    long v;
    int r = def;

    if (t == nil)
        return def;
    s = [t valueForStringKey:key];
    if (s == 0)
        return def;
    v = strtol(s, &end, 10);
    if (end != s && v >= lo && v <= hi)
        r = (int)v;
    else
        IOLog(SNP "table key \"%s\" = \"%s\" ignored (allowed %d..%d)\n", key, s, lo, hi);
    [t freeString:s];
    return r;
}

static int table_yes(IOConfigTable *t, const char *key, int def)
{
    const char *s;
    int r = def;

    if (t == nil)
        return def;
    s = [t valueForStringKey:key];
    if (s == 0)
        return def;
    r = (s[0] == 'Y' || s[0] == 'y') ? 1 : 0;
    [t freeString:s];
    return r;
}

/* Check the ranges the kernel published against what the device tree says. */
static int check_description(IODeviceDescription *desc)
{
    unsigned int n, i;
    IORange *r;

    n = [desc numMemoryRanges];
    r = [desc memoryRangeList];
    if (n == 0 || r == 0)
        return 1;                       /* "no Matching" table: nothing to compare */
    if (n == 3) {                       /* i2s-a: cell, out DMA, in DMA */
        if (r[0].start == snHW.i2sPhys && r[1].start == snHW.dmaOutPhys)
            return 1;
    } else if (n == 5) {                /* i2s: cell, out DMA, in DMA, 2 more */
        if (r[0].start == snHW.i2sPhys && r[1].start == snHW.dmaOutPhys)
            return 1;
    }
    IOLog(SNP "description ranges do not match the device tree (cell %08x, DMA %08x):\n",
          snHW.i2sPhys, snHW.dmaOutPhys);
    for (i = 0; i < n; i++)
        IOLog(SNP "  range %d: %08x len %x\n", i, r[i].start, r[i].size);
    return 0;
}

@implementation PPCSnapper

+ (BOOL)probe:(IODeviceDescription *)desc
{
    PPCSnapper *inst;
    IOConfigTable *t;
    char path[160];
    unsigned int i, n, *ints, mclass;
    IORange *r;
    int probeOnly, allowOther, emuTest;

    t = [desc configTable];
    snDebug = table_int(t, "Debug Level", 1, 0, 3);
    snInitialAtten = table_int(t, "Initial Attenuation", -24, -84, 0);
    snPollMs = table_int(t, "Poll Interval", 20, 10, 200);
    snUseDetect = table_yes(t, "Headphone Detect", 1);
    probeOnly = table_yes(t, "Probe Only", 0);
    allowOther = table_yes(t, "Allow Other Machines", 0);
    emuTest = table_yes(t, "Emulator Test", 0);

    IOLog(SNP "probe: version " SN_VERSION " built " __DATE__ " " __TIME__
          ", debug %d, poll %d ms, initial attenuation %d dB%s\n",
          snDebug, snPollMs, snInitialAtten, probeOnly ? ", PROBE ONLY" : "");

    if (snAttached) {
        IOLog(SNP "already attached; declining this instance\n");
        return NO;
    }
    if (snGaveUp) {
        IOLog(SNP "hardware bring-up already failed in this boot; not retrying (reboot first)\n");
        return NO;
    }

    path[0] = 0;
    if ([desc respondsTo:@selector(getDevicePath:maxLength:useAlias:)])
        [desc getDevicePath:path maxLength:sizeof(path) useAlias:NO];
    n = [desc numMemoryRanges];
    r = [desc memoryRangeList];
    IOLog(SNP "device '%s': %d memory range(s), %d interrupt(s)\n",
          path[0] ? path : "(no device node)", n, [desc numInterrupts]);
    for (i = 0; r && i < n && i < 8; i++)
        SNLOG(1, (SNP "  range %d: %08x len %x\n", i, r[i].start, r[i].size));
    ints = [desc interruptList];
    for (i = 0; ints && i < [desc numInterrupts] && i < 8; i++)
        SNLOG(1, (SNP "  interrupt %d: %d (not used; this driver polls)\n", i, ints[i]));

    mclass = sn_machine_class();
    SNLOG(1, (SNP "kernel machine class %d (9 = Sawtooth)\n", mclass));

    if (!sn_discover(allowOther)) {
        /* Emulator test: only on a machine that is not class 9 and has no
         * snapper at all, so it can never engage on the real MDD. */
        if (emuTest && mclass != 9 && probeOnly == 0) {
            bzero(&snHW, sizeof(snHW));
            snHW.fake = 1;
            snHW.fakeStall = table_yes(t, "Emulator Stall", 0);
            IOLog(SNP "EMULATOR TEST MODE (\"Emulator Test\" = Yes, class %d, no snapper): "
                  "attaching without hardware\n", mclass);
        } else {
            IOLog(SNP "declining: device tree check failed (see lines above)\n");
            return NO;
        }
    }
    snHW.pollMs = snPollMs;

    if (mclass != 9 && !snHW.fake) {
        IOLog(SNP "declining: machine class %d is not 9; the I/O mapping this driver relies on "
              "is only known for class 9\n", mclass);
        return NO;
    }

    if (!snHW.fake && !check_description(desc)) {
        IOLog(SNP "declining: kernel description and device tree disagree\n");
        return NO;
    }

    if (probeOnly) {
        if (mclass == 9)
            sn_probe_report();
        IOLog(SNP "Probe Only = Yes: all checks passed, nothing written to the hardware; declining\n");
        return NO;
    }

    if (!sn_dma_alloc()) {
        IOLog(SNP "declining: cannot allocate the DBDMA ring\n");
        return NO;
    }
    if (!sn_hw_init(snInitialAtten)) {
        snGaveUp = YES;
        IOLog(SNP "declining: hardware bring-up failed (see lines above)\n");
        return NO;
    }

    inst = [self alloc];
    if ([inst initFromDeviceDescription:desc] == nil) {
        /* IOAudio may be half set up; leak the object rather than free it. */
        sn_set_volume(-84, -84, 1);
        snGaveUp = YES;
        IOLog(SNP "declining: IOAudio initFromDeviceDescription failed\n");
        return NO;
    }
    snAttached = YES;

    /* IOAudio's defaults are -42 dB left, 0 dB right; set both. */
    [inst _setOutputAttenuationLeft:snInitialAtten];
    [inst _setOutputAttenuationRight:snInitialAtten];

    IOLog(SNP "attached: 44100 Hz 16-bit stereo output on TAS3004, I2S0 %08x, DBDMA %08x\n",
          snHW.i2sPhys, snHW.dmaOutPhys);
    return YES;
}

- (BOOL)reset
{
    [self setName:"PPCSnapper0"];
    [self setDeviceKind:"Audio"];
    [self setUnit:0];
    SNLOG(2, (SNP "reset (IOAudio init)\n"));
    return YES;
}

- (void)applyVolume
{
    sn_set_volume([self outputAttenuationLeft], [self outputAttenuationRight],
                  [self isOutputMuted]);
}

- (BOOL)startDMAForChannel:(unsigned int)localChannel
                      read:(BOOL)isRead
                    buffer:(IODMABuffer)buffer
   bufferSizeForInterrupts:(unsigned int)bufferSize
{
    vm_address_t addr = 0;
    unsigned int size = 0;

    if (isRead) {
        SNLOG(1, (SNP "recording requested; not supported\n"));
        return NO;
    }
    if ([self sampleRate] != 44100) {
        IOLog(SNP "start refused: sample rate %d (only 44100)\n", [self sampleRate]);
        return NO;
    }
    [self getOutputChannelBuffer:&addr size:&size];
    starts++;
    if (starts <= 3 || snDebug >= 2)
        IOLog(SNP "start #%u: buffer %08x size %u, %u bytes per block, encoding %d, %d ch\n",
              starts, (unsigned int)addr, size, bufferSize, [self dataEncoding], [self channelCount]);
    if (addr == 0 || !sn_dma_build((unsigned int)addr, size, bufferSize))
        return NO;
    detectTick = 0;
    stallReported = NO;
    sn_update_amps(snUseDetect, starts == 1);
    if (!sn_dma_start())
        return NO;
    [self _setTimeout:snPollMs];
    return YES;
}

- (void)stopDMAForChannel:(unsigned int)localChannel read:(BOOL)isRead
{
    if (isRead)
        return;
    sn_dma_stop();
}

- (void)interruptOccurredForInput:(BOOL *)serviceInput forOutput:(BOOL *)serviceOutput
{
    *serviceInput = NO;
    *serviceOutput = servicePending;
    servicePending = NO;
}

/* Runs on IOAudio's I/O thread whenever its message wait times out while a
 * channel is active; with _setTimeout:snPollMs that is our poll. */
- (void)timeoutOccurred
{
    int n, i;

    n = sn_dma_poll();
    if (n == 0 && snHW.running && snHW.stalls * snPollMs >= 2000) {
        /* The DMA engine is not moving.  Retire blocks at about the real
         * rate anyway, so the client (and IOAudio) do not hang forever. */
        if (!stallReported) {
            stallReported = YES;
            IOLog(SNP "ERROR: no output DMA progress for 2 s; discarding audio so clients do not hang\n");
            sn_dma_log_state("stalled");
        }
        n = 1;
    }
    for (i = 0; i < n && snHW.running; i++) {
        servicePending = YES;
        [self _interruptOccurred];      /* IOAudio: retire one block, queue the next */
    }
    servicePending = NO;
    if (snUseDetect && snHW.running) {
        detectTick += snPollMs;
        if (detectTick >= SN_DETECT_EVERY_MS) {
            detectTick = 0;
            sn_update_amps(1, 0);
        }
    }
}

- (void)updateOutputMute                { [self applyVolume]; }
- (void)updateOutputAttenuationLeft     { [self applyVolume]; }
- (void)updateOutputAttenuationRight    { [self applyVolume]; }
- (void)updateInputGainLeft             { }
- (void)updateInputGainRight            { }
- (void)updateLoudnessEnhanced          { }

- (unsigned int)channelCount            { return 2; }
- (unsigned int)channelCountLimit       { return 2; }
- (BOOL)acceptsContinuousSamplingRates  { return NO; }

- (void)getSamplingRatesLow:(int *)lowRate high:(int *)highRate
{
    *lowRate = 44100;
    *highRate = 44100;
}

- (void)getSamplingRates:(int *)rates count:(unsigned int *)numRates
{
    if (rates)
        rates[0] = 44100;
    *numRates = 1;
}

- (void)getDataEncodings:(NXSoundParameterTag *)encodings count:(unsigned int *)numEncodings
{
    if (encodings)
        encodings[0] = NX_SoundStreamDataEncoding_Linear16;
    *numEncodings = 1;
}

@end
