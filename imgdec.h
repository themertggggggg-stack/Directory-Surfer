/*
 * Directory Surfer - Copyright (c) 2026 Nazmi Mert Ertas (Matt Ertas)
 * Licensed under the AROS Public License 1.1 (see LICENSE).
 */
/* imgdec.h - small picture decoders for the preview (portable C): PNG, JPEG (baseline and progressive), GIF (first frame), BMP */
#ifndef IMGDEC_H
#define IMGDEC_H
/* Returns a malloc'd RGB picture (3 bytes per pixel, transparency shown as a light checkerboard) and its size, or NULL if the file is not a
   picture this decoder can read.  Pictures bigger than 40 million pixels are refused. */
unsigned char *Img_Load(const char *path, int *w, int *h);
#endif
