// The SQLite side of Strata: everything here is plain C API calls with prepared statements.
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

#include <chrono>

#include "strata.h"

namespace strata {

namespace {

// Owns a prepared statement and finalizes it when leaving the scope.
class Statement {
public:
    Statement(sqlite3* db, const std::string& sql) { sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt_, nullptr); }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    sqlite3_stmt* get() const { return stmt_; }
    bool ok() const { return stmt_ != nullptr; }
    bool step() { return stmt_ != nullptr && sqlite3_step(stmt_) == SQLITE_ROW; }
    std::string text(int column) const {
        const unsigned char* value = sqlite3_column_text(stmt_, column);
        return value != nullptr ? reinterpret_cast<const char*>(value) : "";
    }
    long long integer(int column) const { return sqlite3_column_int64(stmt_, column); }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

Cell readCell(sqlite3_stmt* stmt, int column) {
    Cell cell;
    cell.type = sqlite3_column_type(stmt, column);
    switch (cell.type) {
        case SQLITE_NULL: break;
        case SQLITE_BLOB: {
            const auto* data = static_cast<const unsigned char*>(sqlite3_column_blob(stmt, column));
            cell.blobSize = static_cast<size_t>(sqlite3_column_bytes(stmt, column));
            static const char digits[] = "0123456789abcdef";
            for (size_t i = 0; i < cell.blobSize && i < 24; i++) {
                cell.text += digits[data[i] >> 4];
                cell.text += digits[data[i] & 15];
            }
            if (cell.blobSize > 24) cell.text += "...";
            break;
        }
        default: {
            const unsigned char* text = sqlite3_column_text(stmt, column);
            int size = sqlite3_column_bytes(stmt, column);
            if (text != nullptr) cell.text.assign(reinterpret_cast<const char*>(text), static_cast<size_t>(size));
            break;
        }
    }
    return cell;
}

// Steps a statement to the end, keeping at most maxRows rows in `result`.
int collectRows(sqlite3_stmt* stmt, Result& result, size_t maxRows) {
    int columns = sqlite3_column_count(stmt);
    if (columns > 0) {
        result.columns.clear();
        result.rows.clear();
        result.truncated = false;
        result.returnedRows = true;
        for (int i = 0; i < columns; i++) {
            const char* name = sqlite3_column_name(stmt, i);
            result.columns.emplace_back(name != nullptr ? name : "?");
        }
    }
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (result.rows.size() >= maxRows) {
            result.truncated = true;
            continue;  // still step to the end, so writes in RETURNING statements complete
        }
        std::vector<Cell> row;
        row.reserve(static_cast<size_t>(columns));
        for (int i = 0; i < columns; i++) row.push_back(readCell(stmt, i));
        result.rows.push_back(std::move(row));
    }
    return rc;
}

}  // namespace

Database::~Database() { close(); }

bool Database::open(const std::string& path, bool writable, std::string& error) {
    close();
    if (!writable && !isSqliteFile(path)) {
        error = "Not a SQLite 3 database (the file does not start with \"SQLite format 3\").";
        return false;
    }
    int flags = (writable ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY) | SQLITE_OPEN_FULLMUTEX;
    int rc = sqlite3_open_v2(path.c_str(), &db_, flags, nullptr);
    if (rc != SQLITE_OK) {
        error = db_ != nullptr ? sqlite3_errmsg(db_) : sqlite3_errstr(rc);
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    sqlite3_busy_timeout(db_, 2000);  // another app holding a lock: wait a little, then report it
    sqlite3_extended_result_codes(db_, 1);
    // A quick read proves the file is a database and the key or format is not unknown.
    char* message = nullptr;
    if (sqlite3_exec(db_, "SELECT count(*) FROM sqlite_schema", nullptr, nullptr, &message) != SQLITE_OK) {
        error = message != nullptr ? message : "cannot read the schema";
        sqlite3_free(message);
        close();
        return false;
    }
    path_ = path;
    writable_ = writable;
    return true;
}

void Database::close() {
    if (db_ != nullptr) sqlite3_close_v2(db_);
    db_ = nullptr;
    writable_ = false;
}

std::vector<SchemaObject> Database::schema() {
    std::vector<SchemaObject> objects;
    if (db_ == nullptr) return objects;
    Statement list(db_, "SELECT type, name, tbl_name, coalesce(sql, '') FROM sqlite_schema "
                        "ORDER BY CASE type WHEN 'table' THEN 0 WHEN 'view' THEN 1 WHEN 'index' THEN 2 ELSE 3 END, name");
    while (list.step()) {
        SchemaObject object;
        object.type = list.text(0);
        object.name = list.text(1);
        object.table = list.text(2);
        object.sql = list.text(3);
        objects.push_back(std::move(object));
    }
    for (SchemaObject& object : objects) {
        if (object.type != "table" && object.type != "view") continue;
        const std::string quoted = quoteIdentifier(object.name);
        object.virtualTable = object.sql.rfind("CREATE VIRTUAL", 0) == 0;
        // table_xinfo also lists generated columns, marked hidden.
        Statement columns(db_, "SELECT cid, name, type, \"notnull\", coalesce(dflt_value, ''), pk, hidden FROM pragma_table_xinfo(?1)");
        if (columns.ok()) {
            sqlite3_bind_text(columns.get(), 1, object.name.c_str(), -1, SQLITE_TRANSIENT);
            while (columns.step()) {
                Column c;
                c.cid = static_cast<int>(columns.integer(0));
                c.name = columns.text(1);
                c.type = columns.text(2);
                c.notNull = columns.integer(3) != 0;
                c.defaultValue = columns.text(4);
                c.primaryKey = static_cast<int>(columns.integer(5));
                c.hidden = columns.integer(6) != 0;
                object.columns.push_back(std::move(c));
            }
        }
        if (object.type != "table") continue;
        Statement table(db_, "SELECT wr, strict FROM pragma_table_list WHERE name = ?1 AND schema = 'main'");
        if (table.ok()) {
            sqlite3_bind_text(table.get(), 1, object.name.c_str(), -1, SQLITE_TRANSIENT);
            if (table.step()) {
                object.withoutRowid = table.integer(0) != 0;
                object.strict = table.integer(1) != 0;
            }
        }
        Statement indexes(db_, "SELECT name, \"unique\", origin, partial FROM pragma_index_list(?1)");
        if (indexes.ok()) {
            sqlite3_bind_text(indexes.get(), 1, object.name.c_str(), -1, SQLITE_TRANSIENT);
            while (indexes.step()) {
                Index index;
                index.name = indexes.text(0);
                index.unique = indexes.integer(1) != 0;
                index.origin = indexes.text(2);
                index.partial = indexes.integer(3) != 0;
                Statement parts(db_, "SELECT coalesce(name, '<expression>') FROM pragma_index_info(?1) ORDER BY seqno");
                if (parts.ok()) {
                    sqlite3_bind_text(parts.get(), 1, index.name.c_str(), -1, SQLITE_TRANSIENT);
                    while (parts.step()) index.columns.push_back(parts.text(0));
                }
                object.indexes.push_back(std::move(index));
            }
        }
        Statement keys(db_, "SELECT \"from\", \"table\", coalesce(\"to\", ''), on_update, on_delete FROM pragma_foreign_key_list(?1)");
        if (keys.ok()) {
            sqlite3_bind_text(keys.get(), 1, object.name.c_str(), -1, SQLITE_TRANSIENT);
            while (keys.step()) object.foreignKeys.push_back({keys.text(0), keys.text(1), keys.text(2), keys.text(3), keys.text(4)});
        }
        if (!object.virtualTable) {
            Statement count(db_, "SELECT count(*) FROM " + quoted);
            if (count.step()) object.rows = count.integer(0);
        }
    }
    return objects;
}

Result Database::run(const std::string& sql, size_t maxRows) {
    Result result;
    if (db_ == nullptr) {
        result.error = "No database is open.";
        return result;
    }
    auto start = std::chrono::steady_clock::now();
    const char* tail = sql.c_str();
    const char* begin = tail;
    long long changesBefore = sqlite3_total_changes64(db_);
    while (tail != nullptr && *tail != '\0') {
        sqlite3_stmt* stmt = nullptr;
        const char* next = nullptr;
        int rc = sqlite3_prepare_v2(db_, tail, -1, &stmt, &next);
        if (rc != SQLITE_OK) {
            result.error = sqlite3_errmsg(db_);
            int offset = sqlite3_error_offset(db_);  // relative to `tail`
            result.errorOffset = offset >= 0 ? static_cast<int>(tail - begin) + offset : static_cast<int>(tail - begin);
            break;
        }
        tail = next;
        if (stmt == nullptr) continue;  // only whitespace or a comment was left
        result.statements++;
        if (!writable_ && !sqlite3_stmt_readonly(stmt)) {
            // SQLite would refuse it anyway on a read-only connection; say why in plain words.
            result.error = "This statement changes the database. Turn on \"Allow writes\" first.";
            sqlite3_finalize(stmt);
            break;
        }
        rc = collectRows(stmt, result, maxRows);
        if (rc != SQLITE_DONE) {
            result.error = rc == SQLITE_INTERRUPT ? "Stopped." : sqlite3_errmsg(db_);
            sqlite3_finalize(stmt);
            break;
        }
        sqlite3_finalize(stmt);
    }
    result.changes = sqlite3_total_changes64(db_) - changesBefore;
    result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

Result Database::page(const std::string& table, const std::string& where, const std::string& orderBy, bool descending,
                      long long offset, int limit, bool withRowid) {
    std::string sql = std::string(withRowid ? "SELECT _rowid_, * FROM " : "SELECT * FROM ") + quoteIdentifier(table);
    if (!where.empty()) sql += " WHERE " + where;
    if (!orderBy.empty()) sql += " ORDER BY " + quoteIdentifier(orderBy) + (descending ? " DESC" : " ASC");
    sql += " LIMIT " + std::to_string(limit) + " OFFSET " + std::to_string(offset);
    Result result;
    sqlite3_stmt* stmt = nullptr;
    auto start = std::chrono::steady_clock::now();
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        result.error = sqlite3_errmsg(db_);
        return result;
    }
    // A WHERE typed in the filter box must not be able to change anything.
    if (!sqlite3_stmt_readonly(stmt)) {
        result.error = "The filter must be a plain expression.";
    } else if (collectRows(stmt, result, static_cast<size_t>(limit)) != SQLITE_DONE) {
        result.error = sqlite3_errmsg(db_);
    }
    sqlite3_finalize(stmt);
    result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

long long Database::count(const std::string& table, const std::string& where, std::string& error) {
    std::string sql = "SELECT count(*) FROM " + quoteIdentifier(table);
    if (!where.empty()) sql += " WHERE " + where;
    Statement statement(db_, sql);
    if (!statement.ok()) {
        error = sqlite3_errmsg(db_);
        return -1;
    }
    if (!sqlite3_stmt_readonly(statement.get())) return -1;
    return statement.step() ? statement.integer(0) : -1;
}

std::vector<std::pair<std::string, std::string>> Database::facts() {
    std::vector<std::pair<std::string, std::string>> out;
    if (db_ == nullptr) return out;
    struct stat info {};
    if (::stat(path_.c_str(), &info) == 0) out.emplace_back("File size", humanSize(static_cast<double>(info.st_size)));
    for (const char* suffix : {"-wal", "-journal"}) {
        if (::stat((path_ + suffix).c_str(), &info) == 0) out.emplace_back(std::string("File ") + suffix, humanSize(static_cast<double>(info.st_size)));
    }
    auto pragma = [&](const char* label, const char* name) {
        Statement statement(db_, std::string("PRAGMA ") + name);
        if (statement.step()) out.emplace_back(label, statement.text(0));
    };
    pragma("Page size", "page_size");
    pragma("Pages", "page_count");
    pragma("Free pages", "freelist_count");
    pragma("Encoding", "encoding");
    pragma("Journal mode", "journal_mode");
    pragma("Auto vacuum", "auto_vacuum");
    pragma("User version", "user_version");
    pragma("Application id", "application_id");
    pragma("Schema version", "schema_version");
    pragma("Foreign keys enforced", "foreign_keys");
    Statement objects(db_, "SELECT type, count(*) FROM sqlite_schema GROUP BY type ORDER BY type");
    while (objects.step()) out.emplace_back("Objects: " + objects.text(0), objects.text(1));
    out.emplace_back("SQLite library", sqlite3_libversion());
    out.emplace_back("Opened", writable_ ? "read-write" : "read-only");
    return out;
}

std::string Database::fullValue(const std::string& table, long long rowid, const std::string& column, bool& isBlob, size_t bytesPerLine) {
    isBlob = false;
    Statement statement(db_, "SELECT " + quoteIdentifier(column) + " FROM " + quoteIdentifier(table) + " WHERE rowid = ?1");
    if (!statement.ok()) return {};
    sqlite3_bind_int64(statement.get(), 1, rowid);
    if (!statement.step()) return {};
    if (sqlite3_column_type(statement.get(), 0) == SQLITE_BLOB) {
        isBlob = true;
        const auto* data = static_cast<const unsigned char*>(sqlite3_column_blob(statement.get(), 0));
        return hexDump(data, static_cast<size_t>(sqlite3_column_bytes(statement.get(), 0)), 4096, bytesPerLine);
    }
    return statement.text(0);
}

std::string quoteIdentifier(const std::string& name) {
    std::string quoted = "\"";
    for (char c : name) {
        if (c == '"') quoted += '"';  // "" inside a quoted identifier is a literal quote
        quoted += c;
    }
    return quoted + "\"";
}

std::string toCsv(const Result& result) {
    // RFC 4180: quote fields that hold a comma, a quote or a line break; double the quotes.
    auto field = [](const std::string& value) {
        if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
        std::string out = "\"";
        for (char c : value) {
            if (c == '"') out += '"';
            out += c;
        }
        return out + "\"";
    };
    std::string csv;
    for (size_t i = 0; i < result.columns.size(); i++) csv += (i ? "," : "") + field(result.columns[i]);
    csv += "\r\n";
    for (const auto& row : result.rows) {
        for (size_t i = 0; i < row.size(); i++) {
            if (i) csv += ',';
            if (row[i].type == SQLITE_BLOB) csv += "x'" + row[i].text + "'";
            else if (row[i].type != SQLITE_NULL) csv += field(row[i].text);
        }
        csv += "\r\n";
    }
    return csv;
}

bool isSqliteFile(const std::string& path) {
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return false;
    char header[16] = {};
    size_t got = std::fread(header, 1, sizeof header, file);
    std::fclose(file);
    return got == sizeof header && std::memcmp(header, "SQLite format 3", 16) == 0;
}

std::string humanSize(double bytes) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int unit = 0;
    while (bytes >= 1024 && unit < 4) {
        bytes /= 1024;
        unit++;
    }
    char text[32];
    std::snprintf(text, sizeof text, unit == 0 ? "%.0f %s" : "%.1f %s", bytes, units[unit]);
    return text;
}

std::string hexDump(const unsigned char* data, size_t size, size_t maxBytes, size_t perLine) {
    std::string out;
    char cell[16];
    for (size_t offset = 0; offset < size && offset < maxBytes; offset += perLine) {
        std::snprintf(cell, sizeof cell, "%06zx  ", offset);
        out += cell;
        for (size_t i = 0; i < perLine; i++) {
            if (offset + i < size) std::snprintf(cell, sizeof cell, "%02x ", data[offset + i]);
            else std::snprintf(cell, sizeof cell, "   ");
            out += cell;
        }
        out += ' ';
        for (size_t i = 0; i < perLine && offset + i < size; i++) {
            unsigned char c = data[offset + i];
            out += (c >= 32 && c < 127) ? static_cast<char>(c) : '.';
        }
        out += '\n';
    }
    if (size > maxBytes) out += "... " + std::to_string(size - maxBytes) + " more bytes\n";
    return out;
}

std::vector<std::string> integrityCheck(std::string path, bool quick) {
    std::vector<std::string> lines;
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        lines.emplace_back(db != nullptr ? sqlite3_errmsg(db) : "cannot open the file");
        sqlite3_close(db);
        return lines;
    }
    auto start = std::chrono::steady_clock::now();
    {
        Statement check(db, quick ? "PRAGMA quick_check(100)" : "PRAGMA integrity_check(100)");
        while (check.step()) lines.push_back(check.text(0));
        Statement keys(db, "PRAGMA foreign_key_check");
        int problems = 0;
        while (keys.step()) {
            if (problems++ < 50) {
                lines.push_back("foreign key: " + keys.text(0) + " row " + keys.text(1) + " has no parent in " + keys.text(2));
            }
        }
        if (problems == 0) lines.emplace_back("foreign keys: ok");
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    lines.push_back("took " + std::to_string(static_cast<long long>(ms)) + " ms");
    sqlite3_close(db);
    return lines;
}

}  // namespace strata
