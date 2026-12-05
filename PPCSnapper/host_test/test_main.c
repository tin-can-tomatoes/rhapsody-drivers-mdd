/*
 * Host-side test of snapper_hw.c against mocked hardware.
 *   make -C host_test     (needs gcc with -m32 support)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock.h"
#include "../PPCSnapper.drvproj/PPCSnapper.lksproj/snapper_hw.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); printf("\n"); } } while (0)

static void expect_tas(int reg, int len, const unsigned char *want, const char *what)
{
    CHECK(mock.tasLen[reg] == len, "%s: TAS reg %02x length %d, want %d", what, reg, mock.tasLen[reg], len);
    CHECK(memcmp(mock.tas[reg], want, len) == 0, "%s: TAS reg %02x contents differ", what, reg);
}

static unsigned int rd_desc(unsigned int i, int w)
{
    return ((volatile unsigned int *)snHW.ring)[4 * i + w];      /* LE == host order */
}

static void test_good_machine(void)
{
    static const unsigned char mcs[] = { 0x60 }, mcs2[] = { 0x02 }, acr[] = { 0x00 };
    static const unsigned char drc[] = { 0x51, 0x02, 0x77, 0xb0, 0x60, 0xa0 };
    static const unsigned char flat[] = { 0x72 };
    static const unsigned char mix[] = { 0x10, 0, 0, 0, 0, 0, 0, 0, 0 };
    static const unsigned char vol24[] = { 0x00, 0x10, 0x00, 0x00, 0x10, 0x00 };
    static const unsigned char vol0[] = { 0x01, 0x00, 0x00, 0x01, 0x00, 0x00 };
    static const unsigned char volmute[] = { 0, 0, 0, 0, 0, 0 };
    void *buf;
    int i, n;

    printf("--- good MDD tree\n");
    mock_reset();
    mock_build_dt(0);
    CHECK(sn_discover(0) == 1, "discover failed on the MDD tree");
    CHECK(snHW.macioBase == 0x80000000, "macio %08x", snHW.macioBase);
    CHECK(snHW.i2sPhys == 0x80010000, "i2s %08x", snHW.i2sPhys);
    CHECK(snHW.dmaOutPhys == 0x80008000, "dma %08x", snHW.dmaOutPhys);
    CHECK(snHW.kwPhys == 0x80018000, "kw %08x", snHW.kwPhys);
    CHECK(snHW.codecAddr == 0x6a, "codec %02x", snHW.codecAddr);
    CHECK(snHW.kwRate == 100, "rate %d", snHW.kwRate);
    CHECK(sn_machine_class() == 9, "class");
    CHECK(sn_dma_alloc() == 1, "dma alloc");
    sn_probe_report();
    CHECK(mock.fcrWrites == 0, "probe report wrote an FCR");

    CHECK(sn_hw_init(-24) == 1, "hw init failed");
    CHECK((mock.fcr1 & 0x3400) == 0x3400, "FCR1 I2S0 bits %08x", mock.fcr1);
    CHECK((mock.fcr1 & 0x01800000) == 0x01800000, "FCR1 other bits disturbed %08x", mock.fcr1);
    CHECK((mock.fcr3 & 0x400) == 0x400, "FCR3 45MHz %08x", mock.fcr3);
    CHECK(mock.i2sSF == 0x41190000, "SF %08x", mock.i2sSF);
    CHECK(mock.i2sDWS == 0x02000200, "DWS %08x", mock.i2sDWS);
    CHECK(mock.codecResets >= 1, "codec never reset");
    expect_tas(0x01, 1, mcs, "MCS");
    expect_tas(0x43, 1, mcs2, "MCS2");
    expect_tas(0x02, 6, drc, "DRC");
    expect_tas(0x05, 1, flat, "treble");
    expect_tas(0x06, 1, flat, "bass");
    expect_tas(0x07, 9, mix, "LMIX");
    expect_tas(0x08, 9, mix, "RMIX");
    expect_tas(0x40, 1, acr, "ACR");
    expect_tas(0x04, 6, vol24, "volume -24");
    CHECK(mock.gpioOut[0x75 - 0x50] == 0x05, "reset line not released: %02x", mock.gpioOut[0x75 - 0x50]);
    /* amps still muted until sn_update_amps */
    CHECK(mock.gpioOut[0x70 - 0x50] == 0x04, "amp-mute should be asserted (low): %02x", mock.gpioOut[0x70 - 0x50]);
    CHECK(mock.gpioOut[0x6f - 0x50] == 0x05, "hp-mute should be asserted (high): %02x", mock.gpioOut[0x6f - 0x50]);

    sn_update_amps(1, 1);
    CHECK(mock.gpioOut[0x70 - 0x50] == 0x05, "speaker amp should be on (high): %02x", mock.gpioOut[0x70 - 0x50]);
    CHECK(mock.gpioOut[0x6f - 0x50] == 0x04, "hp amp should be on (low): %02x", mock.gpioOut[0x6f - 0x50]);
    CHECK(mock.gpioOut[0x76 - 0x50] == 0x04, "master mute should be off (low): %02x", mock.gpioOut[0x76 - 0x50]);
    mock.gpioIn[0x67 - 0x50] = 0;       /* plug headphones */
    sn_update_amps(1, 0);
    CHECK(mock.gpioOut[0x70 - 0x50] == 0x04, "speaker should mute with phones: %02x", mock.gpioOut[0x70 - 0x50]);
    mock.gpioIn[0x67 - 0x50] = 2;
    sn_update_amps(1, 0);
    CHECK(mock.gpioOut[0x70 - 0x50] == 0x05, "speaker back on: %02x", mock.gpioOut[0x70 - 0x50]);

    sn_set_volume(0, 0, 0);
    expect_tas(0x04, 6, vol0, "volume 0");
    sn_set_volume(-10, -10, 1);
    expect_tas(0x04, 6, volmute, "mute");
    sn_set_volume(-84, -84, 0);
    expect_tas(0x04, 6, volmute, "volume -84");

    /* DMA ring over a 128 KB buffer of 32 x 4096-byte blocks */
    if (posix_memalign(&buf, 4096, 131072)) { printf("no memory\n"); return; }
    CHECK(sn_dma_build((unsigned int)buf, 131072, 4096) == 1, "build");
    CHECK(snHW.nDesc == 32 && snHW.nopIndex == 32 && snHW.nBlocks == 32, "ring %d %d", snHW.nDesc, snHW.nopIndex);
    CHECK(rd_desc(0, 0) == 4096, "desc0 w0 %08x", rd_desc(0, 0));
    CHECK(rd_desc(0, 1) == ((unsigned int)buf ^ 0x40000000), "desc0 addr");
    CHECK(rd_desc(32, 0) == 0x600c0000, "nop w0 %08x", rd_desc(32, 0));
    CHECK(rd_desc(32, 2) == snHW.ringPhys, "branch target");
    CHECK(rd_desc(33, 0) == 0x70000000, "stop w0 %08x", rd_desc(33, 0));
    /* unaligned buffer: blocks split at page boundaries */
    CHECK(sn_dma_build((unsigned int)buf + 1024, 4 * 8192, 8192) == 1, "build2");
    CHECK(snHW.nDesc == 12, "split descs %d", snHW.nDesc);
    CHECK(snHW.lastDescOfBlock[0] == 2 && rd_desc(0, 0) == 3072 && rd_desc(1, 0) == 4096 && rd_desc(2, 0) == 1024,
          "split geometry %d %08x %08x %08x", snHW.lastDescOfBlock[0], rd_desc(0, 0), rd_desc(1, 0), rd_desc(2, 0));
    CHECK(sn_dma_build((unsigned int)buf, 131072, 4096) == 1, "rebuild");

    CHECK(sn_dma_start() == 1, "start");
    CHECK(mock.dbCmdptr == snHW.ringPhys, "cmdptr not at ring");
    CHECK(mock.dbControl & 0x8000, "RUN not set");
    mock.dbCmdptr = snHW.ringPhys + 16 * 5;
    n = sn_dma_poll();
    CHECK(n == 5, "poll 5 got %d", n);
    CHECK(sn_dma_poll() == 0, "no progress");
    mock.dbCmdptr = snHW.ringPhys + 16 * 32;    /* at the branch */
    n = sn_dma_poll();
    CHECK(n == 27, "to branch got %d", n);
    mock.dbCmdptr = snHW.ringPhys + 16 * 3;     /* wrapped */
    n = sn_dma_poll();
    CHECK(n == 3, "wrap got %d", n);
    mock.dbCmdptr = 0x1000;                      /* garbage */
    CHECK(sn_dma_poll() == 0, "garbage cmdptr");
    mock.dbCmdptr = snHW.ringPhys + 16 * 4;
    mock.dbStatus |= 0x0800;                      /* DEAD */
    CHECK(sn_dma_poll() == 0 && snHW.running == 0, "dead not handled");
    CHECK(!(mock.dbControl & 0x8000), "RUN still set after dead");
    mock.dbStatus &= ~0x0800;
    CHECK(sn_dma_start() == 1, "restart");
    sn_dma_stop();
    CHECK(!(mock.dbControl & 0x8000) && snHW.running == 0, "stop");
    CHECK(mock.badAccess == 0, "%d unexpected register accesses", mock.badAccess);
    for (i = 0; i < 0x30; i++)
        if (mock.gpioWrites[i] && !(i == 0x1f || i == 0x20 || i == 0x26 || i == 0x25))
            CHECK(0, "wrote to gpio at %02x which is not an audio output gpio", i + 0x50);
    free(buf);
}

static void test_codec_absent(void)
{
    printf("--- codec does not answer\n");
    mock_reset();
    mock_build_dt(0);
    mock.codecPresent = 0;
    CHECK(sn_discover(0) == 1, "discover");
    CHECK(sn_hw_init(-24) == 0, "init should fail without codec");
    CHECK((mock.fcr1 & 0x3400) == 0, "I2S0 bits not restored: %08x", mock.fcr1);
    CHECK((mock.fcr1 & 0x01800000) == 0x01800000, "other FCR1 bits disturbed %08x", mock.fcr1);
    CHECK(mock.gpioOut[0x70 - 0x50] == 0x04, "amp should stay muted");
    CHECK(snHW.hwUp == 0, "hwUp left set");
}

static void test_data_nak(void)
{
    printf("--- codec NAKs data\n");
    mock_reset();
    mock_build_dt(0);
    mock.dataNakAfter = 1;
    CHECK(sn_discover(0) == 1, "discover");
    CHECK(sn_hw_init(-24) == 0, "init should fail on data NAK");
}

static void test_clock_running(void)
{
    printf("--- I2S0 already enabled and clocked (stop/restart path)\n");
    mock_reset();
    mock_build_dt(0);
    mock.fcr1 |= 0x3400;
    mock.i2sSF = 0x12345678;
    CHECK(sn_discover(0) == 1, "discover");
    CHECK(sn_hw_init(-30) == 1, "init");
    CHECK(mock.i2sSF == 0x41190000, "SF %08x", mock.i2sSF);
    CHECK((mock.fcr1 & 0x3400) == 0x3400, "FCR1 %08x", mock.fcr1);
}

static void test_bad_trees(void)
{
    printf("--- tumbler machine\n");
    mock_reset(); mock_build_dt(1);
    CHECK(sn_discover(0) == 0, "tumbler accepted");
    printf("--- no amp-mute gpio\n");
    mock_reset(); mock_build_dt(2);
    CHECK(sn_discover(0) == 0, "missing amp-mute accepted");
    printf("--- reset gpio at an unexpected address\n");
    mock_reset(); mock_build_dt(3);
    CHECK(sn_discover(0) == 0, "address mismatch accepted");
    CHECK(sn_discover(1) == 1, "Allow Other Machines not honoured");
}

int main(void)
{
    snDebug = 2;
    test_good_machine();
    test_codec_absent();
    test_data_nak();
    test_clock_running();
    test_bad_trees();
    printf("%s (%d failure(s))\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
