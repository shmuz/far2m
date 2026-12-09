#pragma once

/*
history.hpp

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

#include <cstdint>
#include <list>
#include <string>
#include <vector>

class Dialog;
class VMenu;

enum enumHISTORYTYPE
{
	HISTORYTYPE_CMD = 0,
	HISTORYTYPE_FOLDER,
	HISTORYTYPE_VIEW,
	HISTORYTYPE_DIALOG
};

enum history_record_type
{
	HR_DEFAULT,
	HR_VIEWER = HR_DEFAULT,
	HR_EDITOR,
	HR_EXTERNAL,
	HR_EXTERNAL_WAIT,
	HR_EDITOR_RO,
};

enum history_return_type
{
	HRT_CANCEL,
	HRT_ENTER,
	HRT_SHIFTENTER,
	HRT_CTRLENTER,
	HRT_F3, //internal
	HRT_F4, //internal
	HRT_CTRLSHIFTENTER,
	HRT_CTRLALTENTER,
};

enum history_remove_dups
{
	HRD_NOREMOVE   = 0,
	HRD_CASESENS   = 1,
	HRD_CASEINSENS = 2,
};

struct HistoryRecord
{
	int Type = HR_DEFAULT;
	FILETIME Timestamp {};
	uint32_t PluginId = SYSID_FAR;
	bool Lock = false;
	FARString strName;
	FARString strData;
	FARString strFile;
};

class History
{
private:
	struct Entry : HistoryRecord
	{
		int64_t Id = 0;
	};

	typedef std::list<Entry>::iterator Iter;

	const enumHISTORYTYPE mHistoryType;
	const size_t mMaxCount;
	const bool mSaveType;
	const std::string mStrRegKey;
	bool mEnableAdd;
	bool mKeepSelectedPos;
	const int *mEnableSave;
	history_remove_dups mRemoveDups;
	std::list<Entry> mList;
	Iter mIterCommon;
	Iter mIterCmdLine;
	bool mLoaded = false;
	bool mDirty = false;
	bool mMigrationChecked = false;
	uint32_t mLoadedDataVersion = 0;
	uint64_t mLoadedLocalSeq = 0;
	uint64_t mLoadedRev = 0;

private:
	bool IsSaveEnabled() const { return mEnableSave && *mEnableSave; }
	bool EqualType(int Type1, int Type2) const;
	const wchar_t *GetDelTitle() const;
	bool IsAllowedForHistory(const wchar_t *Str) const;
	int ProcessMenu(VMenu &HistoryMenu, const wchar_t *Title, int Height, HistoryRecord &RecOut, int &TypeOut);
	bool ReadHistory();
	bool SaveHistory();
	bool UpdateRecordLock(int64_t Id, bool Locked);
	bool DeleteRecordsByIds(const std::vector<int64_t> &Ids);
	bool ClearUnlockedInDB();
	void SyncChanges();
	void MakeItemText(const HistoryRecord &Rec, FARString &strText);

public:
	History(enumHISTORYTYPE TypeHistory, size_t HistoryCount, const std::string &RegKey,
		const int *EnableSave, bool SaveType);
	~History();

public:
	void AddToHistory(const wchar_t *Str,
			int Type = HR_DEFAULT, const wchar_t *Data = nullptr, uint32_t PluginId = SYSID_FAR,
			const wchar_t *File = nullptr);
	static bool ReadLastItem(const FARString &RegKey, FARString &strStr);
	int Select(HistoryRecord &recOut, int &TypeOut);
	int Select(VMenu &HistoryMenu, HistoryRecord &recOut);
	void GetPrev(FARString &strStr);
	void GetNext(FARString &strStr);
	bool GetSimilar(FARString &strStr, int LastCmdPartLength, bool bAppend = false);
	bool GetAllSimilar(VMenu &HistoryMenu, const wchar_t *Str);
	bool DeleteMatching(const FARString &strStr);
	void SetAddMode(bool EnableAdd, history_remove_dups RemoveDups, bool KeepSelectedPos);
	void ResetPosition();
};

