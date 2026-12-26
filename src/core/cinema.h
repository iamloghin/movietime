/* A movie still in cinemas, with no digital release yet. */
#ifndef SB_CINEMA_H
#define SB_CINEMA_H
#include <stddef.h>

enum { CINEMA_NONE = 0, CINEMA_SOON = 1, CINEMA_NOW = 2 };

/* text is a stream's name, title or file name */
int cinema_tag_cam(const char *text);
int cinema_tag_digital(const char *text);

/* released / dvd: ISO dates or "". today: YYYYMMDD. digitalStream: 1 a WEB/Blu-ray stream was seen,
   0 streams were seen and none was digital, -1 streams not known yet. */
int cinema_status(const char *type, const char *released, const char *dvd, int year, int today, int digitalStream);

/* the pill. dvd may be "" ; when it is still ahead it is appended. */
void cinema_badge(int status, int romanian, const char *dvd, int today, char *out, size_t cap);

/* what the screens know once streams have been read */
void cinema_note_stream(const char *id, const char *name, const char *title, const char *filename);
void cinema_streams_done(const char *id);
int  cinema_digital_seen(const char *id); /* 1, 0, or -1 */
void cinema_watch(const char *type, const char *id); /* read this movie's streams for release tags */
#endif
