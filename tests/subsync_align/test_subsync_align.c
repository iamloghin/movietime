/* Dual-mode auto-sync: cue alignment, voice DSP, retry cadence, and the audio fallback. */
#include "core/subsync_align.h"
#include "core/subsync_cont.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void fill_cues(SyncIv *c, int n, double t0, double step) {
  for (int i = 0; i < n; i++) {
    double s = t0 + i * step + (i % 5) * 0.17 + ((i * 7) % 3) * 0.09;
    c[i].s = s; c[i].e = s + 1.05 + (i % 4) * 0.08;
  }
}

static void shift_cues(const SyncIv *in, SyncIv *out, int n, double f, double d) {
  for (int i = 0; i < n; i++) { out[i].s = in[i].s * f + d; out[i].e = in[i].e * f + d; }
}

static double rms(const float *x, int n) { double s = 0; for (int i = 0; i < n; i++) s += x[i] * x[i]; return sqrt(s / (n ? n : 1)); }

static void tone(float *x, int n, int rate, double hz, float amp) {
  for (int i = 0; i < n; i++) x[i] = amp * (float)sin(2 * M_PI * hz * i / rate);
}

int main(void) {
  /* ---- track pick: English non-SDH text, skip pictures ---- */
  MkvTrack tr[5]; memset(tr, 0, sizeof tr);
  tr[0].n = 0; tr[0].text = 0; snprintf(tr[0].codec, sizeof tr[0].codec, "S_HDMV/PGS");
  tr[1].n = 1; tr[1].text = 1; tr[1].sdh = 1; snprintf(tr[1].lang, sizeof tr[1].lang, "eng"); snprintf(tr[1].name, sizeof tr[1].name, "English SDH");
  tr[2].n = 2; tr[2].text = 1; snprintf(tr[2].lang, sizeof tr[2].lang, "fre");
  tr[3].n = 3; tr[3].text = 1; snprintf(tr[3].lang, sizeof tr[3].lang, "eng"); snprintf(tr[3].name, sizeof tr[3].name, "English");
  tr[4].n = 4; tr[4].text = 1; tr[4].forced = 1; snprintf(tr[4].lang, sizeof tr[4].lang, "eng");
  CHECK(subsync_pick_ref_track(tr, 5) == 3, "English non-SDH text is preferred");
  tr[3].text = 0;
  CHECK(subsync_pick_ref_track(tr, 5) == 2, "otherwise any non-forced text track");
  tr[1].text = 0; tr[2].text = 0;
  CHECK(subsync_pick_ref_track(tr, 5) == 4, "forced text only when nothing else");
  tr[4].text = 0;
  CHECK(subsync_pick_ref_track(tr, 5) == -1, "bitmap-only: no text reference");

  /* ---- constant offsets ---- */
  enum { N = 80 };
  SyncIv ref[N], ext[N]; fill_cues(ref, N, 10, 2.35);
  shift_cues(ref, ext, N, 1, 3.2);
  SyncAlign a; int ok = subsync_align_intervals(ext, N, ref, N, 100, 60, 0, &a);
  CHECK(ok && fabs(a.f - 1) < 0.002 && fabs(a.d + 3.2) < 0.12, "constant offset +3.2s");

  shift_cues(ref, ext, N, 1, -7.5);
  ok = subsync_align_intervals(ext, N, ref, N, 100, 60, 0, &a);
  CHECK(ok && fabs(a.f - 1) < 0.002 && fabs(a.d - 7.5) < 0.12, "constant offset -7.5s");

  /* ---- 25 fps vs 23.976 fps ---- */
  double pal = 23.976 / 25.0;
  shift_cues(ref, ext, N, pal, 0);
  ok = subsync_align_intervals(ext, N, ref, N, 100, 60, 0, &a);
  CHECK(ok && fabs(a.f - 25.0 / 23.976) < 0.003 && fabs(a.d) < 0.25, "framerate drift 25 vs 23.976");

  /* ---- mid-movie cut: local window around the playhead ---- */
  SyncIv cutR[120], cutX[120]; fill_cues(cutR, 120, 0, 2.4);
  for (int i = 0; i < 120; i++) {
    double d = cutR[i].s < 180 ? 1.0 : 4.5;
    cutX[i].s = cutR[i].s + d; cutX[i].e = cutR[i].e + d;
  }
  ok = subsync_align_intervals(cutX, 120, cutR, 120, 50, 60, 1, &a);
  CHECK(ok && fabs(a.d + 1.0) < 0.15, "local window before the cut");
  ok = subsync_align_intervals(cutX, 120, cutR, 120, 290, 60, 1, &a);
  CHECK(ok && fabs(a.d + 4.5) < 0.15, "local window after the cut");

  /* ---- center channel ---- */
  CHECK(subsync_voice_index(6) == 2 && subsync_voice_index(8) == 2 && subsync_voice_index(3) == 2, "FC is channel 2 on 3+ layouts");
  CHECK(subsync_voice_index(2) == -1 && subsync_voice_index(1) == -1, "stereo and mono mix");
  short pcm[12] = { 1000, 2000, 9000, 0, 0, 0,  1100, 2100, 8000, 0, 0, 0 };
  float voice[2]; subsync_extract_voice(pcm, 2, 6, voice);
  CHECK(fabs(voice[0] - 9000 / 32768.0f) < 1e-5 && fabs(voice[1] - 8000 / 32768.0f) < 1e-5, "5.1 extract keeps the center");
  short stereo[4] = { 1000, 3000, 2000, 4000 }; float mix[2]; subsync_extract_voice(stereo, 2, 2, mix);
  CHECK(fabs(mix[0] - 2000 / 32768.0f) < 1e-5, "stereo is mixed");

  /* ---- voice band-pass ---- */
  enum { SR = 16000, TN = 16000 };
  float *lo = malloc(TN * sizeof *lo), *mid = malloc(TN * sizeof *mid), *hi = malloc(TN * sizeof *hi);
  tone(lo, TN, SR, 80, 0.5f); tone(mid, TN, SR, 1000, 0.5f); tone(hi, TN, SR, 6000, 0.5f);
  double rlo0 = rms(lo + 2000, TN - 2000), rmid0 = rms(mid + 2000, TN - 2000), rhi0 = rms(hi + 2000, TN - 2000);
  subsync_bandpass(lo, TN, SR); subsync_bandpass(mid, TN, SR); subsync_bandpass(hi, TN, SR);
  double rlo = rms(lo + 2000, TN - 2000), rmid = rms(mid + 2000, TN - 2000), rhi = rms(hi + 2000, TN - 2000);
  CHECK(rmid > rmid0 * 0.45, "1 kHz speech band passes");
  CHECK(rlo < rlo0 * 0.25, "80 Hz rumble is cut");
  CHECK(rhi < rhi0 * 0.25, "6 kHz effects are cut");
  free(lo); free(mid); free(hi);

  /* ---- audio align: speech bursts that match cue times, offset +1.4 s ---- */
  int frames = SR * 40; float *speech = calloc((size_t)frames, sizeof *speech);
  SyncIv ac[16]; fill_cues(ac, 16, 2.0, 2.15);
  for (int i = 0; i < 16; i++) {
    int a0 = (int)((ac[i].s + 1.4) * SR), a1 = (int)((ac[i].e + 1.4) * SR);
    for (int k = a0; k < a1 && k < frames; k++) speech[k] = 0.25f * (float)sin(2 * M_PI * 700 * k / SR);
  }
  subsync_bandpass(speech, frames, SR);
  ok = subsync_align_audio(speech, frames, SR, 0, ac, 16, 60, &a);
  CHECK(a.speech, "dialogue is detected");
  CHECK(ok && fabs(a.d - 1.4) < 0.30, "audio align finds +1.4s");
  memset(speech, 0, (size_t)frames * sizeof *speech);
  ok = subsync_align_audio(speech, frames, SR, 0, ac, 16, 60, &a);
  CHECK(!ok && !a.speech, "silence is no dialogue");
  free(speech);

  /* ---- fallback path ---- */
  CHECK(subsync_fallback_path(1, 1, 1) == 1, "confident ref skips audio");
  CHECK(subsync_fallback_path(0, 0, 1) == 2, "no text track: audio VAD");
  CHECK(subsync_fallback_path(1, 0, 1) == 2, "ref failed: audio VAD");
  CHECK(subsync_fallback_path(0, 0, 0) == 3, "no audio: another subtitle");

  char st[80];
  subsync_status_text(st, sizeof st, "Ref sub", 1.4, 0); CHECK(!strcmp(st, "Synced (Ref sub, +1.4s)"), "tray ref status");
  subsync_status_text(st, sizeof st, "Audio", -0.8, 0); CHECK(!strcmp(st, "Synced (Audio, -0.8s)"), "tray audio status");
  subsync_status_text(st, sizeof st, NULL, 0, 1); CHECK(!strcmp(st, "Waiting for dialogue..."), "tray waiting status");

  /* ---- continuous cadence ---- */
  SubSyncCont c; double t = 10;
  subsync_cont_set(&c, 1);
  CHECK(subsync_cont_take(&c, 1, 1, 0), "first pass due");
  subsync_cont_note(&c, 0);
  CHECK(c.every >= 25 && c.every <= 30, "low confidence retries in 25-30s");
  for (double left = 27; left > 0; ) { double dt = left > 0.5 ? 0.5 : left; t += dt; subsync_cont_tick(&c, dt, t, 1, 1, 0); left -= dt; }
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "under the retry window: waiting");
  for (double left = 2; left > 0; ) { double dt = left > 0.5 ? 0.5 : left; t += dt; subsync_cont_tick(&c, dt, t, 1, 1, 0); left -= dt; }
  CHECK(subsync_cont_take(&c, 1, 1, 0), "about 28s after a low-confidence pass: due");
  subsync_cont_note(&c, 0);
  CHECK(c.every >= 25 && c.every <= 30, "second miss still near 30s");
  subsync_cont_note(&c, 0);
  CHECK(c.every > 30 && c.every <= 60, "bounded backoff after repeated misses");
  subsync_cont_note(&c, 1);
  CHECK(fabs(c.every - 150) < 0.1, "locked: steady 150s");
  for (double left = 149; left > 0; ) { double dt = left > 0.5 ? 0.5 : left; t += dt; subsync_cont_tick(&c, dt, t, 1, 1, 0); left -= dt; }
  CHECK(!c.want, "under 150s after lock: waiting");
  for (double left = 2; left > 0; ) { double dt = left > 0.5 ? 0.5 : left; t += dt; subsync_cont_tick(&c, dt, t, 1, 1, 0); left -= dt; }
  CHECK(c.want, "150s after lock: due");

  /* seek still re-syncs after a lock */
  subsync_cont_note(&c, 1);
  t += 40; subsync_cont_tick(&c, 0.2, t, 1, 1, 0);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "seek: wait to settle");
  for (double left = 3.2; left > 0; ) { double dt = left > 0.5 ? 0.5 : left; t += dt; subsync_cont_tick(&c, dt, t, 1, 1, 0); left -= dt; }
  CHECK(subsync_cont_take(&c, 1, 1, 0), "seek: re-sync after playback settles");

  printf(fails ? "%d of %d checks FAILED\n" : "all ok (%d checks)\n", fails ? fails : checks, checks);
  return fails ? 1 : 0;
}
