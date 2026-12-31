References
==========

Every new `Sdb` starts with its reference counter (`refs`) set to 1. Use
`sdb_ref()` to take an extra reference and `sdb_unref()` to drop one; the
database is freed when the counter reaches 0. `sdb_free()` is an alias of
`sdb_unref()`.

	Sdb *s = sdb_new0 ();   // s->refs = 1
	Sdb *r = sdb_ref (s);   // s->refs = 2
	sdb_unref (r);          // s->refs = 1
	sdb_free (s);           // s->refs = 0, freed

Namespaces take their own reference, so a database passed to `sdb_ns_set()`
stays valid for its caller until `sdb_unref()`:

	Sdb *s = sdb_new0 ();
	Sdb *r = sdb_new0 ();
	sdb_ns_set (s, "r", r); // r->refs = 2
	sdb_free (s);           // s->refs = 0, r->refs = 1
	sdb_free (r);           // r->refs = 0

A namespace created with `sdb_ns (s, "r", 1)` is owned only by its parent.
`sdb_drain()` keeps the old reference count, so existing pointers stay valid,
but a raw alias is a weak reference and must not be unref'd unless `sdb_ref()`
was called on it.
