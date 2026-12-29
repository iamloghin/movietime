#include "core/subsvad.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static int lang_en(const char *l) {
  if (!l || !*l) return 0;
  return !strcasecmp(l, "en") || !strcasecmp(l, "eng") || !strcasecmp(l, "english");
}
static int name_sdh(const char *n) {
  if (!n) return 0;
  char b[160]; size_t i = 0; for (; n[i] && i + 1 < sizeof b; i++) b[i] = (char)tolower((unsigned char)n[i]); b[i] = 0;
  return strstr(b, "sdh") || strstr(b, "hearing") || strstr(b, "cc");
}
int subsvad_is_bitmap_codec(const char *codec) {
  if (!codec) return 0;
  char b[40]; size_t i = 0; for (; codec[i] && i + 1 < sizeof b; i++) b[i] = (char)tolower((unsigned char)codec[i]); b[i] = 0;
  return strstr(b, "pgs") || strstr(b, "hdmv") || strstr(b, "vobsub") || strstr(b, "dvd") || strstr(b, "dvb");
}
int subsvad_pick_ref(const SubRefTrack *tr, int n) {
  int best = -1, rank = -1;
  for (int i = 0; i < n; i++) {
    if (!tr[i].text) continue;
    int sdh = tr[i].sdh || name_sdh(tr[i].name);
    int r = lang_en(tr[i].lang) ? (sdh ? 2 : 3) : (sdh ? 0 : 1);
    if (tr[i].forced) r -= 1;
    if (r > rank) { rank = r; best = i; }
  }
  return best;
}

/* one-pole band edges approximating 300-3400 Hz */
static void bandpass(float *x, int n, int rate) {
  if (n < 2 || rate < 1000) return;
  float hp = expf(-2.f * 3.14159265f * 300.f / (float)rate);
  float lp = expf(-2.f * 3.14159265f * 3400.f / (float)rate);
  float y = 0, prev = x[0];
  for (int i = 0; i < n; i++) { float v = x[i]; y = hp * (y + v - prev); prev = v; x[i] = y; }
  float z = x[0];
  for (int i = 0; i < n; i++) { z = z + (1.f - lp) * (x[i] - z); x[i] = z; }
}

int subsvad_speech_mask(const short *pcm, int nsamp, int ch, int rate, unsigned char **maskOut, int *nmask, double *stepOut) {
  if (maskOut) *maskOut = NULL; if (nmask) *nmask = 0; if (stepOut) *stepOut = 0.05;
  if (!pcm || nsamp < rate / 4 || ch < 1 || rate < 8000) return 0;
  int frames = nsamp / ch; if (frames < 16) return 0;
  float *fc = malloc((size_t)frames * sizeof *fc); if (!fc) return 0;
  int fcIdx = (ch >= 6) ? 2 : -1; /* 5.1 / 7.1: L R C ... */
  for (int i = 0; i < frames; i++) {
    if (fcIdx >= 0) fc[i] = pcm[i * ch + fcIdx] / 32768.f;
    else { float s = 0; for (int c = 0; c < ch; c++) s += pcm[i * ch + c]; fc[i] = (s / ch) / 32768.f; }
  }
  bandpass(fc, frames, rate);
  int hop = rate / 20; if (hop < 1) hop = 1; /* 50 ms */
  int nm = frames / hop; if (nm < 4) { free(fc); return 0; }
  unsigned char *m = calloc((size_t)nm, 1); if (!m) { free(fc); return 0; }
  double *e = malloc((size_t)nm * sizeof *e); if (!e) { free(fc); free(m); return 0; }
  double sum = 0;
  for (int k = 0; k < nm; k++) {
    double acc = 0; int a = k * hop, b = a + hop; if (b > frames) b = frames;
    for (int i = a; i < b; i++) acc += (double)fc[i] * fc[i];
    e[k] = acc / (b - a + 1); sum += e[k];
  }
  double mean = sum / nm, thr = mean * 1.8 + 1e-6;
  int speech = 0;
  for (int k = 0; k < nm; k++) { m[k] = e[k] > thr; speech += m[k]; }
  free(e); free(fc);
  if (speech < 4) { free(m); return 0; }
  *maskOut = m; *nmask = nm; *stepOut = (double)hop / rate; return 1;
}

int subsvad_match(const Cue *cues, int nc, const unsigned char *mask, int nmask, double step, double t0, double *dOut, float *scoreOut) {
  if (!cues || nc < 4 || !mask || nmask < 8 || step <= 0) return 0;
  int bestD = 0, best = -1;
  int span = (int)(SUBSYNC_RANGE_S / step);
  for (int off = -span; off <= span; off++) {
    int hit = 0, tot = 0;
    for (int i = 0; i < nc; i++) {
      double t = cues[i].s + off * step; int k = (int)floor((t - t0) / step);
      if (k < 1 || k >= nmask - 1) continue;
      tot++;
      if (mask[k] && !mask[k - 1]) hit += 2; /* onset */
      else if (mask[k]) hit++;
    }
    if (tot < 4) continue;
    int sc = hit * 1000 / (tot * 2);
    if (sc > best) { best = sc; bestD = off; }
  }
  if (best < 450) return 0;
  int second = -1;
  for (int off = -span; off <= span; off++) {
    if (abs(off - bestD) <= 4) continue; /* a speech window is wider than one hop */
    int hit = 0, tot = 0;
    for (int i = 0; i < nc; i++) {
      double t = cues[i].s + off * step; int k = (int)floor((t - t0) / step);
      if (k < 1 || k >= nmask - 1) continue;
      tot++;
      if (mask[k] && !mask[k - 1]) hit += 2;
      else if (mask[k]) hit++;
    }
    if (tot < 4) continue;
    int sc = hit * 1000 / (tot * 2);
    if (sc > second) second = sc;
  }
  if (second > 0 && best < second + 80) return 0;
  if (dOut) *dOut = bestD * step;
  if (scoreOut) *scoreOut = best / 1000.f;
  return 1;
}

void subsvad_status(char *out, size_t cap, const char *mode, double delaySec, int waiting) {
  if (!out || !cap) return;
  if (waiting) { snprintf(out, cap, "Waiting for dialogue..."); return; }
  if (!mode || !*mode) { snprintf(out, cap, "Synced"); return; }
  snprintf(out, cap, "Synced (%s, %+.1fs)", mode, delaySec);
}
