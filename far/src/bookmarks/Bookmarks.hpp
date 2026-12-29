#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <KeyFileHelper.h>
#include "FARString.hpp"
#include "plclass.hpp"

struct BookmarkData
{
	FARString Name;
	FARString Folder;
	FARString PluginFile;
	FARString PluginData;
	uint32_t  PluginId = SYSID_FAR;

	bool IsEmpty() const
	{
		return Folder.IsEmpty() && PluginId == SYSID_FAR;
	}

	bool SameTarget(const BookmarkData &Other) const
	{
		return PluginId == Other.PluginId
			&& StrCmp(Folder, Other.Folder) == 0
			&& StrCmp(PluginFile, Other.PluginFile) == 0
			&& StrCmp(PluginData, Other.PluginData) == 0;
	}
};

class Bookmarks
{
	KeyFileHelper _kfh;

	static std::string SectionName(int index, int subIndex = 0);
	std::vector<BookmarkData> ReadSlot(int index);
	void WriteEntryNoSave(int index, int subIndex, const BookmarkData &Data);
	void ClearSlotRawNoSave(int index);
	void WriteSlotNoSave(int index, const std::vector<BookmarkData> &Items);
	void CompactDynamicSlotsNoSave(int startIndex);

public:
	Bookmarks();

	int  Count(int index);

	bool Get(int index, int subIndex, BookmarkData &Data, bool ExpandEnv = false);
	bool Get(int index, BookmarkData &Data, bool ExpandEnv = true);

	bool Set(int index, int subIndex, const BookmarkData &Data);
	bool Set(int index, const BookmarkData &Data);
	bool Add(int index, const BookmarkData &Data);

	bool Remove(int index, int subIndex);
	bool ClearSlot(int index);
	bool InsertSlot(int index, const BookmarkData &Data);
	bool Clear(int index);

	bool SwapSlots(int indexA, int indexB);
	bool SwapItems(int index, int subA, int subB);
};

enum class SubMenuAction
{
	CloseAll,
	BackToParent,
	Execute,
};

struct SubMenuResult
{
	SubMenuAction Action = SubMenuAction::CloseAll;
	int SubPos = -1;
};

void ShowBookmarksMenu(int Pos = 0);
SubMenuResult ShowBookmarksSubMenu(int SlotPos, bool Standalone = true);
FARString MakeBookmarkItemName(const BookmarkData &Item);
FARString MakeBookmarkSlotName(Bookmarks &b, int SlotPos);
bool ConfirmClearBookmarkSlot(int Count);
