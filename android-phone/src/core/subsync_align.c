#include "core/subsync_align.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const double SCALES[7] = { 1, 25 / 23.976, 23.976 / 25, 24 / 23.976, 23.976 / 24, 25.0 / 24, 24.0 / 25 };
#define STEP 0.05

static int lang_eng(const char *lang) {
  if (!lang || !lang[0]) return 0;
  return !strncasecmp(lang, "en", 2) || !strncasecmp(lang, "eng", 3);
}
static int name_sdh(const char *name) {
  if (!name || !name[0]) return 0;
  char b[128]; size_t n = strlen(name); if (n >= sizeof b) n = sizeof b - 1;
  for (size_t i = 0; i < n; i++) { char c = name[i]; b[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; } b[n] = 0;
  return strstr(b, "sdh") || strstr(b, "hearing") || strstr(b, " cc") || strstr(b, "[cc]") || strstr(b, "(cc)") || strstr(b, " hi") || strstr(b, "[hi]");
}

int subsync_pick_ref_track(const MkvTrack *tr, int n) {
  int eng = -1, plain = -1, any = -1, forced = -1;
  for (int i = 0; i < n; i++) {
    if (!tr[i].text) continue;
    int sdh = tr[i].sdh || name_sdh(tr[i].name);
    if (tr[i].forced) { if (forced < 0) forced = tr[i].n; continue; }
    if (any < 0) any = tr[i].n;
    if (!sdh && plain < 0) plain = tr[i].n;
    if (lang_eng(tr[i].lang) && !sdh && eng < 0) eng = tr[i].n;
  }
  if (eng >= 0) return eng;
  if (plain >= 0) return plain;
  if (any >= 0) return any;
  return forced;
}

static int in_win(double s, double e, double lo, double hi) { return e > lo && s < hi; }

typedef struct { double r, f, d; } Cand;

static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static int near_t(const double *arr, int n, double v) {
  if (n <= 0) return 0;
  int l = 0, h = n - 1; while (l < h) { int m = (l + h) >> 1; if (arr[m] < v) l = m + 1; else h = m; }
  double a = fabs(arr[l] - v), b = l > 0 ? fabs(arr[l - 1] - v) : 1e9; return (a < b ? a : b) < 0.35;
}
static double overlap_score(int nr, const double *xs, int n, double dd, double W0, double W1,
                            const int *P, int N, const double *RS, const double *RE) {
  double ov = 0, tot = 0; int hit = 0, cnt = 0;
  for (int q = 0; q < n; q++) {
    double s1 = xs[2 * q] + dd, e1 = xs[2 * q + 1] + dd;
    if (e1 <= W0 || s1 >= W1) continue;
    double a = s1 < W0 ? W0 : s1, b = e1 > W1 ? W1 : e1;
    if (b > a) {
      tot += b - a;
      int ia = (int)((a - W0) / STEP), ib = (int)((b - W0) / STEP);
      if (ia < 0) ia = 0; if (ib > N) ib = N; if (ib > ia) ov += (P[ib] - P[ia]) * STEP;
    }
    cnt += 2;
    if (near_t(RS, nr, s1)) hit++; if (near_t(RE, nr, e1)) hit++;
  }
  if (tot < 8) return -1;
  { double r = 0.40 * ov / tot + 0.60 * (cnt ? (double)hit / cnt : 0); return r > 1 ? 1 : r; }
}

static int apart(double f1, double d1, double f2, double d2, double t0, double t1) {
  return fabs(t0 * (f1 - f2) + d1 - d2) > 1.5 || fabs(t1 * (f1 - f2) + d1 - d2) > 1.5;
}

static double pair_rms(const SyncIv *ext, int nx, const SyncIv *ref, int nr, double f, double d, double lo, double hi, int *nout) {
  double rms = 0; int n = 0;
  for (int i = 0; i < nr; i++) {
    if (!in_win(ref[i].s, ref[i].e, lo, hi)) continue;
    double best = 0.45; int got = 0; double xs = 0;
    for (int k = 0; k < nx; k++) { double e = fabs(ext[k].s * f + d - ref[i].s); if (e < best) { best = e; xs = ext[k].s; got = 1; } }
    if (!got) continue; double err = xs * f + d - ref[i].s; rms += err * err; n++;
  }
  if (nout) *nout = n;
  return n ? sqrt(rms / n) : 1e9;
}
static void regress(const SyncIv *ext, int nx, const SyncIv *ref, int nr, double f, double d, double lo, double hi, double *fo, double *doo) {
  *fo = f; *doo = d;
  int n0 = 0; double rms0 = pair_rms(ext, nx, ref, nr, f, d, lo, hi, &n0);
  if (n0 >= 8 && rms0 < 0.08) return; /* already tight: keep the searched offset */
  double sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
  for (int i = 0; i < nr; i++) {
    if (!in_win(ref[i].s, ref[i].e, lo, hi)) continue;
    double best = 0.40, xs = 0; int got = 0;
    for (int k = 0; k < nx; k++) {
      double mapped = ext[k].s * f + d; double e = fabs(mapped - ref[i].s);
      if (e < best) { best = e; xs = ext[k].s; got = 1; }
    }
    if (!got) continue;
    sx += xs; sy += ref[i].s; sxx += xs * xs; sxy += xs * ref[i].s; n++;
  }
  if (n < 8) return;
  double den = n * sxx - sx * sx; if (fabs(den) < 1e-6) return;
  double ff = (n * sxy - sx * sy) / den, dd = (sy - ff * sx) / n;
  if (ff < 0.90 || ff > 1.12) return;
  int m = 0; double rms = pair_rms(ext, nx, ref, nr, ff, dd, lo, hi, &m);
  if (m < 8 || rms > 0.22 || rms > rms0 + 0.01) return;
  double snap = ff; for (int i = 0; i < 7; i++) if (fabs(ff / SCALES[i] - 1) < 0.0007) snap = SCALES[i];
  *fo = snap; *doo = dd + (ff - snap) * (sx / n);
}

int subsync_align_intervals(const SyncIv *ext, int nx, const SyncIv *ref, int nr,
                            double center, double range, int local, SyncAlign *out) {
  memset(out, 0, sizeof *out); out->f = 1;
  if (!ext || !ref || nx < 6 || nr < 6) return 0;
  if (range < 1) range = SUBSYNC_ALIGN_RANGE;
  double lo = local ? center - SUBSYNC_LOCAL_HALF : -1e18, hi = local ? center + SUBSYNC_LOCAL_HALF : 1e18;
  SyncIv *R = malloc((size_t)nr * sizeof *R), *X = malloc((size_t)nx * sizeof *X);
  if (!R || !X) { free(R); free(X); return 0; }
  int nR = 0, nX = 0;
  for (int i = 0; i < nr; i++) if (in_win(ref[i].s, ref[i].e, lo, hi) && ref[i].e > ref[i].s) R[nR++] = ref[i];
  for (int i = 0; i < nx; i++) if (ext[i].e > ext[i].s) X[nX++] = ext[i];
  if (nR < 6 || nX < 6) { free(R); free(X); return 0; }

  double W0 = 1e18, W1 = -1e18;
  for (int i = 0; i < nR; i++) { if (R[i].s < W0) W0 = R[i].s; if (R[i].e > W1) W1 = R[i].e; }
  int N = (int)ceil((W1 - W0) / STEP) + 2; if (N < 4 || N > 400000) { free(R); free(X); return 0; }
  unsigned char *A = calloc((size_t)N, 1); int *P = calloc((size_t)N + 1, sizeof *P);
  double *RS = malloc((size_t)nR * sizeof *RS), *RE = malloc((size_t)nR * sizeof *RE);
  double *xs = malloc((size_t)nX * 2 * sizeof *xs);
  if (!A || !P || !RS || !RE || !xs) { free(A); free(P); free(RS); free(RE); free(xs); free(R); free(X); return 0; }
  for (int i = 0; i < nR; i++) {
    RS[i] = R[i].s; RE[i] = R[i].e;
    int k0 = (int)floor((R[i].s - W0) / STEP), k1 = (int)floor((R[i].e - W0) / STEP);
    if (k0 < 0) k0 = 0; if (k1 > N - 1) k1 = N - 1; for (int k = k0; k <= k1; k++) A[k] = 1;
  }
  for (int i = 0; i < N; i++) P[i + 1] = P[i] + A[i];
  qsort(RS, (size_t)nR, sizeof *RS, cmp_d); qsort(RE, (size_t)nR, sizeof *RE, cmp_d);

  int nd = (int)(2 * range / 0.10) + 1;
  Cand best = { -1, 1, 0 }, second = { -1, 1, 0 };
  double t0 = X[0].s, t1 = X[nX - 1].e;
  for (int si = 0; si < 7; si++) {
    double fs = SCALES[si]; int n = 0;
    for (int i = 0; i < nX; i++) {
      double a = X[i].s * fs, b = X[i].e * fs;
      if (local && (b < lo - range - 2 || a > hi + range + 2)) continue;
      xs[2 * n] = a; xs[2 * n + 1] = b; n++;
    }
    if (n < 6) continue;
    for (int k = 0; k < nd; k++) {
      double dd = -range + k * 0.10;
      double r = overlap_score(nR, xs, n, dd, W0, W1, P, N, RS, RE);
      if (r < 0) continue;
      if (r > best.r) {
        if (best.r >= 0 && apart(fs, dd, best.f, best.d, t0, t1)) second = best;
        best.r = r; best.f = fs; best.d = dd;
      } else if (apart(fs, dd, best.f, best.d, t0, t1) && r > second.r) { second.r = r; second.f = fs; second.d = dd; }
    }
    /* refine the coarse peak of this scale in 50 ms steps */
    if (best.f == fs && best.r >= 0) {
      for (int s = -4; s <= 4; s++) {
        double dd = best.d + s * STEP; if (dd < -range || dd > range) continue;
        double r = overlap_score(nR, xs, n, dd, W0, W1, P, N, RS, RE);
        if (r > best.r) { best.r = r; best.d = dd; }
      }
    }
  }

  double f = best.f, d = best.d;
  if (best.r >= 0) regress(X, nX, R, nR, f, d, lo, hi, &f, &d);
  out->f = f; out->d = round(d * 100) / 100; out->score = (float)(best.r < 0 ? 0 : best.r); out->local = local; out->speech = 1;
  double margin = best.r - (second.r > 0 ? second.r : 0);
  out->ok = best.r >= 0.55 && (best.r >= 0.80 || margin >= 0.05 || second.r < 0);
  free(A); free(P); free(RS); free(RE); free(xs); free(R); free(X);
  return out->ok;
}

int subsync_voice_index(int channels) { return channels >= 3 ? 2 : -1; }

void subsync_extract_voice(const short *in, int frames, int channels, float *out) {
  if (!in || !out || frames <= 0) return;
  if (channels < 1) channels = 1;
  int ix = subsync_voice_index(channels);
  for (int i = 0; i < frames; i++) {
    if (ix >= 0) out[i] = in[i * channels + ix] / 32768.0f;
    else if (channels == 1) out[i] = in[i] / 32768.0f;
    else { float s = 0; for (int c = 0; c < channels; c++) s += in[i * channels + c]; out[i] = (s / channels) / 32768.0f; }
  }
}

/* RBJ cookbook biquad, Direct Form I */
typedef struct { double b0, b1, b2, a1, a2, z1, z2; } Bq;
static void bq_hp(Bq *q, double f, double rate) {
  double w = 2 * M_PI * f / rate, c = cos(w), s = sin(w), al = s / (2 * 0.707), a0 = 1 + al;
  q->b0 = ((1 + c) / 2) / a0; q->b1 = (-(1 + c)) / a0; q->b2 = ((1 + c) / 2) / a0; q->a1 = (-2 * c) / a0; q->a2 = (1 - al) / a0; q->z1 = q->z2 = 0;
}
static void bq_lp(Bq *q, double f, double rate) {
  double w = 2 * M_PI * f / rate, c = cos(w), s = sin(w), al = s / (2 * 0.707), a0 = 1 + al;
  q->b0 = ((1 - c) / 2) / a0; q->b1 = (1 - c) / a0; q->b2 = ((1 - c) / 2) / a0; q->a1 = (-2 * c) / a0; q->a2 = (1 - al) / a0; q->z1 = q->z2 = 0;
}
static float bq_run(Bq *q, float x) {
  double y = q->b0 * x + q->z1; q->z1 = q->b1 * x - q->a1 * y + q->z2; q->z2 = q->b2 * x - q->a2 * y; return (float)y;
}
void subsync_bandpass(float *x, int n, int rate) {
  if (!x || n <= 0 || rate < 8000) return;
  Bq hp, lp; bq_hp(&hp, SUBSYNC_VOICE_LO, rate); bq_lp(&lp, SUBSYNC_VOICE_HI, rate);
  for (int i = 0; i < n; i++) x[i] = bq_run(&lp, bq_run(&hp, x[i]));
}

int subsync_align_audio(const float *pcm, int n, int rate, double t0,
                        const SyncIv *cues, int nc, double range, SyncAlign *out) {
  memset(out, 0, sizeof *out); out->f = 1;
  if (!pcm || n < rate || rate < 8000 || !cues || nc < 6) return 0;
  if (range < 1) range = SUBSYNC_ALIGN_RANGE;
  int hop = rate / 50; if (hop < 1) hop = 1; /* 20 ms */
  int nf = n / hop; if (nf < 40) return 0;
  float *env = malloc((size_t)nf * sizeof *env); unsigned char *sp = calloc((size_t)nf, 1);
  if (!env || !sp) { free(env); free(sp); return 0; }
  for (int i = 0; i < nf; i++) {
    double e = 0; for (int k = 0; k < hop; k++) { float v = pcm[i * hop + k]; e += v * v; }
    env[i] = (float)sqrt(e / hop);
  }
  /* adaptive threshold: a bit above the quiet half of the window */
  float *tmp = malloc((size_t)nf * sizeof *tmp); if (!tmp) { free(env); free(sp); return 0; }
  memcpy(tmp, env, (size_t)nf * sizeof *tmp);
  for (int i = 1; i < nf; i++) { float v = tmp[i]; int j = i; while (j > 0 && tmp[j - 1] > v) { tmp[j] = tmp[j - 1]; j--; } tmp[j] = v; }
  float noise = tmp[nf / 5], peak = tmp[nf - 1]; free(tmp);
  float thr = peak * 0.18f;
  if (noise < peak * 0.45f && thr < noise * 2.4f) thr = noise * 2.4f;
  if (thr < 0.008f) thr = 0.008f;
  if (peak > 0.008f && thr > peak * 0.55f) thr = peak * 0.55f;
  int speech = 0, hang = 0;
  for (int i = 0; i < nf; i++) {
    if (env[i] >= thr) { sp[i] = 1; hang = 4; }
    else if (hang) { sp[i] = 1; hang--; }
    if (sp[i]) speech++;
  }
  free(env);
  out->speech = speech * hop / (double)rate >= 1.0;
  if (!out->speech) { free(sp); return 0; }

  /* correlate the subtitle's cue grid with the speech mask, 20 ms hops */
  double hopS = hop / (double)rate;
  int nd = (int)(2 * range / 0.05) + 1;
  double best = -1, second = -1, bestD = 0, bestF = 1;
  for (int si = 0; si < 7; si++) {
    double fs = SCALES[si];
    for (int k = 0; k < nd; k++) {
      double dd = -range + k * 0.05;
      int hit = 0, cueOn = 0, both = 0;
      for (int i = 0; i < nf; i++) {
        double t = t0 + i * hopS; int on = 0;
        for (int c = 0; c < nc; c++) { double s = cues[c].s * fs + dd, e = cues[c].e * fs + dd; if (t >= s && t < e) { on = 1; break; } }
        if (on) cueOn++;
        if (sp[i]) hit++;
        if (on && sp[i]) both++;
      }
      if (cueOn < 20 || hit < 20) continue;
      double r = (double)both / cueOn * 0.55 + (double)both / hit * 0.45;
      if (r > best) { if (best >= 0 && fabs(dd - bestD) > 1.2) second = best; best = r; bestD = dd; bestF = fs; }
      else if (fabs(dd - bestD) > 1.2 && r > second) second = r;
    }
  }
  free(sp);
  out->f = bestF; out->d = round(bestD * 100) / 100; out->score = (float)(best < 0 ? 0 : best); out->speech = 1;
  out->ok = best >= 0.42 && (best >= 0.62 || second < 0 || best - second >= 0.04);
  return out->ok;
}

int subsync_fallback_path(int hasTextTrack, int refMatched, int audioAvailable) {
  if (hasTextTrack && refMatched) return 1;
  if (audioAvailable) return 2;
  return 3;
}

void subsync_status_text(char *out, int cap, const char *how, double shift, int waiting) {
  if (!out || cap <= 0) return;
  if (waiting) { snprintf(out, (size_t)cap, "Waiting for dialogue..."); return; }
  snprintf(out, (size_t)cap, "Synced (%s, %+.1fs)", how && how[0] ? how : "Ref sub", shift);
}
