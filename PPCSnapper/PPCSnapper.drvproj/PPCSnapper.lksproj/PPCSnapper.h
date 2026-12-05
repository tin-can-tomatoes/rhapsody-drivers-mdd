/*
 * PPCSnapper.h - DriverKit IOAudio driver for the TAS3004 ("snapper")
 * codec of the Power Mac G4 MDD, for Rhapsody 5.6 (Mac OS X Server 1.2v3).
 *
 * Playback only: 44.1 kHz, 16-bit, stereo.  The output DBDMA channel runs
 * a looping ring over IOAudio's channel buffer with interrupts disabled;
 * progress is polled from IOAudio's I/O thread through its receive
 * timeout (-timeoutOccurred), so no interrupt line has to be resolved.
 */

#import <driverkit/IOAudio.h>

#define SN_VERSION "0.1"

@interface PPCSnapper : IOAudio
{
    BOOL            servicePending;
    BOOL            stallReported;
    unsigned int    detectTick;
    unsigned int    starts;
}

+ (BOOL)probe:(IODeviceDescription *)deviceDescription;

- (BOOL)reset;

- (BOOL)startDMAForChannel:(unsigned int)localChannel
                      read:(BOOL)isRead
                    buffer:(IODMABuffer)buffer
   bufferSizeForInterrupts:(unsigned int)bufferSize;
- (void)stopDMAForChannel:(unsigned int)localChannel read:(BOOL)isRead;
- (void)interruptOccurredForInput:(BOOL *)serviceInput forOutput:(BOOL *)serviceOutput;
- (void)timeoutOccurred;

- (void)updateOutputMute;
- (void)updateOutputAttenuationLeft;
- (void)updateOutputAttenuationRight;
- (void)updateInputGainLeft;
- (void)updateInputGainRight;
- (void)updateLoudnessEnhanced;

- (unsigned int)channelCount;
- (unsigned int)channelCountLimit;
- (BOOL)acceptsContinuousSamplingRates;
- (void)getSamplingRatesLow:(int *)lowRate high:(int *)highRate;
- (void)getSamplingRates:(int *)rates count:(unsigned int *)numRates;
- (void)getDataEncodings:(NXSoundParameterTag *)encodings count:(unsigned int *)numEncodings;

@end
