/* Permanent profile lock until logout: after a fresh login the user picks a profile (PIN once if
   set), then the session stays on that profile. Later launches open it with no picker and no PIN.
   Log out clears the lock. */
#ifndef SB_PROFLOCK_H
#define SB_PROFLOCK_H

void proflock_on_login(void);          /* fresh login: clear any old lock, ask for a pick */
void proflock_on_logout(void);         /* clear the lock */
void proflock_lock(const char *id);    /* after the first pick */
int  proflock_on(void);                /* a lock is stored and the profile still exists */
int  proflock_need_pick(void);         /* this login still needs the picker */
const char *proflock_id(void);         /* locked profile id, or "" */
int  proflock_allows(const char *id);  /* 1 if switching to id is allowed */
void proflock_tick(void);              /* deleted locked profile: clear and ask again */
int  proflock_hide_switchers(void);    /* hide Who's watching / bar / Settings profiles */
#endif
