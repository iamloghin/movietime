/* MovieTime start / post-connect navigation: Home only, never the old Stremio
   welcome tour or Who's watching picker. */
#ifndef SB_MTFLOW_H
#define SB_MTFLOW_H

enum { MTFLOW_LOGIN = 0, MTFLOW_HOME = 1 };

int  mtflow_cold_start(int signed_in);     /* signed-in launch -> Home, else Profile ID */
int  mtflow_after_connect(int bootstrap_ok); /* Connect success -> Home */
int  mtflow_after_sign_out(void);          /* Sign Out -> Profile ID */
int  mtflow_after_disabled(void);          /* 403 / disabled profile -> Profile ID */
int  mtflow_show_welcome(void);            /* always 0: no first-start tour */
int  mtflow_show_whos(void);               /* always 0: no Who's watching */
int  mtflow_show_profile_picker(void);     /* always 0: no Switch Profile UI */
void mtflow_mark_ready(void);              /* persist guideSeen / skip picker */

#endif
