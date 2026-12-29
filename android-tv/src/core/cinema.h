/* In-cinemas / no digital release badge for movie detail pages. */
#ifndef SB_CINEMA_H
#define SB_CINEMA_H
#include "cJSON.h"
#include "core/stremio.h"

enum { CINEMA_NONE = 0, CINEMA_NOW = 1, CINEMA_SOON = 2 };

/* Combine release-date metadata with CAM/TS vs WEB-DL/BluRay stream names.
   nstreams 0: date only (upcoming -> SOON; recent theatrical -> NOW). */
int  cinema_kind(const cJSON *meta, const Stream *streams, int nstreams, long nowUnix);
const char *cinema_badge_text(int kind); /* translated, or "" */
int  cinema_is_cam(const char *name);
int  cinema_is_digital(const char *name);
#endif
