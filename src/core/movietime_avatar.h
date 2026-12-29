/* Profile photos: center-crop, 256×256 JPEG, and the 150 KB limit. */
#ifndef SB_MOVIETIME_AVATAR_H
#define SB_MOVIETIME_AVATAR_H
#include <stddef.h>

/* Encode an RGB image as a 256×256 JPEG at about quality 80, lowering quality until it is under 150 KB.
   Returns a malloc'd JPEG and its length, or NULL. */
unsigned char *mt_avatar_jpeg_rgb(const unsigned char *rgb, int w, int h, size_t *len);
/* Decode a photo, center-crop it, and encode the avatar JPEG. */
unsigned char *mt_avatar_jpeg_file(const unsigned char *data, size_t n, size_t *len);

#endif
