/* sdb - MIT - Copyright 2026 */

#include <errno.h>
#include <limits.h>

typedef struct {
	const char *p;
	size_t n;
} JsonSpan;

typedef struct {
	char *p;
	size_t len, cap;
} JsonOutput;

static const char *query_space(const char *p, const char *end) {
	while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
		p++;
	}
	return p;
}

static bool query_append(JsonOutput *o, const char *p, size_t n) {
	if (n > SIZE_MAX - o->len - 1) {
		return false;
	}
	size_t need = o->len + n + 1;
	if (need > o->cap) {
		size_t cap = o->cap > SIZE_MAX / 2? need: o->cap * 2;
		if (cap < need) {
			cap = need;
		}
		char *next = sdb_gh_realloc (o->p, cap);
		if (!next) {
			return false;
		}
		o->p = next;
		o->cap = cap;
	}
	memcpy (o->p + o->len, p, n);
	o->len += n;
	o->p[o->len] = 0;
	return true;
}

static bool query_hex4(const char **p, const char *end, ut32 *cp) {
	if (end - *p < 4) {
		return false;
	}
	ut32 n = 0;
	int i;
	for (i = 0; i < 4; i++) {
		unsigned char ch = (unsigned char)*(*p)++;
		if (ch >= '0' && ch <= '9') {
			n = n * 16 + ch - '0';
		} else if (ch >= 'a' && ch <= 'f') {
			n = n * 16 + ch - 'a' + 10;
		} else if (ch >= 'A' && ch <= 'F') {
			n = n * 16 + ch - 'A' + 10;
		} else {
			return false;
		}
	}
	*cp = n;
	return true;
}

// Match decoded member names without changing their original JSON spans.
static bool query_key_equal(JsonSpan key, JsonSpan wanted) {
	if (key.n < 2 || key.p[0] != '"') {
		return false;
	}
	const char *p = key.p + 1, *end = key.p + key.n - 1;
	const char *w = wanted.p, *wend = w + wanted.n;
	if (!memchr (p, '\\', end - p)) {
		return (size_t)(end - p) == wanted.n && !memcmp (p, w, wanted.n);
	}
	while (p < end) {
		if (*p != '\\') {
			if (w == wend || *w++ != *p++) {
				return false;
			}
			continue;
		}
		p++;
		if (p == end) {
			return false;
		}
		ut32 cp = (unsigned char)*p++;
		switch (cp) {
		case 'b': cp = '\b'; break;
		case 'f': cp = '\f'; break;
		case 'n': cp = '\n'; break;
		case 'r': cp = '\r'; break;
		case 't': cp = '\t'; break;
		case '"': case '\\': case '/': break;
		case 'u':
			if (!query_hex4 (&p, end, &cp)) {
				return false;
			}
			if (cp >= 0xd800 && cp <= 0xdbff) {
				ut32 low;
				if (end - p < 2 || p[0] != '\\' || p[1] != 'u') {
					return false;
				}
				p += 2;
				if (!query_hex4 (&p, end, &low) || low < 0xdc00 || low > 0xdfff) {
					return false;
				}
				cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
			} else if (cp >= 0xdc00 && cp <= 0xdfff) {
				return false;
			}
			break;
		default: return false;
		}
		unsigned char bytes[4];
		size_t n = 1;
		if (cp < 0x80) {
			bytes[0] = cp;
		} else if (cp < 0x800) {
			n = 2;
			bytes[0] = 0xc0 | (cp >> 6);
		} else if (cp < 0x10000) {
			n = 3;
			bytes[0] = 0xe0 | (cp >> 12);
		} else {
			n = 4;
			bytes[0] = 0xf0 | (cp >> 18);
		}
		size_t i;
		for (i = 1; i < n; i++) {
			bytes[i] = 0x80 | ((cp >> (6 * (n - i - 1))) & 0x3f);
		}
		if ((size_t)(wend - w) < n || memcmp (w, bytes, n)) {
			return false;
		}
		w += n;
	}
	return w == wend;
}

// js0n locates spans, but intentionally does not validate bare literals.
static bool query_value(JsonSpan span) {
	const char *p = span.p, *end = p + span.n;
	if (*p == '[' || *p == '{' || *p == '"') {
		return true;
	}
	if ((span.n == 4 && (!memcmp (p, "true", 4) || !memcmp (p, "null", 4)))
		|| (span.n == 5 && !memcmp (p, "false", 5))) {
		return true;
	}
	if (*p == '-') {
		p++;
	}
	if (p == end || *p < '0' || *p > '9') {
		return false;
	}
	if (*p++ != '0') {
		while (p < end && *p >= '0' && *p <= '9') {
			p++;
		}
	}
	if (p < end && *p == '.') {
		const char *start = ++p;
		while (p < end && *p >= '0' && *p <= '9') {
			p++;
		}
		if (p == start) {
			return false;
		}
	}
	if (p < end && (*p == 'e' || *p == 'E')) {
		p++;
		if (p < end && (*p == '+' || *p == '-')) {
			p++;
		}
		const char *start = p;
		while (p < end && *p >= '0' && *p <= '9') {
			p++;
		}
		if (p == start) {
			return false;
		}
	}
	return p == end;
}

typedef bool (*JsonMember)(JsonSpan key, JsonSpan value, void *user);

typedef struct {
	const char *next, *end;
	JsonSpan key;
	JsonMember member;
	void *user;
	char close;
	bool first, failed;
} JsonWalk;

static bool query_token(const char *p, size_t n, void *user) {
	JsonWalk *walk = user;
	const char *next = query_space (walk->next, walk->end);
	if (walk->key.p || !walk->first) {
		char sep = walk->key.p? ':': ',';
		if (next == walk->end || *next++ != sep) {
			goto fail;
		}
		next = query_space (next, walk->end);
	}
	if (next != p || !n || n > (size_t)(walk->end - p)) {
		goto fail;
	}
	walk->next = p + n;
	if (walk->close == '}' && !walk->key.p) {
		if (*p != '"') {
			goto fail;
		}
		walk->key = (JsonSpan){p, n};
		return true;
	}
	next = query_space (walk->next, walk->end);
	if (next == walk->end || (*next != ',' && *next != walk->close)
		|| !query_value ((JsonSpan){p, n})) {
		goto fail;
	}
	if (*next == ',') {
		const char *after = query_space (next + 1, walk->end);
		if (after == walk->end || *after == walk->close) {
			goto fail;
		}
	}
	bool more = walk->member (walk->key, (JsonSpan){p, n}, walk->user);
	walk->key.p = NULL;
	walk->first = false;
	return more;
fail:
	walk->failed = true;
	return false;
}

// Reuse js0n's range walker; no range array proportional to the input size.
static bool query_members(JsonSpan span, JsonMember member, void *user) {
	if (span.n < 2 || span.n > UINT_MAX - 2 || (*span.p != '[' && *span.p != '{')) {
		return false;
	}
	JsonWalk walk = { .next = span.p + 1, .end = span.p + span.n, .member = member,
		.user = user, .close = *span.p == '['? ']': '}', .first = true };
	int result = js0n_walk ((const ut8 *)span.p, span.n, NULL, query_token, &walk);
	if (walk.failed) {
		return false;
	}
	if (result == -1) {
		return true;
	}
	const char *end = query_space (walk.next, walk.end);
	return !result && !walk.key.p && end < walk.end && *end++ == walk.close
		&& query_space (end, walk.end) == walk.end;
}

typedef struct {
	JsonSpan name, found;
	ut64 index, current;
	bool array;
	SdbJsonQueryStatus *status;
	SdbJsonQueryCancel cancel;
	void *user;
} JsonFind;

static bool query_find_member(JsonSpan key, JsonSpan value, void *user) {
	JsonFind *f = user;
	if (f->cancel && f->cancel (f->user)) {
		*f->status = SDB_JSON_QUERY_CANCELLED;
		return false;
	}
	if (f->array? f->current++ == f->index: query_key_equal (key, f->name)) {
		f->found = value;
		return false;
	}
	return true;
}

static bool query_index(JsonSpan span, ut64 *out) {
	ut64 n = 0;
	size_t i;
	if (!span.n) {
		return false;
	}
	for (i = 0; i < span.n; i++) {
		unsigned char ch = span.p[i];
		if (ch < '0' || ch > '9' || n > (UT64_MAX - (ch - '0')) / 10) {
			return false;
		}
		n = n * 10 + ch - '0';
	}
	*out = n;
	return true;
}

// Brackets inside quoted object keys are literal, not path separators.
static const char *query_bracket_end(const char *start, const char *end) {
	if (start < end && *start == '"') {
		const char *p = start + 1;
		while (p < end) {
			if (*p == '\\') {
				if (++p == end) {
					return NULL;
				}
			} else if (*p == '"') {
				return p + 1 < end && p[1] == ']'? p + 1: NULL;
			}
			p++;
		}
		return NULL;
	}
	return memchr (start, ']', end - start);
}

// Resolve each path component inside its bounded, typed parent.
static JsonSpan query_path(JsonSpan span, const char *p, const char *end, SdbJsonQueryStatus *status, SdbJsonQueryCancel cancel, void *user) {
	while (p < end) {
		JsonFind find = { .array = *span.p == '[', .status = status, .cancel = cancel, .user = user };
		bool indexed = *p == '[';
		if (indexed) {
			const char *start = ++p;
			p = query_bracket_end (start, end);
			if (!p) {
				return (JsonSpan){0};
			}
			find.name = (JsonSpan){start, p++ - start};
			if (find.name.n >= 2 && find.name.p[0] == '"' && find.name.p[find.name.n - 1] == '"') {
				find.name.p++;
				find.name.n -= 2;
			}
		} else {
			const char *start = p;
			while (p < end && *p != '.' && *p != '[') {
				p++;
			}
			find.name = (JsonSpan){start, p - start};
		}
		if ((!find.name.n && !indexed) || (*span.p != '[' && *span.p != '{')
			|| (find.array && (!indexed || !query_index (find.name, &find.index)))
			|| !query_members (span, query_find_member, &find) || !find.found.p) {
			return (JsonSpan){0};
		}
		span = find.found;
		if (p < end && *p == '.') {
			if (++p == end || *p == '[' || *p == '.') {
				return (JsonSpan){0};
			}
		} else if (p < end && *p != '[') {
			return (JsonSpan){0};
		}
		continue;
	}
	return span;
}

typedef struct {
	JsonOutput out;
	JsonSpan *fields;
	size_t count;
	ut64 from, to, row;
	bool comma, field_comma;
	SdbJsonQueryStatus *status;
	SdbJsonQueryCancel cancel;
	void *user;
} JsonSlice;

static bool query_project(JsonSpan key, JsonSpan value, void *user) {
	JsonSlice *s = user;
	size_t i;
	for (i = 0; i < s->count; i++) {
		if (query_key_equal (key, s->fields[i])) {
			if ((s->field_comma && !query_append (&s->out, ",", 1))
				|| !query_append (&s->out, key.p, value.p + value.n - key.p)) {
				*s->status = SDB_JSON_QUERY_NOMEM;
				return false;
			}
			s->field_comma = true;
			break;
		}
	}
	return true;
}

static bool query_row(JsonSpan key, JsonSpan value, void *user) {
	JsonSlice *s = user;
	(void)key;
	if (s->cancel && s->cancel (s->user)) {
		*s->status = SDB_JSON_QUERY_CANCELLED;
		return false;
	}
	if (s->row++ < s->from) {
		return true;
	}
	if (s->comma && !query_append (&s->out, ",", 1)) {
		goto nomem;
	}
	s->comma = true;
	if (s->count) {
		if (*value.p != '{') {
			*s->status = SDB_JSON_QUERY_EXPECT_OBJECTS;
			return false;
		}
		s->field_comma = false;
		if (!query_append (&s->out, "{", 1)) {
			goto nomem;
		}
		if (!query_members (value, query_project, s)) {
			*s->status = SDB_JSON_QUERY_EXPECT_OBJECTS;
			return false;
		}
		if (*s->status != SDB_JSON_QUERY_OK) {
			return false;
		}
		if (!query_append (&s->out, "}", 1)) {
			goto nomem;
		}
	} else if (!query_append (&s->out, value.p, value.n)) {
		goto nomem;
	}
	return s->row < s->to;
nomem:
	*s->status = SDB_JSON_QUERY_NOMEM;
	return false;
}

static bool query_fields(JsonSlice *s, const char *p) {
	size_t count = 1;
	const char *end = p + strlen (p), *q;
	for (q = p; q < end; q++) {
		count += *q == ',';
	}
	if (count > SIZE_MAX / sizeof (JsonSpan)) {
		return false;
	}
	s->fields = sdb_gh_malloc (count * sizeof (JsonSpan));
	if (!s->fields) {
		*s->status = SDB_JSON_QUERY_NOMEM;
		return false;
	}
	do {
		q = strchr (p, ',');
		if (!q) {
			q = end;
		}
		const char *start = query_space (p, q), *stop = q;
		while (stop > start && query_space (stop - 1, stop) == stop) {
			stop--;
		}
		if (start == stop) {
			return false;
		}
		s->fields[s->count++] = (JsonSpan){start, stop - start};
		p = q + 1;
	} while (q < end);
	return true;
}

// The first slice on an array starts projection; subsequent brackets belong
// to literal field names. For an object, an existing bracket key wins over
// slice syntax, preserving legacy keys such as "0:1" and "12:label".
static const char *query_slice_start(const char *json, const char *query, JsonSpan *parent, SdbJsonQueryStatus *status, SdbJsonQueryCancel cancel, void *user) {
	const char *end = query + strlen (query);
	JsonSpan root = {0};
	const char *p = strchr (query, '[');
	while (p) {
		const char *close = query_bracket_end (p + 1, end);
		char *bound;
		(void)strtoull (p + 1, &bound, 10);
		if (*bound == ':') {
			if (!root.p) {
				const char *last = json + strlen (json);
				const char *start = query_space (json, last);
				root = (JsonSpan){start, last - start};
			}
			JsonSpan span = p == query || !root.n? root: query_path (root, query, p, status, cancel, user);
			if (*status == SDB_JSON_QUERY_CANCELLED) {
				return NULL;
			}
			if (span.n && *span.p == '{' && close) {
				JsonFind find = { .name = {p + 1, close - p - 1}, .status = status, .cancel = cancel, .user = user };
				if (query_members (span, query_find_member, &find) && find.found.p) {
					p = strchr (close + 1, '[');
					continue;
				}
				if (*status == SDB_JSON_QUERY_CANCELLED) {
					return NULL;
				}
			}
			*parent = span;
			return p;
		}
		p = close? strchr (close + 1, '['): NULL;
	}
	return NULL;
}

SDB_API char *sdb_json_query_str(const char *json, const char *query, SdbJsonQueryStatus *status, SdbJsonQueryCancel cancel, void *user) {
	SdbJsonQueryStatus local = SDB_JSON_QUERY_OK;
	if (!status) {
		status = &local;
	}
	*status = SDB_JSON_QUERY_PATH;
	if (!json || !query) {
		return NULL;
	}
	JsonSpan span = {0};
	const char *slice = query_slice_start (json, query, &span, status, cancel, user);
	if (*status == SDB_JSON_QUERY_CANCELLED) {
		return NULL;
	}
	if (!slice) {
		char *res = sdb_json_get_str (json, query);
		if (res) {
			*status = SDB_JSON_QUERY_OK;
		}
		return res;
	}
	char *end;
	errno = 0;
	ut64 from = strtoull (slice + 1, &end, 10);
	*status = SDB_JSON_QUERY_INVALID_SLICE;
	if (errno == ERANGE || (slice[1] != ':' && (slice[1] < '0' || slice[1] > '9'))) {
		return NULL;
	}
	end++;
	errno = 0;
	ut64 to = *end >= '0' && *end <= '9'? strtoull (end, &end, 10): UT64_MAX;
	if (*end != ']' || errno == ERANGE || (end[1] && end[1] != '.')) {
		return NULL;
	}
	JsonSlice s = { .from = from, .to = to, .status = status, .cancel = cancel, .user = user };
	if (end[1] && !query_fields (&s, end + 2)) {
		goto fail;
	}
	*status = SDB_JSON_QUERY_OK;
	if (!span.n || *span.p != '[') {
		*status = s.count? SDB_JSON_QUERY_EXPECT_OBJECTS: SDB_JSON_QUERY_EXPECT_ARRAY;
		goto fail;
	}
	if (!query_append (&s.out, "[", 1)) {
		*status = SDB_JSON_QUERY_NOMEM;
		goto fail;
	}
	if (from < to && !query_members (span, query_row, &s)) {
		*status = s.count? SDB_JSON_QUERY_EXPECT_OBJECTS: SDB_JSON_QUERY_EXPECT_ARRAY;
		goto fail;
	}
	if (*status != SDB_JSON_QUERY_OK) {
		goto fail;
	}
	if (!query_append (&s.out, "]", 1)) {
		*status = SDB_JSON_QUERY_NOMEM;
		goto fail;
	}
	sdb_gh_free (s.fields);
	return s.out.p;
fail:
	sdb_gh_free (s.fields);
	sdb_gh_free (s.out.p);
	return NULL;
}
