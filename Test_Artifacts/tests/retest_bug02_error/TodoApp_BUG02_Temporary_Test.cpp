#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include "httplib.h"
#include "Libraries/SQLite/sqlite3.h"

// Maximum allowed input lengths (Unicode characters, not UTF-8 bytes)
constexpr std::size_t MAX_TITLE_LENGTH = 100;
constexpr std::size_t MAX_DESCRIPTION_LENGTH = 500;

// Count UTF-8 code points so Persian characters are counted as one character.
std::size_t utf8Length(const std::string& value)
{
    std::size_t count = 0;
    for (unsigned char ch : value)
    {
        if ((ch & 0xC0) != 0x80)
            ++count;
    }
    return count;
}

std::string jsonEscape(const std::string& text)
{
    std::string result;
    for (char c : text)
    {
        switch (c)
        {
        case '"':  result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 32)
                result += ' ';
            else
                result += c;
        }
    }
    return result;
}

bool isUnicodeWhitespace(std::uint32_t cp)
{
    return cp == 0x0009 || cp == 0x000A || cp == 0x000B || cp == 0x000C ||
        cp == 0x000D || cp == 0x0020 || cp == 0x0085 || cp == 0x00A0 ||
        cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) ||
        cp == 0x2028 || cp == 0x2029 || cp == 0x202F ||
        cp == 0x205F || cp == 0x3000;
}

bool isBlank(const std::string& value)
{
    if (value.empty()) return true;

    // Decode UTF-8 code points so non-ASCII spaces (for example U+00A0)
    // cannot bypass the required-title validation.
    for (std::size_t i = 0; i < value.size();)
    {
        const unsigned char first = static_cast<unsigned char>(value[i]);
        std::uint32_t cp = 0;
        std::size_t length = 1;

        if (first < 0x80) cp = first;
        else if ((first & 0xE0) == 0xC0 && i + 1 < value.size())
        {
            cp = first & 0x1F; length = 2;
        }
        else if ((first & 0xF0) == 0xE0 && i + 2 < value.size())
        {
            cp = first & 0x0F; length = 3;
        }
        else if ((first & 0xF8) == 0xF0 && i + 3 < value.size())
        {
            cp = first & 0x07; length = 4;
        }
        else return false; // malformed UTF-8 is not treated as whitespace

        for (std::size_t j = 1; j < length; ++j)
        {
            const unsigned char next = static_cast<unsigned char>(value[i + j]);
            if ((next & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3F);
        }

        if (!isUnicodeWhitespace(cp)) return false;
        i += length;
    }
    return true;
}

bool getTaskId(const httplib::Request& req, int& id)
{
    if (req.matches.size() < 2)
        return false;

    const std::string value = req.matches[1].str();
    char* end = nullptr;
    long parsed = std::strtol(value.c_str(), &end, 10);

    if (end == value.c_str() || *end != '\0' ||
        parsed <= 0 || parsed > std::numeric_limits<int>::max())
        return false;

    id = static_cast<int>(parsed);
    return true;
}

void sendJsonError(httplib::Response& res, int status, const std::string& error)
{
    res.status = status;
    res.set_content(
        "{\"error\":\"" + jsonEscape(error) + "\"}",
        "application/json; charset=utf-8"
    );
}

// TEMPORARY TEST-ONLY callback for BUG-02 error injection.
// Remove this function after completing the controlled error test.
int interruptQuery(void*)
{
    return 1; // Interrupt the SQLite query.
}

int main()
{
    sqlite3* db = nullptr;
    int result = sqlite3_open("todo.db", &db);

    if (result != SQLITE_OK)
    {
        std::cerr << "Database connection failed: "
            << (db ? sqlite3_errmsg(db) : "unknown error") << std::endl;
        if (db) sqlite3_close(db);
        return 1;
    }

    std::cout << "Database connected successfully!" << std::endl;

    const char* createTableSQL =
        "CREATE TABLE IF NOT EXISTS tasks ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "title TEXT NOT NULL,"
        "description TEXT,"
        "is_completed INTEGER NOT NULL DEFAULT 0,"
        "created_at TEXT NOT NULL DEFAULT "
        "(datetime('now','localtime'))"
        ");";

    char* errorMessage = nullptr;
    result = sqlite3_exec(db, createTableSQL, nullptr, nullptr, &errorMessage);

    if (result != SQLITE_OK)
    {
        std::cerr << "Table creation failed: "
            << (errorMessage ? errorMessage : "unknown error") << std::endl;
        sqlite3_free(errorMessage);
        sqlite3_close(db);
        return 1;
    }

    httplib::Server server;

    server.Get("/", [](const httplib::Request&, httplib::Response& res)
        {
            std::ifstream file("www/index.html");
            if (!file.is_open())
            {
                res.status = 404;
                res.set_content("HTML file not found!", "text/plain; charset=utf-8");
                return;
            }

            std::stringstream buffer;
            buffer << file.rdbuf();
            res.set_content(buffer.str(), "text/html; charset=utf-8");
        });

    // Read all tasks
    server.Get("/api/tasks", [db](const httplib::Request& req, httplib::Response& res)
        {
            const char* sql =
                "SELECT id, title, description, is_completed, created_at "
                "FROM tasks ORDER BY id DESC;";

            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                sendJsonError(res, 500, "Database query failed");
                return;
            }

            std::string json = "[";
            bool first = true;

            // TEMPORARY TEST-ONLY fault injection:
            // Add ?test_sqlite_error=1 to force sqlite3_step() to fail.
            if (req.has_param("test_sqlite_error") &&
                req.get_param_value("test_sqlite_error") == "1")
            {
                sqlite3_progress_handler(db, 1, interruptQuery, nullptr);
            }

            int stepResult = SQLITE_OK;
            while ((stepResult = sqlite3_step(stmt)) == SQLITE_ROW)
            {
                if (!first) json += ",";
                first = false;

                int id = sqlite3_column_int(stmt, 0);
                const unsigned char* title = sqlite3_column_text(stmt, 1);
                const unsigned char* description = sqlite3_column_text(stmt, 2);
                int completed = sqlite3_column_int(stmt, 3);
                const unsigned char* createdAt = sqlite3_column_text(stmt, 4);

                json += "{";
                json += "\"id\":" + std::to_string(id) + ",";
                json += "\"title\":\"" + jsonEscape(title ?
                    reinterpret_cast<const char*>(title) : "") + "\",";
                json += "\"description\":\"" + jsonEscape(description ?
                    reinterpret_cast<const char*>(description) : "") + "\",";
                json += "\"is_completed\":" + std::string(completed ? "true" : "false") + ",";
                json += "\"created_at\":\"" + jsonEscape(createdAt ?
                    reinterpret_cast<const char*>(createdAt) : "") + "\"";
                json += "}";
            }

            // Always disable the temporary progress handler before returning.
            sqlite3_progress_handler(db, 0, nullptr, nullptr);
            sqlite3_finalize(stmt);
            if (stepResult != SQLITE_DONE)
            {
                sendJsonError(res, 500, "Database query failed");
                return;
            }
            json += "]";
            res.set_content(json, "application/json; charset=utf-8");
        });

    // Create a task (Sprint 1 + input length validation)
    server.Post("/api/tasks", [db](const httplib::Request& req, httplib::Response& res)
        {
            if (!req.has_param("title"))
            {
                sendJsonError(res, 400, "Title is required");
                return;
            }

            std::string title = req.get_param_value("title");
            std::string description = req.has_param("description") ?
                req.get_param_value("description") : "";

            if (isBlank(title))
            {
                sendJsonError(res, 400, "Title cannot be empty");
                return;
            }
            if (utf8Length(title) > MAX_TITLE_LENGTH)
            {
                sendJsonError(res, 400, "Title must be at most 100 characters");
                return;
            }
            if (utf8Length(description) > MAX_DESCRIPTION_LENGTH)
            {
                sendJsonError(res, 400, "Description must be at most 500 characters");
                return;
            }

            const char* sql = "INSERT INTO tasks (title, description) VALUES (?, ?);";
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                sendJsonError(res, 500, "Database error");
                return;
            }

            sqlite3_bind_text(stmt, 1, title.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, description.c_str(), -1, SQLITE_TRANSIENT);

            if (sqlite3_step(stmt) != SQLITE_DONE)
            {
                sqlite3_finalize(stmt);
                sendJsonError(res, 500, "Could not save task");
                return;
            }

            int newId = static_cast<int>(sqlite3_last_insert_rowid(db));
            sqlite3_finalize(stmt);

            res.status = 201;
            res.set_content(
                "{\"message\":\"Task created successfully\",\"id\":" +
                std::to_string(newId) + "}",
                "application/json; charset=utf-8"
            );
        });

    // Edit a task's title and description
    server.Put(R"(/api/tasks/([0-9]+))",
        [db](const httplib::Request& req, httplib::Response& res)
        {
            int id = 0;
            if (!getTaskId(req, id))
            {
                sendJsonError(res, 400, "Invalid task ID");
                return;
            }
            if (!req.has_param("title"))
            {
                sendJsonError(res, 400, "Title is required");
                return;
            }

            std::string title = req.get_param_value("title");
            std::string description = req.has_param("description") ?
                req.get_param_value("description") : "";

            if (isBlank(title))
            {
                sendJsonError(res, 400, "Title cannot be empty");
                return;
            }
            if (utf8Length(title) > MAX_TITLE_LENGTH)
            {
                sendJsonError(res, 400, "Title must be at most 100 characters");
                return;
            }
            if (utf8Length(description) > MAX_DESCRIPTION_LENGTH)
            {
                sendJsonError(res, 400, "Description must be at most 500 characters");
                return;
            }

            const char* sql =
                "UPDATE tasks SET title = ?, description = ? WHERE id = ?;";
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                sendJsonError(res, 500, "Database error");
                return;
            }

            sqlite3_bind_text(stmt, 1, title.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, description.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 3, id);

            int stepResult = sqlite3_step(stmt);
            int changedRows = sqlite3_changes(db);
            sqlite3_finalize(stmt);

            if (stepResult != SQLITE_DONE)
            {
                sendJsonError(res, 500, "Could not update task");
                return;
            }
            if (changedRows == 0)
            {
                sendJsonError(res, 404, "Task not found");
                return;
            }

            res.set_content("{\"message\":\"Task updated successfully\"}",
                "application/json; charset=utf-8");
        });

    // Change task completion status (true/false)
    server.Patch(R"(/api/tasks/([0-9]+)/status)",
        [db](const httplib::Request& req, httplib::Response& res)
        {
            int id = 0;
            if (!getTaskId(req, id))
            {
                sendJsonError(res, 400, "Invalid task ID");
                return;
            }
            if (!req.has_param("is_completed"))
            {
                sendJsonError(res, 400, "Task status is required");
                return;
            }

            std::string status = req.get_param_value("is_completed");
            int completed = -1;
            if (status == "true" || status == "1") completed = 1;
            else if (status == "false" || status == "0") completed = 0;
            else
            {
                sendJsonError(res, 400, "Invalid task status");
                return;
            }

            const char* sql = "UPDATE tasks SET is_completed = ? WHERE id = ?;";
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                sendJsonError(res, 500, "Database error");
                return;
            }

            sqlite3_bind_int(stmt, 1, completed);
            sqlite3_bind_int(stmt, 2, id);

            int stepResult = sqlite3_step(stmt);
            int changedRows = sqlite3_changes(db);
            sqlite3_finalize(stmt);

            if (stepResult != SQLITE_DONE)
            {
                sendJsonError(res, 500, "Could not update task status");
                return;
            }
            if (changedRows == 0)
            {
                sendJsonError(res, 404, "Task not found");
                return;
            }

            res.set_content("{\"message\":\"Task status updated successfully\"}",
                "application/json; charset=utf-8");
        });

    // Delete a task
    server.Delete(R"(/api/tasks/([0-9]+))",
        [db](const httplib::Request& req, httplib::Response& res)
        {
            int id = 0;
            if (!getTaskId(req, id))
            {
                sendJsonError(res, 400, "Invalid task ID");
                return;
            }

            const char* sql = "DELETE FROM tasks WHERE id = ?;";
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            {
                sendJsonError(res, 500, "Database error");
                return;
            }

            sqlite3_bind_int(stmt, 1, id);
            int stepResult = sqlite3_step(stmt);
            int changedRows = sqlite3_changes(db);
            sqlite3_finalize(stmt);

            if (stepResult != SQLITE_DONE)
            {
                sendJsonError(res, 500, "Could not delete task");
                return;
            }
            if (changedRows == 0)
            {
                sendJsonError(res, 404, "Task not found");
                return;
            }

            res.set_content("{\"message\":\"Task deleted successfully\"}",
                "application/json; charset=utf-8");
        });

    std::cout << "Todo App server is starting..." << std::endl;
    std::cout << "Open: http://localhost:8090" << std::endl;

    if (!server.listen("127.0.0.1", 8090))
    {
        std::cerr << "Server failed to start!" << std::endl;
        sqlite3_close(db);
        return 1;
    }

    sqlite3_close(db);
    return 0;
}