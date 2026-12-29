/* Permanent profile lock until logout: one profile chosen at sign-in, then no
   picker and no PIN on later launches. */
#ifndef SB_PROLOCK_H
#define SB_PROLOCK_H
int  proflock_on(void);                 /* a lock is stored and still valid */
const char *proflock_id(void);          /* locked profile id, or "" */
int  proflock_need_pick(void);          /* signed in, no valid lock: show the picker */
void proflock_set(const char *id);      /* lock to this profile */
void proflock_clear(void);              /* logout */
int  proflock_allows(const char *id);   /* 1 when unlocked, or id is the locked one */
void proflock_apply(void);              /* switch to the locked profile if needed */
void proflock_after_login(void);        /* fresh login: drop any old lock, ask again */
#endif
