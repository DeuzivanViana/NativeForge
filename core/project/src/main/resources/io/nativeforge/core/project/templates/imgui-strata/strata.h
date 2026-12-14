// Strata: a SQLite workbench for the phone.
//
//   db.cpp        the SQLite side: opening, schema, paged table data, running SQL, file facts
//   sample.cpp    builds a sample shop database to try everything on
//   platform.cpp  storage folders and the storage permission (JNI on Android)
//   ui.cpp        theme, fonts, touch scrolling and the file picker
//   views.cpp     the Browse, Schema, SQL and Info tabs
//   main.cpp      SDL3 + OpenGL ES 3 + Dear ImGui setup and the frame loop
//
// Databases open read-only. Writing needs the "Allow writes" switch, which reopens the file
// read-write; until then SQLite itself refuses any statement that would change the file.
#pragma once

#include <sqlite3.h>

#include <atomic>
#include <cstdint>
#include <future>
#include <string>
#include <utility>
#include <vector>

namespace strata {

// ---------------------------------------------------------------- db.cpp

struct Cell {
    int type = SQLITE_NULL;   // SQLITE_INTEGER, SQLITE_FLOAT, SQLITE_TEXT, SQLITE_BLOB or SQLITE_NULL
    std::string text;         // the value as text; for blobs, hex of the first bytes
    size_t blobSize = 0;
};

struct Result {
    std::vector<std::string> columns;
    std::vector<std::vector<Cell>> rows;
    std::string error;
    int errorOffset = -1;     // byte offset in the SQL where SQLite found the error, or -1
    long long changes = 0;    // rows inserted, updated or deleted
    double milliseconds = 0;
    int statements = 0;
    bool truncated = false;   // more rows than the limit; only the first ones are kept
    bool returnedRows = false;
};

struct Column {
    int cid = 0;
    std::string name, type, defaultValue;
    bool notNull = false;
    int primaryKey = 0;       // position in the primary key, 0 if not part of it
    bool hidden = false;      // generated columns
};

struct ForeignKey {
    std::string from, table, to, onUpdate, onDelete;
};

struct Index {
    std::string name, origin;  // origin: c (CREATE INDEX), u (UNIQUE), pk (PRIMARY KEY)
    bool unique = false, partial = false;
    std::vector<std::string> columns;
};

struct SchemaObject {
    std::string type, name, table, sql;  // type: table, view, index, trigger
    long long rows = -1;
    std::vector<Column> columns;
    std::vector<Index> indexes;
    std::vector<ForeignKey> foreignKeys;
    bool withoutRowid = false, strict = false, virtualTable = false;
};

class Database {
public:
    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const std::string& path, bool writable, std::string& error);
    void close();
    bool isOpen() const { return db_ != nullptr; }
    bool writable() const { return writable_; }
    const std::string& path() const { return path_; }

    std::vector<SchemaObject> schema();
    // Runs every statement of `sql` and keeps the rows of the last one that returned any.
    // Safe to call from a worker thread while the UI thread waits; interrupt() stops it.
    Result run(const std::string& sql, size_t maxRows = 5000);
    void interrupt() { if (db_ != nullptr) sqlite3_interrupt(db_); }
    // A page of a table or view, filtered by a WHERE expression and ordered by one column.
    // With withRowid, column 0 is the rowid (for opening a row's full values later).
    Result page(const std::string& table, const std::string& where, const std::string& orderBy, bool descending,
                long long offset, int limit, bool withRowid);
    long long count(const std::string& table, const std::string& where, std::string& error);
    std::vector<std::pair<std::string, std::string>> facts();
    // The whole value of one cell (for blobs and long text in the row viewer).
    std::string fullValue(const std::string& table, long long rowid, const std::string& column, bool& isBlob, size_t bytesPerLine = 16);

private:
    sqlite3* db_ = nullptr;
    std::string path_;
    bool writable_ = false;
};

std::string quoteIdentifier(const std::string& name);
std::string toCsv(const Result& result);
bool isSqliteFile(const std::string& path);
std::string humanSize(double bytes);
std::string hexDump(const unsigned char* data, size_t size, size_t maxBytes = 4096, size_t perLine = 16);
// PRAGMA integrity_check on its own read-only connection; meant for std::async.
std::vector<std::string> integrityCheck(std::string path, bool quick);

// ---------------------------------------------------------------- sample.cpp

bool createSampleDatabase(const std::string& path, std::string& error);

}  // namespace strata

// ---------------------------------------------------------------- platform.cpp

namespace strata::platform {

struct Place {
    std::string label, path;
};
std::vector<Place> places();
std::string storageRoot();
std::string privateFolder();  // the app's own folder, always writable
std::string exportFolder();   // Download/, where CSV exports go

enum class Access { Granted, Asking, Denied };
// Shared storage needs READ/WRITE_EXTERNAL_STORAGE (inside NativeForge and Android 10 or older)
// or the All files access switch (exported apps on Android 11 and newer).
void beginStorageAccess();
Access storageAccess();          // call every frame: picks up the answer to the dialog
void requestStorageAccess();     // the Allow button: asks again or opens the settings page
void refreshStorageAccess();     // back in the foreground

}  // namespace strata::platform
