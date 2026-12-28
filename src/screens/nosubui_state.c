#include "screens/nosubui_state.h"
#include <string.h>

void nosubui_st_reset(NosubUiSt *s) { if (s) memset(s, 0, sizeof *s); }

void nosubui_st_open(NosubUiSt *s) {
  if (!s) return;
  s->open = 1; s->focus = 0; s->restore_play = 0;
}

void nosubui_st_close(NosubUiSt *s) {
  if (!s) return;
  s->open = 0; s->focus = 0;
}

void nosubui_st_move(NosubUiSt *s, int dir) {
  if (!s || !s->open) return;
  if (dir < 0) s->focus = 0;
  else if (dir > 0) s->focus = 1;
}

int nosubui_st_confirm(NosubUiSt *s) {
  if (!s || !s->open) return 0;
  nosubui_st_close(s); s->restore_play = 0; return 1;
}

int nosubui_st_cancel(NosubUiSt *s) {
  if (!s || !s->open) return 0;
  nosubui_st_close(s); s->restore_play = 1; return 1;
}

void nosubui_st_leave(NosubUiSt *s) {
  if (!s) return;
  if (s->open) nosubui_st_cancel(s);
  else nosubui_st_close(s);
}

int nosubui_st_visible(const NosubUiSt *s, int on_detail, int player_open) {
  return s && s->open && (on_detail || player_open);
}
