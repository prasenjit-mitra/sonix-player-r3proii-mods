#ifndef INDIC_H
#define INDIC_H

// Hindi (Devanagari) in the order it is drawn rather than the order it is
// written. LVGL draws letters one after another and has no text shaping, so a
// vowel sign that stands BEFORE the consonant it follows in the text -- the
// short i, ि, as in कि -- would land after it. This moves each one in front of
// its consonant cluster (the consonant, its nukta, and any consonants joined
// to it with a virama), which is where every Devanagari reader expects it.
// Conjuncts still show their virama (क्ष as क्‌ष): drawing those as one shape
// needs the font's own substitutions, which LVGL cannot apply.
//
// Added for downloaded lyrics in Hindi (the user, 2026-12-09), with the Noto
// Sans Devanagari face (fonts.c).

// `text` reordered as a new string the caller frees, or NULL when there is
// nothing to move (no Devanagari short i in it) or no memory.
char *indic_visual(const char *text);

#endif
