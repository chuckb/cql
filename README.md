# CQL

Minimal single-header helpers for running parameterized SQLite from C with little ceremony.

**License:** MIT. Copyright (c) 2025 Charles Benedict Jr. See [LICENSE](LICENSE).

## Features

- **Query** – `cql_db_queryf` runs a SELECT and returns rows (column names, typed values).
- **Exec** – `cql_insertf`, `cql_updatef`, `cql_deletef` run one INSERT/UPDATE/DELETE with `?` parameters; return `.changes` and (for insert) `.last_insert_rowid`.
- **Bulk insert** – `cql_bulk_insertf` inserts all rows from a `CqlRows` using either positional `?` or named `:name` parameters.
- Single-header, stb-style: define `CQL_IMPLEMENTATION` in one `.c` file; include the header everywhere else.

## Requirements

- C99 or later
- [SQLite3](https://sqlite.org) (amalgamation or lib); ensure `sqlite3.h` is on the include path (e.g. `-I vendor`).

## Usage

In exactly one translation unit:

```c
#define CQL_IMPLEMENTATION
#include "cql.h"
```

In other files, `#include "cql.h"` only. Optionally define `CQL_STATIC` before including to use static linkage for the implementation.

## Examples

**Query and iterate rows**

```c
CqlRows rows = cql_db_queryf(db, "select id, name from users where age > ?", DB_INT(21), DB_END());
if (rows.err) { /* handle error */ return; }
for (int r = 0; r < rows.nrows; r++) {
    printf("%s\n", rows.rows[r].cols[1].as.text.ptr);  /* name */
}
cql_rows_free(&rows);
```

**Insert / update / delete**

```c
CqlExecResult res = cql_insertf(db, "insert into users(id, name) values (?, ?)", DB_INT(1), DB_TEXT("alice"), DB_END());
if (res.err) { cql_exec_result_free(&res); return; }
/* res.last_insert_rowid, res.changes */

res = cql_updatef(db, "update users set name = ? where id = ?", DB_TEXT("Alice"), DB_INT(1), DB_END());
res = cql_deletef(db, "delete from users where id = ?", DB_INT(1), DB_END());
cql_exec_result_free(&res);
```

**Bulk insert from a result set**

```c
CqlRows from = cql_db_queryf(db, "select id, name, age from other_table", DB_END());
CqlExecResult bulk = cql_bulk_insertf(db, "insert into users(id, name, age) values (?, ?, ?)", &from);
/* or named: "insert into users(id, name, age) values (:id, :name, :age)" */
cql_rows_free(&from);
cql_exec_result_free(&bulk);
```

**Parameter helpers**

`DB_INT(v)`, `DB_DBL(v)`, `DB_TEXT(s)`, `DB_BLOB(ptr, len)`, `DB_NULL()`. Always end variadic args with `DB_END()`.

**Result types**

- `CqlRows`: `nrows`, `ncols`, `col_names[]`, `rows[]` (each `CqlRow` has `cols[]` of `CqlValue`), `err` (NULL on success).
- `CqlExecResult`: `err`, `last_insert_rowid`, `changes`.
- `CqlValue` types: `DB_VAL_NULL`, `DB_VAL_INT64`, `DB_VAL_DOUBLE`, `DB_VAL_TEXT`, `DB_VAL_BLOB`; read from `.as.i64`, `.as.f64`, `.as.text.ptr`, `.as.blob.ptr`/`.len`.

## Build and test

```bash
make          # download SQLite into vendor if needed, build and run tests
make build    # build test binary only
make clean    # remove test binary
```
