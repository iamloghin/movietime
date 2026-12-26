/* Permanent profile lock until logout: after the first pick the session stays on
   that profile. Later launches open it with no picker and no PIN. Log out clears it. */
#ifndef SB_PROLOCK_H
#define SB_PROLOCK_H

int  proflock_on(void);
const char *proflock_id(void);
void proflock_set(const char *id);     /* lock to this profile */
void proflock_clear(void);             /* logout */
int  proflock_allows(const char *id);  /* 1 when a switch to id is allowed */
int  proflock_hide_switchers(void);
/* apply at start: pick locked profile if it still exists; 0 when the picker must show */
int  proflock_apply_start(void);
#endif
