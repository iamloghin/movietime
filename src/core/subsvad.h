/* Dual-mode subtitle Auto-Sync helpers: reference-track pick, audio VAD, status text. */
#ifndef SB_SUBSVAD_H
#define SB_SUBSVAD_H
#include "core/subs.h"
#include "core/subsync.h"
#include <stddef.h>

#define SUBSYNC_RANGE_S 60.0

typedef struct { int n; const char *lang, *name; int text, sdh, forced; } SubRefTrack;

/* Prefer English non-SDH text; skip bitmap (text==0). Returns index or -1. */
int  subsvad_pick_ref(const SubRefTrack *tr, int n);
/* Isolate FC (index 2 on 5.1/7.1; else mix), 300-3400 Hz band-pass, speech mask at 50 ms. */
int  subsvad_speech_mask(const short *pcm, int nsamp, int ch, int rate, unsigned char **maskOut, int *nmask, double *stepOut);
/* Match cue starts to speech onsets within +-60 s. 1 when confident. */
int  subsvad_match(const Cue *cues, int nc, const unsigned char *mask, int nmask, double step, double t0, double *dOut, float *scoreOut);
void subsvad_status(char *out, size_t cap, const char *mode, double delaySec, int waiting);
int  subsvad_is_bitmap_codec(const char *codec);
#endif
