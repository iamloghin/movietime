/* Cinemagia trailer chooser open/close/visibility. The popup is shown only on
   the detail screen while its open flag is set. */
#ifndef SB_CINEUI_STATE_H
#define SB_CINEUI_STATE_H

typedef struct {
  int open, mode, idx;
} CineUiSt;

void cineui_st_reset(CineUiSt *s);
void cineui_st_open(CineUiSt *s);
void cineui_st_close(CineUiSt *s);
void cineui_st_back(CineUiSt *s);          /* duration list -> chooser; otherwise close */
void cineui_st_select(CineUiSt *s);        /* a trailer / Original was chosen: close at once */
void cineui_st_leave(CineUiSt *s);         /* detail left, other screen, player */
int  cineui_st_visible(const CineUiSt *s, int on_detail, int player_open);

#endif
