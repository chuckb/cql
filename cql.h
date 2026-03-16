/*
   cql.h - minimal embedded SQL helpers for SQLite (single-header)
   Run a parameterized query and get back rows with minimal ceremony.

   USAGE:
     #define CQL_IMPLEMENTATION
     #include "cql.h"

   Do the above in exactly one .c file. In other files, just #include "cql.h".

   REQUIREMENTS:
     - C99 or later
     - SQLite3 (include <sqlite3.h> before cql.h, or ensure it's on the include path)
     - stdlib.h, string.h, stdarg.h, stdint.h (included below if not already)

   OPTIONS (define before including):
     CQL_IMPLEMENTATION  - generate implementation in this translation unit
     CQL_STATIC          - use static linkage for the implementation (default: extern)

   API:
     CqlRows cql_db_queryf(sqlite3 *db, const char *sql, ...);
       - Execute a prepared statement with ? parameters. Variadic args are CqlArg,
         terminated with DB_END(). Returns a CqlRows struct; check rows.err for failure.
     void cql_rows_free(CqlRows *r);
       - Free all memory owned by a CqlRows value. Call when done with results.
     CqlExecResult cql_insertf(sqlite3 *db, const char *sql, ...);
       - Execute an INSERT with ? parameters. Same variadic CqlArg + DB_END().
         Returns CqlExecResult; check .err for failure; .last_insert_rowid and .changes on success.
     CqlExecResult cql_deletef(sqlite3 *db, const char *sql, ...);
       - Execute a DELETE with ? parameters. Same variadic CqlArg + DB_END().
         Returns CqlExecResult; check .err for failure; .changes on success.
     CqlExecResult cql_updatef(sqlite3 *db, const char *sql, ...);
       - Execute an UPDATE with ? parameters. Same variadic CqlArg + DB_END().
         Returns CqlExecResult; check .err for failure; .changes on success.
     void cql_exec_result_free(CqlExecResult *r);
       - Free .err owned by a CqlExecResult. Call when done.
     CqlExecResult cql_bulk_insertf(sqlite3 *db, const char *sql, const CqlRows *rows);
       - Insert all rows from rows into the table. SQL uses ? (positional) or :name (named).
         Positional: rows->ncols must match parameter count; columns bound by index.
         Named: rows->col_names must match parameter names; columns bound by name.
         Returns CqlExecResult; .changes is total rows inserted.

   Parameter/result types: CqlArg (DB_INT, DB_DBL, DB_TEXT, DB_BLOB, DB_NULL, DB_END),
   CqlValue (in CqlRow), CqlRow, CqlRows (nrows, ncols, col_names, rows, err),
   CqlExecResult (err, last_insert_rowid, changes).

   Copyright (c) 2025 Charles Benedict Jr.
   SPDX-License-Identifier: MIT
   See LICENSE file for full terms.
*/

#ifndef CQL_H_INCLUDED
#define CQL_H_INCLUDED

#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
   Dependencies: ensure sqlite3 is on the include path (e.g. -I vendor).
   */
#include <sqlite3.h>

/* ---------------------------------------------------------------------------
   Public types
   */

typedef enum {
    DB_ARG_END = 0,
    DB_ARG_NULL,
    DB_ARG_INT64,
    DB_ARG_DOUBLE,
    DB_ARG_TEXT,
    DB_ARG_BLOB
} CqlArgType;

typedef struct {
    CqlArgType type;
    union {
        int64_t i64;
        double f64;
        const char *text;
        struct {
            const void *ptr;
            int len;
        } blob;
    } as;
} CqlArg;

typedef enum {
    DB_VAL_NULL = 0,
    DB_VAL_INT64,
    DB_VAL_DOUBLE,
    DB_VAL_TEXT,
    DB_VAL_BLOB
} CqlValueType;

typedef struct {
    CqlValueType type;
    union {
        int64_t i64;
        double f64;
        struct {
            char *ptr;
            int len;   /* bytes excluding trailing NUL */
        } text;
        struct {
            void *ptr;
            int len;
        } blob;
    } as;
} CqlValue;

typedef struct {
    int ncols;
    CqlValue *cols;
} CqlRow;

typedef struct {
    int nrows;
    int ncols;
    char **col_names;   /* length ncols */
    CqlRow *rows;        /* length nrows */
    char *err;          /* NULL on success */
} CqlRows;

typedef struct {
    char *err;           /* NULL on success */
    int64_t last_insert_rowid;
    int changes;
} CqlExecResult;

/* Convenience constructors for CqlArg (terminate with DB_END()) */
#define DB_END()    ((CqlArg){ .type = DB_ARG_END })
#define DB_NULL()   ((CqlArg){ .type = DB_ARG_NULL })
#define DB_INT(v)   ((CqlArg){ .type = DB_ARG_INT64,  .as.i64 = (int64_t)(v) })
#define DB_DBL(v)   ((CqlArg){ .type = DB_ARG_DOUBLE, .as.f64 = (double)(v) })
#define DB_TEXT(v)  ((CqlArg){ .type = DB_ARG_TEXT,   .as.text = (v) })
#define DB_BLOB(p,n) ((CqlArg){ .type = DB_ARG_BLOB, .as.blob = { (p), (n) } })

/* Public API (CQL_STATIC => static linkage for single-TU use) */
#ifdef CQL_STATIC
#  define CQL_DEF static
#else
#  define CQL_DEF extern
#endif

CQL_DEF CqlRows cql_db_queryf(sqlite3 *db, const char *sql, ...);
CQL_DEF void cql_rows_free(CqlRows *r);
CQL_DEF CqlExecResult cql_insertf(sqlite3 *db, const char *sql, ...);
CQL_DEF CqlExecResult cql_deletef(sqlite3 *db, const char *sql, ...);
CQL_DEF CqlExecResult cql_updatef(sqlite3 *db, const char *sql, ...);
CQL_DEF CqlExecResult cql_bulk_insertf(sqlite3 *db, const char *sql, const CqlRows *rows);
CQL_DEF void cql_exec_result_free(CqlExecResult *r);

#undef CQL_DEF

/* ---------------------------------------------------------------------------
   Implementation
   */

#ifdef CQL_IMPLEMENTATION

#ifndef CQL_STATIC
#  define CQL_DEF
#else
#  define CQL_DEF static
#endif

static char *cql_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n + 1);
    return p;
}

static void cql_rows_init(CqlRows *r) {
    memset(r, 0, sizeof(*r));
}

static int cql_rows_set_error(CqlRows *r, const char *msg) {
    r->err = cql_strdup(msg ? msg : "unknown error");
    return -1;
}

static int cql_rows_set_sqlite_error(CqlRows *r, sqlite3 *db) {
    return cql_rows_set_error(r, sqlite3_errmsg(db));
}

static void cql_exec_result_set_error(CqlExecResult *r, const char *msg) {
    r->err = cql_strdup(msg ? msg : "unknown error");
}

static int cql_bind_one(sqlite3_stmt *stmt, int idx, CqlArg arg) {
    switch (arg.type) {
        case DB_ARG_NULL:
            return sqlite3_bind_null(stmt, idx);
        case DB_ARG_INT64:
            return sqlite3_bind_int64(stmt, idx, (sqlite3_int64)arg.as.i64);
        case DB_ARG_DOUBLE:
            return sqlite3_bind_double(stmt, idx, arg.as.f64);
        case DB_ARG_TEXT:
            return sqlite3_bind_text(stmt, idx, arg.as.text, -1, SQLITE_TRANSIENT);
        case DB_ARG_BLOB:
            return sqlite3_bind_blob(stmt, idx, arg.as.blob.ptr, arg.as.blob.len, SQLITE_TRANSIENT);
        default:
            return SQLITE_MISUSE;
    }
}

static int cql_bind_value(sqlite3_stmt *stmt, int idx, const CqlValue *v) {
    switch (v->type) {
        case DB_VAL_NULL:
            return sqlite3_bind_null(stmt, idx);
        case DB_VAL_INT64:
            return sqlite3_bind_int64(stmt, idx, (sqlite3_int64)v->as.i64);
        case DB_VAL_DOUBLE:
            return sqlite3_bind_double(stmt, idx, v->as.f64);
        case DB_VAL_TEXT:
            return sqlite3_bind_text(stmt, idx, v->as.text.ptr, v->as.text.len, SQLITE_TRANSIENT);
        case DB_VAL_BLOB:
            return sqlite3_bind_blob(stmt, idx, v->as.blob.ptr, v->as.blob.len, SQLITE_TRANSIENT);
        default:
            return SQLITE_MISUSE;
    }
}

static int cql_append_row(CqlRows *out, CqlRow *row) {
    CqlRow *new_rows = (CqlRow *)realloc(out->rows, sizeof(CqlRow) * (out->nrows + 1));
    if (!new_rows) return -1;
    out->rows = new_rows;
    out->rows[out->nrows++] = *row;
    return 0;
}

CQL_DEF void cql_rows_free(CqlRows *r) {
    if (!r) return;
    if (r->col_names) {
        for (int i = 0; i < r->ncols; i++)
            free(r->col_names[i]);
        free(r->col_names);
    }
    if (r->rows) {
        for (int i = 0; i < r->nrows; i++) {
            CqlRow *row = &r->rows[i];
            for (int j = 0; j < row->ncols; j++) {
                CqlValue *v = &row->cols[j];
                if (v->type == DB_VAL_TEXT) free(v->as.text.ptr);
                if (v->type == DB_VAL_BLOB) free(v->as.blob.ptr);
            }
            free(row->cols);
        }
        free(r->rows);
    }
    free(r->err);
    cql_rows_init(r);
}

CQL_DEF CqlRows cql_db_queryf(sqlite3 *db, const char *sql, ...) {
    CqlRows out;
    cql_rows_init(&out);

    if (!db) {
        cql_rows_set_error(&out, "invalid db handle");
        return out;
    }

    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        cql_rows_set_sqlite_error(&out, db);
        return out;
    }

    CqlArg *args = NULL;
    int nargs = 0;
    va_list ap;
    va_start(ap, sql);
    for (;;) {
        CqlArg arg = va_arg(ap, CqlArg);
        if (arg.type == DB_ARG_END) break;
        CqlArg *new_args = (CqlArg *)realloc(args, sizeof(CqlArg) * (nargs + 1));
        if (!new_args) {
            va_end(ap);
            free(args);
            sqlite3_finalize(stmt);
            cql_rows_set_error(&out, "out of memory");
            return out;
        }
        args = new_args;
        args[nargs++] = arg;
    }
    va_end(ap);

    int expected = sqlite3_bind_parameter_count(stmt);
    if (expected != nargs) {
        free(args);
        sqlite3_finalize(stmt);
        cql_rows_set_error(&out, "parameter count mismatch");
        return out;
    }

    for (int i = 0; i < nargs; i++) {
        rc = cql_bind_one(stmt, i + 1, args[i]);
        if (rc != SQLITE_OK) {
            free(args);
            sqlite3_finalize(stmt);
            if (rc == SQLITE_MISUSE)
                cql_rows_set_error(&out, "invalid parameter type");
            else
                cql_rows_set_sqlite_error(&out, db);
            return out;
        }
    }
    free(args);

    out.ncols = sqlite3_column_count(stmt);
    if (out.ncols > 0) {
        out.col_names = (char **)calloc((size_t)out.ncols, sizeof(char *));
        if (!out.col_names) {
            sqlite3_finalize(stmt);
            cql_rows_set_error(&out, "out of memory");
            return out;
        }
        for (int i = 0; i < out.ncols; i++) {
            const char *name = sqlite3_column_name(stmt, i);
            out.col_names[i] = cql_strdup(name ? name : "");
            if (!out.col_names[i]) {
                sqlite3_finalize(stmt);
                cql_rows_free(&out);
                cql_rows_set_error(&out, "out of memory");
                return out;
            }
        }
    }

    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        CqlRow row;
        row.ncols = out.ncols;
        row.cols = (CqlValue *)calloc((size_t)row.ncols, sizeof(CqlValue));
        if (!row.cols) {
            sqlite3_finalize(stmt);
            cql_rows_free(&out);
            cql_rows_set_error(&out, "out of memory");
            return out;
        }

        for (int i = 0; i < row.ncols; i++) {
            int t = sqlite3_column_type(stmt, i);
            switch (t) {
                case SQLITE_NULL:
                    row.cols[i].type = DB_VAL_NULL;
                    break;
                case SQLITE_INTEGER:
                    row.cols[i].type = DB_VAL_INT64;
                    row.cols[i].as.i64 = (int64_t)sqlite3_column_int64(stmt, i);
                    break;
                case SQLITE_FLOAT:
                    row.cols[i].type = DB_VAL_DOUBLE;
                    row.cols[i].as.f64 = sqlite3_column_double(stmt, i);
                    break;
                case SQLITE_TEXT: {
                    const unsigned char *p = sqlite3_column_text(stmt, i);
                    int n = sqlite3_column_bytes(stmt, i);
                    char *copy = (char *)malloc((size_t)n + 1);
                    if (!copy) {
                        free(row.cols);
                        sqlite3_finalize(stmt);
                        cql_rows_free(&out);
                        cql_rows_set_error(&out, "out of memory");
                        return out;
                    }
                    memcpy(copy, p, (size_t)n);
                    copy[n] = '\0';
                    row.cols[i].type = DB_VAL_TEXT;
                    row.cols[i].as.text.ptr = copy;
                    row.cols[i].as.text.len = n;
                    break;
                }
                case SQLITE_BLOB: {
                    const void *p = sqlite3_column_blob(stmt, i);
                    int n = sqlite3_column_bytes(stmt, i);
                    void *copy = NULL;
                    if (n > 0) {
                        copy = malloc((size_t)n);
                        if (!copy) {
                            free(row.cols);
                            sqlite3_finalize(stmt);
                            cql_rows_free(&out);
                            cql_rows_set_error(&out, "out of memory");
                            return out;
                        }
                        memcpy(copy, p, (size_t)n);
                    }
                    row.cols[i].type = DB_VAL_BLOB;
                    row.cols[i].as.blob.ptr = copy;
                    row.cols[i].as.blob.len = n;
                    break;
                }
                default:
                    free(row.cols);
                    sqlite3_finalize(stmt);
                    cql_rows_free(&out);
                    cql_rows_set_error(&out, "unexpected SQLite column type");
                    return out;
            }
        }

        if (cql_append_row(&out, &row) != 0) {
            for (int i = 0; i < row.ncols; i++) {
                if (row.cols[i].type == DB_VAL_TEXT) free(row.cols[i].as.text.ptr);
                if (row.cols[i].type == DB_VAL_BLOB) free(row.cols[i].as.blob.ptr);
            }
            free(row.cols);
            sqlite3_finalize(stmt);
            cql_rows_free(&out);
            cql_rows_set_error(&out, "out of memory");
            return out;
        }
    }

    if (rc != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        cql_rows_free(&out);
        cql_rows_set_sqlite_error(&out, db);
        return out;
    }

    sqlite3_finalize(stmt);
    return out;
}

CQL_DEF void cql_exec_result_free(CqlExecResult *r) {
    if (!r) return;
    free(r->err);
    r->err = NULL;
    r->last_insert_rowid = 0;
    r->changes = 0;
}

static CqlExecResult cql_exec_no_rows(sqlite3 *db, const char *sql, va_list ap) {
    CqlExecResult result = { 0 };

    if (!db) {
        cql_exec_result_set_error(&result, "invalid db handle");
        return result;
    }

    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        cql_exec_result_set_error(&result, sqlite3_errmsg(db));
        return result;
    }

    CqlArg *args = NULL;
    int nargs = 0;
    for (;;) {
        CqlArg arg = va_arg(ap, CqlArg);
        if (arg.type == DB_ARG_END) break;
        CqlArg *new_args = (CqlArg *)realloc(args, sizeof(CqlArg) * (nargs + 1));
        if (!new_args) {
            free(args);
            sqlite3_finalize(stmt);
            cql_exec_result_set_error(&result, "out of memory");
            return result;
        }
        args = new_args;
        args[nargs++] = arg;
    }

    int expected = sqlite3_bind_parameter_count(stmt);
    if (expected != nargs) {
        free(args);
        sqlite3_finalize(stmt);
        cql_exec_result_set_error(&result, "parameter count mismatch");
        return result;
    }

    for (int i = 0; i < nargs; i++) {
        rc = cql_bind_one(stmt, i + 1, args[i]);
        if (rc != SQLITE_OK) {
            free(args);
            sqlite3_finalize(stmt);
            if (rc == SQLITE_MISUSE)
                cql_exec_result_set_error(&result, "invalid parameter type");
            else
                cql_exec_result_set_error(&result, sqlite3_errmsg(db));
            return result;
        }
    }
    free(args);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        cql_exec_result_set_error(&result, sqlite3_errmsg(db));
        return result;
    }

    result.last_insert_rowid = sqlite3_last_insert_rowid(db);
    result.changes = sqlite3_changes(db);
    sqlite3_finalize(stmt);
    return result;
}

CQL_DEF CqlExecResult cql_insertf(sqlite3 *db, const char *sql, ...) {
    va_list ap;
    va_start(ap, sql);
    CqlExecResult result = cql_exec_no_rows(db, sql, ap);
    va_end(ap);
    return result;
}

CQL_DEF CqlExecResult cql_deletef(sqlite3 *db, const char *sql, ...) {
    va_list ap;
    va_start(ap, sql);
    CqlExecResult result = cql_exec_no_rows(db, sql, ap);
    va_end(ap);
    return result;
}

CQL_DEF CqlExecResult cql_updatef(sqlite3 *db, const char *sql, ...) {
    va_list ap;
    va_start(ap, sql);
    CqlExecResult result = cql_exec_no_rows(db, sql, ap);
    va_end(ap);
    return result;
}

CQL_DEF CqlExecResult cql_bulk_insertf(sqlite3 *db, const char *sql, const CqlRows *rows) {
    CqlExecResult result = { 0 };

    if (!db) {
        cql_exec_result_set_error(&result, "invalid db handle");
        return result;
    }
    if (!rows) {
        cql_exec_result_set_error(&result, "invalid rows");
        return result;
    }

    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        cql_exec_result_set_error(&result, sqlite3_errmsg(db));
        return result;
    }

    int nparam = sqlite3_bind_parameter_count(stmt);
    int has_named = 0;
    for (int i = 1; i <= nparam; i++) {
        if (sqlite3_bind_parameter_name(stmt, i) != NULL) {
            has_named = 1;
            break;
        }
    }

    if (has_named) {
        if (!rows->col_names) {
            sqlite3_finalize(stmt);
            cql_exec_result_set_error(&result, "named parameters require col_names");
            return result;
        }
        for (int r = 0; r < rows->nrows; r++) {
            CqlRow *row = &rows->rows[r];
            for (int c = 0; c < rows->ncols; c++) {
                const char *name = rows->col_names[c];
                int idx = sqlite3_bind_parameter_index(stmt, name);
                if (idx == 0 && name && name[0] != ':' && name[0] != '@' && name[0] != '$') {
                    size_t len = strlen(name) + 2;
                    char *with_prefix = (char *)malloc(len);
                    if (with_prefix) {
                        with_prefix[0] = ':';
                        memcpy(with_prefix + 1, name, strlen(name) + 1);
                        idx = sqlite3_bind_parameter_index(stmt, with_prefix);
                        free(with_prefix);
                    }
                }
                if (idx == 0) {
                    sqlite3_finalize(stmt);
                    cql_exec_result_set_error(&result, "unknown parameter name");
                    return result;
                }
                rc = cql_bind_value(stmt, idx, &row->cols[c]);
                if (rc != SQLITE_OK) {
                    sqlite3_finalize(stmt);
                    if (rc == SQLITE_MISUSE)
                        cql_exec_result_set_error(&result, "invalid value type");
                    else
                        cql_exec_result_set_error(&result, sqlite3_errmsg(db));
                    return result;
                }
            }
            rc = sqlite3_step(stmt);
            if (rc != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                cql_exec_result_set_error(&result, sqlite3_errmsg(db));
                return result;
            }
            result.changes += sqlite3_changes(db);
            sqlite3_reset(stmt);
        }
    } else {
        if (rows->ncols != nparam) {
            sqlite3_finalize(stmt);
            cql_exec_result_set_error(&result, "parameter count mismatch");
            return result;
        }
        for (int r = 0; r < rows->nrows; r++) {
            CqlRow *row = &rows->rows[r];
            for (int c = 0; c < row->ncols; c++) {
                rc = cql_bind_value(stmt, c + 1, &row->cols[c]);
                if (rc != SQLITE_OK) {
                    sqlite3_finalize(stmt);
                    if (rc == SQLITE_MISUSE)
                        cql_exec_result_set_error(&result, "invalid value type");
                    else
                        cql_exec_result_set_error(&result, sqlite3_errmsg(db));
                    return result;
                }
            }
            rc = sqlite3_step(stmt);
            if (rc != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                cql_exec_result_set_error(&result, sqlite3_errmsg(db));
                return result;
            }
            result.changes += sqlite3_changes(db);
            sqlite3_reset(stmt);
        }
    }

    result.last_insert_rowid = sqlite3_last_insert_rowid(db);
    sqlite3_finalize(stmt);
    return result;
}

#  undef CQL_DEF
#endif /* CQL_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif

#endif /* CQL_H_INCLUDED */
