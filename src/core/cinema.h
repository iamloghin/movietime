/* In Cinemas / No Digital Release badge: release-date metadata plus CAM/TS vs
   WEB-DL/BluRay stream signals. Hidden once a digital or Blu-ray release is confirmed. */
#ifndef SB_CINEMA_H
#define SB_CINEMA_H
#include "cJSON.h"
#include "core/stremio.h"

enum { CINEMA_NONE = 0, CINEMA_NOW = 1, CINEMA_SOON = 2 };

int  cinema_kind_of_text(const char *s); /* 1 cam/ts, 2 digital, 0 unknown */
int  cinema_from_meta_streams(const cJSON *meta, const Stream *streams, int n, int todayYmd);
void cinema_badge_text(int kind, char *out, size_t cap);
#endif
