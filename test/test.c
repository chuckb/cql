#define CQL_IMPLEMENTATION
#include "../cql.h"
#include <stdio.h>
#include <string.h>

static int failed;

static void expect(const char *name, int ok, const char *msg) {
    if (!ok) {
        fprintf(stderr, "FAIL %s: %s\n", name, msg ? msg : "assertion failed");
        failed = 1;
    }
}

static void expect_err(const char *name, const char *err, const char *substr) {
    if (!err) {
        fprintf(stderr, "FAIL %s: expected error containing \"%s\", got success\n", name, substr);
        failed = 1;
        return;
    }
    if (!strstr(err, substr)) {
        fprintf(stderr, "FAIL %s: expected error containing \"%s\", got: %s\n", name, substr, err);
        failed = 1;
    }
}

int main(void) {
    printf("Running CQL tests\n");

    sqlite3 *db = NULL;
    if (sqlite3_open(":memory:", &db) != SQLITE_OK) {
        fprintf(stderr, "open failed: %s\n", sqlite3_errmsg(db));
        return 1;
    }

    sqlite3_exec(db,
        "create table users(id integer primary key, name text, age integer);"
        "insert into users values (1,'alice',30), (2,'bob',42), (3,'carl',50);",
        NULL, NULL, NULL);

    printf("  insertf: insert row, check last_insert_rowid and changes\n");
    CqlExecResult ins = cql_insertf(db,
        "insert into users(id, name, age) values (?, ?, ?)",
        DB_INT(4),
        DB_TEXT("dave"),
        DB_INT(28),
        DB_END());
    if (ins.err) {
        fprintf(stderr, "insert failed: %s\n", ins.err);
        cql_exec_result_free(&ins);
        sqlite3_close(db);
        return 1;
    }
    printf("insert: last_insert_rowid=%lld changes=%d\n",
           (long long)ins.last_insert_rowid, ins.changes);
    cql_exec_result_free(&ins);

    printf("  queryf: SELECT with parameters, iterate rows\n");
    CqlRows rows = cql_db_queryf(
        db,
        "select id, name, age from users where age > ? and name <> ? order by age",
        DB_INT(35),
        DB_TEXT("carl"),
        DB_END()
    );

    if (rows.err) {
        fprintf(stderr, "query failed: %s\n", rows.err);
    } else {
        for (int r = 0; r < rows.nrows; r++) {
            CqlRow *row = &rows.rows[r];
            printf("row %d:\n", r);
            for (int c = 0; c < row->ncols; c++) {
                printf("  %s = ", rows.col_names[c]);
                switch (row->cols[c].type) {
                    case DB_VAL_NULL:   printf("NULL"); break;
                    case DB_VAL_INT64:  printf("%lld", (long long)row->cols[c].as.i64); break;
                    case DB_VAL_DOUBLE: printf("%f", row->cols[c].as.f64); break;
                    case DB_VAL_TEXT:   printf("%s", row->cols[c].as.text.ptr); break;
                    case DB_VAL_BLOB:   printf("<blob %d bytes>", row->cols[c].as.blob.len); break;
                }
                printf("\n");
            }
        }
    }

    cql_rows_free(&rows);

    printf("  deletef: delete row by id, check changes and row gone\n");
    CqlExecResult del = cql_deletef(db, "delete from users where id = ?", DB_INT(2), DB_END());
    if (del.err) {
        fprintf(stderr, "delete failed: %s\n", del.err);
        cql_exec_result_free(&del);
        sqlite3_close(db);
        return 1;
    }
    expect("deletef changes", del.changes == 1, "expected 1 row deleted");
    cql_exec_result_free(&del);
    rows = cql_db_queryf(db, "select id from users where id = ?", DB_INT(2), DB_END());
    expect("deletef row gone", rows.nrows == 0 && !rows.err, "row should be gone");
    cql_rows_free(&rows);

    printf("  updatef: UPDATE row by id, check changes and new value\n");
    CqlExecResult upd = cql_updatef(db, "update users set age = ? where id = ?", DB_INT(99), DB_INT(1), DB_END());
    if (upd.err) {
        fprintf(stderr, "update failed: %s\n", upd.err);
        cql_exec_result_free(&upd);
        sqlite3_close(db);
        return 1;
    }
    expect("updatef changes", upd.changes == 1, "expected 1 row updated");
    cql_exec_result_free(&upd);
    rows = cql_db_queryf(db, "select id, age from users where id = ?", DB_INT(1), DB_END());
    expect("updatef value", !rows.err && rows.nrows == 1 && rows.rows[0].cols[1].as.i64 == 99, "age should be 99");
    cql_rows_free(&rows);

    /* --- cql_bulk_insertf: positional --- */
    printf("  bulk_insertf: positional (?) insert from CqlRows\n");
    sqlite3_exec(db, "create table copy(id integer, name text, age integer);", NULL, NULL, NULL);
    rows = cql_db_queryf(db, "select id, name, age from users", DB_END());
    if (rows.err) {
        fprintf(stderr, "bulk_insertf setup query failed: %s\n", rows.err);
        cql_rows_free(&rows);
        sqlite3_close(db);
        return 1;
    }
    CqlExecResult bulk = cql_bulk_insertf(db, "insert into copy(id, name, age) values (?, ?, ?)", &rows);
    expect("bulk_insertf positional", !bulk.err && bulk.changes == (int)rows.nrows, "bulk insert should succeed");
    if (bulk.err) cql_exec_result_free(&bulk);
    cql_rows_free(&rows);
    if (!bulk.err) {
        rows = cql_db_queryf(db, "select count(*) as n from copy", DB_END());
        expect("bulk_insertf positional count", !rows.err && rows.nrows == 1 && rows.rows[0].cols[0].as.i64 == (int64_t)3, "copy should have 3 rows");
        cql_rows_free(&rows);
        cql_exec_result_free(&bulk);
    }

    /* --- cql_bulk_insertf: named --- */
    printf("  bulk_insertf: named (:id :name :age) insert from CqlRows\n");
    sqlite3_exec(db, "create table copy2(id integer, name text, age integer);", NULL, NULL, NULL);
    rows = cql_db_queryf(db, "select id, name, age from users", DB_END());
    if (rows.err) {
        fprintf(stderr, "bulk_insertf named setup query failed: %s\n", rows.err);
        cql_rows_free(&rows);
        sqlite3_close(db);
        return 1;
    }
    bulk = cql_bulk_insertf(db, "insert into copy2(id, name, age) values (:id, :name, :age)", &rows);
    expect("bulk_insertf named", !bulk.err && bulk.changes == (int)rows.nrows, "named bulk insert should succeed");
    if (bulk.err) cql_exec_result_free(&bulk);
    cql_rows_free(&rows);
    if (!bulk.err) {
        rows = cql_db_queryf(db, "select count(*) as n from copy2", DB_END());
        expect("bulk_insertf named count", !rows.err && rows.nrows == 1 && rows.rows[0].cols[0].as.i64 == (int64_t)3, "copy2 should have 3 rows");
        cql_rows_free(&rows);
        cql_exec_result_free(&bulk);
    }

    /* --- bulk_insertf error: invalid db --- */
    printf("  bulk_insertf: expect error for NULL db handle\n");
    rows = cql_db_queryf(db, "select 1", DB_END());
    bulk = cql_bulk_insertf(NULL, "insert into copy(id) values (?)", &rows);
    expect_err("bulk_insertf NULL db", bulk.err, "invalid db handle");
    cql_rows_free(&rows);
    if (bulk.err) cql_exec_result_free(&bulk);

    /* --- bulk_insertf error: invalid rows --- */
    printf("  bulk_insertf: expect error for NULL rows\n");
    bulk = cql_bulk_insertf(db, "insert into copy(id) values (?)", NULL);
    expect_err("bulk_insertf NULL rows", bulk.err, "invalid rows");
    if (bulk.err) cql_exec_result_free(&bulk);

    /* --- bulk_insertf error: positional parameter count mismatch --- */
    printf("  bulk_insertf: expect error when column count != parameter count (positional)\n");
    rows = cql_db_queryf(db, "select id, name from users limit 1", DB_END());
    if (!rows.err) {
        bulk = cql_bulk_insertf(db, "insert into copy(id, name, age) values (?, ?, ?)", &rows);
        expect_err("bulk_insertf param mismatch", bulk.err, "parameter count mismatch");
        cql_rows_free(&rows);
        if (bulk.err) cql_exec_result_free(&bulk);
    }

    /* --- bulk_insertf error: named but col_names NULL --- */
    printf("  bulk_insertf: expect error when named SQL but rows have no col_names\n");
    {
        CqlRows r = { 0 };
        r.nrows = 1;
        r.ncols = 2;
        r.rows = malloc(sizeof(CqlRow));
        r.rows[0].ncols = 2;
        r.rows[0].cols = calloc(2, sizeof(CqlValue));
        r.rows[0].cols[0].type = DB_VAL_INT64;
        r.rows[0].cols[0].as.i64 = 1;
        r.rows[0].cols[1].type = DB_VAL_INT64;
        r.rows[0].cols[1].as.i64 = 2;
        /* r.col_names = NULL */
        bulk = cql_bulk_insertf(db, "insert into copy(id, name) values (:id, :name)", &r);
        expect_err("bulk_insertf named without col_names", bulk.err, "named parameters require col_names");
        free(r.rows[0].cols);
        free(r.rows);
        if (bulk.err) cql_exec_result_free(&bulk);
    }

    /* --- bulk_insertf error: unknown parameter name (named) --- */
    printf("  bulk_insertf: expect error for unknown parameter name\n");
    {
        CqlRows r = { 0 };
        r.nrows = 1;
        r.ncols = 3;
        r.col_names = malloc(3 * sizeof(char *));
        r.col_names[0] = strdup("id");
        r.col_names[1] = strdup("name");
        r.col_names[2] = strdup("unknown_col");
        r.rows = malloc(sizeof(CqlRow));
        r.rows[0].ncols = 3;
        r.rows[0].cols = calloc(3, sizeof(CqlValue));
        r.rows[0].cols[0].type = DB_VAL_INT64;
        r.rows[0].cols[0].as.i64 = 1;
        r.rows[0].cols[1].type = DB_VAL_TEXT;
        r.rows[0].cols[1].as.text.ptr = strdup("x");
        r.rows[0].cols[1].as.text.len = 1;
        r.rows[0].cols[2].type = DB_VAL_INT64;
        r.rows[0].cols[2].as.i64 = 10;
        bulk = cql_bulk_insertf(db, "insert into copy(id, name, age) values (:id, :name, :age)", &r);
        expect_err("bulk_insertf unknown param", bulk.err, "unknown parameter");
        free(r.col_names[0]);
        free(r.col_names[1]);
        free(r.col_names[2]);
        free(r.col_names);
        free(r.rows[0].cols[1].as.text.ptr);
        free(r.rows[0].cols);
        free(r.rows);
        if (bulk.err) cql_exec_result_free(&bulk);
    }

    printf("  queryf: expect error when too many args\n");
    rows = cql_db_queryf(db, "select id from users where id = ?", DB_INT(1), DB_INT(2), DB_END());
    expect_err("queryf too many args", rows.err, "parameter count mismatch");
    cql_rows_free(&rows);

    printf("  queryf: expect error when too few args\n");
    rows = cql_db_queryf(db, "select id from users where id = ? and name = ?", DB_INT(1), DB_END());
    expect_err("queryf too few args", rows.err, "parameter count mismatch");
    cql_rows_free(&rows);

    printf("  insertf: expect error when too few args\n");
    CqlExecResult res = cql_insertf(db, "insert into users(id, name, age) values (?, ?, ?)",
                                   DB_INT(99), DB_TEXT("x"), DB_END());
    expect_err("insertf too few args", res.err, "parameter count mismatch");
    cql_exec_result_free(&res);

    printf("  insertf: expect error when too many args\n");
    res = cql_insertf(db, "insert into users(id, name, age) values (?, ?, ?)",
                      DB_INT(99), DB_TEXT("x"), DB_INT(20), DB_INT(0), DB_END());
    expect_err("insertf too many args", res.err, "parameter count mismatch");
    cql_exec_result_free(&res);

    printf("  queryf: expect error for invalid parameter type\n");
    CqlArg invalid_arg = { .type = (CqlArgType)99 };
    rows = cql_db_queryf(db, "select ?", invalid_arg, DB_END());
    expect_err("queryf invalid arg type", rows.err, "invalid parameter type");
    cql_rows_free(&rows);

    printf("  insertf: expect error for invalid parameter type\n");
    res = cql_insertf(db, "insert into users(id) values (?)", invalid_arg, DB_END());
    expect_err("insertf invalid arg type", res.err, "invalid parameter type");
    cql_exec_result_free(&res);

    printf("  queryf: expect error for NULL db handle\n");
    rows = cql_db_queryf(NULL, "select 1", DB_END());
    expect_err("queryf NULL db", rows.err, "invalid db handle");
    cql_rows_free(&rows);

    printf("  insertf: expect error for NULL db handle\n");
    res = cql_insertf(NULL, "insert into users(id) values (?)", DB_INT(1), DB_END());
    expect_err("insertf NULL db", res.err, "invalid db handle");
    cql_exec_result_free(&res);

    sqlite3_close(db);
    printf("%s\n", failed ? "Some tests failed." : "All tests passed.");
    return failed ? 1 : 0;
}
