/*
 * smsdb.c - insert a received SMS into the stock U8+ SMS database and keep
 *           only the newest N rows.
 *
 * Copyright (c) 2026 Ericanymouse
 * SPDX-License-Identifier: MIT
 *
 * Built as /mnt/userdata/ims/smsdb.so and used by the separately supplied
 * IMS engine through LD_PRELOAD. See helpers/README.md for the interface.
 */
#include <sqlite3.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#ifndef SMSDB_PATH
#define SMSDB_PATH "/mnt/userdata/etc_rw/sms.db"
#endif
#ifndef SMSDB_KEEP_MAX
#define SMSDB_KEEP_MAX 100
#endif

#define SMSDB_STR_(x) #x
#define SMSDB_STR(x) SMSDB_STR_(x)

static char input_buf[8192];

static const char trim_sql[] =
    "DELETE FROM sms WHERE id NOT IN "
    "(SELECT id FROM sms ORDER BY id DESC LIMIT "
    SMSDB_STR(SMSDB_KEEP_MAX) ")";

static size_t slen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static void emit(const char *s)
{
    (void)write(2, s, slen(s));
}

static void emit_err(const char *s, const char *detail)
{
    emit(s);
    if (detail) emit(detail);
    emit("\n");
}

static int days_from_civil(int y, unsigned m, unsigned d)
{
    int era;
    unsigned yoe, doy, doe;
    unsigned m2;

    y -= (m <= 2);
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    m2 = m > 2 ? m - 3U : m + 9U;
    doy = (153U * m2 + 2U) / 5U + d - 1U;
    doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return era * 146097 + (int)doe - 719468;
}

static int digits(const char *s, int pos, int n, int *out)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[pos + i];
        if (c < '0' || c > '9') return -1;
        v = v * 10 + (c - '0');
    }
    *out = v;
    return 0;
}

static int parse_ts(const char *s, int *yy, int *mo, int *dd,
                    int *hh, int *mi, int *ss)
{
    if (slen(s) < 19) return -1;
    if (s[4] != '-' || s[7] != '-' || s[10] != ' ' ||
        s[13] != ':' || s[16] != ':') return -1;
    if (digits(s, 0, 4, yy) || digits(s, 5, 2, mo) || digits(s, 8, 2, dd) ||
        digits(s, 11, 2, hh) || digits(s, 14, 2, mi) || digits(s, 17, 2, ss))
        return -1;
    if (*mo < 1 || *mo > 12 || *dd < 1 || *dd > 31 ||
        *hh < 0 || *hh > 23 || *mi < 0 || *mi > 59 || *ss < 0 || *ss > 59)
        return -1;
    return 0;
}

static void two(char out[3], int v)
{
    out[0] = (char)('0' + (v / 10) % 10);
    out[1] = (char)('0' + v % 10);
    out[2] = 0;
}

static void bind_text(sqlite3_stmt *st, int idx, const char *s)
{
    (void)sqlite3_bind_text(st, idx, s, -1, SQLITE_TRANSIENT);
}

__attribute__((constructor)) static void smsdb_init(void)
{
    ssize_t total = 0;
    char *p, *nul, *sender, *ts, *text;
    size_t rem;
    int y, mo, d, h, mi, s;
    int days, mktime;
    char ys[3], mos[3], ds[3], hs[3], mis[3], ss[3];
    const char *tpdcs;
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int rc;

    for (;;) {
        ssize_t n = read(0, input_buf + total, sizeof(input_buf) - 1 - (size_t)total);
        if (n > 0) {
            total += n;
            if ((size_t)total >= sizeof(input_buf) - 1) break;
            continue;
        }
        break;
    }
    if (total <= 0) {
        emit("smsdb: empty stdin\n");
        _exit(1);
    }
    input_buf[total] = 0;
    p = input_buf;
    rem = (size_t)total;
    nul = memchr(p, 0, rem);
    if (!nul) { emit("smsdb: malformed record\n"); _exit(1); }
    *nul = 0;
    sender = p;
    p = nul + 1;
    rem = (size_t)total - (size_t)(p - input_buf);
    nul = memchr(p, 0, rem);
    if (!nul) { emit("smsdb: malformed record\n"); _exit(1); }
    *nul = 0;
    ts = p;
    text = nul + 1;

    if (parse_ts(ts, &y, &mo, &d, &h, &mi, &s) != 0) {
        emit_err("smsdb: bad timestamp: ", ts);
        _exit(1);
    }
    days = days_from_civil(y, (unsigned)mo, (unsigned)d);
    mktime = days * 86400 + h * 3600 + mi * 60 + s - 8 * 3600;
    two(ys, y % 100);
    two(mos, mo);
    two(ds, d);
    two(hs, h);
    two(mis, mi);
    two(ss, s);
    tpdcs = "0";
    for (const unsigned char *q = (const unsigned char *)text; *q; q++) {
        if (*q >= 0x80) { tpdcs = "8"; break; }
    }
    if (sqlite3_open(SMSDB_PATH, &db) != SQLITE_OK) {
        emit_err("smsdb: open failed: ", db ? sqlite3_errmsg(db) : "?");
        if (db) sqlite3_close(db);
        _exit(1);
    }
    sqlite3_busy_timeout(db, 2000);

    rc = sqlite3_prepare_v2(db,
        "SELECT 1 FROM sms WHERE Mem_Store='nv' AND Number=? AND Content=? "
        "AND Year=? AND Month=? AND Day=? AND Hour=? AND Minute=? AND Second=? LIMIT 1",
        -1, &st, NULL);
    if (rc != SQLITE_OK) {
        emit_err("smsdb: prepare select: ", sqlite3_errmsg(db));
        sqlite3_close(db);
        _exit(1);
    }
    bind_text(st, 1, sender);
    bind_text(st, 2, text);
    bind_text(st, 3, ys);
    bind_text(st, 4, mos);
    bind_text(st, 5, ds);
    bind_text(st, 6, hs);
    bind_text(st, 7, mis);
    bind_text(st, 8, ss);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    st = NULL;
    if (rc == SQLITE_ROW) {
        sqlite3_close(db);
        emit("smsdb: duplicate skipped\n");
        _exit(0);
    }
    if (rc != SQLITE_DONE) {
        emit_err("smsdb: select step: ", sqlite3_errmsg(db));
        sqlite3_close(db);
        _exit(1);
    }

    rc = sqlite3_prepare_v2(db,
        "INSERT INTO sms(ind,Mem_Store,Tag,Number,Cc_Sms,Cc_Ref,Cc_Total,Cc_Seq,"
        "Tp_Dcs,Msg_Ref,Content,Sms_Report_Recived,Draft_Group_Id,Year,Month,Day,"
        "Hour,Minute,Second,TimeZone,Mktime,DisplayMode) "
        "VALUES('0','nv','1',?, '0','0','0','0', ?, '0', ?, '0','', "
        "?,?,?,?,?,?, '+32', ?, '0')",
        -1, &st, NULL);
    if (rc != SQLITE_OK) {
        emit_err("smsdb: prepare insert: ", sqlite3_errmsg(db));
        sqlite3_close(db);
        _exit(1);
    }
    bind_text(st, 1, sender);
    bind_text(st, 2, tpdcs);
    bind_text(st, 3, text);
    bind_text(st, 4, ys);
    bind_text(st, 5, mos);
    bind_text(st, 6, ds);
    bind_text(st, 7, hs);
    bind_text(st, 8, mis);
    bind_text(st, 9, ss);
    (void)sqlite3_bind_int(st, 10, mktime);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    st = NULL;
    if (rc != SQLITE_DONE) {
        emit_err("smsdb: insert step: ", sqlite3_errmsg(db));
        sqlite3_close(db);
        _exit(1);
    }
    if (sqlite3_exec(db, trim_sql, NULL, NULL, NULL) != SQLITE_OK) {
        emit_err("smsdb: trim failed: ", sqlite3_errmsg(db));
        sqlite3_close(db);
        _exit(1);
    }
    sqlite3_close(db);
    emit("smsdb: inserted\n");
    _exit(0);
}
