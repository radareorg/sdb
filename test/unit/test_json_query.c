#include "minunit.h"
#include <sdb/sdb.h>

static bool result(const char *json, const char *query, const char *expected, SdbJsonQueryStatus want) {
	SdbJsonQueryStatus status;
	char *out = sdb_json_query_str (json, query, &status, NULL, NULL);
	bool ok = status == want && (expected? out && !strcmp (expected, out): !out);
	if (!ok) {
		fprintf (stderr, "query %s: got %s, status %d; expected %s, status %d\n", query,
			out? out: "(null)", status, expected? expected: "(null)", want);
	}
	sdb_gh_free (out);
	return ok;
}

bool test_slices(void) {
	mu_assert ("first page", result ("[1,2,3]", "[:1]", "[1]", SDB_JSON_QUERY_OK));
	mu_assert ("last page", result ("[1,2,3]", "[2:9]", "[3]", SDB_JSON_QUERY_OK));
	mu_assert ("empty page", result ("[1,2,3]", "[3:]", "[]", SDB_JSON_QUERY_OK));
	mu_assert ("empty interval", result ("[1]", "[1:0]", "[]", SDB_JSON_QUERY_OK));
	mu_assert ("empty array", result ("  []\n", "[:].name", "[]", SDB_JSON_QUERY_OK));
	mu_assert ("maximum bound", result ("[1,2,3]", "[1:18446744073709551615]", "[2,3]", SDB_JSON_QUERY_OK));
	mu_assert ("overflow", result ("[1]", "[:18446744073709551616]", NULL, SDB_JSON_QUERY_INVALID_SLICE));
	mu_assert ("negative", result ("[1]", "[-1:]", NULL, SDB_JSON_QUERY_INVALID_SLICE));
	mu_assert ("invalid field", result ("[1]", "[:].name,", NULL, SDB_JSON_QUERY_INVALID_SLICE));
	mu_assert ("type", result ("{}", "[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("object required", result ("[1]", "[:].name", NULL, SDB_JSON_QUERY_EXPECT_OBJECTS));
	mu_assert ("mismatched delimiters", result ("[{\"foo\":[1}}]", "[:].foo", NULL, SDB_JSON_QUERY_EXPECT_OBJECTS));
	mu_assert ("missing comma", result ("[1 2]", "[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("missing colon", result ("[{\"name\" 3}]", "[:].name", NULL, SDB_JSON_QUERY_EXPECT_OBJECTS));
	mu_assert ("trailing comma", result ("[1,]", "[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("early trailing comma", result ("[1,]", "[:1]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("invalid literal", result ("[truefalse]", "[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("invalid number", result ("[01]", "[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_end;
}

bool test_projection(void) {
	mu_assert ("raw lexemes and source order", result (
		"[{\"addr\":18446744073709551615,\"n\":-1,\"x\":1.000e-09,\"drop\":true},{\"n\":null},{\"drop\":2}]",
		"[:].x,n,addr,n", "[{\"addr\":18446744073709551615,\"n\":-1,\"x\":1.000e-09},{\"n\":null},{}]", SDB_JSON_QUERY_OK));
	mu_assert ("escaped ASCII field", result ("[{\"\\u006eame\":\"one\",\"x\":1}]", "[:].name", "[{\"\\u006eame\":\"one\"}]", SDB_JSON_QUERY_OK));
	mu_assert ("escaped quote", result ("[{\"a\\\"b\":4}]", "[:].a\"b", "[{\"a\\\"b\":4}]", SDB_JSON_QUERY_OK));
	mu_assert ("unicode surrogate", result ("[{\"\\uD83D\\uDE00\":1}]", "[:].\xF0\x9F\x98\x80", "[{\"\\uD83D\\uDE00\":1}]", SDB_JSON_QUERY_OK));
	mu_assert ("unicode BMP", result ("[{\"\\u4e2d\":1}]", "[:].\xE4\xB8\xAD", "[{\"\\u4e2d\":1}]", SDB_JSON_QUERY_OK));
	mu_assert ("brackets in fields", result ("[{\"a[b]\":1,\"x[:2]\":2,\"drop\":3}]", "[:].a[b],x[:2]", "[{\"a[b]\":1,\"x[:2]\":2}]", SDB_JSON_QUERY_OK));
	mu_assert ("escaped slash", result ("[{\"a\\/b\":false}]", "[:].a/b", "[{\"a\\/b\":false}]", SDB_JSON_QUERY_OK));
	mu_assert ("null escape does not truncate", result ("[{\"name\\u0000suffix\":1,\"name\":2}]", "[:].name", "[{\"name\":2}]", SDB_JSON_QUERY_OK));
	mu_assert ("array strings and nested JSON", result ("[true,\"a,b\",{\"key\":[1,2]},null]", "[1:3]", "[\"a,b\",{\"key\":[1,2]}]", SDB_JSON_QUERY_OK));
	mu_end;
}

bool test_path(void) {
	mu_assert ("legacy access unchanged", result ("{\"ops\":[{\"name\":\"one\"}]}", "ops[0].name", "one", SDB_JSON_QUERY_OK));
	mu_assert ("legacy colon key", result ("{\"object\":{\"a:b\":7}}", "object[a:b]", "7", SDB_JSON_QUERY_OK));
	mu_assert ("numeric colon key", result ("{\"object\":{\"12:label\":7}}", "object[12:label]", "7", SDB_JSON_QUERY_OK));
	mu_assert ("slice-shaped object key", result ("{\"object\":{\"0:1\":8}}", "object[0:1]", "8", SDB_JSON_QUERY_OK));
	mu_assert ("literal key before actual slice", result ("{\"object\":{\"0:1\":[{\"x\":3},{\"x\":4}]}}", "object[0:1][:1].x", "[{\"x\":3}]", SDB_JSON_QUERY_OK));
	mu_assert ("quoted bracket path key", result ("{\"a[b]\":[{\"x\":1}]}", "[\"a[b]\"][:].x", "[{\"x\":1}]", SDB_JSON_QUERY_OK));
	mu_assert ("nested", result ("{\"ops\":[{\"name\":1},{\"name\":2}]}", "ops[1:2].name", "[{\"name\":2}]", SDB_JSON_QUERY_OK));
	mu_assert ("nested path and escaped key", result ("[{\"nested\":{\"\\u006fps\":[1,2]}}]", "[0].nested.ops[:1]", "[1]", SDB_JSON_QUERY_OK));
	mu_assert ("string is not an array", result ("{\"ops\":\"[1,2]\"}", "ops[:1]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("string is not traversable", result ("{\"ops\":\"{\\\"inner\\\":[1]}\"}", "ops.inner[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("missing nested key", result ("{\"ops\":[1,2]}", "ops.missing[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("bad index", result ("[[1]]", "[18446744073709551616][:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_assert ("trailing dot", result ("{\"ops\":[1,2]}", "ops.[:]", NULL, SDB_JSON_QUERY_EXPECT_ARRAY));
	mu_end;
}

static bool cancelled(void *user) {
	int *n = user;
	return --*n == 0;
}

bool test_cancel(void) {
	int calls = 2;
	SdbJsonQueryStatus status;
	char *out = sdb_json_query_str ("[1,2,3]", "[:]", &status, cancelled, &calls);
	mu_assert ("cancelled", !out && status == SDB_JSON_QUERY_CANCELLED && calls == 0);
	mu_end;
}

bool test_database_query(void) {
	Sdb *db = sdb_new0 ();
	sdb_set (db, "rows", "[{\"a\":1},{\"a\":2}]", 0);
	char *out = sdb_querys (db, NULL, 0, "rows:[1:].a");
	mu_assert ("SDB command query", out && !strcmp (out, "[{\"a\":2}]\n"));
	sdb_gh_free (out);
	sdb_set (db, "data", "{\"object\":{\"12:label\":7,\"0:1\":8},\"ops\":[1,2]}", 0);
	out = sdb_json_get (db, "data", "object[12:label]", NULL);
	mu_assert ("legacy numeric colon key", out && !strcmp (out, "7"));
	sdb_gh_free (out);
	out = sdb_json_get (db, "data", "object[0:1]", NULL);
	mu_assert ("legacy slice-shaped key", out && !strcmp (out, "8"));
	sdb_gh_free (out);
	out = sdb_json_get (db, "data", "ops[0:1]", NULL);
	mu_assert ("database array slice", out && !strcmp (out, "[1]"));
	sdb_gh_free (out);
	sdb_free (db);
	mu_end;
}

int all_tests(void) {
	mu_run_test (test_slices);
	mu_run_test (test_projection);
	mu_run_test (test_path);
	mu_run_test (test_cancel);
	mu_run_test (test_database_query);
	return tests_passed != tests_run;
}

int main(int argc, char **argv) {
	return all_tests ();
}
