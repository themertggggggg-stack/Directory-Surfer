/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* imgdec.h - small picture decoders for the preview (portable C): PNG, JPEG (baseline and progressive), GIF (first frame), BMP */
#ifndef IMGDEC_H
#define IMGDEC_H
/* Returns a malloc'd RGB picture (3 bytes per pixel, transparency shown as a light checkerboard) and its size, or NULL if the file is not a
   picture this decoder can read.  Pictures bigger than 40 million pixels are refused. */
unsigned char *Img_Load(const char *path, int *w, int *h);
#endif
