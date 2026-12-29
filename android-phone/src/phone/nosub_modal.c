#include "phone/nosub_modal.h"

static float nmin(float a, float b) { return a < b ? a : b; }
static float nmax(float a, float b) { return a > b ? a : b; }

void nosub_modal_place(float sw, float sh, float insL, float insR, float insT, float insB,
                       float unitsPerDp, int landscape, int titleLines, NosubModal *o) {
  if (unitsPerDp < 0.5f) unitsPerDp = 0.5f;
  if (titleLines < 1) titleLines = 1;
  if (titleLines > 2) titleLines = 2;
  float margin = nmax(20.0f, 16.0f * unitsPerDp);
  float left = insL + margin, right = sw - insR - margin;
  float top = insT + margin, bot = sh - insB - margin;
  if (right < left + 80) { left = margin; right = sw - margin; }
  if (bot < top + 80) { top = margin; bot = sh - margin; }
  float availW = right - left, availH = bot - top;
  float maxW = 420.0f * unitsPerDp;
  if (landscape) maxW = nmin(maxW, sw * 0.60f);
  maxW = nmin(maxW, availW);
  float pad = nmin(28.0f, maxW * 0.08f);
  float btnH = 72, gap = 14;
  float titleH = titleLines * 36.0f;
  float subH = 30;
  float h = 26 + titleH + 8 + subH + 22 + btnH + gap + btnH + 24;
  if (h > availH) h = availH;
  float w = maxW;
  o->w = w; o->h = h;
  o->x = left + (availW - w) * 0.5f;
  o->y = top + (availH - h) * 0.5f;
  o->titleW = w - 2 * pad;
  o->titleX = o->x + w * 0.5f;
  o->titleY = o->y + 26;
  o->subY = o->titleY + titleH + 8;
  o->btnW = w - 2 * pad;
  o->btnX = o->x + pad;
  o->btnH = btnH;
  o->noY = o->y + h - 24 - btnH;
  o->yesY = o->noY - gap - btnH;
}

int nosub_click_goes_to_player(int playerOpen, int dialogOpen) {
  return playerOpen && !dialogOpen;
}

void nosub_dismiss_flags(int *open, int *overlayHeld, int *scrim, int *resume, int choiceContinue) {
  if (open) *open = 0;
  if (overlayHeld) *overlayHeld = 0;
  if (scrim) *scrim = 0;
  if (resume) *resume = choiceContinue ? 1 : 0;
}
