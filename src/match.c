/* sdb - MIT - Copyright 2015-2016 - pancake */

#include "sdb/sdb.h"
#include <ctype.h>

static inline int haveSuffix(const char *glob, int glob_len, const char *sfx) {
	const int sfx_len = strlen (sfx);
	return (glob_len > sfx_len && !strncmp (glob + glob_len - sfx_len, sfx, sfx_len));
}

static inline int havePrefix(const char *glob, int glob_len, const char *pfx) {
	const int pfx_len = strlen (pfx);
	return (pfx_len<glob_len && !strncmp (glob, pfx, pfx_len));
}

enum MatchFlag {
	SDB_LIKE_NONE = 0,
	SDB_LIKE_ICASE = 1, // ?i
	SDB_LIKE_START = 2, // ^
	SDB_LIKE_END = 4,   // $
	SDB_LIKE_BASE64 = 8, // %
	SDB_LIKE_GLOB = 16  // *
};

static inline int chareq(char a, char b, int icase) {
	if (icase) {
		return tolower ((const ut8)a) == tolower ((const ut8)b);
	}
	return a == b;
}

// iterative two-pointer glob match with backtracking, where '*' matches
// any run of characters and the whole string must match the pattern;
// both are bounded by their lengths instead of nul-terminated (the flag
// suffixes may follow blen and base64-decoded data may embed nuls)
static bool globmatch(const char *a, int alen, const char *b, int blen, int icase) {
	const char *ae = a + alen;
	const char *be = b + blen;
	const char *star = NULL;
	const char *sa = NULL;
	while (a < ae) {
		if (b < be && *b == '*') {
			star = b++;
			sa = a;
		} else if (b < be && chareq (*b, *a, icase)) {
			b++;
			a++;
		} else if (star) {
			b = star + 1;
			a = ++sa;
		} else {
			return false;
		}
	}
	while (b < be && *b == '*') {
		b++;
	}
	return b == be;
}

static inline bool match_eq(const char *a, const char *b, int n, int icase) {
	int i;
	for (i = 0; i < n; i++) {
		if (!chareq (a[i], b[i], icase)) {
			return false;
		}
	}
	return true;
}

// Knuth-Morris-Pratt: linear time even for repeated prefixes, bounded by
// lengths so it works with embedded nuls
static bool match_contains(const char *a, int alen, const char *b, int blen, int icase) {
	int stack_fail[128];
	int *fail = stack_fail;
	int i, j;
	if (blen < 1) {
		return true;
	}
	if (blen > 128) {
		fail = (int *)sdb_gh_malloc (blen * sizeof (int));
		if (!fail) {
			return false;
		}
	}
	// fail[i] is the length of the longest border of b[0..i]
	fail[0] = 0;
	for (i = 1, j = 0; i < blen; i++) {
		while (j > 0 && !chareq (b[i], b[j], icase)) {
			j = fail[j - 1];
		}
		if (chareq (b[i], b[j], icase)) {
			j++;
		}
		fail[i] = j;
	}
	for (i = 0, j = 0; i < alen && j < blen; i++) {
		while (j > 0 && !chareq (a[i], b[j], icase)) {
			j = fail[j - 1];
		}
		if (chareq (a[i], b[j], icase)) {
			j++;
		}
	}
	if (fail != stack_fail) {
		sdb_gh_free (fail);
	}
	return j == blen;
}

static inline bool compareString(const char *a, const char *b, int blen, int flags) {
	const int start = flags & SDB_LIKE_START;
	const int end = flags & SDB_LIKE_END;
	const int icase = flags & SDB_LIKE_ICASE;
	char *aa = NULL;
	int alen;
	bool ret = false;
	if (!a || !b || blen < 0) {
		return 0;
	}
	if (flags & SDB_LIKE_BASE64) {
		aa = (char*)sdb_decode (a, &alen);
		if (!aa) {
			return 0;
		}
		a = (const char *)aa;
	} else {
		alen = strlen (a);
	}
	if (flags & SDB_LIKE_GLOB) {
		// globs are anchored on both ends, so ^ and $ are redundant no-ops
		ret = globmatch (a, alen, b, blen, icase);
	} else if (blen <= alen) {
		if (start && end) {
			ret = (alen == blen && match_eq (a, b, blen, icase));
		} else if (start) {
			ret = match_eq (a, b, blen, icase);
		} else if (end) {
			ret = match_eq (a + (alen - blen), b, blen, icase);
		} else {
			ret = match_contains (a, alen, b, blen, icase);
		}
	}
	sdb_gh_free (aa);
	return ret;
}

SDB_API bool sdb_match (const char *str, const char *glob) {
	int glob_len, flags = SDB_LIKE_NONE;
	if (!str || !glob) {
		return false;
	}
	glob_len = strlen (glob);
	if (haveSuffix (glob, glob_len, "?i")) {
		glob_len -= 2;
		flags |= SDB_LIKE_ICASE;
	}
	if (havePrefix (glob, glob_len, "%")) {
		glob++;
		glob_len--;
		flags |= SDB_LIKE_BASE64;
	}
	if (havePrefix (glob, glob_len, "^")) {
		glob++;
		glob_len--;
		flags |= SDB_LIKE_START;
	}
	if (haveSuffix (glob, glob_len, "$")) {
		glob_len--;
		flags |= SDB_LIKE_END;
	}
	if (memchr (glob, '*', glob_len)) {
		flags |= SDB_LIKE_GLOB;
		// a '$' anchor hidden by the stripped '?i' suffix is not seen by
		// haveSuffix, drop it here so it stays a no-op in glob patterns
		if (!(flags & SDB_LIKE_END) && glob_len > 0 && glob[glob_len - 1] == '$') {
			glob_len--;
		}
	}
	return compareString (str, glob, glob_len, flags);
}
