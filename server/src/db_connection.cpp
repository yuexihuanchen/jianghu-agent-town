#include "db_connection.hpp"

#include <sqlite3.h>

#include <stdexcept>
#include <string_view>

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

void DbConnection::close() noexcept {
    for (auto& [sql, entry] : statements_) {
        if (entry.stmt != nullptr) {
            sqlite3_finalize(entry.stmt);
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
        sqlite3_reset(found->second.stmt);
        sqlite3_clear_bindings(found->second.stmt);
        return found->second.stmt;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw_last_error();
    }
    try {
        statements_.emplace(std::string(key), CachedEntry{stmt, false});
    } catch (...) {
        sqlite3_finalize(stmt);
        throw;
    }
    return stmt;
}

DbConnection::StatementCheckout DbConnection::checkout_statement(const char* sql) {
    const std::string_view key(sql);
    const auto found = statements_.find(key);
    if (found != statements_.end()) {
        if (!found->second.in_use) {
            found->second.in_use = true;
            sqlite3_reset(found->second.stmt);
            sqlite3_clear_bindings(found->second.stmt);
            return StatementCheckout{found->second.stmt, &found->second.in_use, false};
        }
        sqlite3_stmt* transient = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &transient, nullptr) != SQLITE_OK) {
            throw_last_error();
        }
        return StatementCheckout{transient, nullptr, true};
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw_last_error();
    }
    try {
        auto [it, inserted] = statements_.emplace(std::string(key), CachedEntry{stmt, true});
        (void)inserted;
        return StatementCheckout{stmt, &it->second.in_use, false};
    } catch (...) {
        sqlite3_finalize(stmt);
        throw;
    }
}

int DbConnection::changes() const noexcept {
    return db_ ? sqlite3_changes(db_) : 0;
}

int DbConnection::total_changes() const noexcept {
    return db_ ? sqlite3_total_changes(db_) : 0;
}

std::int64_t DbConnection::last_insert_rowid() const noexcept {
    return db_ ? sqlite3_last_insert_rowid(db_) : 0;
}

[[noreturn]] void DbConnection::throw_last_error() const {
    throw std::runtime_error(db_ ? sqlite3_errmsg(db_) : "sqlite database closed");
}

CachedStatement::CachedStatement(DbConnection& conn, const char* sql) : conn_(&conn) {
    const auto checkout = conn.checkout_statement(sql);
    stmt_ = checkout.stmt;
    in_use_ = checkout.in_use;
    transient_ = checkout.transient;
}

CachedStatement::~CachedStatement() {
    if (stmt_ != nullptr) {
        if (transient_) {
            sqlite3_finalize(stmt_);
        } else {
            sqlite3_reset(stmt_);
            sqlite3_clear_bindings(stmt_);
            if (in_use_ != nullptr) {
                *in_use_ = false;
            }
        }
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
