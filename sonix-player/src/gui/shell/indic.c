// Devanagari in drawing order -- see indic.h.
#include "src/gui/shell/indic.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SIGN_I 0x093F // ि, the vowel sign drawn before its consonant
#define NUKTA 0x093C
#define VIRAMA 0x094D

static int is_consonant(uint32_t c) { return (c >= 0x0915 && c <= 0x0939) || (c >= 0x0958 && c <= 0x095F) || c == 0x0978 || (c >= 0x0979 && c <= 0x097F); }

// One UTF-8 sequence at *p; advances *p. Bytes that are not valid UTF-8 come
// back as themselves, so nothing is lost on the way back.
static uint32_t next_cp(const unsigned char **p) {
	const unsigned char *s = *p;
	uint32_t c = s[0];
	int n = 0;
	if (c >= 0xF0 && c < 0xF8) {
		n = 3;
		c &= 0x07;
	} else if (c >= 0xE0) {
		n = 2;
		c &= 0x0F;
	} else if (c >= 0xC0) {
		n = 1;
		c &= 0x1F;
	}
	for (int i = 1; i <= n; i++) {
		if ((s[i] & 0xC0) != 0x80) {
			*p = s + 1;
			return 0x80000000u | s[0]; // a stray byte, kept as it was
		}
		c = (c << 6) | (s[i] & 0x3F);
	}
	*p = s + n + 1;
	return c;
}

static char *put_cp(char *o, uint32_t c) {
	if (c & 0x80000000u) {
		*o++ = (char)(c & 0xFF);
	} else if (c < 0x80) {
		*o++ = (char)c;
	} else if (c < 0x800) {
		*o++ = (char)(0xC0 | (c >> 6));
		*o++ = (char)(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		*o++ = (char)(0xE0 | (c >> 12));
		*o++ = (char)(0x80 | ((c >> 6) & 0x3F));
		*o++ = (char)(0x80 | (c & 0x3F));
	} else {
		*o++ = (char)(0xF0 | (c >> 18));
		*o++ = (char)(0x80 | ((c >> 12) & 0x3F));
		*o++ = (char)(0x80 | ((c >> 6) & 0x3F));
		*o++ = (char)(0x80 | (c & 0x3F));
	}
	return o;
}

char *indic_visual(const char *text) {
	// The short i is E0 A4 BF in UTF-8: nothing to do without it.
	if (!text || !strstr(text, "\xE0\xA4\xBF")) {
		return NULL;
	}
	size_t len = strlen(text);
	uint32_t *cp = malloc((len + 1) * sizeof(*cp));
	if (!cp) {
		return NULL;
	}
	size_t n = 0;
	const unsigned char *p = (const unsigned char *)text;
	while (*p) {
		cp[n++] = next_cp(&p);
	}

	for (size_t i = 1; i < n; i++) {
		if (cp[i] != SIGN_I) {
			continue;
		}
		// The cluster it belongs to: back over a nukta to the consonant...
		size_t j = i - 1;
		if (cp[j] == NUKTA && j > 0) {
			j--;
		}
		if (!is_consonant(cp[j])) {
			continue; // not after a consonant: leave it where it is
		}
		// ...and back over every consonant joined to that one by a virama.
		while (j >= 2 && cp[j - 1] == VIRAMA) {
			size_t k = j - 2;
			if (cp[k] == NUKTA && k > 0) {
				k--;
			}
			if (!is_consonant(cp[k])) {
				break;
			}
			j = k;
		}
		memmove(cp + j + 1, cp + j, (i - j) * sizeof(*cp));
		cp[j] = SIGN_I;
	}

	char *out = malloc(len + 1); // the same letters, so the same length
	if (out) {
		char *o = out;
		for (size_t i = 0; i < n; i++) {
			o = put_cp(o, cp[i]);
		}
		*o = '\0';
	}
	free(cp);
	return out;
}
