#include "Store.h"
#include <winsqlite/winsqlite3.h>

namespace tools {
namespace {
struct Query {
    sqlite3_stmt* stmt = nullptr;
    Query(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr); }
    ~Query() { sqlite3_finalize(stmt); }
    void bind(int i, int64_t n) { sqlite3_bind_int64(stmt, i, n); }
    void bind(int i, const std::string& s) { sqlite3_bind_text(stmt, i, s.data(), int(s.size()), SQLITE_TRANSIENT); }
    std::string str(int i) const {
        auto p = sqlite3_column_type(stmt, i) == SQLITE_BLOB
            ? static_cast<const char*>(sqlite3_column_blob(stmt, i))
            : reinterpret_cast<const char*>(sqlite3_column_text(stmt, i));
        return p ? std::string(p, sqlite3_column_bytes(stmt, i)) : std::string{};
    }
    bool done() { return stmt && sqlite3_step(stmt) == SQLITE_DONE; }
    bool row() { return stmt && sqlite3_step(stmt) == SQLITE_ROW; }
};
}

Store::~Store() { if (db) sqlite3_close(db); }
bool Store::open(const wchar_t* path) {
    if (sqlite3_open16(path, &db) != SQLITE_OK) return false;
    return sqlite3_exec(db, "PRAGMA secure_delete=ON; CREATE TABLE IF NOT EXISTS items("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,page INTEGER,body TEXT,marked INTEGER DEFAULT 0,"
        "format INTEGER,detail TEXT DEFAULT '',payload BLOB);", nullptr, nullptr, nullptr) == SQLITE_OK;
}
std::vector<Item> Store::list(Page page) const {
    Query q(db, "SELECT id,body,marked,format,detail FROM items WHERE page=? ORDER BY marked DESC,id DESC");
    q.bind(1, int(page));
    std::vector<Item> out;
    while (q.row()) out.push_back({sqlite3_column_int64(q.stmt, 0), q.str(1),
        sqlite3_column_int(q.stmt, 2) != 0, sqlite3_column_int(q.stmt, 3), q.str(4)});
    return out;
}

int64_t Store::add(Page page, const std::string& text, int format, const std::string& blob) {
    if (page == Page::color || page == Page::history || page == Page::launch || page == Page::server) {
        Query existing(db, "SELECT id FROM items WHERE page=? AND body=? AND format=? AND payload=?");
        existing.bind(1, int(page)); existing.bind(2, text); existing.bind(3, format);
        sqlite3_bind_blob(existing.stmt, 4, blob.data(), int(blob.size()), SQLITE_TRANSIENT);
        if (existing.row()) {
            auto id = sqlite3_column_int64(existing.stmt, 0);
            Query next(db, "SELECT max(id)+1 FROM items");
            if (!next.row()) return id;
            auto newId = sqlite3_column_int64(next.stmt, 0);
            Query bump(db, "UPDATE items SET id=? WHERE id=?");
            bump.bind(1, newId); bump.bind(2, id);
            return bump.done() ? newId : id;
        }
    }
    Query q(db, "INSERT INTO items(page,body,format,payload) VALUES(?,?,?,?)");
    q.bind(1, int(page)); q.bind(2, text); q.bind(3, format);
    sqlite3_bind_blob(q.stmt, 4, blob.data(), int(blob.size()), SQLITE_TRANSIENT);
    if (!q.done()) return 0;
    auto id = sqlite3_last_insert_rowid(db);
    if (page == Page::history || page == Page::color) {
        Query trim(db, "DELETE FROM items WHERE id IN (SELECT id FROM items WHERE page=? AND marked=0 ORDER BY id DESC LIMIT -1 OFFSET 50)");
        trim.bind(1, int(page));
        trim.done();
    }
    return id;
}

bool Store::update(const Item& item) {
    Query q(db, "UPDATE items SET body=?,marked=?,detail=? WHERE id=?");
    q.bind(1, item.text); q.bind(2, item.marked); q.bind(3, item.detail); q.bind(4, item.id);
    return q.done();
}
bool Store::updateConfig(const Item& item, int format, const std::string& blob) {
    Query q(db, "UPDATE items SET body=?,marked=?,format=?,detail=?,payload=? WHERE id=?");
    q.bind(1, item.text); q.bind(2, item.marked); q.bind(3, format); q.bind(4, item.detail);
    sqlite3_bind_blob(q.stmt, 5, blob.data(), int(blob.size()), SQLITE_TRANSIENT); q.bind(6, item.id);
    return q.done();
}
bool Store::remove(int64_t id) {
    Query q(db, "DELETE FROM items WHERE id=?");
    q.bind(1, id);
    return q.done();
}
bool Store::clear(Page page) {
    Query q(db, "DELETE FROM items WHERE page=? AND marked=0");
    q.bind(1, int(page));
    return q.done();
}
std::string Store::payload(int64_t id) const {
    Query q(db, "SELECT payload FROM items WHERE id=?");
    q.bind(1, id);
    return q.row() ? q.str(0) : std::string{};
}
bool Store::recording() const { return !list(Page::settings).empty(); }
bool Store::setRecording(bool on) {
    if (recording() == on) return true;
    return on ? add(Page::settings, "clipboard") != 0 : clear(Page::settings);
}
}
