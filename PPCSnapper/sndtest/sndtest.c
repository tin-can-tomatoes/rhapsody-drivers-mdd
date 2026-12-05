/*
 * sndtest - play a test tone or a .snd file through the Rhapsody sound
 * driver, using the SoundKit C API (SNDStartPlaying), which reaches the
 * kernel audio driver through the "sound" port.
 *
 *   sndtest                     1 kHz tone, 3 s, 44100 Hz 16-bit stereo, -12 dBFS
 *   sndtest -t 5 -f 440         440 Hz for 5 s
 *   sndtest -a 2000             quieter tone (peak amplitude, 1..32767; default 8192)
 *   sndtest -l                  tone in the left channel only (then right only)
 *   sndtest /System/Library/Sounds/Basso.snd
 *
 * Build (in Rhapsody, with the developer tools installed):
 *   cc -O -o sndtest sndtest.c -F/System/Library/PrivateFrameworks -framework SoundKit
 *
 * SoundKit's headers are not shipped with Rhapsody, so the few
 * declarations needed are given here (NeXTSTEP 3.x soundkit API).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct {
    int  magic;             /* ".snd" */
    int  dataLocation;      /* offset of the samples from the start */
    int  dataSize;          /* bytes */
    int  dataFormat;        /* 3 = 16-bit linear */
    int  samplingRate;
    int  channelCount;
    char info[4];
} SNDSoundStruct;

#define SND_MAGIC           0x2e736e64
#define SND_FORMAT_LINEAR_16 3

typedef int (*SNDNotificationFun)(SNDSoundStruct *s, int tag, int err);
extern int SNDReadSoundfile(const char *path, SNDSoundStruct **s);
extern int SNDStartPlaying(SNDSoundStruct *s, int tag, int priority, int preempt,
                           SNDNotificationFun beginFun, SNDNotificationFun endFun);
extern int SNDWait(int tag);

static SNDSoundStruct *make_tone(double secs, double freq, int amp, int chanMask)
{
    int frames = (int)(secs * 44100.0), i;
    SNDSoundStruct *s;
    short *p;
    double w = 2.0 * 3.14159265358979 * freq / 44100.0;

    s = (SNDSoundStruct *)malloc(sizeof(SNDSoundStruct) + frames * 4);
    if (s == NULL)
        return NULL;
    memset(s, 0, sizeof(*s));
    s->magic = SND_MAGIC;
    s->dataLocation = sizeof(SNDSoundStruct);
    s->dataSize = frames * 4;
    s->dataFormat = SND_FORMAT_LINEAR_16;
    s->samplingRate = 44100;
    s->channelCount = 2;
    p = (short *)((char *)s + s->dataLocation);
    for (i = 0; i < frames; i++) {
        short v = (short)(amp * sin(w * i));
        /* 10 ms fade in and out to avoid clicks */
        if (i < 441) v = (short)(v * i / 441);
        if (frames - i < 441) v = (short)(v * (frames - i) / 441);
        p[2 * i]     = (chanMask & 1) ? v : 0;
        p[2 * i + 1] = (chanMask & 2) ? v : 0;
    }
    return s;
}

static int play(SNDSoundStruct *s, int tag, const char *what)
{
    int err;

    printf("sndtest: playing %s: %d Hz, %d channel(s), format %d, %d bytes\n", what,
           s->samplingRate, s->channelCount, s->dataFormat, s->dataSize);
    fflush(stdout);
    err = SNDStartPlaying(s, tag, 5, 0, NULL, NULL);
    if (err != 0) {
        printf("sndtest: SNDStartPlaying failed, error %d\n", err);
        return 1;
    }
    err = SNDWait(tag);
    printf("sndtest: done (SNDWait returned %d)\n", err);
    return 0;
}

int main(int argc, char **argv)
{
    double secs = 3.0, freq = 1000.0;
    int amp = 8192, i, lr = 0, err;
    SNDSoundStruct *s;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-t") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) freq = atof(argv[++i]);
        else if (!strcmp(argv[i], "-a") && i + 1 < argc) amp = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-l")) lr = 1;
        else if (argv[i][0] == '-') {
            fprintf(stderr, "usage: sndtest [-t secs] [-f hz] [-a amplitude] [-l] [file.snd]\n");
            return 2;
        } else {
            err = SNDReadSoundfile(argv[i], &s);
            if (err != 0) {
                printf("sndtest: cannot read %s (error %d)\n", argv[i], err);
                return 1;
            }
            return play(s, 1, argv[i]);
        }
    }
    if (amp < 1) amp = 1;
    if (amp > 32767) amp = 32767;
    if (secs < 0.1) secs = 0.1;
    if (secs > 60) secs = 60;
    if (lr) {
        s = make_tone(secs, freq, amp, 1);
        if (s == NULL || play(s, 1, "tone, LEFT channel only"))
            return 1;
        s = make_tone(secs, freq, amp, 2);
        if (s == NULL || play(s, 2, "tone, RIGHT channel only"))
            return 1;
        return 0;
    }
    s = make_tone(secs, freq, amp, 3);
    if (s == NULL)
        return 1;
    printf("sndtest: %.0f Hz tone, %.1f s, peak %d\n", freq, secs, amp);
    return play(s, 1, "tone");
}
