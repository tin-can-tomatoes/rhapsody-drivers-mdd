/*
 * snapper_hw.h - hardware layer of the PPCSnapper sound driver.
 *
 * Power Mac G4 MDD (PowerMac3,6) running Rhapsody 5.6 / Mac OS X Server
 * 1.2v3 on the stock kernel (kernel-190.1, driverkit-146).  The machine has
 * a TI TAS3004 codec ("snapper") on the KeyLargo I2S0 cell, controlled
 * through the KeyLargo KeyWest I2C port, with the audio amplifier mutes and
 * the codec reset on KeyLargo GPIOs.
 *
 * Everything here is plain C so it can run before any IOAudio object
 * exists: the probe validates and brings up the hardware first and only
 * then creates the driver instance.
 *
 * Address model: the stock kernel maps 0x80000000-0x8FFFFFFF one-to-one
 * (sawtooth_initialize_bats -> PEMapSegment(0x80000000, 0x10000000)) on
 * machine class 9 (Sawtooth), and Apple's PPCAwacs uses the physical
 * addresses of its registers directly.  This driver does the same, and
 * refuses to touch anything unless the machine class is 9 and every
 * register it will use lies inside the KeyLargo mac-io window at
 * 0x80000000-0x8007FFFF.
 */

#ifndef SNAPPER_HW_H
#define SNAPPER_HW_H

#define SNP "PPCSnapper: "

/* Verbosity: 0 errors only, 1 normal (default), 2 detailed, 3 every poll. */
extern int snDebug;
#define SNLOG(lvl, x)  do { if (snDebug >= (lvl)) IOLog x; } while (0)

#define SN_MAX_DESC     250         /* DBDMA descriptors in one page */
#define SN_MAX_BLOCKS   64

/* A GPIO as described by the device tree (audio-gpio nodes). */
typedef struct {
    const char     *name;           /* audio-gpio value we look for */
    unsigned int    addr;           /* absolute address (AAPL,address) or 0 */
    int             active;         /* audio-gpio-active-state */
    unsigned int    expect;         /* address expected on the MDD */
    int             required;
} SnGpio;

enum {
    SN_GP_HP_MUTE = 0,
    SN_GP_AMP_MUTE,
    SN_GP_MASTER_MUTE,
    SN_GP_RESET,
    SN_GP_HP_DETECT,
    SN_GP_LINE_DETECT,
    SN_GP_SPK_DETECT,
    SN_GP_COUNT
};

typedef struct {
    /* --- found in the device tree --- */
    unsigned int    macioBase;      /* KeyLargo base, 0x80000000 on the MDD */
    unsigned int    i2sReg[6];      /* i2s-a "reg": cell, out DMA, in DMA */
    unsigned int    i2sPhys;        /* I2S0 cell registers */
    unsigned int    dmaOutPhys;     /* I2S0 output DBDMA channel */
    unsigned int    kwPhys;         /* KeyWest I2C registers */
    unsigned int    kwStep;         /* register stride (AAPL,address-step) */
    unsigned int    kwRate;         /* AAPL,i2c-rate in kHz */
    unsigned int    codecAddr;      /* 8-bit I2C write address (0x6a) */
    unsigned int    sampleRates[4];
    int             nSampleRates;
    unsigned int    mclkRatio;      /* mclk-sample-rate-ratio */
    SnGpio          gp[SN_GP_COUNT];

    /* --- state --- */
    int             fake;           /* emulator test: no register is touched */
    int             fakeStall;      /* emulator test: DMA never progresses */
    unsigned int    fakeBytes;      /* emulated DMA progress */
    unsigned int    pollMs;
    int             hwUp;           /* cell and codec initialised */
    unsigned int    fcr1Before, fcr3Before;
    int             speakerMuted;   /* last amp-mute state we set */
    int             lastHp, lastLine;

    /* --- output DBDMA ring --- */
    volatile unsigned int *ring;    /* 16-byte descriptors, 4 words each */
    unsigned int    ringPhys;
    int             nDesc;          /* data descriptors */
    int             nopIndex;       /* index of NOP/branch descriptor */
    int             nBlocks;
    unsigned int    blockBytes;
    unsigned char   blockOfDesc[SN_MAX_DESC + 2];
    int             lastDescOfBlock[SN_MAX_BLOCKS];
    int             nextBlock;      /* next block we expect to complete */
    int             running;
    unsigned int    blocksDone;     /* total since start, for logging */
    unsigned int    polls;
    unsigned int    stalls;         /* polls with no progress while running */
} SnapperHW;

extern SnapperHW snHW;

/* Device-tree discovery and checks.  Returns 1 if all required pieces were
 * found and look like the MDD.  Touches no hardware. */
int  sn_discover(int allowOtherAddresses);

/* Machine class from the kernel's powermac_info (9 = Sawtooth). */
unsigned int sn_machine_class(void);

/* Bring up I2S0 (clocks, format), reset and program the codec, set the
 * amplifiers.  Returns 1 on success; on failure everything it changed in
 * KeyLargo is put back and the amplifiers are left muted. */
int  sn_hw_init(int initialVolumeDb);

/* Codec volume: dB in half-dB units is avoided; whole dB, 0 = unity,
 * <= -80 = silence. */
int  sn_set_volume(int leftDb, int rightDb, int mute);

/* Amplifier policy from the detect inputs.  force=1 logs and writes even if
 * nothing changed. */
void sn_update_amps(int useDetect, int force);

/* Output DBDMA. */
int  sn_dma_alloc(void);
int  sn_dma_build(unsigned int vaddr, unsigned int totalBytes, unsigned int blockBytes);
int  sn_dma_start(void);
void sn_dma_stop(void);
int  sn_dma_poll(void);             /* returns number of blocks completed */
void sn_dma_log_state(const char *why);

/* Read-only register snapshot for "Probe Only" (class 9 only). */
void sn_probe_report(void);

/* Register helpers exported for logging. */
unsigned int sn_i2s_read(unsigned int off);

#endif /* SNAPPER_HW_H */
