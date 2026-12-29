/* Profile avatars drawn in the app: twelve presets, or a picture set from the phone. */
#ifndef SB_AVATAR_H
#define SB_AVATAR_H
#define AVATAR_N 12
int avatar_preset_count(void);
const char *avatar_preset_id(int i);
const char *avatar_preset_url(int i); /* optional picture for a later preset list; "" while presets are drawn */
void avatar_draw(float cx, float cy, float d); /* the signed-in profile's avatar, or its initial */
void avatar_draw_preset(const char *id, float cx, float cy, float d);
#endif
