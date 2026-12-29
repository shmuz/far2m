/*
Bookmarks.cpp

Folder shortcuts (2-level storage backed by bookmarks.ini)
*/

#include "headers.hpp"

#include "Bookmarks.hpp"
#include "pathmix.hpp"
#include "strmix.hpp"

Bookmarks::Bookmarks()
	: _kfh(InMyConfig("settings/bookmarks.ini").c_str(), true)
{
}

std::string Bookmarks::SectionName(int index, int subIndex)
{
	if (subIndex <= 0)
		return ToDec(index);

	return ToDec(index) + "." + ToDec(subIndex);
}

void Bookmarks::WriteEntryNoSave(int index, int subIndex, const BookmarkData &Data)
{
	const std::string sec = SectionName(index, subIndex);
	_kfh.RemoveSection(sec);

	_kfh.SetString(sec, "Name",       Data.Name.GetMB().c_str());
	_kfh.SetString(sec, "Path",       Data.Folder.GetMB().c_str());
	_kfh.SetString(sec, "PluginFile", Data.PluginFile.GetMB().c_str());
	_kfh.SetString(sec, "PluginData", Data.PluginData.GetMB().c_str());
	_kfh.SetUInt  (sec, "PluginId",   Data.PluginId);
}

void Bookmarks::ClearSlotRawNoSave(int index)
{
	const int count = Count(index);
	for (int sub = 0; sub < count; ++sub)
	{
		_kfh.RemoveSection(SectionName(index, sub));
	}
	_kfh.RemoveSection(SectionName(index, 0));
}

std::vector<BookmarkData> Bookmarks::ReadSlot(int index)
{
	std::vector<BookmarkData> items;
	if (index < 0)
		return items;

	for (int sub = 0; ; ++sub)
	{
		BookmarkData data;
		if (!Get(index, sub, data, false))
			break;
		items.push_back(std::move(data));
	}

	return items;
}

void Bookmarks::WriteSlotNoSave(int index, const std::vector<BookmarkData> &Items)
{
	ClearSlotRawNoSave(index);
	for (size_t sub = 0; sub < Items.size(); ++sub)
	{
		WriteEntryNoSave(index, static_cast<int>(sub), Items[sub]);
	}
}

void Bookmarks::CompactDynamicSlotsNoSave(int startIndex)
{
	if (startIndex < 10)
		return;

	int dst = startIndex;
	int missCounter = 0;

	for (int src = startIndex; ; ++src)
	{
		auto items = ReadSlot(src);
		if (!items.empty())
		{
			if (dst != src)
			{
				WriteSlotNoSave(dst, items);
				ClearSlotRawNoSave(src);
			}
			++dst;
			missCounter = 0;
		}
		else if (++missCounter >= 10)
		{
			break;
		}
	}
}

int Bookmarks::Count(int index)
{
	if (index < 0)
		return 0;

	int count = 0;
	BookmarkData dummy;
	while (Get(index, count, dummy, false))
	{
		++count;
	}
	return count;
}

bool Bookmarks::Get(int index, int subIndex, BookmarkData &Data, bool ExpandEnv)
{
	if (index < 0 || subIndex < 0)
	{
		Data = BookmarkData{};
		return false;
	}

	const std::string sec = SectionName(index, subIndex);
	FARString strFolder(_kfh.GetString(sec, "Path"));

	if (!strFolder.IsEmpty())
	{
		if (ExpandEnv)
			apiExpandEnvironmentStrings(strFolder, Data.Folder);
		else
			Data.Folder = strFolder;
	}
	else
	{
		Data.Folder.Clear();
	}

	Data.Name       = _kfh.GetString(sec, "Name");
	Data.PluginFile = _kfh.GetString(sec, "PluginFile");
	Data.PluginData = _kfh.GetString(sec, "PluginData");
	Data.PluginId   = _kfh.GetUInt  (sec, "PluginId", SYSID_FAR);

	return !Data.IsEmpty();
}

bool Bookmarks::Get(int index, BookmarkData &Data, bool ExpandEnv)
{
	return Get(index, 0, Data, ExpandEnv);
}

bool Bookmarks::Set(int index, int subIndex, const BookmarkData &Data)
{
	if (index < 0 || subIndex < 0)
		return false;

	if (Data.IsEmpty())
		return Remove(index, subIndex);

	const int count = Count(index);
	if (subIndex > count)
		subIndex = count;

	WriteEntryNoSave(index, subIndex, Data);
	return _kfh.Save();
}

bool Bookmarks::Set(int index, const BookmarkData &Data)
{
	return Set(index, 0, Data);
}

bool Bookmarks::Add(int index, const BookmarkData &Data)
{
	if (index < 0 || Data.IsEmpty())
		return false;

	const auto existing = ReadSlot(index);
	for (const auto &item : existing)
	{
		if (item.SameTarget(Data))
			return false;
	}

	WriteEntryNoSave(index, static_cast<int>(existing.size()), Data);
	return _kfh.Save();
}

bool Bookmarks::InsertSlot(int index, const BookmarkData &Data)
{
	if (index < 10 || Data.IsEmpty())
		return false;

	int end = index;
	while (Count(end) > 0)
		++end;

	for (int i = end; i > index; --i)
	{
		WriteSlotNoSave(i, ReadSlot(i - 1));
	}

	WriteSlotNoSave(index, { Data });
	return _kfh.Save();
}

bool Bookmarks::Remove(int index, int subIndex)
{
	const int count = Count(index);
	if (index < 0 || subIndex < 0 || subIndex >= count)
		return false;

	for (int i = subIndex; i + 1 < count; ++i)
	{
		BookmarkData nextData;
		Get(index, i + 1, nextData, false);
		WriteEntryNoSave(index, i, nextData);
	}
	_kfh.RemoveSection(SectionName(index, count - 1));

	if (count == 1 && index >= 10)
	{
		CompactDynamicSlotsNoSave(index);
	}

	return _kfh.Save();
}

bool Bookmarks::ClearSlot(int index)
{
	if (index < 0)
		return false;

	ClearSlotRawNoSave(index);
	if (index >= 10)
	{
		CompactDynamicSlotsNoSave(index);
	}

	return _kfh.Save();
}

bool Bookmarks::Clear(int index)
{
	return ClearSlot(index);
}

bool Bookmarks::SwapSlots(int indexA, int indexB)
{
	if (indexA < 0 || indexB < 0 || indexA == indexB)
		return false;

	const auto itemsA = ReadSlot(indexA);
	const auto itemsB = ReadSlot(indexB);

	// Do not swap a dynamic slot (>= 10) with an empty dynamic slot
	if (indexA >= 10 && indexB >= 10 && (itemsA.empty() || itemsB.empty()))
		return false;

	if (itemsA.empty() && itemsB.empty())
		return false;

	WriteSlotNoSave(indexA, itemsB);
	WriteSlotNoSave(indexB, itemsA);

	// If a dynamic slot was swapped with an empty fixed slot (e.g. 10 -> 9), close the gap at >= 10
	if (indexA >= 10 && itemsB.empty())
		CompactDynamicSlotsNoSave(indexA);
	else if (indexB >= 10 && itemsA.empty())
		CompactDynamicSlotsNoSave(indexB);

	return _kfh.Save();
}

bool Bookmarks::SwapItems(int index, int subA, int subB)
{
	const int count = Count(index);
	if (index < 0 || subA < 0 || subB < 0 || subA >= count || subB >= count || subA == subB)
		return false;

	BookmarkData dataA, dataB;
	if (!Get(index, subA, dataA, false) || !Get(index, subB, dataB, false))
		return false;

	WriteEntryNoSave(index, subA, dataB);
	WriteEntryNoSave(index, subB, dataA);
	return _kfh.Save();
}
