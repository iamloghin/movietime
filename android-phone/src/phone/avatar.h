/* Profile avatar: a bundled preset drawn in the app, or the saved photo. */
#ifndef SB_PHONE_AVATAR_H
#define SB_PHONE_AVATAR_H

void ph_avatar_draw(float x, float y, float s);
void ph_avatar_preset_draw(const char *id, float x, float y, float s);

#endif
