/* In Cinemas / No Digital Release badge: release-date metadata plus CAM vs WEB-DL stream signals. */
#ifndef SB_CINEMABADGE_H
#define SB_CINEMABADGE_H

enum { CINEMA_NONE = 0, CINEMA_NOW = 1, CINEMA_SOON = 2 };

/* released: ISO date or year; streamBlob: concatenated stream names/titles (may be NULL);
   nStreams: how many streams were seen (-1 unknown / still loading). */
int cinema_kind_of_text(const char *text); /* 1 CAM-like, 2 digital/Blu-ray, 0 unknown */
int cinema_badge_kind(const char *released, const char *streamBlob, int nStreams, int isMovie);
void cinema_badge_text(int kind, int romanian, char *out, int cap);
void cinema_probe_reset(void);
void cinema_probe_add(const char *text);
void cinema_probe_done(int nStreams);
int  cinema_probe_n(void);
const char *cinema_probe_blob(void);
#endif
