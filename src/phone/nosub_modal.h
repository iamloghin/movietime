/* Missing-subtitle popup: where the card sits, and the flags a dismiss must clear. */
#ifndef SB_NOSUB_MODAL_H
#define SB_NOSUB_MODAL_H

typedef struct {
  float x, y, w, h;
  float titleX, titleY, titleW; /* titleX is the centre: wrapped centred text anchors on x */
  float subY;
  float btnX, btnW, btnH, yesY, noY;
} NosubModal;

/* unitsPerDp: layout units in one dp. landscape: cap the card at 60% of the screen as well as 420 dp.
   titleLines: 1 or 2. The card stays inside the safe area (insets plus a margin). */
void nosub_modal_place(float sw, float sh, float insL, float insR, float insT, float insB,
                       float unitsPerDp, int landscape, int titleLines, NosubModal *o);

/* A tap during playback is the player's OK, unless this dialog is open and must receive the hit. */
int nosub_click_goes_to_player(int playerOpen, int dialogOpen);

/* Clears the dialog, the overlay hold, and the scrim. resume is 1 only for "Da, continuă". */
void nosub_dismiss_flags(int *open, int *overlayHeld, int *scrim, int *resume, int choiceContinue);

#endif
