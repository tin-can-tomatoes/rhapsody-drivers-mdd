/* Host-side stand-ins for the DriverKit calls used by snapper_hw.c. */
#ifndef SN_HOST_H
#define SN_HOST_H
void IOLog(const char *fmt, ...);
void IODelay(unsigned int us);
void IOSleep(unsigned int ms);
unsigned int mock_rd32le(unsigned int addr);
void mock_wr32le(unsigned int addr, unsigned int v);
unsigned int mock_rd8(unsigned int addr);
void mock_wr8(unsigned int addr, unsigned int v);
#endif
