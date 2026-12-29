#ifndef SB_CINEPICK_H
#define SB_CINEPICK_H
void cinepick_note(const char *year, const char *imdb);
void cinepick_open(const char *type, const char *id, const char *name);
void cinepick_tick_prefetch(const char *title, const char *year, const char *imdb);
void cinepick_cancel(void);
int  cinepick_open_p(void);
void cinepick_mark_play(void);          /* the next trailer play is a Cinemagia MP4 */
int  cinepick_play_failed(void);        /* 1 when the fail notice took over */
#endif
