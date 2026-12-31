JSON
====

JSON is a popular format to store structured data into arrays and hashtables in textual form. The name stands for JavaScript Object Notation, but it is in fact a little more strict because it requires all keys to be quoted (not in js).

Sdb supports to parse and modify jsons using a query path which points to the target and then allows to modify its value which is directly serialized into a valid JSON value (boolean, decimal number, quoted string).

This is the most basic example:

    > json={"hello":"world"}
    > json:hello
    < world

You may notice the ':' character used to split the key containing the json string and the path to access the given element.

We can also set a new value for this field:

    > json:hello=123
    > json
    < {"hello":123}

JSON also supports arrays, and they can be used as a replacement for `sdb_array`, but it should not beat in speed.

Those are some other examples using more JSON features:

    > json={"foo":[1,2,3],"bar":true}
    > json:foo[0]
    < 1

    > json={"foo":[1,2,3],"bar":true}
    > json:foo[1]=false
    > json:bar=
    > json
    {"foo":[1,false,3]}

A JSON array query can return a page of its values or select object fields:

    > json={"foo":[{"name":"first","id":1},{"name":"next","id":2}]}
    > json:foo[0:1].name,id
    < [{"name":"first","id":1}]

The bounds are nonnegative, zero-based and end-exclusive; either can be
omitted. The optional comma-separated field names preserve source order and
omit missing fields. The result is always a JSON array (possibly empty);
numbers and escaped keys/values retain the original representation.

The C API `sdb_json_query_str` operates directly on a JSON string and may
be used without a database. It reports a status on error and supports
an optional cancellation callback. Free returned strings with `sdb_gh_free`.
Ordinary paths keep the existing string-value behavior. An existing object
key in brackets is literal (including a key such as `12:label` or `0:1`);
a slice applies to an array. Field names after the slice may contain brackets.

A finite page stops the row traversal after its last requested element.
The initial string length is still measured, and nested queries locate the
full parent value before slicing. Thus this is not constant-time access to
a page or producer-side pagination. The source is expected to be valid JSON.
