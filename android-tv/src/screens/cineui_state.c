#include "screens/cineui_state.h"
#include <string.h>

void cineui_st_reset(CineUiSt *s) { if (s) memset(s, 0, sizeof *s); }

void cineui_st_open(CineUiSt *s) {
  if (!s) return;
  s->open = 1; s->mode = 0; s->idx = 0;
}

void cineui_st_close(CineUiSt *s) {
  if (!s) return;
  s->open = 0; s->mode = 0; s->idx = 0;
}

void cineui_st_back(CineUiSt *s) {
  if (!s || !s->open) return;
  if (s->mode == 1) { s->mode = 0; s->idx = 0; return; }
  cineui_st_close(s);
}

void cineui_st_select(CineUiSt *s) { cineui_st_close(s); }

void cineui_st_leave(CineUiSt *s) { cineui_st_close(s); }

int cineui_st_visible(const CineUiSt *s, int on_detail, int player_open) {
  return s && s->open && on_detail && !player_open;
}
