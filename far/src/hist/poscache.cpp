/*
poscache.cpp

Кэш позиций в файлах для viewer/editor
*/
/*
Copyright (c) 1996 Eugene Roshal
Copyright (c) 2000 Far Group
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the authors may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include "headers.hpp"

#include "poscache.hpp"
#include "statedb.hpp"
#include "config.hpp"
#include "ConfigOpt.hpp"
#include "KeyFileHelper.h"

#include <sys/stat.h>
#include <ctime>

static constexpr uint8_t BOOKMARK_BLOB_VERSION = 1;

FilePositionCache::FilePositionCache(FilePositionCacheKind kind)
	: _kind(kind),
	_legacy_path(InMyConfig((kind == FPCK_VIEWER) ? "history/viewer.pos" : "history/editor.pos"))
{
}

FilePositionCache::~FilePositionCache()
{
	if (IsSaveEnabled() && !_mem_cache.empty()) {
		FlushMemCache();
	}
}

bool FilePositionCache::IsSaveEnabled() const
{
	return (_kind == FPCK_VIEWER && Opt.ViOpt.SavePos)
		|| (_kind == FPCK_EDITOR && Opt.EdOpt.SavePos);
}

const char *FilePositionCache::MigrationMetaKey() const
{
	return (_kind == FPCK_VIEWER) ? "migrated_pos_viewer" : "migrated_pos_editor";
}

static void NormalizePathKey(const wchar_t *name, std::string &path)
{
	if (!name || !*name) {
		path.clear();
		return;
	}

	if (*name != L'<') {
		FARString full_name;
		ConvertNameToFull(name, full_name);
		Wide2MB(full_name, path);

	}
	else {
		Wide2MB(name, path);
	}
}

static size_t ParamCountToSave(const DWORD64 *param)
{
	for (size_t i = POSCACHE_PARAM_COUNT; i != 0; --i) {
		if (param[i - 1] != 0) {
			return i;
		}
	}

	return 0;
}

static size_t PositionCountToSave(const DWORD64 *position)
{
	if (position) {
		for (size_t i = POSCACHE_BOOKMARK_COUNT; i != 0; --i) {
			if (position[i - 1] != POS_NONE) {
				return i;
			}
		}
	}

	return 0;
}

static bool EncodeBookmarks(const PosCache &poscache, std::vector<uint8_t> &out)
{
	out.clear();
	uint8_t counts[POSCACHE_POSITION_COUNT] {};
	size_t total = 0;
	for (size_t i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
		const size_t cnt = PositionCountToSave(poscache.Position[i]);
		counts[i] = static_cast<uint8_t>(cnt);
		total += cnt;
	}
	if (total == 0)
		return false;

	out.reserve(1 + POSCACHE_POSITION_COUNT + total * sizeof(uint64_t));
	out.push_back(BOOKMARK_BLOB_VERSION);
	for (size_t i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
		out.push_back(counts[i]);
	}
	for (size_t i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
		for (size_t j = 0; j < counts[i]; ++j) {
			const uint64_t v = poscache.Position[i][j];
			for (int b = 0; b < 8; ++b) {
				out.push_back(static_cast<uint8_t>((v >> (b * 8)) & 0xFF));
			}
		}
	}
	return true;
}

static void ResetPositions(PosCache &poscache)
{
	for (size_t i = 0; i < ARRAYSIZE(poscache.Position); ++i) {
		if (poscache.Position[i]) {
			memset(poscache.Position[i], 0xff,
				sizeof(poscache.Position[i][0]) * POSCACHE_BOOKMARK_COUNT);
		}
	}
}

static void DecodeBookmarks(const std::vector<uint8_t> &blob, PosCache &poscache)
{
	if (blob.size() < 1 + POSCACHE_POSITION_COUNT || blob[0] != BOOKMARK_BLOB_VERSION)
		return;

	size_t total = 0;
	for (size_t i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
		if (blob[1 + i] > POSCACHE_BOOKMARK_COUNT)
			return;
		total += blob[1 + i];
	}
	if (blob.size() != 1 + POSCACHE_POSITION_COUNT + total * sizeof(uint64_t))
		return;

	size_t off = 1 + POSCACHE_POSITION_COUNT;
	for (size_t i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
		const size_t cnt = blob[1 + i];
		for (size_t j = 0; j < cnt; ++j) {
			uint64_t v = 0;
			for (int b = 0; b < 8; ++b) {
				v |= static_cast<uint64_t>(blob[off++]) << (b * 8);
			}
			if (poscache.Position[i]) {
				poscache.Position[i][j] = v;
			}
		}
	}
}

static void ApplyElementsLimitInTx(StateDB::Session &db, int kind)
{
	ConfigOptAssertLoaded();
	const int64_t max_entries = Opt.MaxPositionCache > 0 ? static_cast<int64_t>(Opt.MaxPositionCache) : 0;
	const int64_t threshold = max_entries + max_entries / 4 + 16;

	int64_t current_count = 0;
	{
		StateStmt cnt_stmt = db.Prepare("SELECT COUNT(*) FROM poscache WHERE kind = ?1;");
		if (!cnt_stmt || !cnt_stmt.BindInt(1, kind))
			return;
		const int rc = cnt_stmt.Step();
		if (rc == SQLITE_ROW) {
			current_count = cnt_stmt.ColumnInt64(0);
		}
		else {
			db.ReportError(rc, "poscache count");
			return;
		}
	}

	if (max_entries == 0 && current_count > 0) {
		StateStmt del_stmt = db.Prepare("DELETE FROM poscache WHERE kind = ?1;");
		if (del_stmt && del_stmt.BindInt(1, kind)) {
			const int rc = del_stmt.Step();
			if (rc != SQLITE_DONE)
				db.ReportError(rc, "poscache clear");
		}
		return;
	}

	if (current_count > threshold) {
		const int64_t to_delete = current_count - max_entries;
		StateStmt del_stmt = db.Prepare(
			"DELETE FROM poscache "
			"WHERE kind = ?1 AND path IN ("
			"  SELECT path FROM poscache WHERE kind = ?1 ORDER BY ts ASC LIMIT ?2"
			");");
		if (del_stmt && del_stmt.BindInt(1, kind) && del_stmt.BindInt64(2, to_delete)) {
			const int rc = del_stmt.Step();
			if (rc != SQLITE_DONE)
				db.ReportError(rc, "poscache evict");
		}
	}
}

static bool QueryRow(StateDB::Session &db, int kind, const std::string &path, PosCache &poscache)
{
	StateStmt stmt = db.Prepare(
		"SELECT p0, p1, p2, p3, p4, bookmarks FROM poscache WHERE kind = ?1 AND path = ?2;");
	if (!stmt || !stmt.BindInt(1, kind) || !stmt.BindText(2, path))
		return false;

	const int rc = stmt.Step();
	if (rc == SQLITE_ROW) {
		for (size_t i = 0; i < POSCACHE_PARAM_COUNT; ++i) {
			poscache.Param[i] = static_cast<DWORD64>(stmt.ColumnInt64(static_cast<int>(i)));
		}
		ResetPositions(poscache);
		std::vector<uint8_t> blob;
		if (stmt.ColumnBlob(5, blob)) {
			DecodeBookmarks(blob, poscache);
		}
		return true;
	}

	if (rc != SQLITE_DONE) {
		db.ReportError(rc, "poscache select");
	}
	return false;
}

void FilePositionCache::MigrateLegacyIfNeeded()
{
	if (_migration_checked)
		return;

	auto db = StateDB::Instance().Acquire();
	if (!db)
		return;

	const std::string meta_key = MigrationMetaKey();
	std::string meta_val;
	if (db.GetMeta(meta_key, meta_val)) {
		_migration_checked = true;
		return;
	}

	struct stat st {};
	const bool has_legacy = (stat(_legacy_path.c_str(), &st) == 0 && S_ISREG(st.st_mode));

	StateTx tx = db.BeginImmediate();
	if (!tx)
		return;

	// Re-check inside write lock so concurrent instances do not double-import.
	if (db.GetMeta(meta_key, meta_val)) {
		tx.Commit();
		_migration_checked = true;
		return;
	}

	if (has_legacy) {
		KeyFileHelper kfh(_legacy_path);
		const std::vector<std::string> sections = kfh.EnumSections();

		StateStmt ins = db.Prepare(
			"INSERT OR IGNORE INTO poscache "
			"(kind, path, p0, p1, p2, p3, p4, bookmarks, ts) "
			"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9);");

		if (ins) {
			DWORD64 pos_buf[POSCACHE_POSITION_COUNT][POSCACHE_BOOKMARK_COUNT];
			std::vector<uint8_t> blob;

			for (const auto &sec : sections) {
				const KeyFileValues *values = kfh.GetSectionValues(sec);
				if (!values)
					continue;

				PosCache pc {};
				values->GetBytes(reinterpret_cast<unsigned char *>(pc.Param), sizeof(pc.Param), "Par");
				for (unsigned int i = 0; i < POSCACHE_POSITION_COUNT; ++i) {
					memset(pos_buf[i], 0xff, sizeof(pos_buf[i]));
					char key[32];
					snprintf(key, sizeof(key), "Pos%u", i);
					values->GetBytes(reinterpret_cast<unsigned char *>(pos_buf[i]),
						sizeof(pos_buf[i]), key);
					pc.Position[i] = pos_buf[i];
				}

				const bool has_bm = EncodeBookmarks(pc, blob);
				if (ParamCountToSave(pc.Param) == 0 && !has_bm)
					continue;

				const unsigned long long ts = kfh.GetULL(sec, "TS", 0);

				ins.Reset();
				ins.BindInt(1, static_cast<int>(_kind));
				ins.BindText(2, sec);
				for (size_t i = 0; i < POSCACHE_PARAM_COUNT; ++i) {
					ins.BindInt64(static_cast<int>(3 + i), static_cast<int64_t>(pc.Param[i]));
				}
				if (has_bm)
					ins.BindBlob(8, blob.data(), blob.size());
				else
					ins.BindNull(8);
				ins.BindInt64(9, static_cast<int64_t>(ts));

				const int rc = ins.Step();
				if (rc != SQLITE_DONE)
					db.ReportError(rc, "poscache migrate");
			}
		}
	}

	db.SetMeta(meta_key, "1");
	if (tx.Commit()) {
		_migration_checked = true;
	}
}

void FilePositionCache::FlushMemCache()
{
	if (_mem_cache.empty())
		return;

	MigrateLegacyIfNeeded();

	auto db = StateDB::Instance().Acquire();
	if (!db)
		return;

	StateTx tx = db.BeginImmediate();
	if (!tx)
		return;

	StateStmt upsert = db.Prepare(
		"INSERT OR REPLACE INTO poscache "
		"(kind, path, p0, p1, p2, p3, p4, bookmarks, ts) "
		"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9);");
	StateStmt del = db.Prepare("DELETE FROM poscache WHERE kind = ?1 AND path = ?2;");
	if (!upsert || !del)
		return;

	bool ok = true;
	for (const auto &kv : _mem_cache) {
		const std::string &path = kv.first;
		const MemEntry &e = kv.second;

		std::string legacy_path = path;
		FilePathHashSuffix(legacy_path);
		if (legacy_path != path) {
			del.Reset();
			del.BindInt(1, static_cast<int>(_kind));
			del.BindText(2, legacy_path);
			const int rc = del.Step();
			if (rc != SQLITE_DONE) {
				db.ReportError(rc, "poscache delete legacy");
				ok = false;
				break;
			}
		}

		if (e.Deleted) {
			del.Reset();
			del.BindInt(1, static_cast<int>(_kind));
			del.BindText(2, path);
			const int rc = del.Step();
			if (rc != SQLITE_DONE) {
				db.ReportError(rc, "poscache delete");
				ok = false;
				break;
			}
		}
		else {
			upsert.Reset();
			upsert.BindInt(1, static_cast<int>(_kind));
			upsert.BindText(2, path);
			for (size_t i = 0; i < POSCACHE_PARAM_COUNT; ++i) {
				upsert.BindInt64(static_cast<int>(3 + i), static_cast<int64_t>(e.Param[i]));
			}
			if (!e.Bookmarks.empty())
				upsert.BindBlob(8, e.Bookmarks.data(), e.Bookmarks.size());
			else
				upsert.BindNull(8);
			upsert.BindInt64(9, e.Ts);
			const int rc = upsert.Step();
			if (rc != SQLITE_DONE) {
				db.ReportError(rc, "poscache upsert");
				ok = false;
				break;
			}
		}
	}

	if (ok) {
		ApplyElementsLimitInTx(db, static_cast<int>(_kind));
		if (tx.Commit()) {
			_mem_cache.clear();
		}
	}
}

void FilePositionCache::AddPosition(const wchar_t *name, PosCache &poscache)
{
	if (!name || !*name)
		return;

	std::string path;
	NormalizePathKey(name, path);
	if (path.empty())
		return;

	MemEntry entry;
	const size_t param_count = ParamCountToSave(poscache.Param);
	const bool has_bookmarks = EncodeBookmarks(poscache, entry.Bookmarks);
	const bool have_some_to_save = (param_count > 0) || has_bookmarks;

	entry.Deleted = !have_some_to_save;
	if (have_some_to_save) {
		memcpy(entry.Param, poscache.Param, sizeof(entry.Param));
		const time_t now = time(nullptr);
		entry.Ts = now > 0 ? static_cast<int64_t>(now) : 0;
	}

	_mem_cache[path] = std::move(entry);

	if (IsSaveEnabled()) {
		FlushMemCache();
	}
}

bool FilePositionCache::GetPosition(const wchar_t *name, PosCache &poscache)
{
	if (!name || !*name)
		return false;

	std::string path;
	NormalizePathKey(name, path);
	if (path.empty())
		return false;

	auto it = _mem_cache.find(path);
	if (it != _mem_cache.end()) {
		if (it->second.Deleted)
			return false;
		memcpy(poscache.Param, it->second.Param, sizeof(poscache.Param));
		ResetPositions(poscache);
		if (!it->second.Bookmarks.empty()) {
			DecodeBookmarks(it->second.Bookmarks, poscache);
		}
		return true;
	}

	MigrateLegacyIfNeeded();

	auto db = StateDB::Instance().Acquire();
	if (!db)
		return false;

	if (QueryRow(db, static_cast<int>(_kind), path, poscache))
		return true;

	// Fallback for legacy-migrated rows whose INI section name had a hash suffix
	std::string legacy_path = path;
	FilePathHashSuffix(legacy_path);
	if (legacy_path != path) {
		return QueryRow(db, static_cast<int>(_kind), legacy_path, poscache);
	}

	return false;
}

