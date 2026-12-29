/*
BookmarksMenu.cpp

Folder shortcuts UI (2-level Far3-style menu)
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

#include "Bookmarks.hpp"
#include "keys.hpp"
#include "lang.hpp"
#include "vmenu.hpp"
#include "cmdline.hpp"
#include "ctrlobj.hpp"
#include "filepanels.hpp"
#include "panel.hpp"
#include "message.hpp"
#include "pathmix.hpp"
#include "strmix.hpp"
#include "interf.hpp"
#include "dialog.hpp"
#include "DialogBuilder.hpp"
#include <farplug-wide.h>
#include "plugins.hpp"
#include "DlgGuid.hpp"

static const wchar_t HelpBookmarks[] = L"Bookmarks";

static FARString EscapeAmpersands(const FARString &Str)
{
	FARString Out;
	for (const wchar_t *p = Str.CPtr(); *p; ++p)
	{
		Out += *p;
		if (*p == L'&')
			Out += L'&';
	}
	return Out;
}

static bool CaptureCurrentPanelBookmark(Panel *ActivePanel, BookmarkData &Data)
{
	if (!ActivePanel)
		return false;

	if (ActivePanel->GetMode() == PLUGIN_PANEL)
	{
		PanelHandle *ph = ActivePanel->GetPluginHandle();
		if (!ph || !ph->pPlugin)
			return false;

		OpenPluginInfo Info{};
		ActivePanel->GetOpenPluginInfo(&Info);
		if (!(Info.Flags & OPIF_SHORTCUT))
			return false;

		Data.PluginId   = ph->pPlugin->GetSysID();
		Data.PluginFile = NullToEmpty(Info.HostFile);
		Data.Folder     = NullToEmpty(Info.CurDir);
		Data.PluginData = NullToEmpty(Info.ShortcutData);
		return true;
	}

	ActivePanel->GetCurDir(Data.Folder);
	if (Data.Folder.IsEmpty())
		Data.Folder = CtrlObject->CmdLine->GetCurDir();

	Data.PluginId = SYSID_FAR;
	Data.PluginFile.Clear();
	Data.PluginData.Clear();
	return !Data.Folder.IsEmpty();
}

static bool EditBookmarkItem(Bookmarks &b, int SlotPos, int SubPos)
{
	BookmarkData Data;
	b.Get(SlotPos, SubPos, Data, false);

	DialogBuilder Builder(Msg::BookmarksTitle, HelpBookmarks);
	Builder.SetId(FolderShortcutsDlgId);
	Builder.AddText(Msg::FSShortcutName);
	Builder.AddEditField(&Data.Name, 50, L"FS_Name", 0);
	Builder.AddText(Msg::FSShortcutPath);
	Builder.AddEditField(&Data.Folder, 50, L"FS_Path", DIF_EDITPATH);
	if (Data.PluginId != SYSID_FAR)
	{
		Plugin *pPlugin = CtrlObject->Plugins.FindPlugin(Data.PluginId);
		FARString Text;
		if (pPlugin)
			Text.Format(L" %ls ", pPlugin->GetTitle());
		else
			Text.Format(L" Plugin: 0x%08X ", Data.PluginId);

		Builder.AddSeparator(Text);
		Builder.AddText(Msg::FSShortcutPluginFile);
		Builder.AddEditField(&Data.PluginFile, 50, L"FS_PluginFile", DIF_EDITPATH);
		Builder.AddText(Msg::FSShortcutPluginData);
		Builder.AddEditField(&Data.PluginData, 50, L"FS_PluginData", 0);
	}
	Builder.AddOKCancel();

	if (Builder.ShowDialog())
	{
		bool Saved = true;

		if (Data.PluginId == SYSID_FAR)
		{
			Unquote(Data.Folder);
			if (!IsLocalRootPath(Data.Folder))
				DeleteEndSlash(Data.Folder);

			if (!Data.Folder.IsEmpty())
			{
				FARString strExpanded;
				apiExpandEnvironmentStrings(Data.Folder, strExpanded);

				const DWORD Attr = apiGetFileAttributes(strExpanded);
				if (Attr == INVALID_FILE_ATTRIBUTES || (Attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
				{
					WINPORT(SetLastError)(ERROR_PATH_NOT_FOUND);
					Saved = (Message(MSG_WARNING | MSG_ERRORTYPE, 2, Msg::Error, Data.Folder,
							Msg::SaveThisShortcut, Msg::Yes, Msg::No) == 0);
				}
			}
		}

		if (Saved)
		{
			return b.Set(SlotPos, SubPos, Data);
		}
	}

	return false;
}

FARString MakeBookmarkItemName(const BookmarkData &Item)
{
	if (!Item.Name.IsEmpty())
		return Item.Name;

	if (Item.PluginId == SYSID_FAR)
		return Item.Folder;

	FormatString Text;
	const auto plugin = CtrlObject->Plugins.FindPlugin(Item.PluginId);

	if (plugin)
		Text << plugin->GetTitle();
	else
		Text << FARString().Format(L"0x%08X", Item.PluginId);

	if (!Item.PluginFile.IsEmpty())
		Text << L" : " << Item.PluginFile;
	if (!Item.Folder.IsEmpty())
		Text << L" : " << Item.Folder;
	if (!Item.PluginData.IsEmpty())
		Text << L" : " << Item.PluginData;

	return Text.strValue();
}

FARString MakeBookmarkSlotName(Bookmarks &b, int SlotPos)
{
	BookmarkData Data;
	return b.Get(SlotPos, 0, Data, false) ? MakeBookmarkItemName(Data) : FARString();
}

bool ConfirmClearBookmarkSlot(int Count)
{
	FARString ConfirmText;
	ConfirmText.Format(Msg::BookmarksDeleteGroup, Count);
	return Message(MSG_WARNING, 2, Msg::BookmarksTitle, ConfirmText, Msg::Yes, Msg::No) == 0;
}

SubMenuResult ShowBookmarksSubMenu(int SlotPos, bool Standalone)
{
	int SubPos = 0;

	for (;;)
	{
		Bookmarks b;
		const int Count = b.Count(SlotPos);
		if (Count <= 0)
			return { SubMenuAction::BackToParent, -1 };

		if (SubPos < 0)
			SubPos = 0;
		else if (SubPos >= Count)
			SubPos = Count - 1;

		FARString Title(Msg::BookmarksTitle);
		if (SlotPos < 10)
			Title.AppendFormat(L": %d", SlotPos);

		int ExitCode = -1;
		bool Rebuild = false;
		{
			MenuItemEx ListItem;
			VMenu SubMenu(Title, nullptr, 0, ScrY - 4);
			SubMenu.SetFlags(VMENU_WRAPMODE | VMENU_SHOWAMPERSAND);
			SubMenu.SetHelp(HelpBookmarks);
			SubMenu.SetPosition(-1, -1, 0, 0);
			SubMenu.SetId(FolderShortcutsId);
			SubMenu.SetBottomTitle(Msg::BookmarkBottom);

			for (int I = 0; I < Count; ++I)
			{
				BookmarkData Data;
				b.Get(SlotPos, I, Data, false);

				ListItem.Clear();
				ListItem.strName = MakeBookmarkItemName(Data);
				ListItem.SetSelect(I == SubPos);
				SubMenu.AddItem(&ListItem);
			}

			SubMenu.Show();

			while (!SubMenu.Done() && !Rebuild)
			{
				FarKey Key = SubMenu.ReadInput();
				int SelPos = SubMenu.GetSelectPos();

				switch (Key)
				{
					case KEY_BS:
					case KEY_LEFT:
						SubMenu.Hide();
						return { SubMenuAction::BackToParent, -1 };

					case KEY_ESC:
						SubMenu.Hide();
						// Change to SubMenuAction::BackToParent unconditionally if Esc should
						// also open the top-level menu when launched via RCtrl+0..9
						return { Standalone ? SubMenuAction::CloseAll : SubMenuAction::BackToParent, -1 };

					case KEY_F10:
						SubMenu.Hide();
						return { SubMenuAction::CloseAll, -1 };

					case KEY_SHIFTUP:
						if (SelPos > 0 && b.SwapItems(SlotPos, SelPos, SelPos - 1))
						{
							SubPos = SelPos - 1;
							Rebuild = true;
						}
						break;

					case KEY_SHIFTDOWN:
						if (SelPos + 1 < Count && b.SwapItems(SlotPos, SelPos, SelPos + 1))
						{
							SubPos = SelPos + 1;
							Rebuild = true;
						}
						break;

					case KEY_NUMDEL:
					case KEY_DEL:
						if (b.Remove(SlotPos, SelPos))
						{
							SubPos = SelPos;
							Rebuild = true;
						}
						break;

					case KEY_NUMPAD0:
					case KEY_INS:
					{
						BookmarkData Data;
						if (CaptureCurrentPanelBookmark(CtrlObject->Cp()->ActivePanel, Data)
								&& b.Add(SlotPos, Data))
						{
							SubPos = Count;
							Rebuild = true;
						}
						break;
					}

					case KEY_F4:
						if (EditBookmarkItem(b, SlotPos, SelPos))
						{
							SubPos = SelPos;
							Rebuild = true;
						}
						break;

					default:
						SubMenu.ProcessInput();
						break;
				}
			}

			if (!Rebuild)
				ExitCode = SubMenu.Modal::GetExitCode();

			SubMenu.Hide();
		}

		if (Rebuild)
			continue;

		if (ExitCode >= 0)
			return { SubMenuAction::Execute, ExitCode };

		return { Standalone ? SubMenuAction::CloseAll : SubMenuAction::BackToParent, -1 };
	}
}

int ShowBookmarksPickSubMenu(Bookmarks &b, int SlotPos)
{
	const int Count = b.Count(SlotPos);
	if (Count <= 0)
		return -1;

	FARString Title(Msg::BookmarksTitle);
	if (SlotPos < 10)
		Title.AppendFormat(L": %d", SlotPos);

	MenuItemEx ListItem;
	VMenu SubMenu(Title, nullptr, 0, ScrY - 4);
	SubMenu.SetFlags(VMENU_WRAPMODE | VMENU_SHOWAMPERSAND);
	SubMenu.SetHelp(HelpBookmarks);
	SubMenu.SetPosition(-1, -1, 0, 0);
	SubMenu.SetId(FolderShortcutsId);

	for (int I = 0; I < Count; ++I)
	{
		BookmarkData Data;
		b.Get(SlotPos, I, Data, false);

		ListItem.Clear();
		ListItem.strName = MakeBookmarkItemName(Data);
		ListItem.SetSelect(I == 0);
		SubMenu.AddItem(&ListItem);
	}

	SubMenu.Show();

	while (!SubMenu.Done())
	{
		FarKey Key = SubMenu.ReadInput();
		switch (Key)
		{
			case KEY_BS:
			case KEY_LEFT:
				SubMenu.Hide();
				return -1;

			default:
				SubMenu.ProcessInput();
				break;
		}
	}

	const int ExitCode = SubMenu.Modal::GetExitCode();
	SubMenu.Hide();
	return ExitCode;
}

static int ShowBookmarksMenuIteration(int Pos)
{
	int ExitCode = -1;
	int OpenSubMenuSlot = -1;
	Bookmarks b;
	{
		int TotalItems = 10;
		while (b.Count(TotalItems) > 0)
			++TotalItems;
		++TotalItems; // trailing <None> slot for appending new dynamic bookmarks

		if (Pos < 0)
			Pos = 0;
		else if (Pos >= TotalItems)
			Pos = TotalItems - 1;

		MenuItemEx ListItem;
		VMenu FolderList(Msg::BookmarksTitle, nullptr, 0, ScrY - 4);
		FolderList.SetFlags(VMENU_WRAPMODE);
		FolderList.SetHelp(HelpBookmarks);
		FolderList.SetPosition(-1, -1, 0, 0);
		FolderList.SetId(FolderShortcutsId);
		FolderList.SetBottomTitle(Msg::BookmarkBottom);

		// Pass 1: collect slot labels and compute the column width
		struct RowInfo
		{
			int Count = 0;
			FARString Text;
		};

		std::vector<RowInfo> Rows;
		Rows.reserve(TotalItems);
		bool HasSubmenus = false;
		size_t ContentWidth = 0;

		for (int I = 0; I < TotalItems; ++I)
		{
			RowInfo Row;
			Row.Count = b.Count(I);
			if (Row.Count == 0)
			{
				Row.Text = Msg::ShortcutNone;
			}
			else
			{
				Row.Text = MakeBookmarkSlotName(b, I);
				if (Row.Count > 1)
					HasSubmenus = true;
			}

			if (Row.Text.GetLength() > ContentWidth)
				ContentWidth = Row.Text.GetLength();
			Rows.push_back(std::move(Row));
		}

		FARString SamplePrefix;
		SamplePrefix.Format(L"%ls+0", Msg::RightCtrl.CPtr());
		const size_t PrefixWidth = SamplePrefix.GetLength();

		const size_t Overhead = PrefixWidth + 3 + (HasSubmenus ? 2 : 0) + 6;
		const size_t MaxContentWidth = (ScrX > static_cast<int>(Overhead + 12))
				? static_cast<size_t>(ScrX) - Overhead
				: 12;
		if (ContentWidth > MaxContentWidth)
			ContentWidth = MaxContentWidth;

		const FARString EmptyPrefix(std::wstring(PrefixWidth, L' ').c_str());

		// Pass 2: format, pad, escape '&', and populate VMenu
		for (int I = 0; I < TotalItems; ++I)
		{
			ListItem.Clear();

			FARString Text = Rows[I].Text;
			if (Text.GetLength() > ContentWidth)
				TruncPathStr(Text, static_cast<int>(ContentWidth));

			if (HasSubmenus && Text.GetLength() < ContentWidth)
				Text += std::wstring(ContentWidth - Text.GetLength(), L' ').c_str();

			Text = EscapeAmpersands(Text);

			if (I < 10)
				ListItem.strName.Format(L"%ls+&%d ", Msg::RightCtrl.CPtr(), I);
			else
				ListItem.strName = EmptyPrefix + L" ";

			ListItem.strName += BoxSymbols[BS_V1];
			ListItem.strName += L' ';
			ListItem.strName += Text;

			if (HasSubmenus)
				ListItem.strName += (Rows[I].Count > 1) ? L" \x25BA" : L"  ";

			ListItem.SetSelect(I == Pos);
			FolderList.AddItem(&ListItem);
		}

		FolderList.Show();

		while (!FolderList.Done() && OpenSubMenuSlot == -1)
		{
			FarKey Key = FolderList.ReadInput();
			int SelPos = FolderList.GetSelectPos();

			switch (Key)
			{
				case KEY_SHIFTUP:
					if (SelPos > 0 && b.Count(SelPos) > 0 && b.SwapSlots(SelPos, SelPos - 1))
						return SelPos - 1;
					break;

				case KEY_SHIFTDOWN:
					if (b.Count(SelPos) > 0 && b.SwapSlots(SelPos, SelPos + 1))
						return SelPos + 1;
					break;

				case KEY_RIGHT:
					if (b.Count(SelPos) > 1)
						OpenSubMenuSlot = SelPos;
					break;

				case KEY_NUMDEL:
				case KEY_DEL:
				{
					const int Count = b.Count(SelPos);
					if (Count == 0)
						break;
					if (Count > 1 && !ConfirmClearBookmarkSlot(Count))
						break;

					b.ClearSlot(SelPos);
					return SelPos;
				}

				case KEY_NUMPAD0:
				case KEY_INS:
				{
					// Use > 1 instead of > 0 if you want direct append on 1-item slots
					if (SelPos < 10 && b.Count(SelPos) > 0)
					{
						OpenSubMenuSlot = SelPos;
						break;
					}

					BookmarkData Data;
					if (CaptureCurrentPanelBookmark(CtrlObject->Cp()->ActivePanel, Data))
					{
						const bool Ok = (SelPos < 10)
								? b.Add(SelPos, Data)
								: b.InsertSlot(SelPos, Data);
						if (Ok)
							return SelPos;
					}
					break;
				}

				case KEY_F4:
					if (b.Count(SelPos) > 1)
					{
						OpenSubMenuSlot = SelPos;
					}
					else if (EditBookmarkItem(b, SelPos, 0))
					{
						return SelPos;
					}
					break;

				default:
					FolderList.ProcessInput();
					break;
			}
		}

		if (OpenSubMenuSlot == -1)
			ExitCode = FolderList.Modal::GetExitCode();

		if (OpenSubMenuSlot == -1 && ExitCode >= 0 && b.Count(ExitCode) > 1)
			OpenSubMenuSlot = ExitCode;

		// Keep FolderList visible behind the submenu
		if (OpenSubMenuSlot >= 0)
		{
			const SubMenuResult Res = ShowBookmarksSubMenu(OpenSubMenuSlot, false);
			FolderList.Hide();

			if (Res.Action == SubMenuAction::Execute)
			{
				CtrlObject->Cp()->ActivePanel->ExecShortcutFolder(OpenSubMenuSlot, Res.SubPos);
				return -1;
			}
			if (Res.Action == SubMenuAction::CloseAll)
			{
				return -1;
			}
			return OpenSubMenuSlot;
		}

		FolderList.Hide();
	}

	if (ExitCode >= 0 && b.Count(ExitCode) == 1)
	{
		CtrlObject->Cp()->ActivePanel->ExecShortcutFolder(ExitCode, 0);
	}

	return -1;
}

void ShowBookmarksMenu(int Pos)
{
	if (Pos < 0)
		Pos = 0;

	while (Pos != -1)
	{
		Pos = ShowBookmarksMenuIteration(Pos);
	}
}
