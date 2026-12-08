#include "db_connection.hpp"

#include <sqlite3.h>

#include <stdexcept>
#include <string_view>
#include <utility>

namespace zhongnan {
namespace {

bool is_memory_path(const std::string& path) noexcept {
    return path == ":memory:" || path.find("mode=memory") != std::string::npos;
}

}  // namespace

DbConnection::DbConnection(const std::string& path, Mode mode) : path_(path), mode_(mode) {
    const int flags = mode_ == Mode::read_write
        ? (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE)
        : SQLITE_OPEN_READONLY;
    const int rc = sqlite3_open_v2(path_.c_str(), &db_, flags, nullptr);
    if (rc != SQLITE_OK) {
        const std::string msg = db_ ? sqlite3_errmsg(db_) : "open game database failed";
        close();
        throw std::runtime_error(msg);
    }
    try {
        if (sqlite3_busy_timeout(db_, 3000) != SQLITE_OK) {
            throw_last_error();
        }
        if (mode_ == Mode::read_write) {
            execute("PRAGMA foreign_keys = ON;");
            if (!is_memory_path(path_)) {
                execute("PRAGMA journal_mode = WAL; "
                        "PRAGMA synchronous = NORMAL; "
                        "PRAGMA temp_store = MEMORY; "
                        "PRAGMA cache_size = -16000;");
            }
        } else {
            execute("PRAGMA query_only = ON; "
                    "PRAGMA temp_store = MEMORY; "
                    "PRAGMA cache_size = -16000;");
        }
    } catch (...) {
        close();
        throw;
    }
}

DbConnection::~DbConnection() {
    close();
}

DbConnection::DbConnection(DbConnection&& other) noexcept
    : path_(std::move(other.path_)),
      mode_(other.mode_),
      db_(std::exchange(other.db_, nullptr)),
      statements_(std::move(other.statements_)) {
    other.statements_.clear();
}

DbConnection& DbConnection::operator=(DbConnection&& other) noexcept {
    if (this != &other) {
        close();
        path_ = std::move(other.path_);
        mode_ = other.mode_;
        db_ = std::exchange(other.db_, nullptr);
        statements_ = std::move(other.statements_);
        other.statements_.clear();
    }
    return *this;
}

void DbConnection::close() noexcept {
    for (auto& [sql, stmt] : statements_) {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
    statements_.clear();
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

void DbConnection::execute(const char* sql) {
    if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw_last_error();
    }
}

sqlite3_stmt* DbConnection::acquire_statement(const char* sql) {
    const std::string_view key(sql);
    const auto found = statements_.find(key);
    if (found != statements_.end()) {
        sqlite3_reset(found->second);
        sqlite3_clear_bindings(found->second);
        return found->second;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw_last_error();
    }
    try {
        statements_.emplace(std::string(key), stmt);
    } catch (...) {
        sqlite3_finalize(stmt);
        throw;
    }
    return stmt;
}

int DbConnection::changes() const noexcept {
    return sqlite3_changes(db_);
}

int DbConnection::total_changes() const noexcept {
    return sqlite3_total_changes(db_);
}

std::int64_t DbConnection::last_insert_rowid() const noexcept {
    return sqlite3_last_insert_rowid(db_);
}

[[noreturn]] void DbConnection::throw_last_error() const {
    throw std::runtime_error(db_ ? sqlite3_errmsg(db_) : "sqlite database closed");
}

CachedStatement::CachedStatement(DbConnection& conn, const char* sql)
    : conn_(&conn), stmt_(conn.acquire_statement(sql)) {}

CachedStatement::~CachedStatement() {
    if (stmt_ != nullptr) {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }
}

void CachedStatement::bind(int index, std::int64_t value) {
    if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) {
        conn_->throw_last_error();
    }
}

void CachedStatement::bind(int index, const std::string& value) {
    if (sqlite3_bind_text64(stmt_, index, value.data(), value.size(),
                            SQLITE_TRANSIENT, SQLITE_UTF8) != SQLITE_OK) {
        conn_->throw_last_error();
    }
}

bool CachedStatement::row() {
    const int result = sqlite3_step(stmt_);
    if (result == SQLITE_ROW) return true;
    if (result != SQLITE_DONE) conn_->throw_last_error();
    return false;
}

void CachedStatement::write() {
    if (sqlite3_step(stmt_) != SQLITE_DONE) {
        conn_->throw_last_error();
    }
}

std::int64_t CachedStatement::integer(int index) const {
    return sqlite3_column_int64(stmt_, index);
}

std::string CachedStatement::text(int index) const {
    const auto* value = sqlite3_column_text(stmt_, index);
    if (value == nullptr) return {};
    return {reinterpret_cast<const char*>(value),
            static_cast<std::size_t>(sqlite3_column_bytes(stmt_, index))};
}

DbTransaction::DbTransaction(DbConnection& conn) : conn_(&conn) {
    conn_->execute("BEGIN IMMEDIATE");
}

DbTransaction::~DbTransaction() {
    if (!committed_ && conn_ != nullptr && conn_->raw() != nullptr) {
        sqlite3_exec(conn_->raw(), "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

void DbTransaction::commit() {
    conn_->execute("COMMIT");
    committed_ = true;
}

}  // namespace zhongnan
