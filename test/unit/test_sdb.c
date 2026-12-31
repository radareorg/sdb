#include "minunit.h"
#include <sdb/sdb.h>
#include <fcntl.h>
#include <stdio.h>

static bool foreach_delete_cb(void *user, const char *key, const char *val) {
	if (strcmp (key, "bar")) {
		sdb_unset (user, key, 0);
	}
	return 1;
}

bool test_sdb_foreach_delete(void) {
	Sdb *db = sdb_new (NULL, NULL, false);
	sdb_set (db, "foo", "bar", 0);
	sdb_set (db, "bar", "cow", 0);
	sdb_set (db, "low", "bar", 0);
	sdb_foreach (db, foreach_delete_cb, db);

	mu_assert ("Item not deleted", ! (int) (size_t)sdb_const_get (db, "foo", NULL));
	mu_assert ("Item not deleted", (int) (size_t)sdb_const_get (db, "bar", NULL));

	sdb_free (db);
	mu_end;
}

bool test_sdb_list_delete(void) {
	Sdb *db = sdb_new (NULL, NULL, false);
	sdb_set (db, "foo", "bar", 0);
	sdb_set (db, "bar", "cow", 0);
	sdb_set (db, "low", "bar", 0);
	SdbList *list = sdb_foreach_list (db, true);
	SdbListIter *iter;
	SdbKv *kv;
	ls_foreach (list, iter, kv) {
		//printf ("--> %s\n", kv->key);
		sdb_unset (db, kv->base.key, 0);
	}
	SdbList *list2 = sdb_foreach_list (db, true);
	mu_assert ("List is empty", !ls_length (list2));
	ls_free (list);
	ls_free (list2);
	sdb_free (db);
	mu_end;
}

static inline int fakerand() {
	static int i = 1;
	return i++;
}

static bool test_sdb_list_big(void) {
	char buffer[256];
	Sdb *db = sdb_new0 ();
	int i;
	for (i = 0; i < 500000; i++) {
		(void)snprintf (buffer, sizeof (buffer), "0x%x", fakerand ());
		sdb_num_set (db, buffer, i + 1, 0);
	}
	ut64 now = sdb_now ();
	SdbList *list = sdb_foreach_list (db, true);
	ut64 then = sdb_now ();
	printf ("(TIME DIFF = %d) ", (int) (then - now));
	// TODO: verify if its sorted
	ls_free (list);
	sdb_free (db);
	mu_end;
}

bool test_sdb_delete_none(void) {
	Sdb *db = sdb_new (NULL, NULL, false);
	sdb_set (db, "foo", "bar", 0);
	sdb_set (db, "bar", "cow", 0);
	sdb_set (db, "low", "bar", 0);
	sdb_unset (db, "fundas", 0);
	sdb_unset (db, "barnas", 0);
	sdb_unset (db, "bar", 0);
	sdb_unset (db, "pinuts", 0);
	SdbList *list = sdb_foreach_list (db, false);
	mu_assert_eq (ls_length (list), 2, "Unmatched rows");
	ls_free (list);
	sdb_free (db);
	mu_end;
}

bool test_sdb_delete_alot(void) {
	Sdb *db = sdb_new (NULL, NULL, false);
	char buffer[32];
	const int count = 2048;
	int i;

	for (i = 0; i < count; i++) {
		(void)snprintf (buffer, sizeof (buffer), "key.%d", i);
		sdb_set (db, buffer, "bar", 0);
	}
	for (i = 0; i < count; i++) {
		(void)snprintf (buffer, sizeof (buffer), "key.%d", i);
		sdb_unset (db, buffer, 0);
	}
	SdbList *list = sdb_foreach_list (db, false);
	mu_assert_eq (ls_length (list), 0, "Unmatched rows");
	ls_free (list);
	sdb_free (db);

	mu_end;
}

bool test_sdb_unset_return(void) {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "foo", "bar", 0);
	int ret = sdb_unset (db, "foo", 0);
	mu_assert ("Unset failed", ret != 0);
	mu_assert ("Item not deleted", !sdb_exists (db, "foo"));
	sdb_free (db);
	mu_end;
}

bool test_sdb_rename_prefix(void) {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "zign|old|foo", "aaa", 0);
	sdb_set (db, "zign|old|bar", "bbb", 0);
	sdb_set (db, "zign|keep|foo", "ccc", 0);

	int ret = sdb_rename_prefix (db, "zign|old|", "zign|new|");
	mu_assert_eq (ret, 2, "Renamed keys");
	mu_assert ("Old foo still exists", !sdb_exists (db, "zign|old|foo"));
	mu_assert ("Old bar still exists", !sdb_exists (db, "zign|old|bar"));
	mu_assert ("New foo missing", !strcmp (sdb_const_get (db, "zign|new|foo", NULL), "aaa"));
	mu_assert ("New bar missing", !strcmp (sdb_const_get (db, "zign|new|bar", NULL), "bbb"));
	mu_assert ("Unmatched key changed", !strcmp (sdb_const_get (db, "zign|keep|foo", NULL), "ccc"));

	sdb_free (db);
	mu_end;
}

bool test_sdb_milset(void) {
	int i = 0;
	const int MAX = 19999999;
	Sdb *s = sdb_new0 ();
	sdb_set (s, "foo", "bar", 0);
	for (i = 0; i < MAX; i++) {
		if (!sdb_set (s, "foo", "bar", 0)) {
			mu_assert ("milset: sdb_set failed", 0);
			break;
		}
	}
	sdb_free (s);
	mu_end;
}

static bool test_sdb_milset_random(void) {
	int i = 0;
	const int MAX = 19999999;
	bool solved = true;
	char buffer[256];
	Sdb *s = sdb_new0 ();
	sdb_set (s, "foo", "bar", 0);
	for (i = 0; i < MAX; i++) {
		(void)snprintf (buffer, sizeof (buffer), "bar%d", i);
		if (!sdb_set (s, "foo", buffer, 0)) {
			solved = false;
			break;
		}
	}
	mu_assert ("milset: sdb_set", solved);
	sdb_free (s);
	mu_end;
}

bool test_sdb_namespace(void) {
	bool solved = false;
	const char *dbname = ".bar";
	Sdb *s = sdb_new0 ();
	if (!s) {
		return false;
	}
	unlink (dbname);
	Sdb *n = sdb_ns (s, dbname, 1);
	if (n) {
		sdb_set (n, "user.pancake", "pancake foo", 0);
		sdb_set (n, "user.password", "jklsdf8r3o", 0);
		/* FIXED BUG1 ns_sync doesnt creates the database file */
		sdb_ns_sync (s);
		// sdb_sync (n);
		/* FIXED BUG2 crash in free */
		sdb_free (s);

		int fd = open (dbname, O_RDONLY);
		if (fd != -1) {
			close (fd);
			solved = true;
		}
		unlink (dbname);
	}
	mu_assert ("namespace sync", solved);
	mu_end;
}

static bool foreach_filter_cb(void *user, const char *key, const char *val) {
	return key[0] == 'b';
}

bool test_sdb_ref(void) {
	Sdb *s = sdb_new0 ();
	mu_assert_notnull (sdb_ref (s), "sdb_ref returns sdb");
	mu_assert_eq (s->refs, 2, "sdb_ref increments refs");
	mu_assert_false (sdb_unref (s), "sdb_unref keeps live sdb");
	mu_assert_eq (s->refs, 1, "sdb_unref decrements refs");
	mu_assert_true (sdb_unref (s), "sdb_unref frees last reference");
	mu_assert_null (sdb_ref (NULL), "sdb_ref NULL");
	mu_assert_false (sdb_unref (NULL), "sdb_unref NULL");
	mu_end;
}

bool test_sdb_ns_unset(void) {
	Sdb *s = sdb_new0 ();
	mu_assert_notnull (sdb_ns (s, "created", 1), "namespace not created");
	mu_assert_true (sdb_ns_unset (s, "created", NULL), "unset by name failed");
	mu_assert_null (sdb_ns (s, "created", 0), "namespace still present");

	// the caller keeps its own reference to an sdb added with sdb_ns_set
	Sdb *owned = sdb_new0 ();
	mu_assert_true (sdb_ns_set (s, "owned", owned), "namespace not set");
	mu_assert_true (sdb_ns_unset (s, NULL, owned), "unset by sdb failed");
	sdb_set (owned, "key", "value", 0);
	mu_assert_streq (sdb_const_get (owned, "key", NULL), "value", "owned sdb not usable after unset");
	sdb_free (owned);

	// Removing a branch must preserve its externally owned/shared descendants.
	Sdb *branch = sdb_ns (s, "branch", 1);
	mu_assert_notnull (branch, "branch not created");
	Sdb *shared = sdb_new0 ();
	mu_assert_true (sdb_ns_set (branch, "shared", shared), "nested namespace not set");
	mu_assert_true (sdb_ns_set (s, "keep", shared), "shared namespace not set");
	sdb_set (shared, "key", "value", 0);
	mu_assert_true (sdb_ns_unset (s, "branch", NULL), "branch unset failed");
	mu_assert_eq (shared->refs, 2, "remaining references lost");
	mu_assert_streq (sdb_const_get (sdb_ns (s, "keep", 0), "key", NULL), "value", "shared descendant freed");
	mu_assert_true (sdb_ns_unset (s, "keep", NULL), "shared namespace unset failed");
	mu_assert_eq (shared->refs, 1, "caller reference lost");
	sdb_free (shared);

	// A backreference must not let the removed branch destroy its parent.
	branch = sdb_ns (s, "branch", 1);
	mu_assert_notnull (branch, "branch not recreated");
	mu_assert_true (sdb_ns_set (branch, "parent", s), "parent reference not set");
	mu_assert_true (sdb_ns_unset (s, "branch", NULL), "branch with backreference unset failed");
	mu_assert_eq (s->refs, 1, "parent reference lost");

	sdb_free (s);
	mu_end;
}

bool test_sdb_foreach_filter(void) {
	Sdb *db = sdb_new (NULL, NULL, false);
	sdb_set (db, "foo", "bar", 0);
	sdb_set (db, "bar", "cow", 0);
	sdb_set (db, "boo", "cow", 0);
	sdb_set (db, "low", "bar", 0);
	sdb_set (db, "bip", "cow", 0);
	SdbList *ls = sdb_foreach_list_filter (db, foreach_filter_cb, true);
	SdbListIter *it = ls_iterator (ls);
	HtPPKv *kv = ls_iter_get (it);
	mu_assert_streq ((const char *)kv->key, "bar", "list should be sorted");
	kv = ls_iter_get (it);
	mu_assert_streq ((const char *)kv->key, "bip", "list should be sorted");
	kv = ls_iter_get (it);
	mu_assert_streq ((const char *)kv->key, "boo", "list should be sorted");
	mu_assert_null (it, "list should be terminated");
	ls_free (ls);
	sdb_free (db);
	mu_end;
}

bool test_sdb_copy() {
	Sdb *src = sdb_new0 ();
	sdb_set (src, "i am", "thou", 0);
	sdb_set (src, "thou art", "i", 0);
	Sdb *sub = sdb_ns (src, "subns", true);
	sdb_set (sub, "radare", "cool", 0);
	sdb_set (sub, "radare2", "cooler", 0);
	sdb_set (sub, "cutter", "coolest", 0);

	Sdb *dst = sdb_new0 ();
	sdb_copy (src, dst);
	sdb_free (src);

	mu_assert_eq (sdb_count (dst), 2, "root count");
	mu_assert_streq (sdb_const_get (dst, "i am", 0), "thou", "root entries");
	mu_assert_streq (sdb_const_get (dst, "thou art", 0), "i", "root entries");
	mu_assert_eq (ls_length (dst->ns), 1, "sub ns count");
	Sdb *dst_sub = sdb_ns (dst, "subns", false);
	mu_assert_notnull (dst_sub, "subns");
	mu_assert_eq (sdb_count (dst_sub), 3, "sub ns entries count");
	mu_assert_streq (sdb_const_get (dst_sub, "radare", 0), "cool", "sub ns entries");
	mu_assert_streq (sdb_const_get (dst_sub, "radare2", 0), "cooler", "sub ns entries");
	mu_assert_streq (sdb_const_get (dst_sub, "cutter", 0), "coolest", "sub ns entries");

	sdb_free (dst);
	mu_end;
}

#define PERTURBATOR "\\,\";]\n [\r}{'=/"

static const char *text_ref_simple =
	"/\n"
	"aaa=stuff\n"
	"bbb=other stuff\n"
	"somekey=somevalue\n"
	"\n"
	"/subnamespace\n"
	"\\/more stuff=in sub\n"
	"key in sub=value in sub\n"
	"\n"
	"/subnamespace/subsub\n"
	"some stuff=also down here\n";

// the order in here is implementation-defined
static const char *text_ref_simple_unsorted =
	"/\n"
	"aaa=stuff\n"
	"somekey=somevalue\n"
	"bbb=other stuff\n"
	"\n"
	"/subnamespace\n"
	"key in sub=value in sub\n"
	"\\/more stuff=in sub\n"
	"\n"
	"/subnamespace/subsub\n"
	"some stuff=also down here\n";

static const char *text_ref =
	"/\n"
	"\\\\,\";]\\n [\\r}{'\\=/key\\\\,\";]\\n [\\r}{'\\=/=\\\\,\";]\\n [\\r}{'=/value\\\\,\";]\\n [\\r}{'=/\n"
	"aaa=stuff\n"
	"bbb=other stuff\n"
	"\n"
	"/sub\\\\,\";]\\n [\\r}{'=\\/namespace\n"
	"\\/more stuff\\n=\\nin\\nsub\\n\n"
	"key\\\\,\";]\\n [\\r}{'\\=/in sub=value\\\\,\";]\\n [\\r}{'=/in sub\n"
	"\n"
	"/sub\\\\,\";]\\n [\\r}{'=\\/namespace/subsub\n"
	"some stuff=also down here\n";

static const char *text_ref_bad_nl =
	"/\r\n"
	"non=unix\r"
	"newlines=should\n"
	"be=banned";

static const char *text_ref_broken =
	"/////\n"
	"just garbage\n"
	"no\\=equal\\=here\n"
	"=nokey\n"
	"novalue=\n"
	"more/garbage/////\n"
	"\\/\\/\\/unnecessary=\\/escapes\\u\\x\\a\n"
	"////some/////subns/\n"
	"more=equal=signs=than=one=\n"
	"////some//subns//more\n"
	"////some//subns//more/further//////\n"
	"escape=newlines\\\n"
	"also escape=nothingness\\";

static const char *text_ref_path_last_line =
	"/\r\n"
	"some=stuff\r"
	"/a/useless/namespace";

static Sdb *text_ref_simple_db() {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "somekey", "somevalue", 0);
	sdb_set (db, "aaa", "stuff", 0);
	sdb_set (db, "bbb", "other stuff", 0);

	Sdb *sub = sdb_ns (db, "subnamespace", true);
	sdb_set (sub, "key in sub", "value in sub", 0);
	sdb_set (sub, "/more stuff", "in sub", 0);

	Sdb *subsub = sdb_ns (sub, "subsub", true);
	sdb_set (subsub, "some stuff", "also down here", 0);
	return db;
}

static Sdb *text_ref_db() {
	Sdb *db = sdb_new0 ();
	sdb_set (db, PERTURBATOR "key" PERTURBATOR, PERTURBATOR "value" PERTURBATOR, 0);
	sdb_set (db, "aaa", "stuff", 0);
	sdb_set (db, "bbb", "other stuff", 0);

	Sdb *sub = sdb_ns (db, "sub" PERTURBATOR "namespace", true);
	sdb_set (sub, "key" PERTURBATOR "in sub", "value" PERTURBATOR "in sub", 0);
	sdb_set (sub, "/more stuff\n", "\nin\nsub\n", 0);

	Sdb *subsub = sdb_ns (sub, "subsub", true);
	sdb_set (subsub, "some stuff", "also down here", 0);
	return db;
}

static Sdb *text_ref_bad_nl_db() {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "non", "unix", 0);
	sdb_set (db, "newlines", "should", 0);
	sdb_set (db, "be", "banned", 0);
	return db;
}

static Sdb *text_ref_broken_db() {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "///unnecessary", "/escapesuxa", 0);
	Sdb *a = sdb_ns (db, "some", true);
	Sdb *b = sdb_ns (a, "subns", true);
	sdb_set (b, "more", "equal=signs=than=one=", 0);
	Sdb *c = sdb_ns (b, "more", true);
	Sdb *d = sdb_ns (c, "further", true);
	sdb_set (d, "escape", "newlines", 0);
	sdb_set (d, "also escape", "nothingness", 0);
	return db;
}

static Sdb *text_ref_path_last_line_db() {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "some", "stuff", 0);
	Sdb *a = sdb_ns (db, "a", true);
	Sdb *b = sdb_ns (a, "useless", true);
	sdb_ns (b, "namespace", true);
	return db;
}

static int tmpfile_new(const char *filename, const char *buf, size_t sz) {
	int fd = open (filename, O_RDWR | O_CREAT | O_TRUNC | O_BINARY, 0644);
	if (fd < 0) {
		return -1;
	}
	if (!buf) {
		return fd;
	}
	int w = write (fd, buf, sz);
	if (w < (int)sz) {
		close (fd);
		return -1;
	}
	lseek (fd, 0, SEEK_SET);
	return fd;
}

#define TEST_BUF_SZ 0x4000

bool test_sdb_text_save_simple() {
	Sdb *db = text_ref_simple_db ();

	int fd = tmpfile_new (".text_save_simple", NULL, 0);
	bool succ = sdb_text_save_fd (db, fd, true);
	lseek (fd, 0, SEEK_SET);
	char buf[TEST_BUF_SZ] = { 0 };
	read (fd, buf, sizeof (buf) - 1);
	close (fd);
	unlink (".text_save_simple");

	sdb_free (db);

	mu_assert_true (succ, "save success");
	mu_assert_streq (buf, text_ref_simple, "text save");

	mu_end;
}

bool test_sdb_text_save_simple_unsorted() {
	Sdb *db = text_ref_simple_db ();

	int fd = tmpfile_new (".text_save_simple_unsorted", NULL, 0);
	bool succ = sdb_text_save_fd (db, fd, false);
	lseek (fd, 0, SEEK_SET);
	char buf[TEST_BUF_SZ] = { 0 };
	read (fd, buf, sizeof (buf) - 1);
	close (fd);
	unlink (".text_save_simple_unsorted");

	sdb_free (db);

	mu_assert_true (succ, "save success");
	mu_assert_streq (buf, text_ref_simple_unsorted, "text save");

	mu_end;
}

bool test_sdb_text_save() {
	Sdb *db = text_ref_db ();

	int fd = tmpfile_new (".text_save", NULL, 0);
	bool succ = sdb_text_save_fd (db, fd, true);
	lseek (fd, 0, SEEK_SET);
	char buf[TEST_BUF_SZ] = { 0 };
	read (fd, buf, sizeof (buf) - 1);
	close (fd);
	unlink (".text_save");

	sdb_free (db);

	mu_assert_true (succ, "save success");
	mu_assert_streq (buf, text_ref, "text save");

	mu_end;
}

static void diff_cb(const SdbDiff *diff, void *user) {
	char buf[2048];
	if (sdb_diff_format (buf, sizeof (buf), diff) < 0) {
		return;
	}
	printf ("%s\n", buf);
}

bool test_sdb_text_load_simple() {
	char *buf = strdup (text_ref_simple);
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load_buf (db, buf, strlen (buf));
	free (buf);

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_simple_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

bool test_sdb_text_load() {
	char *buf = strdup (text_ref);
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load_buf (db, buf, strlen (buf));
	free (buf);

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

bool test_sdb_text_load_bad_nl() {
	char *buf = strdup (text_ref_bad_nl);
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load_buf (db, buf, strlen (buf));
	free (buf);

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_bad_nl_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

bool test_sdb_text_load_broken() {
	char *buf = strdup (text_ref_broken);
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load_buf (db, buf, strlen (buf));
	free (buf);

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_broken_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

bool test_sdb_text_load_path_last_line() {
	char *buf = strdup (text_ref_path_last_line);
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load_buf (db, buf, strlen (buf));
	free (buf);

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_path_last_line_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

bool test_sdb_text_load_file() {
	close (tmpfile_new (".text_load_simple", text_ref_simple, strlen (text_ref_simple)));
	Sdb *db = sdb_new0 ();
	bool succ = sdb_text_load (db, ".text_load_simple");
	unlink (".text_load_simple");

	mu_assert_true (succ, "load success");
	Sdb *ref_db = text_ref_simple_db ();
	bool eq = sdb_diff (ref_db, db, diff_cb, NULL);
	sdb_free (ref_db);
	sdb_free (db);
	mu_assert_true (eq, "load correct");
	mu_end;
}

static bool test_strbuf_append(void) {
	StrBuf *sb = strbuf_new ();
	strbuf_append (sb, "abc", 0);
	sb->size = sb->len + 2;
	strbuf_append (sb, "", 1);
	mu_assert_eq (sb->len, 4, "append newline at exact capacity");
	mu_assert_eq (sb->size, 5, "exact fit needs no growth");
	strbuf_append (sb, "def", 0);
	mu_assert_eq (sb->len, 7, "append after growing");
	mu_assert_streq (sb->buf, "abc\ndef", "preserve data and terminate after growth");
	strbuf_free (sb);
	mu_end;
}

static bool test_sdb_decode_raw_bounds(void) {
	char short_in[3] = { 'Q', 'U', 'J' };
	ut8 out3[3] = { 0 };
	int n = sdb_decode_raw (out3, short_in, 3);
	mu_assert_eq (n, 0, "short non-4-byte block returns 0");

	char tail_in[5] = { 'Q', 'U', 'J', 'D', 'Q' };
	n = sdb_decode_raw (out3, tail_in, 5);
	mu_assert_eq (n, 3, "full block decoded before trailing short byte");
	mu_assert_true (memcmp (out3, "ABC", 3) == 0, "decoded ABC");

	ut8 sentinel[3] = { 'Z', 'Z', 'Z' };
	n = sdb_decode_raw (sentinel, "QQ==", 4);
	mu_assert_eq (n, 1, "single padded byte decoded");
	mu_assert_true (memcmp (sentinel, "AZZ", 3) == 0, "decoded A without touching spare bytes");

	memset (sentinel, 'Z', sizeof (sentinel));
	n = sdb_decode_raw (sentinel, "QUI=", 4);
	mu_assert_eq (n, 2, "two padded bytes decoded");
	mu_assert_true (memcmp (sentinel, "ABZ", 3) == 0, "decoded AB without touching spare byte");

	memset (sentinel, 'Z', sizeof (sentinel));
	n = sdb_decode_raw (sentinel, "====", 4);
	mu_assert_eq (n, 0, "all-padding block returns 0");
	mu_assert_true (memcmp (sentinel, "ZZZ", 3) == 0, "invalid block does not write output");

	n = sdb_decode_raw (sentinel, "Q===", 4);
	mu_assert_eq (n, 0, "single-char padded block returns 0");
	mu_assert_true (memcmp (sentinel, "ZZZ", 3) == 0, "single-char padded block does not write output");

	mu_end;
}

static bool test_sdb_const_get_len_disk(void) {
	const char *path = "test_const_get_len_disk.sdb";
	remove (path);
	Sdb *db = sdb_new (NULL, path, false);
	mu_assert_notnull (db, "create disk sdb");
	mu_assert_true (sdb_disk_create (db), "create disk dump");
	sdb_disk_insert (db, "k", "hello");
	sdb_disk_insert (db, "arr", "a,b");
	sdb_disk_insert (db, "sorted", "a,c");
	sdb_disk_insert (db, "ins", "a,b");
	sdb_disk_insert (db, "empty", "");
	mu_assert_true (sdb_disk_finish (db), "finish disk dump");
	sdb_free (db);

	db = sdb_new (NULL, path, false);
	mu_assert_notnull (db, "reopen disk sdb");

	int vlen = -1;
	const char *v = sdb_const_get_len (db, "k", &vlen, NULL);
	mu_assert_streq (v, "hello", "disk value");
	mu_assert_eq (vlen, 5, "disk vlen excludes trailing NUL");
	mu_assert_streq (sdb_const_get (db, "k", NULL), "hello", "disk value without vlen");

	vlen = -1;
	mu_assert_null (sdb_const_get_len (db, "empty", &vlen, NULL), "empty disk value");
	mu_assert_eq (vlen, 0, "empty disk vlen");
	vlen = -1;
	mu_assert_null (sdb_const_get_len (db, "missing", &vlen, NULL), "missing disk key");
	mu_assert_eq (vlen, 0, "missing disk vlen");

	mu_assert_true (sdb_array_insert (db, "ins", 1, "x", 0), "array insert on disk key");
	mu_assert_streq (sdb_const_get (db, "ins", NULL), "a,x,b", "inserted disk array");

	mu_assert_true (sdb_concat (db, "k", " world", 0), "concat on disk key");
	mu_assert_streq (sdb_const_get (db, "k", NULL), "hello world", "concatenated disk value");

	mu_assert_true (sdb_array_append (db, "arr", "c", 0), "array append on disk key");
	mu_assert_streq (sdb_const_get (db, "arr", NULL), "a,b,c", "appended disk array");

	mu_assert_true (sdb_array_add_sorted (db, "sorted", "z", 0), "array add sorted on disk key");
	mu_assert_streq (sdb_const_get (db, "sorted", NULL), "a,c,z", "sorted disk array");

	sdb_free (db);
	remove (path);
	mu_end;
}

static const char *gperf_get(const char *k) {
	return strcmp (k, "k")? NULL: "hello";
}

static bool test_sdb_const_get_len_gperf(void) {
	SdbGperf gp = { "test", gperf_get, NULL, NULL };
	Sdb *db = sdb_new0 ();
	mu_assert_eq (sdb_open_gperf (db, &gp), 0, "open gperf");

	int vlen = -1;
	mu_assert_streq (sdb_const_get_len (db, "k", &vlen, NULL), "hello", "gperf value");
	mu_assert_eq (vlen, 5, "gperf vlen");
	vlen = -1;
	mu_assert_null (sdb_const_get_len (db, "missing", &vlen, NULL), "missing gperf key");
	mu_assert_eq (vlen, 0, "missing gperf vlen");
	sdb_free (db);
	mu_end;
}

static bool test_sdb_dump_dupnext_max_key(void) {
	char long_key[SDB_MAX_KEY];
	char k[SDB_MAX_KEY];
	char *v = NULL;
	int vlen = 0;
	memset (long_key, 'k', sizeof (long_key) - 1);
	long_key[sizeof (long_key) - 1] = 0;
	unlink (".dump_max_key");
	Sdb *db = sdb_new (NULL, ".dump_max_key", false);
	mu_assert_true (sdb_disk_create (db), "create disk database");
	mu_assert_true (sdb_disk_insert (db, long_key, "first"), "insert longest key");
	mu_assert_true (sdb_disk_insert (db, "next", "second"), "insert key after the longest");
	mu_assert_true (sdb_disk_finish (db), "finish disk database");

	sdb_dump_begin (db);
	mu_assert_true (sdb_dump_dupnext (db, k, &v, &vlen), "read longest key");
	mu_assert_streq (k, long_key, "longest key round trip");
	mu_assert_streq (v, "first", "value of longest key");
	mu_assert_eq (vlen, 6, "value length counts the nul");
	sdb_gh_free (v);
	mu_assert_true (sdb_dump_dupnext (db, k, &v, NULL), "read entry after longest key");
	mu_assert_streq (k, "next", "key after longest key");
	mu_assert_streq (v, "second", "value after longest key");
	sdb_gh_free (v);
	mu_assert_false (sdb_dump_dupnext (db, k, &v, NULL), "no more entries");

	sdb_dump_begin (db);
	mu_assert_true (sdb_dump_dupnext (db, k, NULL, NULL), "read longest key without value");
	mu_assert_streq (k, long_key, "longest key without value");
	mu_assert_true (sdb_dump_dupnext (db, k, NULL, NULL), "skip value of longest key");
	mu_assert_streq (k, "next", "key after skipped value");
	mu_assert_false (sdb_dump_dupnext (db, k, NULL, NULL), "no more keys");

	sdb_dump_begin (db);
	mu_assert_true (sdb_dump_dupnext (db, NULL, &v, NULL), "read value without key");
	mu_assert_streq (v, "first", "value without key");
	sdb_gh_free (v);
	mu_assert_true (sdb_dump_dupnext (db, NULL, NULL, &vlen), "skip key and value");
	mu_assert_eq (vlen, 7, "length of skipped value");
	mu_assert_false (sdb_dump_dupnext (db, NULL, NULL, NULL), "no more records");

	sdb_disk_unlink (db);
	sdb_free (db);
	mu_end;
}

int all_tests() {
	// XXX two bugs found with crash
	mu_run_test (test_sdb_namespace);
	mu_run_test (test_sdb_ref);
	mu_run_test (test_sdb_ns_unset);
	mu_run_test (test_sdb_foreach_delete);
	mu_run_test (test_sdb_list_delete);
	mu_run_test (test_sdb_delete_none);
	mu_run_test (test_sdb_delete_alot);
	mu_run_test (test_sdb_unset_return);
	mu_run_test (test_sdb_rename_prefix);
	mu_run_test (test_sdb_milset);
	mu_run_test (test_sdb_milset_random);
	mu_run_test (test_sdb_list_big);
	mu_run_test (test_sdb_foreach_filter);
	mu_run_test (test_sdb_copy);
	mu_run_test (test_sdb_text_save_simple);
	mu_run_test (test_sdb_text_save_simple_unsorted);
	mu_run_test (test_sdb_text_load_simple);
	mu_run_test (test_sdb_text_save);
	mu_run_test (test_sdb_text_load);
	mu_run_test (test_sdb_text_load_bad_nl);
	mu_run_test (test_sdb_text_load_broken);
	mu_run_test (test_sdb_text_load_path_last_line);
	mu_run_test (test_sdb_text_load_file);
	mu_run_test (test_strbuf_append);
	mu_run_test (test_sdb_decode_raw_bounds);
	mu_run_test (test_sdb_const_get_len_disk);
	mu_run_test (test_sdb_const_get_len_gperf);
	mu_run_test (test_sdb_dump_dupnext_max_key);
	return tests_passed != tests_run;
}

int main(int argc, char **argv) {
	return all_tests ();
}
