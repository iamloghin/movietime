/* D-pad confirmation when Play would start without a preferred-language subtitle. */
#ifndef SB_NOSUBUI_H
#define SB_NOSUBUI_H
#include "core/nosubok.h"

void nosubui_cancel(void);
void nosubui_tick(void);
int  nosubui_open_p(void);
void nosubui_hold(void); /* keep the dialog as the overlay while it is open */
int  nosubui_visible(void);
/* 1: play now (not remembered path already logged). 0: popup is open, do not play. */
int  nosubui_before_play(const NosubSnap *snap, void (*go)(void), int from_streams);
void nosubui_log_missing(const NosubSnap *snap); /* POST once per item+episode this session */
void nosubui_over_player(const NosubSnap *snap); /* pause already done: show the D-pad modal over the film */
void nosubui_session_reset(void);
#endif
