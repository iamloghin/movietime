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

/* În cinema membership and digital-release wording. The label stays for as long as the title is known
   to be in cinemas: a later meta refresh or stream list does not clear it. */
void cinema_catalog_begin(void);
void cinema_note_meta(const char *id, const char *status, const char *date, int inCatalog);
void cinema_note_missing(const char *id, int routeMissing); /* 404. routeMissing: the detail route is not deployed */
int  cinema_in_cinemas(const char *id); /* 1 show the label, 0 hide */
void cinema_release_label(const char *id, int romanian, char *out, size_t cap);
void cinema_detail_ask(const char *id); /* GET /catalog/in-cinema/{id}, cached */
/* status/date from a catalog meta or a detail reply. Missing fields stay empty. */
void cinema_fields_of(const char *status, const char *statusCamel, const char *date, const char *dateCamel, char *statusOut, size_t statusCap, char *dateOut, size_t dateCap);
#endif
