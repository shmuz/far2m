#pragma once

#include <sqlite3.h>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

class StateStmt
{
	sqlite3_stmt *_stmt = nullptr;
	int _last_rc = SQLITE_OK;

public:
	StateStmt() = default;
	StateStmt(sqlite3 *db, const char *sql);
	~StateStmt();

	StateStmt(const StateStmt &) = delete;
	StateStmt &operator=(const StateStmt &) = delete;

	StateStmt(StateStmt &&other) noexcept;
	StateStmt &operator=(StateStmt &&other) noexcept;

	explicit operator bool() const { return _stmt != nullptr; }
	int LastRC() const { return _last_rc; }

	bool BindInt(int idx, int val);
	bool BindInt64(int idx, int64_t val);
	bool BindText(int idx, const std::string &val);
	bool BindBlob(int idx, const void *data, size_t size);
	bool BindNull(int idx);

	int Step();
	void Reset();

	bool ColumnIsNull(int col) const;
	int ColumnInt(int col) const;
	int64_t ColumnInt64(int col) const;
	std::string ColumnText(int col) const;
	bool ColumnBlob(int col, std::vector<uint8_t> &out) const;
};

class StateTx
{
	sqlite3 *_db = nullptr;
	bool _active = false;
	int _last_rc = SQLITE_OK;

public:
	explicit StateTx(sqlite3 *db);
	~StateTx();

	StateTx(const StateTx &) = delete;
	StateTx &operator=(const StateTx &) = delete;

	StateTx(StateTx &&other) noexcept;
	StateTx &operator=(StateTx &&other) noexcept;

	explicit operator bool() const { return _active; }
	int LastRC() const { return _last_rc; }

	bool Commit();
	void Rollback();
};

class StateDB
{
	std::mutex _mutex;
	std::string _db_path;
	sqlite3 *_db = nullptr;
	bool _corrupt = false;

	StateDB();
	~StateDB();

	bool EnsureOpenLocked();
	int InitSchemaLocked();
	void QuarantineCorruptLocked();

	static bool EnsureParentDir(const std::string &file_path);
	static void TryEnableWal(sqlite3 *db);

public:
	static constexpr int SCHEMA_VERSION = 1;

	class Session
	{
		StateDB &_owner;
		std::unique_lock<std::mutex> _lock;
		sqlite3 *_db = nullptr;

	public:
		Session(StateDB &owner, std::unique_lock<std::mutex> &&lock, sqlite3 *db)
			: _owner(owner), _lock(std::move(lock)), _db(db) {}

		Session(const Session &) = delete;
		Session &operator=(const Session &) = delete;

		explicit operator bool() const { return _db != nullptr; }
		sqlite3 *Db() const { return _db; }

		StateStmt Prepare(const char *sql);
		bool Exec(const char *sql);
		StateTx BeginImmediate();

		uint32_t DataVersion();
		bool GetMeta(const std::string &key, std::string &value);
		bool SetMeta(const std::string &key, const std::string &value);

		void ReportError(int rc, const char *context);
	};

	static StateDB &Instance();

	Session Acquire();
	void Close();
};

