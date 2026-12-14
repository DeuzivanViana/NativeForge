// The four tabs of an open database: Browse (paged table data), Schema, SQL and Info.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>

#include "app.h"

namespace strata {

namespace {

const SchemaObject* findObject(const App& app, const std::string& name) {
    for (const SchemaObject& object : app.schema) {
        if (object.name == name && (object.type == "table" || object.type == "view")) return &object;
    }
    return nullptr;
}

bool hasRowid(const SchemaObject* object) {
    return object != nullptr && object->type == "table" && !object->withoutRowid && !object->virtualTable;
}

std::string withThousands(long long value) {
    std::string digits = std::to_string(value < 0 ? -value : value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ",");
    return (value < 0 ? "-" : "") + digits;
}

// One cell: NULL dimmed, numbers in amber and right-aligned, blobs in violet, long text cut.
void drawCell(const Cell& cell) {
    switch (cell.type) {
        case SQLITE_NULL: ImGui::TextDisabled("NULL"); break;
        case SQLITE_INTEGER:
        case SQLITE_FLOAT: {
            float width = ImGui::CalcTextSize(cell.text.c_str()).x;
            float room = ImGui::GetContentRegionAvail().x;
            if (room > width) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - width);
            ImGui::TextColored(color::number, "%s", cell.text.c_str());
            break;
        }
        case SQLITE_BLOB: ImGui::TextColored(color::blob, "blob %s", humanSize(static_cast<double>(cell.blobSize)).c_str()); break;
        default: {
            // A line break or a very long value would make the row tall or wide: show the start.
            size_t end = std::min(cell.text.find('\n'), static_cast<size_t>(80));
            if (end < cell.text.size()) ImGui::Text("%.*s...", static_cast<int>(end), cell.text.c_str());
            else ImGui::TextUnformatted(cell.text.c_str());
        }
    }
}

std::string jsonString(const std::string& text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char escaped[8];
                    std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
                    out += escaped;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::string sqlLiteral(const Cell& cell) {
    switch (cell.type) {
        case SQLITE_NULL: return "NULL";
        case SQLITE_INTEGER:
        case SQLITE_FLOAT: return cell.text;
        case SQLITE_BLOB: return cell.blobSize <= 24 ? "x'" + cell.text + "'" : "NULL /* blob of " + std::to_string(cell.blobSize) + " bytes */";
        default: {
            std::string out = "'";
            for (char c : cell.text) out += c == '\'' ? std::string("''") : std::string(1, c);
            return out + "'";
        }
    }
}

const char* typeName(int type) {
    switch (type) {
        case SQLITE_INTEGER: return "integer";
        case SQLITE_FLOAT: return "real";
        case SQLITE_TEXT: return "text";
        case SQLITE_BLOB: return "blob";
        default: return "null";
    }
}

// The row viewer: every column of one row with its full value, and ways to copy it.
void drawRowViewer(App& app) {
    if (app.viewedRow < 0 || app.viewedRow >= static_cast<int>(app.page.rows.size())) {
        app.viewedRow = -1;
        return;
    }
    if (!ImGui::IsPopupOpen("Row")) ImGui::OpenPopup("Row");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x * 0.94f, viewport->WorkSize.y * 0.8f));
    ImGui::SetNextWindowPos(ImVec2(viewport->GetCenter().x, viewport->GetCenter().y), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (!ImGui::BeginPopupModal("Row", &open, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) return;
    const SchemaObject* object = findObject(app, app.table);
    const bool rowid = hasRowid(object);
    const auto& row = app.page.rows[static_cast<size_t>(app.viewedRow)];
    const size_t first = rowid ? 1 : 0;
    if (ImGui::Button("Copy JSON")) {
        std::string json = "{";
        for (size_t i = first; i < row.size(); i++) {
            json += (i > first ? ", " : "") + jsonString(app.page.columns[i]) + ": ";
            const Cell& cell = row[i];
            json += cell.type == SQLITE_NULL ? "null" : cell.type == SQLITE_INTEGER || cell.type == SQLITE_FLOAT ? cell.text : jsonString(cell.text);
        }
        ImGui::SetClipboardText((json + "}").c_str());
        showToast(app, "Row copied as JSON");
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy INSERT")) {
        std::string columns, values;
        for (size_t i = first; i < row.size(); i++) {
            columns += (i > first ? ", " : "") + quoteIdentifier(app.page.columns[i]);
            values += (i > first ? ", " : "") + sqlLiteral(row[i]);
        }
        ImGui::SetClipboardText(("INSERT INTO " + quoteIdentifier(app.table) + " (" + columns + ") VALUES (" + values + ");").c_str());
        showToast(app, "Row copied as an INSERT statement");
    }
    ImGui::SameLine();
    if (ImGui::Button("Close")) open = false;
    if (rowid) {
        ImGui::SameLine();
        ImGui::TextDisabled("rowid %s", row[0].text.c_str());
    }
    ImGui::BeginChild("fields", ImVec2(0, 0));
    touchScroll(app.scale);
    for (size_t i = first; i < row.size(); i++) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextColored(color::accent, "%s", app.page.columns[i].c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s", typeName(row[i].type));
        ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize("Copy").x - ImGui::GetStyle().FramePadding.x * 2);
        ImGui::PushFont(app.monoFont, 0.0f);
        if (row[i].type == SQLITE_BLOB) {
            ImGui::NewLine();
            static std::string dump;
            static long long dumpRow = -1;
            static size_t dumpColumn = 0;
            if (rowid && (dumpRow != std::atoll(row[0].text.c_str()) || dumpColumn != i)) {
                bool isBlob = false;
                dumpRow = std::atoll(row[0].text.c_str());
                dumpColumn = i;
                // As many bytes per line as fit: 16 on tablets, 8 or 4 on phones.
                float charWidth = ImGui::CalcTextSize("0").x;
                size_t chars = static_cast<size_t>(ImGui::GetContentRegionAvail().x / (charWidth > 0 ? charWidth : 8));
                size_t perLine = chars >= 76 ? 16 : chars >= 44 ? 8 : 4;
                dump = app.db.fullValue(app.table, dumpRow, app.page.columns[i], isBlob, perLine);
            }
            ImGui::TextUnformatted(rowid ? dump.c_str() : ("first bytes: " + row[i].text).c_str());
        } else {
            ImGui::PopFont();
            if (ImGui::SmallButton("Copy")) {
                ImGui::SetClipboardText(row[i].text.c_str());
                showToast(app, "Copied " + app.page.columns[i]);
            }
            ImGui::PushFont(app.monoFont, 0.0f);
            if (row[i].type == SQLITE_NULL) ImGui::TextDisabled("NULL");
            else ImGui::TextWrapped("%s", row[i].text.c_str());
        }
        ImGui::PopFont();
        ImGui::Separator();
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!open) {
        app.viewedRow = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// EXPLAIN QUERY PLAN rows (id, parent, notused, detail) as an indented tree.
bool drawQueryPlan(const Result& result) {
    if (result.columns.size() != 4 || result.columns[0] != "id" || result.columns[1] != "parent" || result.columns[3] != "detail") return false;
    std::map<std::string, int> depth;
    ImGui::SeparatorText("Query plan");
    for (const auto& row : result.rows) {
        int level = row[1].text == "0" || depth.find(row[1].text) == depth.end() ? 0 : depth[row[1].text] + 1;
        depth[row[0].text] = level;
        const std::string& detail = row[3].text;
        // A full SCAN without an index is the line worth noticing.
        bool scan = detail.rfind("SCAN", 0) == 0 && detail.find("USING") == std::string::npos;
        ImGui::Indent(static_cast<float>(level) * ImGui::GetFontSize());
        ImGui::TextColored(scan ? color::number : color::text, "%s %s", level ? "\xe2\x94\x94" : "\xe2\x80\xa2", detail.c_str());
        ImGui::Unindent(static_cast<float>(level) * ImGui::GetFontSize());
    }
    ImGui::TextDisabled("SCAN without USING INDEX reads the whole table.");
    return true;
}

// Where in the SQL an error is: "line 2, column 14" and that line with a caret under it.
void drawErrorPosition(App& app, const char* sql, int offset) {
    if (offset < 0 || offset > static_cast<int>(std::strlen(sql))) return;
    int line = 1, lineStart = 0;
    for (int i = 0; i < offset; i++) {
        if (sql[i] == '\n') {
            line++;
            lineStart = i + 1;
        }
    }
    const char* end = std::strchr(sql + lineStart, '\n');
    int length = end ? static_cast<int>(end - sql) - lineStart : static_cast<int>(std::strlen(sql + lineStart));
    ImGui::TextDisabled("line %d, column %d", line, offset - lineStart + 1);
    ImGui::PushFont(app.monoFont, 0.0f);
    ImGui::Text("%.*s", length, sql + lineStart);
    ImGui::TextColored(color::error, "%*s^", offset - lineStart, "");
    ImGui::PopFont();
}

void exportCsv(App& app, const Result& result) {
    const std::string& path = app.db.path();
    std::string base = path.substr(path.rfind('/') + 1);
    base = base.substr(0, base.rfind('.'));
    char stamp[32];
    std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
    std::string file = platform::exportFolder() + "/strata-" + base + "-" + stamp + ".csv";
    std::ofstream out(file, std::ios::binary);
    out << toCsv(result);
    if (out.good()) showToast(app, "Saved " + std::to_string(result.rows.size()) + " rows to " + file);
    else showToast(app, "Could not write " + file, true);
}

void reloadAfterChanges(App& app) {
    app.schema = app.db.schema();
    app.facts = app.db.facts();
    app.pageDirty = true;
}

}  // namespace

int drawGrid(App& app, const char* id, const Result& result, long long firstNumber, bool sortable, bool firstColumnIsRowid,
             ImVec2 size) {
    int tapped = -1;
    const int first = firstColumnIsRowid ? 1 : 0;
    const int columns = static_cast<int>(result.columns.size()) - first;
    if (columns <= 0) return -1;
    ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
    if (sortable) flags |= ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate;
    if (!ImGui::BeginTable(id, columns + 1, flags, size)) return -1;
    touchScroll(app.scale);
    ImGui::TableSetupScrollFreeze(1, 1);  // the row number and the header stay in view
    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoHide);
    for (int c = 0; c < columns; c++) {
        bool sorted = sortable && result.columns[static_cast<size_t>(c + first)] == app.orderBy;
        ImGuiTableColumnFlags columnFlags = sorted ? (app.descending ? ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending
                                                                     : ImGuiTableColumnFlags_DefaultSort)
                                                   : 0;
        ImGui::TableSetupColumn(result.columns[static_cast<size_t>(c + first)].c_str(), columnFlags, 0.0f);
    }
    ImGui::TableHeadersRow();
    if (sortable) {
        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs != nullptr && specs->SpecsDirty) {
            std::string column = specs->SpecsCount > 0 ? result.columns[static_cast<size_t>(specs->Specs[0].ColumnIndex - 1 + first)] : "";
            bool descending = specs->SpecsCount > 0 && specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
            if (column != app.orderBy || descending != app.descending) {
                app.orderBy = column;
                app.descending = descending;
                app.offset = 0;
                app.pageDirty = true;
            }
            specs->SpecsDirty = false;
        }
    }
    ImGuiListClipper clipper;  // only the rows on screen are laid out
    clipper.Begin(static_cast<int>(result.rows.size()));
    while (clipper.Step()) {
        for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
            const auto& row = result.rows[static_cast<size_t>(r)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            char number[32];
            std::snprintf(number, sizeof number, "%lld##%d", firstNumber + r, r);
            ImGui::PushStyleColor(ImGuiCol_Text, color::dim);
            if (ImGui::Selectable(number, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) tapped = r;
            ImGui::PopStyleColor();
            for (int c = 0; c < columns; c++) {
                ImGui::TableSetColumnIndex(c + 1);
                drawCell(row[static_cast<size_t>(c + first)]);
            }
        }
    }
    ImGui::EndTable();
    return tapped;
}

// ---------------------------------------------------------------- Browse

void drawBrowse(App& app) {
    if (queryRunning(app)) {
        ImGui::TextDisabled("A query is running in the SQL tab.");
        return;
    }
    const SchemaObject* object = findObject(app, app.table);
    if (object == nullptr) {
        ImGui::TextDisabled("This database has no tables yet. Create one in the SQL tab.");
        return;
    }
    if (app.pageDirty) {
        std::string error;
        app.page = app.db.page(app.table, app.appliedFilter, app.orderBy, app.descending, app.offset, app.pageSize, hasRowid(object));
        app.total = app.db.count(app.table, app.appliedFilter, error);
        app.pageDirty = false;
    }

    float half = ImGui::GetContentRegionAvail().x * 0.5f;
    ImGui::SetNextItemWidth(half);
    char preview[160];
    std::snprintf(preview, sizeof preview, "%s %s", object->type == "view" ? "view" : "table", app.table.c_str());
    if (ImGui::BeginCombo("##table", preview, ImGuiComboFlags_HeightLarge)) {
        for (const SchemaObject& item : app.schema) {
            if (item.type != "table" && item.type != "view") continue;
            char label[200];
            if (item.rows >= 0) std::snprintf(label, sizeof label, "%s  (%s)", item.name.c_str(), withThousands(item.rows).c_str());
            else std::snprintf(label, sizeof label, "%s  (%s)", item.name.c_str(), item.type.c_str());
            if (ImGui::Selectable(label, item.name == app.table)) {
                app.table = item.name;
                app.filter[0] = '\0';
                app.appliedFilter.clear();
                app.orderBy.clear();
                app.offset = 0;
                app.pageDirty = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    bool canBack = app.offset > 0;
    bool canForward = app.total < 0 || app.offset + app.pageSize < app.total;
    ImGui::BeginDisabled(!canBack);
    if (ImGui::ArrowButton("##previous", ImGuiDir_Left)) {
        app.offset = std::max(0LL, app.offset - app.pageSize);
        app.pageDirty = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canForward);
    if (ImGui::ArrowButton("##next", ImGuiDir_Right)) {
        app.offset += app.pageSize;
        app.pageDirty = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    long long shown = static_cast<long long>(app.page.rows.size());
    ImGui::TextDisabled("%s-%s of %s", withThousands(shown ? app.offset + 1 : 0).c_str(), withThousands(app.offset + shown).c_str(),
                        app.total >= 0 ? withThousands(app.total).c_str() : "?");

    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Clear").x - ImGui::GetStyle().FramePadding.x * 2 - ImGui::GetStyle().ItemSpacing.x);
    ImGui::PushFont(app.monoFont, 0.0f);
    bool apply = ImGui::InputTextWithHint("##where", "WHERE  price_cents > 1000 AND name LIKE 'U%'", app.filter, sizeof app.filter,
                                          ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopFont();
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        app.filter[0] = '\0';
        apply = true;
    }
    if (apply) {
        app.appliedFilter = app.filter;
        app.offset = 0;
        app.pageDirty = true;
    }
    if (!app.page.error.empty()) {
        ImGui::TextColored(color::error, "%s", app.page.error.c_str());
        return;
    }
    if (app.page.rows.empty()) {
        ImGui::TextDisabled(app.appliedFilter.empty() ? "The table is empty." : "No rows match the filter.");
        return;
    }
    ImGui::PushFont(app.monoFont, 0.0f);
    int tapped = drawGrid(app, "browse", app.page, app.offset + 1, true, hasRowid(object), ImVec2(0, 0));
    ImGui::PopFont();
    if (tapped >= 0) app.viewedRow = tapped;
    drawRowViewer(app);
}

// ---------------------------------------------------------------- Schema

void drawSchema(App& app) {
    if (queryRunning(app)) {
        ImGui::TextDisabled("A query is running in the SQL tab.");
        return;
    }
    ImGui::BeginChild("schema", ImVec2(0, 0));
    touchScroll(app.scale);
    std::string section;
    for (const SchemaObject& object : app.schema) {
        if (object.type != section) {
            section = object.type;
            ImGui::SeparatorText((section + "s").c_str());
        }
        ImGui::PushID((object.type + object.name).c_str());
        std::string label = object.name;
        if (object.rows >= 0) label += "   " + withThousands(object.rows) + " rows";
        if (object.type == "index" || object.type == "trigger") label += "   on " + object.table;
        if (ImGui::CollapsingHeader(label.c_str())) {
            std::string flags;
            if (object.strict) flags += "STRICT  ";
            if (object.withoutRowid) flags += "WITHOUT ROWID  ";
            if (object.virtualTable) flags += "virtual table  ";
            if (!flags.empty()) ImGui::TextColored(color::blob, "%s", flags.c_str());
            if (!object.columns.empty() && ImGui::BeginTable("columns", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
                for (const Column& column : object.columns) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (column.primaryKey) ImGui::TextColored(color::accent, "%s", column.name.c_str());
                    else ImGui::TextUnformatted(column.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextColored(color::number, "%s", column.type.empty() ? "(any)" : column.type.c_str());
                    ImGui::TableNextColumn();
                    std::string notes;
                    if (column.primaryKey) notes += "PK ";
                    if (column.notNull) notes += "NOT NULL ";
                    if (column.hidden) notes += "generated ";
                    if (!column.defaultValue.empty()) notes += "= " + column.defaultValue;
                    ImGui::TextDisabled("%s", notes.c_str());
                }
                ImGui::EndTable();
            }
            for (const Index& index : object.indexes) {
                std::string columns;
                for (const std::string& c : index.columns) columns += (columns.empty() ? "" : ", ") + c;
                ImGui::BulletText("%s%s (%s)%s", index.unique ? "unique " : "", index.name.c_str(), columns.c_str(), index.partial ? " partial" : "");
            }
            for (const ForeignKey& key : object.foreignKeys) {
                ImGui::BulletText("%s -> %s(%s)  on delete %s", key.from.c_str(), key.table.c_str(), key.to.empty() ? "pk" : key.to.c_str(),
                                  key.onDelete.c_str());
            }
            if (!object.sql.empty()) {
                ImGui::PushFont(app.monoFont, 0.0f);
                ImGui::PushStyleColor(ImGuiCol_Text, color::dim);
                ImGui::TextWrapped("%s", object.sql.c_str());
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            if (object.type == "table" || object.type == "view") {
                if (ImGui::Button("Browse")) {
                    app.table = object.name;
                    app.filter[0] = '\0';
                    app.appliedFilter.clear();
                    app.orderBy.clear();
                    app.offset = 0;
                    app.pageDirty = true;
                    app.tab = Tab::Browse;
                }
                ImGui::SameLine();
                if (ImGui::Button("Query")) {
                    std::snprintf(app.sql, sizeof app.sql, "SELECT *\nFROM %s\nLIMIT 100;", quoteIdentifier(object.name).c_str());
                    app.tab = Tab::Sql;
                }
                ImGui::SameLine();
            }
            if (!object.sql.empty() && ImGui::Button("Copy SQL")) {
                ImGui::SetClipboardText(object.sql.c_str());
                showToast(app, "Copied the CREATE statement");
            }
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------- SQL

void drawSql(App& app) {
    // A finished query: take its result and refresh what it may have changed.
    if (app.running.valid() && !queryRunning(app)) {
        app.result = app.running.get();
        app.hasResult = true;
        if (app.db.writable()) reloadAfterChanges(app);
    }
    const bool busy = queryRunning(app);
    const std::string table = quoteIdentifier(app.table.empty() ? "table_name" : app.table);
    const std::string snippets[] = {
        "SELECT *\nFROM " + table + "\nLIMIT 100;",
        "SELECT count(*)\nFROM " + table + ";",
        "EXPLAIN QUERY PLAN\nSELECT *\nFROM " + table + "\nWHERE rowid > 10;",
        "SELECT name, type, \"notnull\", pk\nFROM pragma_table_info('" + app.table + "');",
        "SELECT type, name, tbl_name\nFROM sqlite_schema\nORDER BY type, name;",
        "SELECT *\nFROM pragma_index_list('" + app.table + "');",
    };
    static const char* const snippetNames[] = {"First 100 rows", "Count rows", "Explain a query", "Columns", "All objects", "Indexes"};
    float third = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
    ImGui::SetNextItemWidth(third);
    if (ImGui::BeginCombo("##snippets", "Snippets", ImGuiComboFlags_HeightLarge)) {
        for (size_t i = 0; i < sizeof snippetNames / sizeof snippetNames[0]; i++) {
            if (ImGui::Selectable(snippetNames[i])) std::snprintf(app.sql, sizeof app.sql, "%s", snippets[i].c_str());
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(third);
    if (ImGui::BeginCombo("##history", "History", ImGuiComboFlags_HeightLarge)) {
        if (app.history.empty()) ImGui::TextDisabled("Queries you run appear here.");
        for (size_t i = 0; i < app.history.size(); i++) {
            std::string first = app.history[i].substr(0, app.history[i].find('\n'));
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(first.c_str())) std::snprintf(app.sql, sizeof app.sql, "%s", app.history[i].c_str());
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    bool writes = app.db.writable();
    if (ImGui::Checkbox("Allow writes", &writes)) {
        if (writes) app.askWrites = true;
        else openDatabase(app, app.db.path(), false);
    }
    if (app.askWrites) {
        ImGui::OpenPopup("Allow writes?");
        app.askWrites = false;
    }
    if (ImGui::BeginPopupModal("Allow writes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetMainViewport()->WorkSize.x * 0.8f);
        ImGui::TextWrapped("Strata reopens the file read-write. INSERT, UPDATE, DELETE, DROP and the rest then change it at once, "
                           "with no undo. Keep a copy of databases that matter, and do not edit the database of an app that is running.");
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Allow writes")) {
            openDatabase(app, app.db.path(), true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::PushFont(app.monoFont, 0.0f);
    ImGui::InputTextMultiline("##sql", app.sql, sizeof app.sql, ImVec2(-1, ImGui::GetTextLineHeight() * 7.5f),
                              ImGuiInputTextFlags_AllowTabInput);
    ImGui::PopFont();

    if (busy) {
        if (ImGui::Button("Stop")) app.db.interrupt();
        ImGui::SameLine();
        ImGui::TextColored(color::number, "Running...");
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(color::accent.x * 0.35f, color::accent.y * 0.35f, color::accent.z * 0.35f, 1.0f));
        bool run = ImGui::Button("Run");
        ImGui::PopStyleColor();
        if (run && app.sql[0] != '\0') {
            std::string sql = app.sql;
            app.history.erase(std::remove(app.history.begin(), app.history.end(), sql), app.history.end());
            app.history.insert(app.history.begin(), sql);
            if (app.history.size() > 40) app.history.resize(40);
            saveLists(app);
            Database* db = &app.db;
            // On a worker thread, so a slow query leaves the screen responsive and Stop works.
            app.running = std::async(std::launch::async, [db, sql] { return db->run(sql); });
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) app.sql[0] = '\0';
        if (app.hasResult && app.result.returnedRows && !app.result.rows.empty()) {
            ImGui::SameLine();
            if (ImGui::Button("Save CSV")) exportCsv(app, app.result);
        }
    }
    if (!app.hasResult || busy) return;

    const Result& result = app.result;
    if (!result.error.empty()) {
        ImGui::TextColored(color::error, "%s", result.error.c_str());
        drawErrorPosition(app, app.history.empty() ? app.sql : app.history.front().c_str(), result.errorOffset);
        return;
    }
    if (result.returnedRows) {
        ImGui::TextColored(color::ok, "%zu row%s%s  %.2f ms", result.rows.size(), result.rows.size() == 1 ? "" : "s",
                           result.truncated ? " (first ones only)" : "", result.milliseconds);
    } else {
        ImGui::TextColored(color::ok, "Done: %d statement%s, %lld row%s changed  %.2f ms", result.statements, result.statements == 1 ? "" : "s",
                           result.changes, result.changes == 1 ? "" : "s", result.milliseconds);
    }
    if (result.returnedRows && !drawQueryPlan(result)) {
        ImGui::PushFont(app.monoFont, 0.0f);
        drawGrid(app, "result", result, 1, false, false, ImVec2(0, 0));
        ImGui::PopFont();
    }
}

// ---------------------------------------------------------------- Info

void drawInfo(App& app) {
    if (queryRunning(app)) {
        ImGui::TextDisabled("A query is running in the SQL tab.");
        return;
    }
    ImGui::BeginChild("info", ImVec2(0, 0));
    touchScroll(app.scale);
    ImGui::TextDisabled("%s", app.db.path().c_str());
    if (ImGui::BeginTable("facts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        for (const auto& [name, value] : app.facts) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(value.c_str());
        }
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Checks");
    bool checking = app.checking.valid() && app.checking.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    if (app.checking.valid() && !checking) app.checkLines = app.checking.get();
    ImGui::BeginDisabled(checking);
    if (ImGui::Button("Quick check")) app.checking = std::async(std::launch::async, integrityCheck, app.db.path(), true);
    ImGui::SameLine();
    if (ImGui::Button("Integrity check")) app.checking = std::async(std::launch::async, integrityCheck, app.db.path(), false);
    ImGui::EndDisabled();
    if (checking) ImGui::TextColored(color::number, "Checking every page...");
    for (const std::string& line : app.checkLines) {
        bool good = line == "ok" || line.rfind("foreign keys: ok", 0) == 0 || line.rfind("took", 0) == 0;
        ImGui::TextColored(good ? color::ok : color::error, "%s", line.c_str());
    }

    ImGui::SeparatorText("Schema");
    if (ImGui::Button("Copy the whole schema as SQL")) {
        std::string all;
        for (const SchemaObject& object : app.schema) {
            if (!object.sql.empty()) all += object.sql + ";\n\n";
        }
        ImGui::SetClipboardText(all.c_str());
        showToast(app, "Copied " + std::to_string(app.schema.size()) + " CREATE statements");
    }
    if (ImGui::Button("Reload")) reloadAfterChanges(app);
    ImGui::EndChild();
}

}  // namespace strata
