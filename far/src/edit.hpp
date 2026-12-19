#pragma once

/*
edit.hpp

Реализация одиночной строки редактирования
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

#include "scrobj.hpp"
#include "colors.hpp"
#include "farcolors.hpp"
#include "bitflags.hpp"
#include "FilesSuggestor.hpp"
#include "RegExp.hpp"
#include <memory>
#include <vector>

// Младший байт (маска 0xFF) юзается классом ScreenObject!!!
enum FLAGS_CLASS_EDITLINE
{
	FEDITLINE_MARKINGBLOCK     = 0x00000100,
	FEDITLINE_DROPDOWNBOX      = 0x00000200,
	FEDITLINE_CLEARFLAG        = 0x00000400,
	FEDITLINE_PASSWORDMODE     = 0x00000800,
	FEDITLINE_EDITBEYONDEND    = 0x00001000,
	FEDITLINE_EDITORMODE       = 0x00002000,
	FEDITLINE_OVERTYPE         = 0x00004000,
	FEDITLINE_DELREMOVESBLOCKS = 0x00008000,	// Del удаляет блоки (Opt.EditorDelRemovesBlocks)
	FEDITLINE_PERSISTENTBLOCKS = 0x00010000,	// Постоянные блоки (Opt.EditorPersistentBlocks)
	FEDITLINE_SHOWWHITESPACE   = 0x00020000,
	FEDITLINE_READONLY         = 0x00040000,
	FEDITLINE_CURSORVISIBLE    = 0x00080000,
	// Если ни один из FEDITLINE_PARENT_ не указан (или указаны оба), то Edit
	// явно не в диалоге юзается.
	FEDITLINE_PARENT_SINGLELINE = 0x00100000,		// обычная строка ввода в диалоге
	FEDITLINE_PARENT_MULTILINE  = 0x00200000,		// для будущего Memo-Edit (DI_EDITOR или DIF_MULTILINE)
	FEDITLINE_PARENT_EDITOR     = 0x00400000,		// "вверху" обычный редактор
	FEDITLINE_HASSPECIALWIDTH   = 0x00800000,
	FEDITLINE_DEFAULT_ED_COLOR  = 0x01000000,
	FEDITLINE_CALLBACK_ACTIVE   = 0x02000000,
};

struct ColorItem
{
	DWORD64 Color;
	int StartPos;
	int EndPos;
	unsigned int Flags;
	unsigned int Priority;
	uint32_t Owner;

	bool operator<(const ColorItem &rhs) const { return Priority < rhs.Priority; }
};

enum SetCPFlags
{
	SETCP_NOERROR    = 0x00000000,
	SETCP_WC2MBERROR = 0x00000001,
	SETCP_MB2WCERROR = 0x00000002,
	SETCP_OTHERERROR = 0x10000000,
};

class Edit : public ScreenObject
{
	friend class DlgEdit;
	friend class Editor;
	friend class EditControl;

public:
	typedef void (*EDITCHANGEFUNC)(void *aParam);
	struct Callback
	{
		bool Active;
		EDITCHANGEFUNC m_Callback;
		void *m_Param;
	};

public:
	Edit *m_next;
	Edit *m_prev;

private:
	struct DialogExtra
	{
		FARString Mask;
		uint64_t Color = F_LIGHTGRAY | B_BLACK;
		uint64_t SelColor = F_WHITE | B_BLACK;
		uint64_t ColorUnChanged = 0;
		Callback Cb{true, nullptr, nullptr};
		int MaxLength = -1;
		int PrevCurPos = 0;
		int MSelStart = -1;
		int CursorSize = -1;
		bool HasCustomColor = false;
	};

	FARString m_Str;
	std::unique_ptr<std::vector<ColorItem>> m_ColorList;
	std::unique_ptr<DialogExtra> m_Extra;
	const FARString *m_strWordDiv;

	int m_LeftPos;
	int m_CurPos;
	int m_SelStart;
	int m_SelEnd;
	UINT m_codepage;	// BUGBUG

	int16_t m_TabSize;		// 14.02.2001 IS - Размер табуляции - по умолчанию равен Opt.TabSize;
	uint8_t m_TabExpandMode;
	uint8_t m_EndType;

private:
	DialogExtra &EnsureExtra()
	{
		if (!m_Extra) {
			m_Extra.reset(new DialogExtra);
			m_Extra->PrevCurPos = m_CurPos;
		}
		return *m_Extra;
	}
	bool HasMask() const { return m_Extra && !m_Extra->Mask.IsEmpty(); }
	void SetPrevCurPos(int Pos) { if (m_Extra) m_Extra->PrevCurPos = Pos; }
	int GetPrevCurPos() const { return m_Extra ? m_Extra->PrevCurPos : m_CurPos; }
	int GetCursorSizeVal() const { return m_Extra ? m_Extra->CursorSize : -1; }
	uint64_t GetTextColor() const;
	uint64_t GetSelColor() const;

protected:
	bool IsCallbackActive() const { return soFlags.Check(FEDITLINE_CALLBACK_ACTIVE); }
	void SetCallbackActive(bool Active) { soFlags.Change(FEDITLINE_CALLBACK_ACTIVE, Active); }

private:
	void DisplayObject() override;
	bool InsertKey(FarKey Key);
	int RecurseProcessKey(FarKey Key);
	void DeleteBlock();
	void ApplyColor();
	int GetNextCursorPos(int Position, int Where) const;
	void RefreshStrByMask(bool InitMode = false);
	bool KeyMatchedMask(int Key) const;
	static bool CharInMask(wchar_t Char, wchar_t Mask);

	int ProcessCtrlQ();
	int ProcessInsDate(const wchar_t *Str);
	bool ProcessInsPlainText(const wchar_t *Str);

	static bool CheckCharMask(wchar_t Chr);
	bool ProcessInsPath(FarKey Key, int PrevSelStart = -1, int PrevSelEnd = 0);

	int RealPosToCell(int PrevLength, int PrevPos, int Pos, int *CorrectPos) const;
	void SanitizeSelectionRange();
	const wchar_t *GetWordDiv() const;
	bool IsWordDivX(int Pos) const;
	bool IsSpaceX(int Pos) const;
	bool IsEolX(int Pos) const;
	void CheckForSpecialWidthChars(const wchar_t *CheckStr = nullptr, int Length = 0);

protected:
	int CalcRTrimmedStrSize() const;

	int CalcPosFwdTo(int Pos, int LimitPos = -1) const;
	int CalcPosBwdTo(int Pos) const;

	inline int CalcPosFwd(int LimitPos = -1) const { return CalcPosFwdTo(m_CurPos, LimitPos); }
	inline int CalcPosBwd() const { return CalcPosBwdTo(m_CurPos); }

public:
	Edit(ScreenObject *pOwner = nullptr, Callback *aCallback = nullptr);
	~Edit() override;

public:
	DWORD SetCodePage(UINT codepage);	// BUGBUG
	UINT GetCodePage() const;					// BUGBUG
	int StrSize() const { return m_Str.GetLength(); }

	virtual void FastShow();
	int ProcessKey(FarKey Key) override;
	int ProcessMouse(MOUSE_EVENT_RECORD *MouseEvent) override;
	int64_t VMProcess(int OpCode, void *vParam = nullptr, int64_t iParam = 0) override;

	// ! Функция установки текущих Color,SelColor и ColorUnChanged!
	void SetObjectColor(uint64_t Color, uint64_t SelColor = 0xf,
			uint64_t ColorUnChanged = FarColorToReal(COL_DIALOGEDITUNCHANGED));
	// + Функция получения текущих Color,SelColor
	long GetObjectColor() const { return MAKELONG(GetTextColor(), GetSelColor()); }
	uint64_t GetObjectColorUnChanged() const;

	void SetTabSize(int NewSize) { m_TabSize = static_cast<int16_t>(NewSize); }
	int GetTabSize() const { return m_TabSize; }

	void SetDelRemovesBlocks(int Mode) { soFlags.Change(FEDITLINE_DELREMOVESBLOCKS, Mode); }
	int GetDelRemovesBlocks() const { return soFlags.Check(FEDITLINE_DELREMOVESBLOCKS); }

	void SetPersistentBlocks(int Mode) { soFlags.Change(FEDITLINE_PERSISTENTBLOCKS, Mode); }
	int GetPersistentBlocks() const { return soFlags.Check(FEDITLINE_PERSISTENTBLOCKS); }

	void SetShowWhiteSpace(int Mode) { soFlags.Change(FEDITLINE_SHOWWHITESPACE, Mode); }

	void GetString(wchar_t *Str, int MaxSize) const;
	const FARString& GetString() const { return m_Str; }

	void SetHiString(const wchar_t *Str);
	void SetString(const wchar_t *Str, int Length = -1);

	void SetBinaryString(const wchar_t *Str, int Length);

	void GetBinaryString(const wchar_t **Str, const wchar_t **EOL, int &Length) const;

	void SetEOL(const wchar_t *EOL);
	const wchar_t *GetEOL() const;

	bool GetSelString(wchar_t *Str, int MaxSize) const;
	bool GetSelString(FARString &strStr) const;

	int GetLength() const;

	void InsertString(const wchar_t *Str);
	void InsertBinaryString(const wchar_t *Str, int Length);

	bool Search(const FARString &Str, FARString &ReplaceStr, int Position, int Case, int WholeWords,
			int Reverse, RegExp *RE, int& SearchLength);

	void SetClearFlag(bool Add) { soFlags.Change(FEDITLINE_CLEARFLAG, Add); }
	bool GetClearFlag() const { return soFlags.Check(FEDITLINE_CLEARFLAG); }
	void SetCurPos(int NewPos)
	{
		m_CurPos = NewPos;
		SetPrevCurPos(NewPos);
	}
	int GetCurPos() const { return m_CurPos; }
	int GetCellCurPos() const;
	void SetCellCurPos(int NewPos);
	int GetLeftPos() const { return (m_LeftPos); }
	void SetLeftPos(int NewPos) { m_LeftPos = NewPos; }
	void SetPasswordMode(bool Mode) { soFlags.Change(FEDITLINE_PASSWORDMODE, Mode); }
	void SetMaxLength(int Length)
	{
		if (Length != -1 || m_Extra)
			EnsureExtra().MaxLength = Length;
	}

	// Получение максимального значения строки для потребностей Dialod API
	int GetMaxLength() const { return m_Extra ? m_Extra->MaxLength : -1; }

	void SetInputMask(const wchar_t *InputMask);
	const wchar_t *GetInputMask() const { return m_Extra ? m_Extra->Mask.CPtr() : L""; }

	void SetOvertypeMode(bool Mode) { soFlags.Change(FEDITLINE_OVERTYPE, Mode); }
	bool GetOvertypeMode() const { return soFlags.Check(FEDITLINE_OVERTYPE); }

	void SetConvertTabs(int Mode) { m_TabExpandMode = static_cast<uint8_t>(Mode); }
	int GetConvertTabs() const { return m_TabExpandMode; }

	int RealPosToCell(int Pos) const;
	int CellPosToReal(int Pos) const;
	void Select(int Start, int End);
	void AddSelect(int Start, int End);
	void GetSelection(int &Start, int &End) const;
	bool IsSelection() const { return m_SelStart != -1 || m_SelEnd != 0; }
	void GetRealSelection(int &Start, int &End) const;
	void SetEditBeyondEnd(bool Mode) { soFlags.Change(FEDITLINE_EDITBEYONDEND, Mode); }
	void SetEditorMode(bool Mode) { soFlags.Change(FEDITLINE_EDITORMODE, Mode); }
	void ExpandTabs();

	void InsertTab();

	void AddColor(const ColorItem *col);
	size_t DeleteColor(int ColorPos, uint32_t Owner);
	bool GetColor(ColorItem &col_item, int Index) const;
	void AutoDeleteColors();

	void Xlat(bool All = false);

	void SetDialogParent(DWORD Sets);
	void SetCursorType(bool Visible, DWORD Size);
	void GetCursorType(bool &Visible, DWORD &Size) const;
	void SetCursorVisibleFlag(bool Visible) { soFlags.Change(FEDITLINE_CURSORVISIBLE, Visible); }
	bool GetReadOnly() const { return soFlags.Check(FEDITLINE_READONLY); }
	void SetReadOnly(bool NewReadOnly) { soFlags.Change(FEDITLINE_READONLY, NewReadOnly); }
	int GetDropDownBox() const { return soFlags.Check(FEDITLINE_DROPDOWNBOX); }
	void SetDropDownBox(int NewDropDownBox) { soFlags.Change(FEDITLINE_DROPDOWNBOX, NewDropDownBox); }
	void SetWordDiv(const FARString &WordDiv) { m_strWordDiv = &WordDiv; }
	virtual void Changed(bool DelBlock = false);
};

class History;
class VMenu;
// Надстройка над Edit.
// Одиночная строка ввода для диалогов и комстроки (не для редактора)

class EditControl : public Edit
{
	const std::vector<std::string> *pCustomCompletionList;
	History *pHistory;
	FarList *pList;
	std::unique_ptr<MenuFilesSuggestor> m_pSuggestor;
	bool Selection;
	int SelectionStart;
	BitFlags ECFlags;
	bool ACState;

	void SetMenuPos(VMenu &menu);
	void AutoCompleteProcMenu(int &Result, bool Manual, bool DelBlock, FarKey &BackKey);
	int AutoCompleteProc(bool Manual, bool DelBlock, FarKey &BackKey);
	void PopulateCompletionMenu(VMenu &ComplMenu, const FARString &strFilter);
	void RemoveSelectedCompletionMenuItem(VMenu &ComplMenu);

public:
	enum ECFLAGS
	{
		EC_ENABLEAUTOCOMPLETE       = 0x1,
		EC_ENABLEFNCOMPLETE         = 0x2,
		EC_ENABLEFNCOMPLETE_ESCAPED = 0x4,
	};

	EditControl(ScreenObject *pOwner = nullptr, Callback *aCallback = nullptr,
			History *iHistory = 0, FarList *iList = 0, DWORD iFlags = 0);
	int ProcessMouse(MOUSE_EVENT_RECORD *MouseEvent) override;
	void Show() override;
	void Changed(bool DelBlock = false) override;
	void SetCallbackState(bool Enable) { SetCallbackActive(Enable); }

	void AutoComplete(bool Manual, bool DelBlock);
	void EnableAC(bool Permanent = false);
	void DisableAC(bool Permanent = false);
	void RevertAC() { ACState ? EnableAC() : DisableAC(); }
	void ShowCustomCompletionList(const std::vector<std::string> &list);
};
