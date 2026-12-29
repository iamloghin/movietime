/* How the sources tray lays out the All tab.
   The TV pins the stream playing and the best fit above the addon groups, and leaves those
   two out of the groups so they are not listed twice.
   The phone draws only addon headers and stream cards. A stream left out of its group never
   appears, so an addon that returned the one stream now playing (torbox-fallback, often)
   showed 0. On the phone those streams stay under their addon. */
#ifndef SB_SRCROWS_H
#define SB_SRCROWS_H

/* 1: the All tab pins the playing stream and the best fit above the groups */
static inline int src_all_pins(int phone) { return phone ? 0 : 1; }

/* 1: this stream is left out of its addon group on the All tab */
static inline int src_group_skips(int phone, int allTab, int isPlaying, int isBest) {
  return src_all_pins(phone) && allTab && (isPlaying || isBest);
}

/* 1: an addon that answered with no streams still gets a header (the phone chip can show 0) */
static inline int src_all_shows_empty(int phone) { return phone ? 1 : 0; }

#endif
