#pragma once

/*
editor.hpp

Редактор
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

#include <list>
#include <unordered_set>
#include "scrobj.hpp"
#include <farplug-wide.h>
#include "poscache.hpp"
#include "bitflags.hpp"
#include "config.hpp"
#include "noncopyable.hpp"
#include "FARString.hpp"
#include "stddlg.hpp"

class FileEditor;

struct InternalEditorBookMark
{
	DWORD64 Line[POSCACHE_BOOKMARK_COUNT];
	DWORD64 Cursor[POSCACHE_BOOKMARK_COUNT];
	DWORD64 ScreenLine[POSCACHE_BOOKMARK_COUNT];
	DWORD64 LeftPos[POSCACHE_BOOKMARK_COUNT];
};

struct InternalEditorSessionBookmark
{
	DWORD Line;
	DWORD Cursor;
	DWORD ScreenLine;
	DWORD LeftPos;
	InternalEditorSessionBookmark *prev, *next;
};

struct EditorCacheParams
{
	int Line;
	int LinePos;
	int ScreenLine;
	int LeftPos;
	int CodePage;

	InternalEditorBookMark SavePos;
};

struct EditorUndoData
{
	int Type {0};
	int StrPos {0};
	int StrNum {0};
	wchar_t EOL[10]{0};
	int Length {0};
	wchar_t *Str {nullptr};

public:
	EditorUndoData() = default;
	EditorUndoData(const EditorUndoData &) = delete;
	EditorUndoData &operator=(const EditorUndoData &) = delete;
	~EditorUndoData() { delete[] Str; }

	static size_t EstimateMemoryUsage(bool HasStr, int aLength)
	{
		return sizeof(EditorUndoData) + 2 * sizeof(void *)
				+ (HasStr ? (static_cast<size_t>(aLength > 0 ? aLength : 0) + 1) * sizeof(wchar_t) : 0);
	}

	size_t MemoryUsage() const
	{
		return EstimateMemoryUsage(Str != nullptr, Length);
	}

	void SetData(int aType, const wchar_t *aStr, const wchar_t *aEol, int aStrNum, int aStrPos, int aLength)
	{
		Type = aType;
		StrPos = aStrPos;
		StrNum = aStrNum;
		if (aEol != EOL)
			far_wcsncpy(EOL, aEol ? aEol : L"", ARRAYSIZE(EOL) - 1);

		delete[] Str;
		Str = nullptr;
		Length = 0;

		if (aStr) {
			const int SafeLen = aLength > 0 ? aLength : 0;
			Str = new (std::nothrow) wchar_t[SafeLen + 1];

			if (Str) {
				if (SafeLen > 0)
					wmemmove(Str, aStr, SafeLen);
				Str[SafeLen] = 0;
				Length = SafeLen;
			}
		}
	}
};

// Младший байт (маска 0xFF) юзается классом ScreenObject!!!
enum FLAGS_CLASS_EDITOR
{
	FEDITOR_MODIFIED              = 0x00000200,
	FEDITOR_JUSTMODIFIED          = 0x00000400,  // 10.08.2000 skv: need to send EE_REDRAW 2.
	                                             // set to 1 by TextChanged, no matter what is value of State.
	FEDITOR_MARKINGBLOCK          = 0x00000800,
	FEDITOR_MARKINGVBLOCK         = 0x00001000,
	FEDITOR_WASCHANGED            = 0x00002000,
	FEDITOR_OVERTYPE              = 0x00004000,
	FEDITOR_NEWUNDO               = 0x00010000,
	FEDITOR_UNDOSAVEPOSLOST       = 0x00020000,
	FEDITOR_DISABLEUNDO           = 0x00040000,  // возможно процесс Undo уже идет?
	FEDITOR_LOCKMODE              = 0x00080000,
	FEDITOR_CURPOSCHANGEDBYPLUGIN = 0x00100000,  // позиция была изменена плагином (ECTL_SETPOSITION)
	FEDITOR_ISRESIZEDCONSOLE      = 0x00800000,
	FEDITOR_PROCESSCTRLQ          = 0x02000000,  // нажата Ctrl-Q и идет процесс вставки кода символа
	FEDITOR_REPARSING             = 0x40000000,  // ECTL_REPARSE in process: prevents recursion
	FEDITOR_DIALOGMEMOEDIT        = 0x80000000,  // Editor используется в диалоге в качестве DI_MEMOEDIT
};

class Edit;

class Editor : public ScreenObject
{
	friend class DlgEdit;
	friend class FileEditor;

private:
	/* $ 04.11.2003 SKV
	  на любом выходе если была нажата кнопка выделения,
	  и она его "сняла" (сделала 0-й ширины), то его надо убрать.
	*/
	class EditorBlockGuard : public NonCopyable
	{
		Editor &ed;
		void (Editor::*method)();
		bool needCheckUnmark;

	public:
		void SetNeedCheckUnmark(bool State) { needCheckUnmark = State; }
		EditorBlockGuard(Editor &ed, void (Editor::*method)())
				: ed(ed), method(method), needCheckUnmark(false) {}
		~EditorBlockGuard()
		{
			if (needCheckUnmark)
				(ed.*method)();
		}
	};

	std::list<EditorUndoData> m_UndoData;
	std::list<EditorUndoData>::iterator m_UndoPos;
	std::list<EditorUndoData>::iterator m_UndoSavePos;
	int m_UndoSkipLevel;
	size_t m_UndoDataSize;

	int m_LastChangeStrPos;
	int m_NumLastLine;
	int m_NumLine;

	Edit *m_LastSearchLine {};   // Pointer to the line of the last match
	int m_LastSearchPos {};      // Start position of the last match
	int m_LastSearchLen {};      // Length of the last match (SearchLength)

	/* $ 26.02.2001 IS
		 Сюда запомним размер табуляции и в дальнейшем будем использовать его,
		 а не Opt.TabSize
	*/
	EditorOptions m_EdOpt;

	int m_Pasting;
	wchar_t m_GlobalEOL[10];

	// работа с блоками из макросов (MCODE_F_EDITOR_SEL)
	Edit *m_MBlockStart;
	int m_MBlockStartX;

	Edit *m_BlockStart;
	int m_BlockStartLine;
	Edit *m_VBlockStart;

	int m_VBlockX;
	int m_VBlockSizeX;
	int m_VBlockY;
	int m_VBlockSizeY;

	int m_MaxRightPos;

	int m_XX2;    // scrollbar

	SearchReplaceDlgParams m_LastSearch;

	UINT m_codepage;    // BUGBUG

	int m_StartLine;
	int m_StartChar;

	InternalEditorBookMark m_SavePos;

	InternalEditorSessionBookmark *m_StackPos;
	bool m_NewStackPos;

	int m_EditorID;

	FileEditor *m_HostFileEditor;
	Edit *m_TopList;
	Edit *m_EndList;
	Edit *m_TopScreen;
	Edit *m_CurLine;
	Edit *m_LastGetLine;
	int m_LastGetLineNumber;

	int MouseSelStartingLine{-1}, MouseSelStartingPos{-1};

	std::unordered_set<Edit *> m_AutoDeletedColors;

	bool m_showCursor;
	FARString m_virtualFileName;

	static std::map<int, Editor*> IdMap;

private:
	enum NextType {
		NEXT_NONE, NEXT_FORWARD, NEXT_BACKWARD
	};
	int GetTopScreenLineNumber();
	void DisplayObject() override;
	void ShowEditor(bool CurLineOnly);
	void DeleteString(Edit *DelPtr, int LineNumber, bool DeleteLast, int UndoLine);
	void InsertString();
	void Up();
	void Down();
	void ScrollDown();
	void ScrollUp();
	bool Search(bool ReplaceMode, NextType Next);

	void GoToLine(int Line);
	void GoToPosition();

	void TextChanged(bool State);

	int CalcDistance(Edit *From, Edit *To, int MaxDist);
	void Paste(const wchar_t *Src = nullptr, int SrcSize = -1);
	void Copy(bool Append);
	void DeleteBlock();
	bool MarkBlockFromPlugin(bool SelVBlock, int SelStartLine, int SelStartPos, int SelWidth, int SelHeight);
	bool MarkBlock(bool SelVBlock, int SelStartLine, int SelStartPos, int SelWidth, int SelHeight);
	void UnmarkBlock();
	void UnmarkEmptyBlock();
	void UnmarkMacroBlock();

	void ProcessPasteEvent();

	void AddUndoData(int Type, const wchar_t *Str = nullptr, const wchar_t *Eol = nullptr, int StrNum = 0,
			int StrPos = 0, int Length = 0);
	void AddUndoData(Edit *pEdit, int StrNum);
	void Undo(bool redo);
	void SelectAll();
	// void SetStringsTable();
	void BlockLeft();
	void BlockRight();
	void DeleteVBlock();
	void VCopy(bool Append);
	void VPaste(wchar_t *ClipText, size_t ClipSize);
	void VBlockShift(bool Left);
	Edit *GetStringByNumber(int DestLine);
	static void EditorShowMsg(const wchar_t *Title, const wchar_t *Msg, const wchar_t *Name, int Percent);

	bool SetBookmark(DWORD Pos);
	bool GotoBookmark(DWORD Pos);

	bool ClearSessionBookmarks();
	bool DeleteSessionBookmark(InternalEditorSessionBookmark *sb_delete);
	bool RestoreSessionBookmark();
	bool AddSessionBookmark(bool blNewPos);
	InternalEditorSessionBookmark *PointerToFirstSessionBookmark(int *piCount = nullptr) const;
	InternalEditorSessionBookmark *PointerToLastSessionBookmark(int *piCount = nullptr) const;
	InternalEditorSessionBookmark *PointerToSessionBookmark(int Idx) const;
	bool BackSessionBookmark();
	bool PrevSessionBookmark();
	bool NextSessionBookmark();
	bool LastSessionBookmark();
	bool GotoSessionBookmark(int Idx);
	bool PushSessionBookmark();
	bool PopSessionBookmark();
	int  CurrentSessionBookmarkIdx() const;
	bool GetSessionBookmark(int Idx, EditorBookmarks *Param) const;
	int  GetSessionBookmarks(EditorBookmarks *Param) const;

	int BlockStart2NumLine(int *Pos);
	int BlockEnd2NumLine(int *Pos);
	bool CheckLine(Edit *line);
	wchar_t *Block2Text(wchar_t *ptrInitData, size_t InitSize, size_t &OutSize);
	wchar_t *Block2Text(wchar_t *ptrInitData);
	wchar_t *VBlock2Text(wchar_t *ptrInitData, size_t InitSize, size_t &OutSize);
	wchar_t *VBlock2Text(wchar_t *ptrInitData);
	void TurnOffMarkingBlock();
	void ResetLastSearch();

public:
	Editor(ScreenObject *pOwner = nullptr, bool DialogUsed = false);
	~Editor() override;

public:
	int GetEditorID() const { return m_EditorID; }
	static Editor* GetEditorById(int Id);
	void SetVirtualFileName(const wchar_t *name) { m_virtualFileName = name; }

	void SetCacheParams(EditorCacheParams *pp);
	void GetCacheParams(EditorCacheParams *pp);

	bool SetCodePage(UINT codepage);                                            // BUGBUG
	UINT GetCodePage();                                                         // BUGBUG

	int SetRawData(const wchar_t *SrcBuf, int SizeSrcBuf, bool TextFormat); // преобразование из буфера в список
	int GetRawData(wchar_t **DestBuf, int &SizeDestBuf, bool TextFormat = false); // преобраз. из списка в буфер

	int ProcessKey(FarKey Key) override;
	int ReProcessKey(FarKey Key, bool CalledFromPlugin = true);
	int ProcessMouse(MOUSE_EVENT_RECORD *MouseEvent) override;
	int64_t VMProcess(int OpCode, void *vParam = nullptr, int64_t iParam = 0) override;

	void KeepInitParameters();
	void SetStartPos(int LineNum, int CharNum);
	bool IsFileModified() const;
	bool IsFileChanged() const;
	void SetTitle(const wchar_t *Title);
	long GetCurPos();
	int EditorControl(int Command, void *Param);
	void SetHostFileEditor(FileEditor *Editor) { m_HostFileEditor = Editor; }
	static void SetReplaceMode(bool Mode);
	FileEditor *GetHostFileEditor() { return m_HostFileEditor; }
	void PrepareResizedConsole() { soFlags.Set(FEDITOR_ISRESIZEDCONSOLE); }

	void SetTabSize(int NewSize);
	int GetTabSize() const { return m_EdOpt.TabSize; }

	void SetConvertTabs(int NewMode);
	int GetConvertTabs() const { return m_EdOpt.ExpandTabs; }

	void SetDelRemovesBlocks(int NewMode);
	int GetDelRemovesBlocks() const { return m_EdOpt.DelRemovesBlocks; }

	void SetPersistentBlocks(int NewMode);
	int GetPersistentBlocks() const { return m_EdOpt.PersistentBlocks; }

	void SetAutoIndent(int NewMode) { m_EdOpt.AutoIndent = NewMode; }
	int GetAutoIndent() const { return m_EdOpt.AutoIndent; }

	void SetAutoDetectCodePage(int NewMode) { m_EdOpt.AutoDetectCodePage = NewMode; }
	int GetAutoDetectCodePage() const { return m_EdOpt.AutoDetectCodePage; }

	void SetCursorBeyondEOL(int NewMode);
	int GetCursorBeyondEOL() const { return m_EdOpt.CursorBeyondEOL; }

	void SetBSLikeDel(int NewMode) { m_EdOpt.BSLikeDel = NewMode; }
	int GetBSLikeDel() const { return m_EdOpt.BSLikeDel; }

	void SetCharCodeBase(int NewMode) { m_EdOpt.CharCodeBase = NewMode % 3; }
	int GetCharCodeBase() const { return m_EdOpt.CharCodeBase; }

	void SetReadOnlyLock(int NewMode) { m_EdOpt.ReadOnlyLock = NewMode & 3; }
	int GetReadOnlyLock() const { return m_EdOpt.ReadOnlyLock; }

	void SetShowScrollBar(int NewMode) { m_EdOpt.ShowScrollBar = NewMode; }
	bool IsScrollbarShown() const;

	void SetSearchPickUpWord(int NewMode) { m_EdOpt.SearchPickUpWord = NewMode; }

	void SetWordDiv(const wchar_t *WordDiv) { m_EdOpt.strWordDiv = WordDiv; }
	const wchar_t *GetWordDiv() { return m_EdOpt.strWordDiv; }

	int GetShowWhiteSpace() const { return m_EdOpt.ShowWhiteSpace; }
	void SetShowWhiteSpace(int NewMode);

	void GetSavePosMode(int &SavePos, int &SaveShortPos);

	// передавайте в качестве значения параметра "-1" для параметра,
	// который не нужно менять
	void SetSavePosMode(int SavePos, int SaveShortPos);

	void GetRowCol(const wchar_t *argv, int *row, int *col);

	int GetLineCurPos();
	void BeginVBlockMarking();
	void AdjustVBlock(int PrevX);

	void Xlat();
	static void PR_EditorShowMsg();

	void FreeAllocatedData(bool FreeUndo = true);

	Edit *CreateString(const wchar_t *lpwszStr, int nLength);
	Edit *InsertString(const wchar_t *lpwszStr, int nLength, Edit *pAfter=nullptr, int AfterLineNumber=-1);

	void SetDialogParent(DWORD Sets);
	void SetReadOnly(bool NewReadOnly) { soFlags.Change(FEDITOR_LOCKMODE, NewReadOnly); }
	bool GetReadOnly() { return soFlags.Check(FEDITOR_LOCKMODE); }
	void SetOvertypeMode(int Mode);
	int GetOvertypeMode();
	void SetEditBeyondEnd(int Mode);
	void SetClearFlag(bool Add);
	bool GetClearFlag();

	int GetCurCol();
	int GetCurRow() { return m_NumLine; }
	void SetCurPos(int NewCol, int NewRow = -1);
	void SetCursorType(bool Visible, DWORD Size);
	void GetCursorType(bool &Visible, DWORD &Size);
	void SetShowCursor(bool Enable) { m_showCursor = Enable; }
	void SetObjectColor(uint64_t Color, uint64_t SelColor, uint64_t ColorUnChanged);
	void DrawScrollbar();
	void AutoDeleteColors();

	void SetPosition(int X1, int Y1, int X2, int Y2) override;
};
