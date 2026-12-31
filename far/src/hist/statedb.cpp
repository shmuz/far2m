#include "headers.hpp"

#include "statedb.hpp"

#include <sys/stat.h>
#include <unistd.h>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <ctime>

static bool IsCorruptRC(int rc)
{
	const int base = rc & 0xFF;
	return base == SQLITE_CORRUPT || base == SQLITE_NOTADB;
}

// --- StateStmt ---

StateStmt::StateStmt(sqlite3 *db, const char *sql)
{
	if (db && sql) {
		_last_rc = sqlite3_prepare_v2(db, sql, -1, &_stmt, nullptr);
		if (_last_rc != SQLITE_OK) {
			_stmt = nullptr;
		}
	}
}

StateStmt::~StateStmt()
{
	if (_stmt) {
		sqlite3_finalize(_stmt);
	}
}

StateStmt::StateStmt(StateStmt &&other) noexcept
	: _stmt(other._stmt), _last_rc(other._last_rc)
{
	other._stmt = nullptr;
	other._last_rc = SQLITE_OK;
}

StateStmt &StateStmt::operator=(StateStmt &&other) noexcept
{
	if (this != &other) {
		if (_stmt) {
			sqlite3_finalize(_stmt);
		}
		_stmt = other._stmt;
		_last_rc = other._last_rc;
		other._stmt = nullptr;
		other._last_rc = SQLITE_OK;
	}
	return *this;
}

bool StateStmt::BindInt(int idx, int val)
{
	if (!_stmt)
		return false;
	_last_rc = sqlite3_bind_int(_stmt, idx, val);
	return _last_rc == SQLITE_OK;
}

bool StateStmt::BindInt64(int idx, int64_t val)
{
	if (!_stmt)
		return false;
	_last_rc = sqlite3_bind_int64(_stmt, idx, static_cast<sqlite3_int64>(val));
	return _last_rc == SQLITE_OK;
}

bool StateStmt::BindText(int idx, const std::string &val)
{
	if (!_stmt)
		return false;
	_last_rc = sqlite3_bind_text(_stmt, idx, val.data(), static_cast<int>(val.size()), SQLITE_TRANSIENT);
	return _last_rc == SQLITE_OK;
}

bool StateStmt::BindBlob(int idx, const void *data, size_t size)
{
	if (!_stmt)
		return false;
	if (!data || size == 0) {
		_last_rc = sqlite3_bind_null(_stmt, idx);
	}
	else {
		_last_rc = sqlite3_bind_blob(_stmt, idx, data, static_cast<int>(size), SQLITE_TRANSIENT);
	}
	return _last_rc == SQLITE_OK;
}

bool StateStmt::BindNull(int idx)
{
	if (!_stmt)
		return false;
	_last_rc = sqlite3_bind_null(_stmt, idx);
	return _last_rc == SQLITE_OK;
}

int StateStmt::Step()
{
	if (!_stmt)
		return SQLITE_MISUSE;
	_last_rc = sqlite3_step(_stmt);
	return _last_rc;
}

void StateStmt::Reset()
{
	if (_stmt) {
		sqlite3_reset(_stmt);
		sqlite3_clear_bindings(_stmt);
		_last_rc = SQLITE_OK;
	}
}

bool StateStmt::ColumnIsNull(int col) const
{
	return !_stmt || sqlite3_column_type(_stmt, col) == SQLITE_NULL;
}

int StateStmt::ColumnInt(int col) const
{
	return _stmt ? sqlite3_column_int(_stmt, col) : 0;
}

int64_t StateStmt::ColumnInt64(int col) const
{
	return _stmt ? static_cast<int64_t>(sqlite3_column_int64(_stmt, col)) : 0;
}

std::string StateStmt::ColumnText(int col) const
{
	if (!_stmt)
		return {};
	const unsigned char *text = sqlite3_column_text(_stmt, col);
	if (!text)
		return {};
	const int len = sqlite3_column_bytes(_stmt, col);
	return std::string(reinterpret_cast<const char *>(text), len > 0 ? static_cast<size_t>(len) : 0);
}

bool StateStmt::ColumnBlob(int col, std::vector<uint8_t> &out) const
{
	out.clear();
	if (!_stmt || sqlite3_column_type(_stmt, col) == SQLITE_NULL)
		return false;
	const void *data = sqlite3_column_blob(_stmt, col);
	const int len = sqlite3_column_bytes(_stmt, col);
	if (!data || len <= 0)
		return false;
	const auto *bytes = static_cast<const uint8_t *>(data);
	out.assign(bytes, bytes + len);
	return true;
}

// --- StateTx ---

StateTx::StateTx(sqlite3 *db) : _db(db)
{
	if (_db) {
		_last_rc = sqlite3_exec(_db, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
		_active = (_last_rc == SQLITE_OK);
	}
}

StateTx::~StateTx()
{
	Rollback();
}

StateTx::StateTx(StateTx &&other) noexcept
	: _db(other._db), _active(other._active), _last_rc(other._last_rc)
{
	other._db = nullptr;
	other._active = false;
	other._last_rc = SQLITE_OK;
}

StateTx &StateTx::operator=(StateTx &&other) noexcept
{
	if (this != &other) {
		Rollback();
		_db = other._db;
		_active = other._active;
		_last_rc = other._last_rc;
		other._db = nullptr;
		other._active = false;
		other._last_rc = SQLITE_OK;
	}
	return *this;
}

bool StateTx::Commit()
{
	if (!_active || !_db)
		return false;

	_last_rc = sqlite3_exec(_db, "COMMIT;", nullptr, nullptr, nullptr);
	_active = false;
	if (_last_rc != SQLITE_OK) {
		if (!sqlite3_get_autocommit(_db)) {
			sqlite3_exec(_db, "ROLLBACK;", nullptr, nullptr, nullptr);
		}
		return false;
	}
	return true;
}

void StateTx::Rollback()
{
	if (_active && _db) {
		sqlite3_exec(_db, "ROLLBACK;", nullptr, nullptr, nullptr);
		_active = false;
	}
}

// --- StateDB::Session ---

StateStmt StateDB::Session::Prepare(const char *sql)
{
	StateStmt stmt(_db, sql);
	if (!stmt && _db) {
		ReportError(stmt.LastRC(), sql);
	}
	return stmt;
}

bool StateDB::Session::Exec(const char *sql)
{
	if (!_db || !sql)
		return false;
	const int rc = sqlite3_exec(_db, sql, nullptr, nullptr, nullptr);
	if (rc != SQLITE_OK) {
		ReportError(rc, sql);
		return false;
	}
	return true;
}

StateTx StateDB::Session::BeginImmediate()
{
	StateTx tx(_db);
	if (!tx && _db) {
		ReportError(tx.LastRC(), "BEGIN IMMEDIATE");
	}
	return tx;
}

uint32_t StateDB::Session::DataVersion()
{
	StateStmt stmt = Prepare("PRAGMA data_version;");
	if (!stmt)
		return 0;
	const int rc = stmt.Step();
	if (rc == SQLITE_ROW) {
		return static_cast<uint32_t>(stmt.ColumnInt64(0));
	}
	if (rc != SQLITE_DONE) {
		ReportError(rc, "PRAGMA data_version");
	}
	return 0;
}

bool StateDB::Session::GetMeta(const std::string &key, std::string &value)
{
	StateStmt stmt = Prepare("SELECT value FROM meta WHERE key = ?1;");
	if (!stmt || !stmt.BindText(1, key))
		return false;
	const int rc = stmt.Step();
	if (rc == SQLITE_ROW) {
		value = stmt.ColumnText(0);
		return true;
	}
	if (rc != SQLITE_DONE) {
		ReportError(rc, "GetMeta");
	}
	return false;
}

bool StateDB::Session::SetMeta(const std::string &key, const std::string &value)
{
	StateStmt stmt = Prepare("INSERT OR REPLACE INTO meta (key, value) VALUES (?1, ?2);");
	if (!stmt || !stmt.BindText(1, key) || !stmt.BindText(2, value))
		return false;
	const int rc = stmt.Step();
	if (rc != SQLITE_DONE) {
		ReportError(rc, "SetMeta");
		return false;
	}
	return true;
}

void StateDB::Session::ReportError(int rc, const char *context)
{
	if (rc == SQLITE_OK || rc == SQLITE_ROW || rc == SQLITE_DONE)
		return;

	fprintf(stderr, "StateDB error (%d: %s) in %s\n",
			rc, _db ? sqlite3_errmsg(_db) : sqlite3_errstr(rc),
			context ? context : "?");

	if (IsCorruptRC(rc)) {
		_owner._corrupt = true;
	}
}

// --- StateDB ---

StateDB::StateDB() = default;

StateDB::~StateDB()
{
	Close();
}

StateDB &StateDB::Instance()
{
	static StateDB s_instance;
	return s_instance;
}

bool StateDB::EnsureParentDir(const std::string &file_path)
{
	const size_t slash = file_path.rfind('/');
	if (slash == std::string::npos || slash == 0)
		return true;

	const std::string dir = file_path.substr(0, slash);
	for (size_t pos = 1; pos <= dir.size(); ++pos) {
		if (pos == dir.size() || dir[pos] == '/') {
			const std::string sub = dir.substr(0, pos);
			struct stat st {};
			if (stat(sub.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
				continue;
			if (mkdir(sub.c_str(), 0755) != 0 && errno != EEXIST)
				return false;
		}
	}
	return true;
}

void StateDB::TryEnableWal(sqlite3 *db)
{
	bool wal_ok = false;
	{
		StateStmt stmt(db, "PRAGMA journal_mode = WAL;");
		if (stmt && stmt.Step() == SQLITE_ROW) {
			std::string mode = stmt.ColumnText(0);
			for (char &ch : mode) {
				ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
			}
			wal_ok = (mode == "wal");
		}
	}

	if (!wal_ok) {
		// Graceful fallback for network mounts (NFS/SSHFS) that reject WAL shared memory
		sqlite3_exec(db, "PRAGMA journal_mode = DELETE;", nullptr, nullptr, nullptr);
	}
}

void StateDB::QuarantineCorruptLocked()
{
	if (_db) {
		sqlite3_close(_db);
		_db = nullptr;
	}
	_corrupt = false;

	if (_db_path.empty())
		return;

	char suffix[64];
	snprintf(suffix, sizeof(suffix), ".corrupt.%lld", static_cast<long long>(time(nullptr)));
	const std::string backup = _db_path + suffix;
	if (rename(_db_path.c_str(), backup.c_str()) == 0) {
		fprintf(stderr, "StateDB: quarantined corrupt database to '%s'\n", backup.c_str());
	}
	else {
		unlink(_db_path.c_str());
	}
	unlink((_db_path + "-wal").c_str());
	unlink((_db_path + "-shm").c_str());
}

int StateDB::InitSchemaLocked()
{
	auto read_version = [&](int &ver) -> int {
		StateStmt stmt(_db, "PRAGMA user_version;");
		if (!stmt)
			return stmt.LastRC();
		const int rc = stmt.Step();
		if (rc == SQLITE_ROW) {
			ver = stmt.ColumnInt(0);
			return SQLITE_OK;
		}
		return (rc == SQLITE_DONE) ? SQLITE_OK : rc;
	};

	int version = 0;
	int rc = read_version(version);
	if (rc != SQLITE_OK)
		return rc;

	if (version >= SCHEMA_VERSION)
		return SQLITE_OK;

	// Must run outside a transaction; persisted in DB header once set.
	TryEnableWal(_db);

	StateTx tx(_db);
	if (!tx)
		return tx.LastRC();

	// Re-check inside write lock in case another far2m instance initialized first.
	rc = read_version(version);
	if (rc != SQLITE_OK)
		return rc;
	if (version >= SCHEMA_VERSION) {
		tx.Commit();
		return SQLITE_OK;
	}

	static const char *const kSchemaDDL =
		"CREATE TABLE IF NOT EXISTS meta ("
		"  key   TEXT PRIMARY KEY,"
		"  value TEXT NOT NULL DEFAULT ''"
		") WITHOUT ROWID;"

		"CREATE TABLE IF NOT EXISTS history ("
		"  id        INTEGER PRIMARY KEY AUTOINCREMENT,"
		"  reg_key   TEXT    NOT NULL,"
		"  name      TEXT    NOT NULL,"
		"  data      TEXT    NOT NULL DEFAULT '',"
		"  file      TEXT    NOT NULL DEFAULT '',"
		"  plugin_id INTEGER NOT NULL DEFAULT 0,"
		"  type      INTEGER NOT NULL DEFAULT 0,"
		"  locked    INTEGER NOT NULL DEFAULT 0,"
		"  ts        INTEGER NOT NULL DEFAULT 0"
		");"
		"CREATE INDEX IF NOT EXISTS idx_history_key_id   ON history (reg_key, id);"
		"CREATE INDEX IF NOT EXISTS idx_history_key_ts   ON history (reg_key, ts DESC, id DESC);"
		"CREATE INDEX IF NOT EXISTS idx_history_key_name ON history (reg_key, name);"

		"CREATE TABLE IF NOT EXISTS poscache ("
		"  kind      INTEGER NOT NULL,"
		"  path      TEXT    NOT NULL,"
		"  p0        INTEGER NOT NULL DEFAULT 0,"
		"  p1        INTEGER NOT NULL DEFAULT 0,"
		"  p2        INTEGER NOT NULL DEFAULT 0,"
		"  p3        INTEGER NOT NULL DEFAULT 0,"
		"  p4        INTEGER NOT NULL DEFAULT 0,"
		"  bookmarks BLOB,"
		"  ts        INTEGER NOT NULL DEFAULT 0,"
		"  PRIMARY KEY (kind, path)"
		") WITHOUT ROWID;"
		"CREATE INDEX IF NOT EXISTS idx_poscache_kind_ts ON poscache (kind, ts ASC);"

		"PRAGMA user_version = 1;";

	rc = sqlite3_exec(_db, kSchemaDDL, nullptr, nullptr, nullptr);
	if (rc != SQLITE_OK)
		return rc;

	return tx.Commit() ? SQLITE_OK : tx.LastRC();
}

bool StateDB::EnsureOpenLocked()
{
	if (_db && !_corrupt)
		return true;

	if (_db_path.empty()) {
		_db_path = InMyConfig("history/state.sqlite3");
	}

	if (_corrupt) {
		QuarantineCorruptLocked();
	}

	if (!EnsureParentDir(_db_path)) {
		fprintf(stderr, "StateDB: failed to create parent directory for '%s'\n", _db_path.c_str());
		return false;
	}

	for (int attempt = 0; attempt < 2; ++attempt) {
		const int open_rc = sqlite3_open_v2(
				_db_path.c_str(), &_db,
				SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
				nullptr);
		if (open_rc != SQLITE_OK) {
			fprintf(stderr, "StateDB: sqlite3_open_v2('%s') failed (%d: %s)\n",
					_db_path.c_str(), open_rc,
					_db ? sqlite3_errmsg(_db) : sqlite3_errstr(open_rc));
			if (_db) {
				sqlite3_close(_db);
				_db = nullptr;
			}
			return false;
		}

		sqlite3_busy_timeout(_db, 3000);
		sqlite3_exec(_db, "PRAGMA synchronous = NORMAL;", nullptr, nullptr, nullptr);

		const int init_rc = InitSchemaLocked();
		if (init_rc == SQLITE_OK)
			return true;

		fprintf(stderr, "StateDB: InitSchema failed (%d: %s)\n",
				init_rc, sqlite3_errmsg(_db));

		if (attempt == 0 && IsCorruptRC(init_rc)) {
			QuarantineCorruptLocked();
			continue;
		}

		sqlite3_close(_db);
		_db = nullptr;
		return false;
	}

	return false;
}

StateDB::Session StateDB::Acquire()
{
	std::unique_lock<std::mutex> lock(_mutex);
	sqlite3 *db = EnsureOpenLocked() ? _db : nullptr;
	return Session(*this, std::move(lock), db);
}

void StateDB::Close()
{
	std::lock_guard<std::mutex> lock(_mutex);
	if (_db) {
		sqlite3_close(_db);
		_db = nullptr;
	}
}

