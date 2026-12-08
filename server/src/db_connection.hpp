#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>

struct sqlite3;
struct sqlite3_stmt;

namespace zhongnan {

class CachedStatement;

class DbConnection {
public:
    enum class Mode { read_write, read_only };

    explicit DbConnection(const std::string& path, Mode mode = Mode::read_write);
    ~DbConnection();

    DbConnection(const DbConnection&) = delete;
    DbConnection& operator=(const DbConnection&) = delete;
    DbConnection(DbConnection&&) = delete;
    DbConnection& operator=(DbConnection&&) = delete;

    sqlite3* raw() const noexcept { return db_; }
    const std::string& path() const noexcept { return path_; }
    Mode mode() const noexcept { return mode_; }

    void execute(const char* sql);
    sqlite3_stmt* acquire_statement(const char* sql);
    std::size_t cached_statement_count() const noexcept { return statements_.size(); }

    int changes() const noexcept;
    int total_changes() const noexcept;
    std::int64_t last_insert_rowid() const noexcept;
    [[noreturn]] void throw_last_error() const;

private:
    friend class CachedStatement;

    struct CachedEntry {
        sqlite3_stmt* stmt = nullptr;
        bool in_use = false;
    };

    struct StatementCheckout {
        sqlite3_stmt* stmt = nullptr;
        bool* in_use = nullptr;
        bool transient = false;
    };

    StatementCheckout checkout_statement(const char* sql);
    void close() noexcept;

    std::string path_;
    Mode mode_ = Mode::read_write;
    sqlite3* db_ = nullptr;
    std::map<std::string, CachedEntry, std::less<>> statements_;
};

class CachedStatement {
public:
    CachedStatement(DbConnection& conn, const char* sql);
    ~CachedStatement();

    CachedStatement(const CachedStatement&) = delete;
    CachedStatement& operator=(const CachedStatement&) = delete;

    void bind(int index, std::int64_t value);
    void bind(int index, const std::string& value);
    bool row();
    void write();
    std::int64_t integer(int index) const;
    std::string text(int index) const;

private:
    DbConnection* conn_ = nullptr;
    sqlite3_stmt* stmt_ = nullptr;
    bool* in_use_ = nullptr;
    bool transient_ = false;
};

class DbTransaction {
public:
    explicit DbTransaction(DbConnection& conn);
    ~DbTransaction();

    DbTransaction(const DbTransaction&) = delete;
    DbTransaction& operator=(const DbTransaction&) = delete;

    void commit();

private:
    DbConnection* conn_ = nullptr;
    bool committed_ = false;
};

}  // namespace zhongnan
