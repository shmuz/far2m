/*
history.cpp

История (Alt-F8, Alt-F11, Alt-F12)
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

#include "clipboard.hpp"
#include "config.hpp"
#include "ConfigRW.hpp"
#include "ctrlobj.hpp"
#include "datetime.hpp"
#include "dialog.hpp"
#include "DlgGuid.hpp"
#include "FileMasksProcessor.hpp"
#include "history.hpp"
#include "interf.hpp"
#include "keys.hpp"
#include "lang.hpp"
#include "message.hpp"
#include "statedb.hpp"
#include "vmenu.hpp"

#include <atomic>
#include <cstdlib>

// Legacy INI keys (used only for one-time lazy migration into StateDB)
static const char NKeyExtras[]   = "Extras";
static const char NKeyFiles[]    = "Files";
static const char NKeyLines[]    = "Lines";
static const char NKeyLocks[]    = "Locks";
static const char NKeyPluginId[] = "PluginId";
static const char NKeyTimes[]    = "Times";
static const char NKeyTypes[]    = "Types";
static const char NKeyVersion[]  = "Version";

#define LEGACY_SAVE_VERSION 2

// Bumped on every committed History write in this process so sibling History
// instances sharing the same reg_key detect updates even when SQLite's
// cross-process PRAGMA data_version does not change.
static std::atomic<uint64_t> sLocalHistoryWriteSeq{0};

static int64_t FileTimeToInt64(const FILETIME &ft)
{
	return static_cast<int64_t>(
			(static_cast<uint64_t>(ft.dwHighDateTime) << 32) | static_cast<uint64_t>(ft.dwLowDateTime));
}

static FILETIME Int64ToFileTime(int64_t ts)
{
	const uint64_t u = static_cast<uint64_t>(ts);
	FILETIME ft {};
	ft.dwLowDateTime = static_cast<DWORD>(u & 0xFFFFFFFFu);
	ft.dwHighDateTime = static_cast<DWORD>(u >> 32);
	return ft;
}

static std::string MigrationMetaKey(const std::string &reg_key)
{
	return "migrated_hist:" + reg_key;
}

static std::string RevMetaKey(const std::string &reg_key)
{
	return "hrev:" + reg_key;
}

static uint64_t ReadHistoryRev(StateDB::Session &db, const std::string &reg_key)
{
	std::string val;
	if (!db.GetMeta(RevMetaKey(reg_key), val) || val.empty())
		return 0;
	return strtoull(val.c_str(), nullptr, 10);
}

static uint64_t BumpHistoryRevInTx(StateDB::Session &db, const std::string &reg_key)
{
	const uint64_t next_rev = ReadHistoryRev(db, reg_key) + 1;
	db.SetMeta(RevMetaKey(reg_key), std::to_string(next_rev));
	return next_rev;
}

static bool ExtractLegacyHistoryString(FARString &Trg, const FARString &Src, size_t &Pos)
{
	const size_t SrcLen = Src.GetLength();
	if (Pos >= SrcLen || Src[Pos] != L'[')
		return false;

	size_t Cur = Pos + 1;
	if (Cur >= SrcLen || !iswdigit(Src[Cur]))
		return false;

	size_t Len = 0;
	while (Cur < SrcLen && iswdigit(Src[Cur])) {
		const size_t Digit = static_cast<size_t>(Src[Cur] - L'0');
		if (Digit > SrcLen || Len > (SrcLen - Digit) / 10)
			return false;
		Len = Len * 10 + Digit;
		++Cur;
	}

	if (Cur >= SrcLen || Src[Cur] != L']')
		return false;

	++Cur;
	if (Len > SrcLen - Cur)
		return false;

	Trg = Src.SubStr(Cur, Len);
	Pos = Cur + Len;
	return true;
}

// Parses a legacy INI history section (supporting both v1 and v2 formats).
// Returns false if the section does not exist in INI; true if it exists.
// Output records are in legacy INI order (newest first).
static bool ParseLegacyIniSection(const std::string &reg_key, std::vector<HistoryRecord> &out)
{
	out.clear();
	ConfigReader cfg_reader(reg_key);
	if (!cfg_reader.HasSection())
		return false;

	FARString strLines;
	if (!cfg_reader.GetString(strLines, NKeyLines))
		return true;

	FARString strExtras, strLocks, strTypes, strFiles;
	std::vector<unsigned char> vTimes, vPluginId;

	const int Version = cfg_reader.GetInt(NKeyVersion, LEGACY_SAVE_VERSION - 1);
	cfg_reader.GetBytes(vTimes, NKeyTimes);
	cfg_reader.GetBytes(vPluginId, NKeyPluginId);
	cfg_reader.GetString(strLocks, NKeyLocks);
	cfg_reader.GetString(strTypes, NKeyTypes);
	cfg_reader.GetString(strExtras, NKeyExtras);
	cfg_reader.GetString(strFiles, NKeyFiles);

	size_t LinesPos = 0, TypesPos = 0, LocksPos = 0, TimePos = 0;
	size_t ExtrasPos = 0, FilesPos = 0, PluginIdPos = 0;

	while (LinesPos < strLines.GetLength()) {
		HistoryRecord Rec;

		if (Version == LEGACY_SAVE_VERSION) {
			if (ExtractLegacyHistoryString(Rec.strName, strLines, LinesPos)) {
				ExtractLegacyHistoryString(Rec.strData, strExtras, ExtrasPos);
				ExtractLegacyHistoryString(Rec.strFile, strFiles, FilesPos);
			}
			else {
				break;
			}
		}
		else {
			size_t LineEnd, ExtraEnd;
			if (!strLines.Pos(LineEnd, L'\n', LinesPos))
				LineEnd = strLines.GetLength();

			Rec.strName = strLines.SubStr(LinesPos, LineEnd - LinesPos);
			LinesPos = (LineEnd < strLines.GetLength()) ? (LineEnd + 1) : strLines.GetLength();

			if (ExtrasPos < strExtras.GetLength()) {
				if (!strExtras.Pos(ExtraEnd, L'\n', ExtrasPos))
					ExtraEnd = strExtras.GetLength();

				Rec.strData = strExtras.SubStr(ExtrasPos, ExtraEnd - ExtrasPos);
				ExtrasPos = (ExtraEnd < strExtras.GetLength()) ? (ExtraEnd + 1) : strExtras.GetLength();
			}
		}

		if (TypesPos < strTypes.GetLength()) {
			if (iswdigit(strTypes[TypesPos])) {
				Rec.Type = strTypes[TypesPos] - L'0';
			}
			++TypesPos;
		}

		if (LocksPos < strLocks.GetLength()) {
			if (iswdigit(strLocks[LocksPos])) {
				Rec.Lock = (strLocks[LocksPos] != L'0');
			}
			++LocksPos;
		}

		if (TimePos + sizeof(FILETIME) <= vTimes.size()) {
			memcpy(&Rec.Timestamp, vTimes.data() + TimePos, sizeof(FILETIME));
			TimePos += sizeof(FILETIME);
		}

		if (PluginIdPos + sizeof(uint32_t) <= vPluginId.size()) {
			memcpy(&Rec.PluginId, vPluginId.data() + PluginIdPos, sizeof(uint32_t));
			PluginIdPos += sizeof(uint32_t);
		}

		out.push_back(std::move(Rec));
	}

	return true;
}

static bool MigrateLegacyKeyIfNeeded(StateDB::Session &db, const std::string &reg_key)
{
	const std::string meta_key = MigrationMetaKey(reg_key);
	std::string meta_val;
	if (db.GetMeta(meta_key, meta_val))
		return true;

	std::vector<HistoryRecord> records;
	if (!ParseLegacyIniSection(reg_key, records))
		return false;

	StateTx tx = db.BeginImmediate();
	if (!tx)
		return false;

	// Re-check inside write lock so concurrent instances do not double-import.
	if (db.GetMeta(meta_key, meta_val)) {
		tx.Commit();
		return true;
	}

	if (!records.empty()) {
		StateStmt ins = db.Prepare(
			"INSERT INTO history (reg_key, name, data, file, plugin_id, type, locked, ts) "
			"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);");
		if (!ins)
			return false;

		// INI stores newest-first; insert oldest-first so AUTOINCREMENT ids preserve order.
		for (auto it = records.rbegin(); it != records.rend(); ++it) {
			ins.Reset();
			ins.BindText(1, reg_key);
			ins.BindText(2, it->strName.GetMB());
			ins.BindText(3, it->strData.GetMB());
			ins.BindText(4, it->strFile.GetMB());
			ins.BindInt64(5, static_cast<int64_t>(it->PluginId));
			ins.BindInt(6, it->Type);
			ins.BindInt(7, it->Lock ? 1 : 0);
			ins.BindInt64(8, FileTimeToInt64(it->Timestamp));
			const int rc = ins.Step();
			if (rc != SQLITE_DONE) {
				db.ReportError(rc, "history migrate insert");
				return false;
			}
		}

		BumpHistoryRevInTx(db, reg_key);
	}

	db.SetMeta(meta_key, "1");
	if (!tx.Commit())
		return false;

	if (!records.empty()) {
		sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed);
	}
	return true;
}

static const wchar_t *GetNamePrefix(int Type)
{
	switch (Type) {
		case HR_VIEWER:             // вьювер
			return Msg::HistoryView;
		case HR_EDITOR:             // обычное открытие в редакторе
		case HR_EDITOR_RO:          // открытие с локом
			return Msg::HistoryEdit;
		case HR_EXTERNAL:           // external - без ожидания
		case HR_EXTERNAL_WAIT:      // external - AlwaysWaitFinish
			return Msg::HistoryExt;
		default:
			return L"";
	}
}

static bool IsSameDay(const FILETIME &ft1, const FILETIME &ft2)
{
	SYSTEMTIME st1, st2;
	FILETIME lt;

	WINPORT(FileTimeToLocalFileTime)(&ft1, &lt);
	WINPORT(FileTimeToSystemTime)(&lt, &st1);

	WINPORT(FileTimeToLocalFileTime)(&ft2, &lt);
	WINPORT(FileTimeToSystemTime)(&lt, &st2);

	return st1.wDay == st2.wDay && st1.wMonth == st2.wMonth && st1.wYear == st2.wYear;
}

History::History(enumHISTORYTYPE TypeHistory, size_t HistoryCount, const std::string &RegKey,
		const int *EnableSave, bool SaveType)
	:
	mHistoryType(TypeHistory),
	mMaxCount(HistoryCount),
	mSaveType(SaveType),
	mStrRegKey(RegKey),
	mEnableAdd(true),
	mKeepSelectedPos(false),
	mEnableSave(EnableSave),
	mRemoveDups(HRD_CASESENS),
	mIterCommon(mList.end()),
	mIterCmdLine(mList.end())
{
}

History::~History()
{
	if (mDirty && IsSaveEnabled()) {
		SaveHistory();
	}
}

void History::ResetPosition()
{
	mIterCommon = mList.end();
	mIterCmdLine = mList.end();
}

bool History::IsAllowedForHistory(const wchar_t *Str) const
{
	if (!Str)
		return false;

	if (mHistoryType == HISTORYTYPE_CMD) {
		static FileMasksProcessor fmp;
		static FARString sLastExceptions;
		static bool sInitialized = false;
		static bool sMaskValid = false;

		if (!sInitialized || sLastExceptions != Opt.AutoComplete.Exceptions) {
			sLastExceptions = Opt.AutoComplete.Exceptions;
			sMaskValid = fmp.Set(sLastExceptions, FMF_SILENT);
			sInitialized = true;
		}

		return !(sMaskValid && fmp.Compare(Str, true));
	}
	return true;
}

void History::AddToHistory(const wchar_t *Str, int Type, const wchar_t *Data, uint32_t PluginId,
		const wchar_t *File)
{
	if (!mEnableAdd || !Str || mMaxCount == 0)
		return;

	if (CtrlObject->Macro.IsExecuting() && CtrlObject->Macro.IsHistoryDisabled(mHistoryType))
		return;

	if (!IsAllowedForHistory(Str)) {
		fprintf(stderr, "AddToHistory - disallowed: '%ls'\n", Str);
		return;
	}

	Entry AddRecord;
	AddRecord.strName = Str;
	AddRecord.Type = Type;
	AddRecord.PluginId = PluginId;
	if (Data)
		AddRecord.strData = Data;
	if (File)
		AddRecord.strFile = File;
	WINPORT(GetSystemTimeAsFileTime)(&AddRecord.Timestamp);    // in UTC

	auto apply_in_memory = [&](Entry &&rec) {
		if (mRemoveDups != HRD_NOREMOVE) {
			auto Cmp = (mRemoveDups == HRD_CASESENS) ? StrCmp : StrCmpI;
			for (auto Item = mList.begin(); Item != mList.end(); ++Item) {
				if (EqualType(rec.Type, Item->Type) && !Cmp(rec.strName, Item->strName)) {
					rec.Lock = rec.Lock || Item->Lock;
					mList.erase(Item);
					break;
				}
			}
		}

		for (auto Item = mList.begin(); Item != mList.end() && mList.size() >= mMaxCount; ) {
			if (!Item->Lock)
				Item = mList.erase(Item);
			else
				++Item;
		}

		mList.push_back(std::move(rec));
		if (mHistoryType == HISTORYTYPE_DIALOG) {
			std::stable_partition(mList.begin(), mList.end(), [](const auto &x) { return !x.Lock; });
		}
		ResetPosition();
	};

	if (!IsSaveEnabled()) {
		if (!mLoaded) {
			SyncChanges();
		}
		apply_in_memory(std::move(AddRecord));
		mDirty = true;
		return;
	}

	if (mDirty) {
		SaveHistory();
	}

	bool persisted = false;
	{
		auto db = StateDB::Instance().Acquire();
		if (db) {
			if (!mMigrationChecked) {
				MigrateLegacyKeyIfNeeded(db, mStrRegKey);
				mMigrationChecked = true;
			}

			StateTx tx = db.BeginImmediate();
			if (tx) {
				const uint64_t prev_rev = ReadHistoryRev(db, mStrRegKey);
				const std::string name_mb = AddRecord.strName.GetMB();
				const std::string data_mb = AddRecord.strData.GetMB();
				const std::string file_mb = (mHistoryType == HISTORYTYPE_FOLDER) ? AddRecord.strFile.GetMB() : std::string();
				const uint32_t plugin_id = (mHistoryType == HISTORYTYPE_FOLDER) ? AddRecord.PluginId : SYSID_FAR;
				const int rec_type = mSaveType ? AddRecord.Type : HR_DEFAULT;

				std::vector<int64_t> dup_ids;
				if (mRemoveDups == HRD_CASESENS) {
					StateStmt sel = db.Prepare(
						"SELECT id, type, locked FROM history WHERE reg_key = ?1 AND name = ?2;");
					if (sel && sel.BindText(1, mStrRegKey) && sel.BindText(2, name_mb)) {
						int rc;
						while ((rc = sel.Step()) == SQLITE_ROW) {
							if (EqualType(rec_type, sel.ColumnInt(1))) {
								if (sel.ColumnInt(2) != 0)
									AddRecord.Lock = true;
								dup_ids.push_back(sel.ColumnInt64(0));
							}
						}
						if (rc != SQLITE_DONE)
							db.ReportError(rc, "history dedup sens");
					}
				} else if (mRemoveDups == HRD_CASEINSENS) {
					StateStmt sel = db.Prepare(
						"SELECT id, name, type, locked FROM history WHERE reg_key = ?1;");
					if (sel && sel.BindText(1, mStrRegKey)) {
						int rc;
						while ((rc = sel.Step()) == SQLITE_ROW) {
							if (EqualType(rec_type, sel.ColumnInt(2))) {
								const std::wstring cand = StrMB2Wide(sel.ColumnText(1));
								if (StrCmpI(AddRecord.strName, cand.c_str()) == 0) {
									if (sel.ColumnInt(3) != 0)
										AddRecord.Lock = true;
									dup_ids.push_back(sel.ColumnInt64(0));
								}
							}
						}
						if (rc != SQLITE_DONE)
							db.ReportError(rc, "history dedup insens");
					}
				}

				bool ok = true;
				if (!dup_ids.empty()) {
					StateStmt del = db.Prepare("DELETE FROM history WHERE id = ?1 AND reg_key = ?2;");
					if (!del) {
						ok = false;
					}
					else {
						for (int64_t dup_id : dup_ids) {
							del.Reset();
							del.BindInt64(1, dup_id);
							del.BindText(2, mStrRegKey);
							const int rc = del.Step();
							if (rc != SQLITE_DONE) {
								db.ReportError(rc, "history dedup delete");
								ok = false;
								break;
							}
						}
					}
				}

				int64_t new_id = 0;
				if (ok) {
					StateStmt ins = db.Prepare(
						"INSERT INTO history (reg_key, name, data, file, plugin_id, type, locked, ts) "
						"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);");
					if (!ins
							|| !ins.BindText(1, mStrRegKey)
							|| !ins.BindText(2, name_mb)
							|| !ins.BindText(3, data_mb)
							|| !ins.BindText(4, file_mb)
							|| !ins.BindInt64(5, static_cast<int64_t>(plugin_id))
							|| !ins.BindInt(6, rec_type)
							|| !ins.BindInt(7, AddRecord.Lock ? 1 : 0)
							|| !ins.BindInt64(8, FileTimeToInt64(AddRecord.Timestamp))) {
						ok = false;
					}
					else {
						const int rc = ins.Step();
						if (rc != SQLITE_DONE) {
							db.ReportError(rc, "history insert");
							ok = false;
						}
						else {
							new_id = static_cast<int64_t>(sqlite3_last_insert_rowid(db.Db()));
						}
					}
				}

				if (ok) {
					StateStmt trim = db.Prepare(
						"DELETE FROM history "
						"WHERE id IN ("
						"  SELECT id FROM history "
						"  WHERE reg_key = ?1 AND locked = 0 AND id != ?3 "
						"  ORDER BY id ASC "
						"  LIMIT MAX(0, (SELECT COUNT(*) FROM history WHERE reg_key = ?1) - ?2)"
						");");
					if (trim
							&& trim.BindText(1, mStrRegKey)
							&& trim.BindInt64(2, static_cast<int64_t>(mMaxCount))
							&& trim.BindInt64(3, new_id)) {
						const int rc = trim.Step();
						if (rc != SQLITE_DONE) {
							db.ReportError(rc, "history trim");
							ok = false;
						}
					}
					else {
						ok = false;
					}
				}

				if (ok) {
					db.SetMeta(MigrationMetaKey(mStrRegKey), "1");
					const uint64_t new_rev = BumpHistoryRevInTx(db, mStrRegKey);
					if (tx.Commit()) {
						persisted = true;
						const uint64_t seq = sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed) + 1;
						AddRecord.Id = new_id;
						if (mLoaded) {
							if (prev_rev == mLoadedRev) {
								apply_in_memory(std::move(AddRecord));
								mLoadedRev = new_rev;
								mLoadedDataVersion = db.DataVersion();
								mLoadedLocalSeq = seq;
							}
							else {
								// Another instance committed concurrently; force reload on next read.
								mLoaded = false;
								mList.clear();
								ResetPosition();
							}
						}
					}
				}
			}
		}
	}

	if (!persisted) {
		// DB unavailable: keep the entry in memory for the current session.
		apply_in_memory(std::move(AddRecord));
		mDirty = true;
	}
}

bool History::SaveHistory()
{
	if (!IsSaveEnabled())
		return true;

	// for dialogs, locked items should show first (be last in the list)
	if (mHistoryType == HISTORYTYPE_DIALOG) {
		std::stable_partition(mList.begin(), mList.end(), [](const auto &x) { return !x.Lock; });
		ResetPosition();
	}

	auto db = StateDB::Instance().Acquire();
	if (!db)
		return false;

	StateTx tx = db.BeginImmediate();
	if (!tx)
		return false;

	{
		StateStmt del = db.Prepare("DELETE FROM history WHERE reg_key = ?1;");
		if (!del || !del.BindText(1, mStrRegKey))
			return false;
		const int rc = del.Step();
		if (rc != SQLITE_DONE) {
			db.ReportError(rc, "history save clear");
			return false;
		}
	}

	if (!mList.empty()) {
		StateStmt ins = db.Prepare(
			"INSERT INTO history (reg_key, name, data, file, plugin_id, type, locked, ts) "
			"VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);");
		if (!ins)
			return false;

		for (auto &Item : mList) {
			ins.Reset();
			ins.BindText(1, mStrRegKey);
			ins.BindText(2, Item.strName.GetMB());
			ins.BindText(3, Item.strData.GetMB());
			ins.BindText(4, (mHistoryType == HISTORYTYPE_FOLDER) ? Item.strFile.GetMB() : std::string());
			ins.BindInt64(5, static_cast<int64_t>(
					(mHistoryType == HISTORYTYPE_FOLDER) ? Item.PluginId : SYSID_FAR));
			ins.BindInt(6, mSaveType ? Item.Type : HR_DEFAULT);
			ins.BindInt(7, Item.Lock ? 1 : 0);
			ins.BindInt64(8, FileTimeToInt64(Item.Timestamp));
			const int rc = ins.Step();
			if (rc != SQLITE_DONE) {
				db.ReportError(rc, "history save insert");
				return false;
			}
			Item.Id = static_cast<int64_t>(sqlite3_last_insert_rowid(db.Db()));
		}
	}

	db.SetMeta(MigrationMetaKey(mStrRegKey), "1");
	const uint64_t new_rev = BumpHistoryRevInTx(db, mStrRegKey);
	if (!tx.Commit())
		return false;

	mDirty = false;
	mLoaded = true;
	mMigrationChecked = true;
	mLoadedRev = new_rev;
	mLoadedDataVersion = db.DataVersion();
	mLoadedLocalSeq = sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed) + 1;
	return true;
}

bool History::UpdateRecordLock(int64_t Id, bool Locked)
{
	if (!IsSaveEnabled()) {
		mDirty = true;
		return true;
	}
	if (mDirty || Id == 0)
		return SaveHistory();

	auto db = StateDB::Instance().Acquire();
	if (!db) {
		mDirty = true;
		return false;
	}

	StateTx tx = db.BeginImmediate();
	if (!tx) {
		mDirty = true;
		return false;
	}

	const uint64_t prev_rev = ReadHistoryRev(db, mStrRegKey);
	StateStmt upd = db.Prepare("UPDATE history SET locked = ?1 WHERE id = ?2 AND reg_key = ?3;");
	if (!upd || !upd.BindInt(1, Locked ? 1 : 0) || !upd.BindInt64(2, Id) || !upd.BindText(3, mStrRegKey))
		return false;

	const int rc = upd.Step();
	if (rc != SQLITE_DONE) {
		db.ReportError(rc, "history update lock");
		return false;
	}

	const uint64_t new_rev = BumpHistoryRevInTx(db, mStrRegKey);
	if (!tx.Commit())
		return false;

	const uint64_t seq = sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed) + 1;
	if (prev_rev == mLoadedRev) {
		mLoadedRev = new_rev;
		mLoadedDataVersion = db.DataVersion();
		mLoadedLocalSeq = seq;
	}
	else {
		mLoaded = false;
	}
	return true;
}

bool History::DeleteRecordsByIds(const std::vector<int64_t> &Ids)
{
	if (Ids.empty())
		return true;
	if (!IsSaveEnabled()) {
		mDirty = true;
		return true;
	}
	if (mDirty)
		return SaveHistory();

	auto db = StateDB::Instance().Acquire();
	if (!db) {
		mDirty = true;
		return false;
	}

	StateTx tx = db.BeginImmediate();
	if (!tx) {
		mDirty = true;
		return false;
	}

	const uint64_t prev_rev = ReadHistoryRev(db, mStrRegKey);
	StateStmt del = db.Prepare("DELETE FROM history WHERE id = ?1 AND reg_key = ?2;");
	if (!del)
		return false;

	for (int64_t id : Ids) {
		if (id == 0)
			continue;
		del.Reset();
		del.BindInt64(1, id);
		del.BindText(2, mStrRegKey);
		const int rc = del.Step();
		if (rc != SQLITE_DONE) {
			db.ReportError(rc, "history delete by id");
			return false;
		}
	}

	const uint64_t new_rev = BumpHistoryRevInTx(db, mStrRegKey);
	if (!tx.Commit())
		return false;

	const uint64_t seq = sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed) + 1;
	if (prev_rev == mLoadedRev) {
		mLoadedRev = new_rev;
		mLoadedDataVersion = db.DataVersion();
		mLoadedLocalSeq = seq;
	}
	else {
		mLoaded = false;
	}
	return true;
}

bool History::ClearUnlockedInDB()
{
	if (!IsSaveEnabled()) {
		mDirty = true;
		return true;
	}
	if (mDirty)
		return SaveHistory();

	auto db = StateDB::Instance().Acquire();
	if (!db) {
		mDirty = true;
		return false;
	}

	StateTx tx = db.BeginImmediate();
	if (!tx) {
		mDirty = true;
		return false;
	}

	const uint64_t prev_rev = ReadHistoryRev(db, mStrRegKey);
	StateStmt del = db.Prepare("DELETE FROM history WHERE reg_key = ?1 AND locked = 0;");
	if (!del || !del.BindText(1, mStrRegKey))
		return false;

	const int rc = del.Step();
	if (rc != SQLITE_DONE) {
		db.ReportError(rc, "history clear unlocked");
		return false;
	}

	const uint64_t new_rev = BumpHistoryRevInTx(db, mStrRegKey);
	if (!tx.Commit())
		return false;

	const uint64_t seq = sLocalHistoryWriteSeq.fetch_add(1, std::memory_order_relaxed) + 1;
	if (prev_rev == mLoadedRev) {
		mLoadedRev = new_rev;
		mLoadedDataVersion = db.DataVersion();
		mLoadedLocalSeq = seq;
	}
	else {
		mLoaded = false;
	}
	return true;
}

bool History::ReadLastItem(const FARString &RegKey, FARString &Str)
{
	Str.Clear();
	if (RegKey.IsEmpty())
		return false;

	const std::string reg_key = RegKey.GetMB();
	auto db = StateDB::Instance().Acquire();
	if (!db)
		return false;

	MigrateLegacyKeyIfNeeded(db, reg_key);

	StateStmt stmt = db.Prepare(
		"SELECT name FROM history WHERE reg_key = ?1 ORDER BY ts DESC, id DESC LIMIT 1;");
	if (!stmt || !stmt.BindText(1, reg_key))
		return false;

	const int rc = stmt.Step();
	if (rc == SQLITE_ROW) {
		Str = StrMB2Wide(stmt.ColumnText(0)).c_str();
		return true;
	}
	if (rc != SQLITE_DONE) {
		db.ReportError(rc, "history read last item");
	}
	return false;
}

bool History::ReadHistory()
{
	auto db = StateDB::Instance().Acquire();
	if (!db)
		return false;

	if (!mMigrationChecked) {
		MigrateLegacyKeyIfNeeded(db, mStrRegKey);
		mMigrationChecked = true;
	}

	mList.clear();
	ResetPosition();

	if (mMaxCount > 0) {
		// For dialog history, keep locked items at the back of mList so they appear first
		// when ProcessMenu iterates in reverse, and avoid truncating locked entries first.
		const char *sql = (mHistoryType == HISTORYTYPE_DIALOG)
			? "SELECT id, name, data, file, plugin_id, type, locked, ts "
			  "FROM history WHERE reg_key = ?1 ORDER BY locked DESC, id DESC LIMIT ?2;"
			: "SELECT id, name, data, file, plugin_id, type, locked, ts "
			  "FROM history WHERE reg_key = ?1 ORDER BY id DESC LIMIT ?2;";

		StateStmt stmt = db.Prepare(sql);
		if (!stmt || !stmt.BindText(1, mStrRegKey) || !stmt.BindInt64(2, static_cast<int64_t>(mMaxCount)))
			return false;

		int rc;
		while ((rc = stmt.Step()) == SQLITE_ROW) {
			auto &AddRecord = mList.emplace_front();
			AddRecord.Id = stmt.ColumnInt64(0);
			AddRecord.strName = StrMB2Wide(stmt.ColumnText(1)).c_str();
			AddRecord.strData = StrMB2Wide(stmt.ColumnText(2)).c_str();
			AddRecord.strFile = StrMB2Wide(stmt.ColumnText(3)).c_str();
			AddRecord.PluginId = static_cast<uint32_t>(stmt.ColumnInt64(4));
			AddRecord.Type = stmt.ColumnInt(5);
			AddRecord.Lock = (stmt.ColumnInt(6) != 0);
			AddRecord.Timestamp = Int64ToFileTime(stmt.ColumnInt64(7));
		}
		if (rc != SQLITE_DONE) {
			db.ReportError(rc, "history select");
			return false;
		}
	}

	mLoaded = true;
	mLoadedDataVersion = db.DataVersion();
	mLoadedLocalSeq = sLocalHistoryWriteSeq.load(std::memory_order_relaxed);
	mLoadedRev = ReadHistoryRev(db, mStrRegKey);
	return true;
}

void History::SyncChanges()
{
	if (mDirty) {
		if (IsSaveEnabled()) {
			SaveHistory();
		}
		else {
			return;
		}
	}

	auto db = StateDB::Instance().Acquire();
	if (!db)
		return;

	if (!mMigrationChecked) {
		MigrateLegacyKeyIfNeeded(db, mStrRegKey);
		mMigrationChecked = true;
	}

	const uint32_t cur_dv = db.DataVersion();
	const uint64_t cur_seq = sLocalHistoryWriteSeq.load(std::memory_order_relaxed);
	if (mLoaded && cur_dv == mLoadedDataVersion && cur_seq == mLoadedLocalSeq)
		return;

	const uint64_t cur_rev = ReadHistoryRev(db, mStrRegKey);
	if (mLoaded && cur_rev == mLoadedRev) {
		mLoadedDataVersion = cur_dv;
		mLoadedLocalSeq = cur_seq;
		return;
	}

	mList.clear();
	ResetPosition();

	if (mMaxCount > 0) {
		const char *sql = (mHistoryType == HISTORYTYPE_DIALOG)
			? "SELECT id, name, data, file, plugin_id, type, locked, ts "
			  "FROM history WHERE reg_key = ?1 ORDER BY locked DESC, id DESC LIMIT ?2;"
			: "SELECT id, name, data, file, plugin_id, type, locked, ts "
			  "FROM history WHERE reg_key = ?1 ORDER BY id DESC LIMIT ?2;";

		StateStmt stmt = db.Prepare(sql);
		if (!stmt || !stmt.BindText(1, mStrRegKey) || !stmt.BindInt64(2, static_cast<int64_t>(mMaxCount)))
			return;

		int rc;
		while ((rc = stmt.Step()) == SQLITE_ROW) {
			auto &AddRecord = mList.emplace_front();
			AddRecord.Id = stmt.ColumnInt64(0);
			AddRecord.strName = StrMB2Wide(stmt.ColumnText(1)).c_str();
			AddRecord.strData = StrMB2Wide(stmt.ColumnText(2)).c_str();
			AddRecord.strFile = StrMB2Wide(stmt.ColumnText(3)).c_str();
			AddRecord.PluginId = static_cast<uint32_t>(stmt.ColumnInt64(4));
			AddRecord.Type = stmt.ColumnInt(5);
			AddRecord.Lock = (stmt.ColumnInt(6) != 0);
			AddRecord.Timestamp = Int64ToFileTime(stmt.ColumnInt64(7));
		}
		if (rc != SQLITE_DONE) {
			db.ReportError(rc, "history sync select");
			return;
		}
	}

	mLoaded = true;
	mLoadedDataVersion = cur_dv;
	mLoadedLocalSeq = cur_seq;
	mLoadedRev = cur_rev;
}

const wchar_t *History::GetDelTitle() const
{
	switch (mHistoryType) {
		case HISTORYTYPE_CMD:
		case HISTORYTYPE_DIALOG:
			return Msg::HistoryTitle;
		case HISTORYTYPE_FOLDER:
			return Msg::FolderHistoryTitle;
		default:
			return Msg::ViewHistoryTitle;
	}
}

int History::Select(HistoryRecord &RecOut, int &TypeOut)
{
	const wchar_t *Title, *HelpTopic;
	const GUID *Guid;

	switch (mHistoryType) {
		case HISTORYTYPE_CMD:
			Title = Msg::HistoryTitle;
			HelpTopic = L"History";
			Guid = &HistoryCmdId;
			break;

		case HISTORYTYPE_FOLDER:
			Title = Msg::FolderHistoryTitle;
			HelpTopic = L"HistoryFolders";
			Guid = &HistoryFolderId;
			break;

		case HISTORYTYPE_VIEW:
			Title = Msg::ViewHistoryTitle;
			HelpTopic = L"HistoryViews";
			Guid = &HistoryEditViewId;
			break;

		default:
			return HRT_CANCEL;
	}

	const int Height = ScrY - 8;
	VMenu HistoryMenu(Title, nullptr, 0, Height);
	HistoryMenu.SetFlags(VMENU_SHOWAMPERSAND | VMENU_WRAPMODE);
	HistoryMenu.SetHelp(HelpTopic);
	HistoryMenu.SetId(*Guid);
	HistoryMenu.SetPosition(-1, -1, 0, 0);

	return ProcessMenu(HistoryMenu, Title, Height, RecOut, TypeOut);
}

int History::Select(VMenu &HistoryMenu, HistoryRecord &RecOut)
{
	int TypeOut = HR_DEFAULT;
	return ProcessMenu(HistoryMenu, nullptr, Opt.Dialogs.CBoxMaxHeight, RecOut, TypeOut);
}

void History::MakeItemText(const HistoryRecord &Rec, FARString &strText)
{
	strText.Clear();

	if (mHistoryType == HISTORYTYPE_FOLDER && Rec.PluginId != SYSID_FAR) {
		Plugin *pPlugin = CtrlObject->Plugins.FindPlugin(Rec.PluginId);
		if (pPlugin) {
			strText.Format(L"%ls:", pPlugin->GetTitle());
		}
		else {
			strText.Format(L"{%08X}:", Rec.PluginId);
		}
		strText += Rec.strFile;
		strText += L":";
		strText += Rec.strName;
	}
	else {
		if (mHistoryType == HISTORYTYPE_VIEW) {
			strText += GetNamePrefix(Rec.Type);
			strText += L":";
			strText += (Rec.Type == HR_EDITOR_RO ? L"-" : L" ");
		}
		strText += Rec.strName;
	}
}

int History::ProcessMenu(VMenu &HistoryMenu, const wchar_t *Title, int Height, HistoryRecord &RecOut,
		int &TypeOut)
{
	Dialog *Dlg = HistoryMenu.GetDialog();
	TypeOut = HR_DEFAULT;
	MenuItemEx MenuItem;
	auto SelectedRecord = mList.end();
	FarListPos Pos = {0, 0};
	int MenuExitCode = -1;
	int RetCode = HRT_ENTER;
	bool SetUpMenuPos = false;
	int DeltaMenuPos = -1;
	std::vector<Iter> IterVector;

	auto GetIterAt = [&](int MenuPos) -> Iter {
		if (MenuPos < 0)
			return mList.end();
		const auto RawIndex = reinterpret_cast<uintptr_t>(
				HistoryMenu.GetUserData(nullptr, sizeof(void *), MenuPos));
		if (RawIndex == 0 || RawIndex > IterVector.size())
			return mList.end();
		return IterVector[RawIndex - 1];
	};

	SyncChanges();
	if (mHistoryType == HISTORYTYPE_DIALOG && mList.empty())
		return HRT_CANCEL;

	mIterCommon = mList.end();
	for (bool Done = false; !Done; ) {
		IterVector.clear();
		IterVector.reserve(mList.size());

		bool IsUpdate = false;
		FILETIME CurTimestamp {};
		HistoryMenu.DeleteItems();
		HistoryMenu.Modal::ClearDone();
		if (Title) {
			HistoryMenu.SetTitle(FARString().Format(L"%ls (%lu)", Title, (unsigned long)mList.size()));
		}

		const auto LastItem = mList.empty() ? mList.end() : std::prev(mList.end());

		// заполнение пунктов меню
		auto AddMenuItem = [&](Iter Item) {
			if (Opt.HistoryShowDates && !IsSameDay(Item->Timestamp, CurTimestamp)) {
				FARString strDate, strTime;
				ConvertDate(Item->Timestamp, strDate, strTime, 0, 0, false);
				MenuItem.Clear();
				MenuItem.strName = strDate;
				MenuItem.Flags = LIF_SEPARATOR;
				HistoryMenu.AddItem(&MenuItem);
				CurTimestamp = Item->Timestamp;
			}

			MenuItem.Clear();
			MakeItemText(*Item, MenuItem.strName);
			MenuItem.SetCheck(Item->Lock ? 1 : 0);

			if (!SetUpMenuPos) {
				if (mIterCommon == Item || (mIterCommon == mList.end() && Item == LastItem)) {
					Pos.SelectPos = HistoryMenu.GetItemCount();
					MenuItem.SetSelect(true);
				}
			}

			// NB: VMenu just copies userdata pointers, no memory allocation takes place.
			// Store 1-based index so missing/separator userdata (0) cannot alias index 0.
			HistoryMenu.SetUserData(reinterpret_cast<void *>(IterVector.size() + 1), sizeof(void *),
					HistoryMenu.AddItem(&MenuItem));
			IterVector.push_back(Item);
		};

		if (mHistoryType == HISTORYTYPE_DIALOG) {
			for (auto rit = mList.rbegin(); rit != mList.rend(); ++rit)
				AddMenuItem(std::prev(rit.base()));
		}
		else {
			for (auto Item = mList.begin(); Item != mList.end(); ++Item)
				AddMenuItem(Item);
		}

		if (mHistoryType == HISTORYTYPE_DIALOG)
			Dlg->SetComboBoxPos();
		else
			HistoryMenu.SetPosition(-1, -1, 0, 0);

		if (SetUpMenuPos) {
			const auto ItemCount = HistoryMenu.GetItemCount();
			Pos.SelectPos = ItemCount ? Max(0, Min(Pos.SelectPos, ItemCount - 1)) : 0;
			Pos.TopPos = Max(0, Min(Pos.TopPos, ItemCount - Height));
			HistoryMenu.SetSelectPos(&Pos);
			SetUpMenuPos = false;
		} else if (DeltaMenuPos >= 0) {
			Pos.TopPos = Max(0, Min(Pos.SelectPos - DeltaMenuPos, HistoryMenu.GetItemCount() - Height));
			HistoryMenu.SetSelectPos(&Pos);
			DeltaMenuPos = -1;
		}

		HistoryMenu.Show();

		while (!HistoryMenu.Done()) {
			if (mHistoryType == HISTORYTYPE_DIALOG && (!Dlg->GetDropDownOpened() || mList.empty())) {
				HistoryMenu.ProcessKey(KEY_ESC);
				continue;
			}

			FarKey Key = HistoryMenu.ReadInput();

			if (mHistoryType == HISTORYTYPE_DIALOG && Key == KEY_TAB) // Tab в списке хистори диалогов - аналог Enter
			{
				HistoryMenu.ProcessKey(KEY_ENTER);
				continue;
			}

			HistoryMenu.GetSelectPos(&Pos);
			auto CurrentIter = GetIterAt(Pos.SelectPos);

			switch (Key) {
				case KEY_CTRLR:    // обновить с удалением недоступных
					if (mHistoryType == HISTORYTYPE_FOLDER || mHistoryType == HISTORYTYPE_VIEW)
					{
						std::vector<Iter> to_remove;
						std::vector<int64_t> del_ids;

						for (auto it = mList.begin(); it != mList.end(); ++it) {
							if (!it->Lock
									&& it->PluginId == SYSID_FAR
									&& it->Type != HR_EXTERNAL && it->Type != HR_EXTERNAL_WAIT
									&& (mHistoryType == HISTORYTYPE_VIEW || it->Type == HR_DEFAULT)
									&& apiGetFileAttributes(it->strName) == INVALID_FILE_ATTRIBUTES) {
								to_remove.push_back(it);
								del_ids.push_back(it->Id);
							}
						}

						int DelCount = (int)to_remove.size();
						if (DelCount && 0 == Message(MSG_WARNING, 2, Title,
								FARString().Format(Msg::HistoryRefreshConfirm, DelCount), Msg::Ok, Msg::Cancel))
						{
							for (auto it : to_remove) {
								mList.erase(it); // with std::list, other iterators aren't invalidated
							}
							ResetPosition();
							DeleteRecordsByIds(del_ids);
							HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
							HistoryMenu.SetUpdateRequired(true);
							IsUpdate = true;
						}
					}
					break;

				case KEY_CTRLSHIFTNUMENTER:
				case KEY_CTRLNUMENTER:
				case KEY_SHIFTNUMENTER:
				case KEY_CTRLSHIFTENTER:
				case KEY_CTRLENTER:
				case KEY_SHIFTENTER:
				case KEY_CTRLALTENTER:
				case KEY_CTRLALTNUMENTER: {
					if (mHistoryType == HISTORYTYPE_DIALOG || CurrentIter == mList.end())
						break;

					HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
					Done = true;
					RetCode = (Key == KEY_CTRLALTENTER || Key == KEY_CTRLALTNUMENTER) ? HRT_CTRLALTENTER
							: (Key == KEY_CTRLSHIFTENTER || Key == KEY_CTRLSHIFTNUMENTER) ? HRT_CTRLSHIFTENTER
							: (Key == KEY_SHIFTENTER || Key == KEY_SHIFTNUMENTER) ? HRT_SHIFTENTER : HRT_CTRLENTER;
					break;
				}

				case KEY_F3:
				case KEY_F4:
				case KEY_NUMPAD5:
				case KEY_SHIFTNUMPAD5:
					if (mHistoryType == HISTORYTYPE_VIEW && CurrentIter != mList.end()) {
						HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
						Done = true;
						RetCode = (Key == KEY_F4) ? HRT_F4 : HRT_F3;
					}
					break;

				// $ 09.04.2001 SVS - Фича - копирование из истории строки в Clipboard
				case KEY_CTRLC:
				case KEY_CTRLINS:
				case KEY_CTRLNUMPAD0: {
					if (CurrentIter != mList.end())
						CopyToClipboard(CurrentIter->strName);

					break;
				}

				// Lock/Unlock
				case KEY_INS:
				case KEY_NUMPAD0: {
					if (CurrentIter != mList.end()) {
						CurrentIter->Lock = !CurrentIter->Lock;
						const int64_t rec_id = CurrentIter->Id;
						const bool new_lock = CurrentIter->Lock;
						HistoryMenu.Hide();
						ResetPosition();
						if (mHistoryType == HISTORYTYPE_DIALOG) {
							std::stable_partition(mList.begin(), mList.end(),
									[](const auto &x) { return !x.Lock; });
						}
						UpdateRecordLock(rec_id, new_lock);
						HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
						HistoryMenu.SetUpdateRequired(true);
						IsUpdate = true;
						SetUpMenuPos = true;
					}

					break;
				}

				case KEY_SHIFTNUMDEL:
				case KEY_SHIFTDEL: {
					if (CurrentIter != mList.end()) {
						if (!CurrentIter->Lock) {
							const int64_t del_id = CurrentIter->Id;
							HistoryMenu.Hide();
							mList.erase(CurrentIter);
							ResetPosition();
							DeleteRecordsByIds({del_id});
							HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
							HistoryMenu.SetUpdateRequired(true);
							IsUpdate = true;
							SetUpMenuPos = true;
						}
					}

					break;
				}

				case KEY_NUMDEL:
				case KEY_DEL: {
					if (HistoryMenu.GetItemCount() &&
							(!Opt.Confirm.HistoryClear ||
									!Message(MSG_WARNING, 2, GetDelTitle(), Msg::HistoryClear, Msg::Clear, Msg::Cancel)))
					{
						for (auto Item = mList.begin(); Item != mList.end(); ) {
							if (Item->Lock)    // залоченные не трогаем
								++Item;
							else
								Item = mList.erase(Item);
						}

						ResetPosition();
						HistoryMenu.Hide();
						ClearUnlockedInDB();
						HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
						HistoryMenu.SetUpdateRequired(true);
						IsUpdate = true;
					}

					break;
				}

				case KEY_CTRLT:
					Opt.HistoryShowDates = !Opt.HistoryShowDates;
					mIterCommon = CurrentIter;
					DeltaMenuPos = Pos.SelectPos - Pos.TopPos;
					HistoryMenu.Modal::SetExitCode(Pos.SelectPos);
					HistoryMenu.SetUpdateRequired(true);
					IsUpdate = true;
					break;

				default:
					HistoryMenu.ProcessInput();
					break;
			}
		}

		if (IsUpdate)
			continue;

		Done = true;
		MenuExitCode = HistoryMenu.Modal::GetExitCode();

		if (MenuExitCode >= 0)
		{
			SelectedRecord = GetIterAt(MenuExitCode);

			if (SelectedRecord == mList.end())
				return HRT_CANCEL;

			const auto HR = SelectedRecord->Type;
			if (HR != HR_EXTERNAL && HR != HR_EXTERNAL_WAIT // ignore external
					&& RetCode != HRT_CTRLENTER
					&& (mHistoryType == HISTORYTYPE_VIEW || (mHistoryType == HISTORYTYPE_FOLDER && HR == HR_DEFAULT))
					&& SelectedRecord->PluginId == SYSID_FAR
					&& apiGetFileAttributes(SelectedRecord->strName) == INVALID_FILE_ATTRIBUTES)
			{
				WINPORT(SetLastError)(ERROR_FILE_NOT_FOUND);

				if (mHistoryType == HISTORYTYPE_VIEW && HR == HR_EDITOR) // Edit? тогда спросим и если надо создадим
				{
					if (!Message(MSG_WARNING | MSG_ERRORTYPE, 2, Title, SelectedRecord->strName,
								Msg::ViewHistoryIsCreate, Msg::HYes, Msg::HNo))
						break;
				}
				else
					Message(MSG_WARNING | MSG_ERRORTYPE, 1, Title, SelectedRecord->strName, Msg::Ok);

				Done = false;
				SetUpMenuPos = true;
				HistoryMenu.Modal::SetExitCode(Pos.SelectPos = MenuExitCode);
				continue;
			}
		}
	}

	if (MenuExitCode < 0 || SelectedRecord == mList.end())
		return HRT_CANCEL;

	if (mKeepSelectedPos) {
		mIterCommon = SelectedRecord;
	}

	RecOut = *SelectedRecord;

	switch (RetCode) {
		case HRT_CANCEL:
			break;

		case HRT_ENTER:
		case HRT_SHIFTENTER:
		case HRT_CTRLENTER:
		case HRT_CTRLSHIFTENTER:
		case HRT_CTRLALTENTER:
			TypeOut = SelectedRecord->Type;
			break;

		case HRT_F3:
			TypeOut = HR_VIEWER;
			RetCode = HRT_ENTER;
			break;

		case HRT_F4:
			TypeOut = (SelectedRecord->Type == HR_EDITOR_RO) ? HR_EDITOR_RO : HR_EDITOR;
			RetCode = HRT_ENTER;
			break;
	}

	return RetCode;
}

void History::GetPrev(FARString &strStr)
{
	if (mIterCmdLine == mList.end()) {
		SyncChanges();
		if (!mList.empty())
			mIterCmdLine = std::prev(mList.end());
	} else if (mIterCmdLine != mList.begin()) {
		--mIterCmdLine;
	}
	else {
		SyncChanges();
		mIterCmdLine = mList.begin();
	}

	if (mIterCmdLine != mList.end())
		strStr = mIterCmdLine->strName;
	else
		strStr.Clear();
}

void History::GetNext(FARString &strStr)
{
	if (mIterCmdLine != mList.end())
		++mIterCmdLine;
	else
		SyncChanges();

	if (mIterCmdLine != mList.end())
		strStr = mIterCmdLine->strName;
	else
		strStr.Clear();
}

bool History::DeleteMatching(const FARString &strStr)
{
	SyncChanges();

	for (auto Item = mList.begin(); Item != mList.end(); ++Item) {
		if (!Item->Lock && Item->strName == strStr) {
			const int64_t del_id = Item->Id;
			mList.erase(Item);
			ResetPosition();
			DeleteRecordsByIds({del_id});
			return true;
		}
	}

	return false;
}

bool History::GetSimilar(FARString &strStr, int LastCmdPartLength, bool bAppend)
{
	SyncChanges();
	int Length = (int)strStr.GetLength();

	if (LastCmdPartLength >= 0 && LastCmdPartLength < Length)
		Length = LastCmdPartLength;

	if (LastCmdPartLength == -1)
		ResetPosition();

	if (mList.empty())
		return false;

	auto StepBack = [&](Iter it) -> Iter {
		return (it == mList.begin()) ? mList.end() : std::prev(it);
	};

	for (auto Item = StepBack(mIterCommon); Item != mIterCommon; Item = StepBack(Item)) {
		if (Item == mList.end())
			continue;

		if (!StrCmpNI(strStr, Item->strName, Length) && StrCmp(strStr, Item->strName)) {
			if (bAppend)
				strStr += &Item->strName[Length];
			else
				strStr = Item->strName;

			mIterCommon = Item;
			return true;
		}
	}

	return false;
}

bool History::GetAllSimilar(VMenu &HistoryMenu, const wchar_t *Str)
{
	if (!Str)
		return false;

	SyncChanges();
	int Length = StrLength(Str);
	for (auto Item = mList.rbegin(); Item != mList.rend(); ++Item) {
		if (!StrCmpNI(Str, Item->strName, Length)
			&& StrCmp(Str, Item->strName)
			&& IsAllowedForHistory(Item->strName)
			&& HistoryMenu.FindItem(0, Item->strName, LIFIND_EXACTMATCH | LIFIND_KEEPAMPERSAND) < 0)
						// after #2241 history may have duplicate names
		{
			HistoryMenu.AddItem(Item->strName);
		}
	}
	return false;
}

void History::SetAddMode(bool EnableAdd, history_remove_dups RemoveDups, bool KeepSelectedPos)
{
	mEnableAdd = EnableAdd;
	mRemoveDups = RemoveDups;
	mKeepSelectedPos = KeepSelectedPos;
}

bool History::EqualType(int Type1, int Type2) const
{
	return (Type1 == Type2) || (mHistoryType == HISTORYTYPE_VIEW &&
		((Type1 == HR_EDITOR_RO && Type2 == HR_EDITOR) || (Type1 == HR_EDITOR && Type2 == HR_EDITOR_RO)));
}

