/* "Continue without subtitles?" popup: open / focus / confirm / cancel.
   Visible on the detail screen, and over the player once subtitle lists settle. */
#ifndef SB_NOSUBUI_STATE_H
#define SB_NOSUBUI_STATE_H

typedef struct {
  int open, focus;     /* focus 0 = Da, continuă; 1 = Anulează */
  int restore_play;    /* 1 after cancel / Back: Details Play should take the focus */
} NosubUiSt;

void nosubui_st_reset(NosubUiSt *s);
void nosubui_st_open(NosubUiSt *s);
void nosubui_st_close(NosubUiSt *s);
void nosubui_st_move(NosubUiSt *s, int dir); /* -1 / +1 between the two buttons */
int  nosubui_st_confirm(NosubUiSt *s);       /* 1 if it was open: closes, no focus restore */
int  nosubui_st_cancel(NosubUiSt *s);        /* Back / Anulează: closes, restore Play */
void nosubui_st_leave(NosubUiSt *s);
int  nosubui_st_visible(const NosubUiSt *s, int on_detail, int player_open);

#endif
