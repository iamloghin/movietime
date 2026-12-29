/* MovieTime profile avatar: a drawn preset, a phone picture, or the name's first letter. */
#ifndef SB_MTAVATAR_H
#define SB_MTAVATAR_H

void mtavatar_draw(float cx, float cy, float d);
void mtavatar_draw_preset(const char *id, float cx, float cy, float d, float alpha);

#endif
