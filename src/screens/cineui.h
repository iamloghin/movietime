/* D-pad trailer chooser: Cinemagia (x) / Original, then a duration list. */
#ifndef SB_CINEUI_H
#define SB_CINEUI_H
void cineui_prefetch(const char *type, const char *id, const char *title, int year, const char *imdb);
void cineui_cancel(void);
void cineui_open(const char *type, const char *id, const char *title);
int  cineui_open_p(void);
int  cineui_visible(void);            /* open AND the detail screen is up AND no player */
void cineui_tick(void);
#endif
