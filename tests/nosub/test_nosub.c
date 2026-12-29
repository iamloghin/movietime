/* Missing-subtitle popup: landscape card stays a centred modal, and a dismiss clears the overlay. */
#include "phone/nosub_modal.h"
#include <stdio.h>
#include <stdlib.h>

static int fails;
static void ok(int cond, const char *msg) {
  if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; }
  else fprintf(stderr, "ok %s\n", msg);
}

int main(void) {
  NosubModal m;
  /* phone landscape player layout: 1600x900, about 1.75 units per dp */
  nosub_modal_place(1600, 900, 0, 0, 0, 0, 1.75f, 1, 2, &m);
  ok(m.w <= 420.0f * 1.75f + 0.5f, "landscape card is at most 420 dp");
  ok(m.w <= 1600 * 0.60f + 0.5f, "landscape card is at most 60% of the screen");
  ok(m.w < 1600 - 80, "landscape card is not edge to edge");
  ok(m.x > 40 && m.x + m.w < 1600 - 40, "landscape card is inset from both sides");
  ok(m.x + m.w * 0.5f > 799 && m.x + m.w * 0.5f < 801, "landscape card is centred");
  ok(m.titleX > m.x + m.w * 0.5f - 0.5f && m.titleX < m.x + m.w * 0.5f + 0.5f, "title anchor is the card centre");
  ok(m.titleX - m.titleW * 0.5f >= m.x - 0.5f, "centred title stays inside the card");
  ok(m.titleX - m.titleW * 0.5f > 0, "centred title stays on screen");
  ok(m.btnX >= m.x && m.btnX + m.btnW <= m.x + m.w + 0.5f, "buttons fit the card");
  ok(m.yesY >= m.y && m.noY + m.btnH <= m.y + m.h + 0.5f, "buttons fit the card height");

  /* the old layout: full width minus PAD, title centred on the left inset, walks off the left edge */
  float oldX = 28, oldAnchor = oldX + 28, oldTitleW = 520;
  ok(oldAnchor - oldTitleW * 0.5f < 0, "old title anchor clips off the left edge");

  /* cutouts: card stays inside the safe area */
  nosub_modal_place(1950, 900, 72, 48, 0, 24, 2.4f, 1, 2, &m);
  ok(m.x >= 72 + 16, "card clears the left cutout");
  ok(m.x + m.w <= 1950 - 48 - 16, "card clears the right cutout");
  ok(m.y >= 16 && m.y + m.h <= 900 - 24, "card clears the bottom inset");
  ok(m.titleX - m.titleW * 0.5f >= m.x, "title stays inside the card beside a cutout");

  /* portrait still caps at 420 dp and stays centred */
  nosub_modal_place(720, 1600, 0, 0, 48, 32, 1.75f, 0, 2, &m);
  ok(m.w <= 420.0f * 1.75f + 0.5f, "portrait card is at most 420 dp");
  ok(m.x > 20 && m.x + m.w < 700, "portrait card is inset");
  ok(m.titleX - m.titleW * 0.5f > 0, "portrait title stays on screen");

  ok(nosub_click_goes_to_player(1, 0) == 1, "a tap during playback is the player's OK");
  ok(nosub_click_goes_to_player(1, 1) == 0, "a tap on the open dialog is not swallowed as player OK");
  ok(nosub_click_goes_to_player(0, 0) == 0, "a tap outside playback is a normal hit");

  int open = 1, overlay = 1, scrim = 1, resume = 0;
  nosub_dismiss_flags(&open, &overlay, &scrim, &resume, 1);
  ok(!open && !overlay && !scrim && resume, "continue clears the dialog, overlay and scrim, and resumes");
  open = overlay = scrim = 1; resume = 1;
  nosub_dismiss_flags(&open, &overlay, &scrim, &resume, 0);
  ok(!open && !overlay && !scrim && !resume, "cancel clears the dialog, overlay and scrim, and does not resume");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  fprintf(stderr, "nosub tests passed\n");
  return 0;
}
