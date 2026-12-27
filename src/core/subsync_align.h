/* Subtitle auto-sync helpers: pick an embedded text reference, line cue intervals up
   (offset and frame-rate), and match a voice envelope when the file has no text track.
   Pure C, no player: the unit tests call these directly. */
#ifndef SB_SUBSYNC_ALIGN_H
#define SB_SUBSYNC_ALIGN_H
#include "core/mkvsubs.h"

typedef struct { double s, e; } SyncIv;
typedef struct { int ok; double d, f; float score; int local; int speech; } SyncAlign;

#define SUBSYNC_ALIGN_RANGE 60.0
#define SUBSYNC_LOCAL_HALF 90.0
#define SUBSYNC_VOICE_LO 300.0
#define SUBSYNC_VOICE_HI 3400.0

/* English non-SDH non-forced text first, then any non-forced text, then any text. Bitmap tracks are skipped.
   Returns the track order n, or -1. */
int subsync_pick_ref_track(const MkvTrack *tr, int n);

/* Align external cue intervals to a reference. new time = old * f + d.
   local: only cues within SUBSYNC_LOCAL_HALF of center (mid-movie cuts). range: seconds of offset searched. */
int subsync_align_intervals(const SyncIv *ext, int nx, const SyncIv *ref, int nr,
                            double center, double range, int local, SyncAlign *out);

/* Center (FC) is index 2 when the layout has at least 3 channels; otherwise -1 (mix). */
int subsync_voice_index(int channels);
void subsync_extract_voice(const short *in, int frames, int channels, float *out);
void subsync_bandpass(float *x, int n, int rate);

/* pcm: mono voice, already extracted. t0: film time of the first sample.
   speech=0 and ok=0 when the window has almost no dialogue. */
int subsync_align_audio(const float *pcm, int n, int rate, double t0,
                        const SyncIv *cues, int nc, double range, SyncAlign *out);

/* 1 embedded reference, 2 audio VAD, 3 another subtitle made for the file. */
int subsync_fallback_path(int hasTextTrack, int refMatched, int audioAvailable);

void subsync_status_text(char *out, int cap, const char *how, double shift, int waiting);
#endif
