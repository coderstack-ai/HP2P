#ifndef HYBRID_CHAT_DB_UTIL_H_
#define HYBRID_CHAT_DB_UTIL_H_

#include "sqlite3.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace chat_db {

inline void CopyText(char* dest, std::size_t capacity, const unsigned char* text) {
  if (capacity == 0) {
    return;
  }
  std::size_t length = 0;
  if (text != nullptr) {
    length = std::strlen(reinterpret_cast<const char*>(text));
  }
  if (length >= capacity) {
    length = capacity - 1;
    while (length > 0 && (text[length] & 0xc0) == 0x80) {
      --length;
    }
  }
  if (length > 0) {
    std::memcpy(dest, text, length);
  }
  dest[length] = '\0';
}

class Statement {
 public:
  Statement() = default;
  explicit Statement(sqlite3_stmt* stmt) : stmt_(stmt) {}
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;
  Statement(Statement&& other) noexcept : stmt_(other.stmt_) { other.stmt_ = nullptr; }
  Statement& operator=(Statement&& other) noexcept {
    if (this != &other) {
      sqlite3_finalize(stmt_);
      stmt_ = other.stmt_;
      other.stmt_ = nullptr;
    }
    return *this;
  }
  ~Statement() { sqlite3_finalize(stmt_); }

  sqlite3_stmt* Get() const { return stmt_; }

 private:
  sqlite3_stmt* stmt_ = nullptr;
};

inline bool Prepare(sqlite3* db, const char* sql, Statement& out, std::string& error) {
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    error = sqlite3_errmsg(db);
    return false;
  }
  out = Statement(stmt);
  return true;
}

inline bool Exec(sqlite3* db, const char* sql, std::string& error) {
  char* message = nullptr;
  if (sqlite3_exec(db, sql, nullptr, nullptr, &message) != SQLITE_OK) {
    error = message != nullptr ? message : "sqlite exec failed";
    sqlite3_free(message);
    return false;
  }
  return true;
}

inline void CloseDb(sqlite3*& db) {
  if (db != nullptr) {
    sqlite3_close(db);
    db = nullptr;
  }
}

inline bool OpenDb(sqlite3*& db, const std::string& path, const char* schema, std::string& error) {
  CloseDb(db);
  if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) !=
      SQLITE_OK) {
    error = db != nullptr ? sqlite3_errmsg(db) : "sqlite open failed";
    CloseDb(db);
    return false;
  }
  return Exec(db, schema, error);
}

inline std::filesystem::path DataDir() {
#ifdef _WIN32
  PWSTR wide = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &wide)) && wide != nullptr) {
    std::filesystem::path path(wide);
    CoTaskMemFree(wide);
    return path / "HP2P";
  }
  if (wide != nullptr) {
    CoTaskMemFree(wide);
  }
  return {};
#else
  const char* xdg = std::getenv("XDG_DATA_HOME");
  if (xdg != nullptr && xdg[0] != '\0') {
    return std::filesystem::path(xdg) / "HP2P";
  }
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".local" / "share" / "HP2P";
  }
  return {};
#endif
}

}  // namespace chat_db

#endif
