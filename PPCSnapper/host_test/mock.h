#ifndef MOCK_H
#define MOCK_H
struct mock_state {
    unsigned int fcr1, fcr3, fcrWrites;
    unsigned int i2sIntr, i2sSF, i2sDWS, frames;
    unsigned int dbControl, dbStatus, dbCmdptr;
    unsigned char gpioOut[0x30], gpioIn[0x30];
    unsigned int gpioWrites[0x30];
    unsigned int kwMode, kwCtl, kwStatus, kwIsr, kwIer, kwAddr, kwSub;
    int pendingIrq, codecPresent, codecInReset, codecResets, nakPending, dataNakAfter;
    unsigned char cur[16]; int curLen; unsigned int curSub;
    unsigned char tas[256][16]; int tasLen[256]; int tasWrites;
    int badAccess;
};
extern struct mock_state mock;
extern int mock_quiet;
extern unsigned int powermac_info[];
void mock_reset(void);
void mock_build_dt(int variant);
#endif
