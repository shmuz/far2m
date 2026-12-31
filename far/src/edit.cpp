/*
edit.cpp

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

#include "headers.hpp"

#include "Bookmarks.hpp"
#include "chgmmode.hpp"
#include "clipboard.hpp"
#include "config.hpp"
#include "ctrlobj.hpp"
#include "edit.hpp"
#include "filepanels.hpp"
#include "history.hpp"
#include "interf.hpp"
#include "keyboard.hpp"
#include "macroopcode.hpp"
#include "panelmix.hpp"
#include "pathmix.hpp"
#include "scrbuf.hpp"
#include "xlat.hpp"

static int Recurse = 0;

enum
{
	EOL_NONE,
	EOL_CR,
	EOL_LF,
	EOL_CRLF,
	EOL_CRCRLF
};
static const wchar_t *EOL_TYPE_CHARS[] = {L"", L"\r", L"\n", L"\r\n", L"\r\r\n"};

#define EDMASK_ANY    L'X'    // позволяет вводить в строку ввода любой символ;
#define EDMASK_DSS    L'#'    // позволяет вводить в строку ввода цифры, пробел и знак минуса;
#define EDMASK_DIGIT  L'9'    // позволяет вводить в строку ввода только цифры;
#define EDMASK_DIGITS L'N'    // позволяет вводить в строку ввода только цифры и пробелы;
#define EDMASK_ALPHA  L'A'    // позволяет вводить в строку ввода только буквы.
#define EDMASK_HEX    L'H'    // позволяет вводить в строку ввода шестнадцатиричные символы.

class DisableCallback
{
	bool OldState;
	BitFlags &m_Flags;

public:
	explicit DisableCallback(BitFlags &aFlags)
		: OldState(aFlags.Check(FEDITLINE_CALLBACK_ACTIVE)), m_Flags(aFlags)
	{
		m_Flags.Clear(FEDITLINE_CALLBACK_ACTIVE);
	}
	void Restore() { m_Flags.Change(FEDITLINE_CALLBACK_ACTIVE, OldState); }
	~DisableCallback() { Restore(); }
};

Edit::Edit(ScreenObject *aOwner, Callback *aCallback)
	:
	m_next(nullptr),
	m_prev(nullptr),
	m_strWordDiv(&Opt.strWordDiv),
	m_LeftPos(0),
	m_CurPos(0),
	m_SelStart(-1),
	m_SelEnd(0),
	m_codepage(0),
	m_TabSize(static_cast<int16_t>(Opt.EdOpt.TabSize)),
	m_TabExpandMode(EXPAND_NOTABS),
	m_EndType(EOL_NONE)
{
	soFlags.Set(FEDITLINE_EDITBEYONDEND | FEDITLINE_CURSORVISIBLE | FEDITLINE_CALLBACK_ACTIVE);

	if (aCallback) {
		soFlags.Change(FEDITLINE_CALLBACK_ACTIVE, aCallback->Active);
		if (aCallback->m_Callback || aCallback->m_Param)
			EnsureExtra().Cb = *aCallback;
	}

	SetOwner(aOwner);

	soFlags.Change(FEDITLINE_DELREMOVESBLOCKS, Opt.EdOpt.DelRemovesBlocks);
	soFlags.Change(FEDITLINE_PERSISTENTBLOCKS, Opt.EdOpt.PersistentBlocks);
	soFlags.Change(FEDITLINE_SHOWWHITESPACE, Opt.EdOpt.ShowWhiteSpace);
}

Edit::~Edit()
{
}

inline const wchar_t *Edit::GetWordDiv() const
{
	return m_strWordDiv->CPtr();
}

inline bool Edit::IsWordDivX(int Pos) const
{
	return IsWordDiv(GetWordDiv(), m_Str[Pos]);
}

inline bool Edit::IsSpaceX(int Pos) const
{
	return IsSpace(m_Str[Pos]);
}

inline bool Edit::IsEolX(int Pos) const
{
	return IsEol(m_Str[Pos]);
}

DWORD Edit::SetCodePage(UINT codepage)
{
	DWORD Ret = SETCP_NOERROR;
	DWORD wc2mbFlags = WC_NO_BEST_FIT_CHARS;
	BOOL UsedDefaultChar = FALSE;
	LPBOOL lpUsedDefaultChar = &UsedDefaultChar;

	if (m_codepage == CP_UTF7 || m_codepage == CP_UTF8 || m_codepage == CP_UTF16LE
			|| m_codepage == CP_UTF16BE)    // BUGBUG: CP_SYMBOL, 50xxx, 57xxx too
	{
		wc2mbFlags = 0;
		lpUsedDefaultChar = nullptr;
	}

	DWORD mb2wcFlags = MB_ERR_INVALID_CHARS;

	if (codepage == CP_UTF7)    // BUGBUG: CP_SYMBOL, 50xxx, 57xxx too
	{
		mb2wcFlags = 0;
	}

	if (codepage != m_codepage) {
		if (!m_Str.IsEmpty()) {
			// m_codepage = codepage;
			int length = WINPORT(WideCharToMultiByte)(m_codepage, wc2mbFlags, m_Str, StrSize(), nullptr, 0,
					nullptr, lpUsedDefaultChar);

			if (UsedDefaultChar)
				Ret|= SETCP_WC2MBERROR;

			if (length <= 0) {
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			char *decoded = (char *)malloc(length);

			if (!decoded) {
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			length = WINPORT(WideCharToMultiByte)(m_codepage, 0, m_Str, StrSize(), decoded, length, nullptr, nullptr);
			if (length <= 0) {
				free(decoded);
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			int length2 = WINPORT(MultiByteToWideChar)(codepage, mb2wcFlags, decoded, length, nullptr, 0);

			if (!length2 && WINPORT(GetLastError)() == ERROR_NO_UNICODE_TRANSLATION) {
				Ret|= SETCP_MB2WCERROR;
				length2 = WINPORT(MultiByteToWideChar)(codepage, 0, decoded, length, nullptr, 0);
			}

			if (length2 <= 0) {
				free(decoded);
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			wchar_t *encoded = (wchar_t *)malloc((length2 + 1) * sizeof(wchar_t));

			if (!encoded) {
				free(decoded);
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			length2 = WINPORT(MultiByteToWideChar)(codepage, 0, decoded, length, encoded, length2);
			free(decoded);
			if (length2 <= 0) {
				free(encoded);
				Ret|= SETCP_OTHERERROR;
				return Ret;
			}

			encoded[length2] = L'\0';
			m_Str.Copy(encoded, length2);
			free(encoded);
			soFlags.Clear(FEDITLINE_HASSPECIALWIDTH);
			CheckForSpecialWidthChars();
		}

		m_codepage = codepage;
		Changed();
	}

	return Ret;
}

UINT Edit::GetCodePage() const
{
	return m_codepage;
}

void Edit::DisplayObject()
{
	if (soFlags.Check(FEDITLINE_DROPDOWNBOX)) {
		soFlags.Clear(FEDITLINE_CLEARFLAG);    // при дроп-даун нам не нужно никакого unchanged text
		m_SelStart = 0;
		m_SelEnd = StrSize();                // а также считаем что все выделено -
											 //    надо же отличаться от обычных Edit
	}

	//   Вычисление нового положения курсора в строке с учётом m_Mask.
	int Value = (GetPrevCurPos() > m_CurPos) ? -1 : 1;
	m_CurPos = GetNextCursorPos(m_CurPos, Value);
	FastShow();

	/*
		$ 26.07.2000 tran
		при DropDownBox курсор выключаем
		не знаю даже - попробовал но не очень красиво вышло
	*/
	if (soFlags.Check(FEDITLINE_CURSORVISIBLE)) {
		if (soFlags.Check(FEDITLINE_DROPDOWNBOX))
			::SetCursorType(false, 10);
		else {
			const int CursorSize = GetCursorSizeVal();
			if (soFlags.Check(FEDITLINE_OVERTYPE)) {
				int NewCursorSize = (Opt.CursorSize[2] ? Opt.CursorSize[2] : 99);
				::SetCursorType(true, CursorSize == -1 ? NewCursorSize : CursorSize);
			}
			else {
				int NewCursorSize = (Opt.CursorSize[0] ? Opt.CursorSize[0] : 10);
				::SetCursorType(true, CursorSize == -1 ? NewCursorSize : CursorSize);
			}
		}

		MoveCursor(X1 + GetCellCurPos() - m_LeftPos, Y1);
	}
}

void Edit::SetCursorType(bool Visible, DWORD Size)
{
	soFlags.Change(FEDITLINE_CURSORVISIBLE, Visible);
	if (Size != static_cast<DWORD>(-1) || m_Extra)
		EnsureExtra().CursorSize = static_cast<int>(Size);
	::SetCursorType(Visible, Size);
}

void Edit::GetCursorType(bool &Visible, DWORD &Size) const
{
	Visible = soFlags.Check(FEDITLINE_CURSORVISIBLE);
	Size = static_cast<DWORD>(GetCursorSizeVal());
}

//   Вычисление нового положения курсора в строке с учётом m_Mask.
int Edit::GetNextCursorPos(int Position, int Where) const
{
	int Result = Position;

	if (HasMask() && (Where == -1 || Where == 1)) {
		const FARString &Mask = m_Extra->Mask;
		bool PosChanged = false;
		int MaskLen = StrLength(Mask);

		for (int i = Position; i < MaskLen && i >= 0; i+= Where) {
			if (CheckCharMask(Mask[i])) {
				Result = i;
				PosChanged = true;
				break;
			}
		}

		if (!PosChanged) {
			for (int i = Min(Position, MaskLen - 1); i >= 0; i--) {
				if (CheckCharMask(Mask[i])) {
					Result = i;
					PosChanged = true;
					break;
				}
			}
		}

		if (!PosChanged) {
			for (int i = Max(Position, 0); i < MaskLen; i++) {
				if (CheckCharMask(Mask[i])) {
					Result = i;
					break;
				}
			}
		}
	}

	return Result;
}

void Edit::FastShow()
{
	int EditLength = ObjWidth;

	if (!soFlags.Check(FEDITLINE_EDITBEYONDEND) && m_CurPos > StrSize())
		m_CurPos = StrSize();

	const int MaxLength = GetMaxLength();
	if (MaxLength != -1)
	{
		if (StrSize() > MaxLength)
			m_Str.Truncate(MaxLength);

		m_CurPos = Min(m_CurPos, Max(MaxLength - 1, 0));
	}

	int CellCurPos = GetCellCurPos();

	/* $ 31.07.2001 KM
	  ! Для комбобокса сделаем отображение строки
		с первой позиции.
	*/
	int RealLeftPos = -1;
	if (!soFlags.Check(FEDITLINE_DROPDOWNBOX)) {
		if (CellCurPos - m_LeftPos > EditLength - 1) {
			// tricky left pos shifting to
			// - avoid m_LeftPos pointing into middle of full-width char cells pair
			// - ensure RealLeftPos really shifted in case string starts by some long character
			for (int ShiftBy = 1; ShiftBy <= Max(static_cast<int>(m_TabSize), 2); ++ShiftBy) {
				RealLeftPos = CellPosToReal(CellCurPos - EditLength + ShiftBy);
				int NewLeftPos = RealPosToCell(RealLeftPos);
				if (m_LeftPos != NewLeftPos) {
					m_LeftPos = NewLeftPos;
					break;
				}
			}
		}

		m_LeftPos = Min(m_LeftPos, CellCurPos);
	}

	if (RealLeftPos == -1)
		RealLeftPos = CellPosToReal(m_LeftPos);

	GotoXY(X1, Y1);
	int CellSelStart = (m_SelStart == -1) ? -1 : RealPosToCell(m_SelStart);
	int CellSelEnd = (m_SelEnd < 0) ? -1 : RealPosToCell(m_SelEnd);

	int iTrailingSpacesPos = StrSize(); // for Visual show trailing spaces/tabs in dialog editlines

	/* $ 17.08.2000 KM
	   Если есть маска, сделаем подготовку строки, то есть
	   все "постоянные" символы в маске, не являющиеся шаблонными
	   должны постоянно присутствовать в m_Str
	*/
	if (HasMask())
		RefreshStrByMask();
	// for Visual show trailing spaces/tabs in dialog editlines (not in masked)
	else if (soFlags.Check(FEDITLINE_PARENT_SINGLELINE|FEDITLINE_PARENT_MULTILINE)) {
		for (iTrailingSpacesPos = StrSize(); iTrailingSpacesPos > 0; iTrailingSpacesPos--)
			if (!std::iswblank(m_Str[iTrailingSpacesPos-1]))
				break;
	}

	std::vector<wchar_t> OutStr;
	int OutStrCells = 0;
	bool joining = false;
	for (int i = RealLeftPos; i < StrSize() && OutStrCells < EditLength; ++i) {
		auto wc = m_Str[i];
		auto showSymbols = (soFlags.Check(FEDITLINE_SHOWWHITESPACE) && soFlags.Check(FEDITLINE_EDITORMODE))
				|| (i >= iTrailingSpacesPos);
		if (showSymbols) {
			switch(wc) {
				case 0x0020: //space
					wc = L'\xB7'; // ·
					break;
				case 0x00A0: //no-break space
					wc = L'\xB0'; // °
					break;
				case 0x00AD: //soft hyphen
					wc = L'\xAC'; // ¬
					break;
				case 0x2028: //line separator
					wc = L'\x2424'; // ␤
					break;
				case 0x2029: //paragraph separator
					wc = L'\xB6'; // ¶
					break;
				case 0x2000 ... 0x200A: //other spaces
				case 0x202F: case 0x205F:
				case 0x180E: case 0x3000:
					wc = L'\x2420'; // ␠
					break;
				case 0x200B ... 0x200D: //zero-width
				case 0x2060: case 0xFEFF:
					wc = L'\x2422'; // ␢
					break;
				case 0x200E ... 0x200F: //text direction marks and shaping controls
				case 0x202A ... 0x202E:
				case 0x2066 ... 0x206F:
					wc = L'\x2194'; // ↔
					break;
			}
		}

		if (wc == L'\t') {
			for (int j = 0, S = m_TabSize - (m_LeftPos + OutStrCells) % m_TabSize;
					j < S && OutStrCells < EditLength;
					++j, ++OutStrCells)
			{
				OutStr.emplace_back(showSymbols && j == 0 ? L'\x2192' : L' '); // →
			}
		}
		else {
			if (wc == CharClasses::ZERO_WIDTH_JOINER) {
				joining = true;
			}
			else if (CharClasses::IsFullWidth(&m_Str[i])) {
				if (OutStrCells + 2 > EditLength) {
					OutStr.emplace_back(L' ');
					OutStrCells++;
					break;
				}
				if (!joining) OutStrCells+= 2;
				joining = false;
			}
			else if (!CharClasses::IsXxxfix(wc)) {
				if (!joining) OutStrCells++;
				joining = false;
			}

			OutStr.emplace_back(wc ? wc : L' ');
		}
	}

	if (soFlags.Check(FEDITLINE_PASSWORDMODE)) {
		OutStr.resize(OutStrCells);
		std::fill(OutStr.begin(), OutStr.end(), L'*');
	}

	OutStr.emplace_back(0);
	const uint64_t Color = GetTextColor();
	const uint64_t SelColor = GetSelColor();
	SetColor(Color);

	if (CellSelStart == -1) {
		if (soFlags.Check(FEDITLINE_CLEARFLAG)) {
			SetColor(GetObjectColorUnChanged());

			if (HasMask()) {
				RemoveTrailingSpaces(OutStr.data());
				OutStr.resize(wcslen(OutStr.data()));
				OutStrCells = StrCellsCount(OutStr.data(), OutStr.size());
				OutStr.emplace_back(0);
			}

			FS << fmt::Cells() << fmt::LeftAlign() << OutStr.data();
			SetColor(Color);
			int BlankLength = EditLength - OutStrCells;

			if (BlankLength > 0) {
				FS << fmt::Cells() << fmt::Expand(BlankLength) << L"";
			}
		}
		else {
			FS << fmt::LeftAlign() << fmt::Cells() << fmt::Size(EditLength) << OutStr.data();
		}
	}
	else {
		CellSelStart = Max(CellSelStart - m_LeftPos, 0);

		bool AllString = (CellSelEnd == -1);

		if (AllString)
			CellSelEnd = EditLength;
		else
			CellSelEnd = Max(CellSelEnd - m_LeftPos, 0);

		for (; OutStrCells < EditLength; ++OutStrCells) {
			OutStr.emplace(OutStr.begin() + OutStr.size() - 1, L' ');
		}

		/* $ 24.08.2000 SVS
		   ! У DropDowList`а выделение по полной программе - на всю видимую длину
			 ДАЖЕ ЕСЛИ ПУСТАЯ СТРОКА
		*/
		if (CellSelStart >= EditLength /*|| !AllString && CellSelStart>=StrSize()*/
				|| CellSelEnd < CellSelStart) {
			if (soFlags.Check(FEDITLINE_DROPDOWNBOX)) {
				SetColor(SelColor);
				FS << fmt::Cells() << fmt::Expand(X2 - X1 + 1) << OutStr.data();
			} else
				Text(OutStr.data());
		}
		else {
			FS << fmt::Cells() << fmt::Truncate(CellSelStart) << OutStr.data();
			SetColor(SelColor);

			if (!soFlags.Check(FEDITLINE_DROPDOWNBOX)) {
				FS << fmt::Cells() << fmt::Skip(CellSelStart) << fmt::Truncate(CellSelEnd - CellSelStart)
				   << OutStr.data();

				if (CellSelEnd < EditLength) {
					// SetColor(soFlags.Check(FEDITLINE_CLEARFLAG) ? m_SelColor:m_Color);
					SetColor(Color);
					FS << fmt::Cells() << fmt::Skip(CellSelEnd) << OutStr.data();
				}
			}
			else {
				FS << fmt::Cells() << fmt::Expand(X2 - X1 + 1) << OutStr.data();
			}
		}
	}

	/* $ 26.07.2000 tran
	   при дроп-даун цвета нам не нужны */
	if (!soFlags.Check(FEDITLINE_DROPDOWNBOX))
		ApplyColor();
}

int Edit::RecurseProcessKey(FarKey Key)
{
	Recurse++;
	int RetCode = ProcessKey(Key);
	Recurse--;
	return RetCode;
}

// Функция вставки всякой хреновени - от шорткатов до имен файлов
bool Edit::ProcessInsPath(FarKey Key, int PrevSelStart, int PrevSelEnd)
{
	bool RetCode = false;
	BookmarkData Data;

	if (Key >= KEY_RCTRL0 && Key <= KEY_RCTRL9) {   // шорткаты?
		if (!soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX)) {
			Bookmarks b;
			const int SlotPos = Key - KEY_RCTRL0;
			const int Count = b.Count(SlotPos);

			if (Count == 1) {
				RetCode = b.Get(SlotPos, 0, Data, true) && !Data.Folder.IsEmpty();
			}
			else if (Count > 1) {
				const int SubPos = ShowBookmarksPickSubMenu(b, SlotPos);
				if (SubPos >= 0)
					RetCode = b.Get(SlotPos, SubPos, Data, true) && !Data.Folder.IsEmpty();
			}
		}
	}
	else {                                          // Пути/имена?
		RetCode = _MakePath1(Key, Data.Folder, nullptr, false); // always not escaping path names
	}

	// Если что-нить получилось, именно его и вставим (PathName)
	if (RetCode && !soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX)) {
		if (soFlags.Check(FEDITLINE_CLEARFLAG)) {
			m_LeftPos = 0;
			SetString(L"");
		}

		if (PrevSelStart != -1) {
			m_SelStart = PrevSelStart;
			m_SelEnd = PrevSelEnd;
		}

		if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS))
			DeleteBlock();

		InsertString(Data.Folder);
		soFlags.Clear(FEDITLINE_CLEARFLAG);
	}

	return RetCode;
}

int64_t Edit::VMProcess(int OpCode, void *vParam, int64_t iParam)
{
	switch (OpCode) {
		case MCODE_C_EMPTY:
			return !GetLength();

		case MCODE_C_SELECTED:
			return m_SelStart != -1 && m_SelStart < m_SelEnd;

		case MCODE_C_EOF:
			return m_CurPos >= StrSize();

		case MCODE_C_BOF:
			return !m_CurPos;

		case MCODE_V_ITEMCOUNT:
			return StrSize();

		case MCODE_V_CURPOS:
			return m_CurPos + 1;

		case MCODE_F_EDITOR_SEL: {

			switch ((INT_PTR)vParam) {
				case 0:    // Get Param
				{
					switch (iParam) {
						case 0:    // FirstLine
						case 2:    // LastLine
						case 4:    // block type (0=nothing 1=stream, 2=column)
							return IsSelection() ? 1 : 0;
						case 1:    // FirstPos
							return IsSelection() ? m_SelStart + 1 : 0;
						case 3:    // LastPos
							return IsSelection() ? m_SelEnd : 0;
					}

					break;
				}
				case 1:    // Set Pos
				{
					if (IsSelection()) {
						switch (iParam) {
							case 0:    // begin block (FirstLine & FirstPos)
							case 1:    // end block (LastLine & LastPos)
							{
								SetCurPos(iParam ? m_SelEnd : m_SelStart);
								Show();
								return 1;
							}
						}
					}

					break;
				}
				case 2:    // Set Stream Selection Edge
				case 3:    // Set Column Selection Edge
				{
					switch (iParam) {
						case 0:    // selection start
						{
							EnsureExtra().MSelStart = GetCurPos();
							return 1;
						}
						case 1:    // selection finish
						{
							const int MSelStart = m_Extra ? m_Extra->MSelStart : -1;
							if (MSelStart != -1) {
								if (MSelStart != GetCurPos())
									Select(MSelStart, GetCurPos());
								else
									Select(-1, 0);

								Show();
								m_Extra->MSelStart = -1;
								return 1;
							}

							return 0;
						}
					}

					break;
				}
				case 4:    // UnMark sel block
				{
					Select(-1, 0);
					if (m_Extra)
						m_Extra->MSelStart = -1;
					Show();
					return 1;
				}
			}

			break;
		}
	}

	return 0;
}

int Edit::CalcRTrimmedStrSize() const
{
	int TrimSize = StrSize();
	while (TrimSize > 0 && (IsSpaceX(TrimSize - 1) || IsEolX(TrimSize - 1))) {
		--TrimSize;
	}
	return TrimSize;
}

int Edit::CalcPosFwdTo(int Pos, int LimitPos) const
{
	bool joining = false;
	if (LimitPos != -1) {
		if (Pos < LimitPos) {
			++Pos;
			// Skip combining marks and ZWJ sequences
			for ( ; Pos < LimitPos && Pos < StrSize(); ++Pos) {
				if (m_Str[Pos] == CharClasses::ZERO_WIDTH_JOINER) {
					joining = true;
				} else if (CharClasses::IsXxxfix(m_Str[Pos])) {
					continue;
				} else if (joining) {
					joining = false;
				}
				else {
					break;
				}
			}
		}
	}
	else {
		++Pos;
		for ( ; Pos < StrSize(); ++Pos) {
			if (m_Str[Pos] == CharClasses::ZERO_WIDTH_JOINER) {
				joining = true;
			} else if (CharClasses::IsXxxfix(m_Str[Pos])) {
				continue;
			} else if (joining) {
				joining = false;
			}
			else {
				break;
			}
		}
	}

	return Pos;
}

int Edit::CalcPosBwdTo(int Pos) const
{
	if (Pos <= 0)
		return 0;

	--Pos;
	for ( ; Pos > 0 && Pos < StrSize(); --Pos) {
		if (m_Str[Pos] == CharClasses::ZERO_WIDTH_JOINER) {
			continue;
		} else if (CharClasses::IsXxxfix(m_Str[Pos])) {
			continue;
		} else if (m_Str[Pos - 1] == CharClasses::ZERO_WIDTH_JOINER) {
			continue;
		}
		else {
			break;
		}
	}

	return Pos;
}

int Edit::ProcessKey(FarKey Key)
{
	switch (Key) {
		case KEY_ADD:
			Key = L'+';
			break;
		case KEY_SUBTRACT:
			Key = L'-';
			break;
		case KEY_MULTIPLY:
			Key = L'*';
			break;
		case KEY_DIVIDE:
			Key = L'/';
			break;
		case KEY_DECIMAL:
			Key = L'.';
			break;
		case KEY_CTRLC:
			Key = KEY_CTRLINS;
			break;
		case KEY_CTRLV:
			Key = KEY_SHIFTINS;
			break;
		case KEY_CTRLX:
			Key = KEY_SHIFTDEL;
			break;
	}

	int PrevSelStart = -1, PrevSelEnd = 0;

	if (!soFlags.Check(FEDITLINE_DROPDOWNBOX) && Key == KEY_CTRLL) {
		soFlags.Swap(FEDITLINE_READONLY);
	}

	/* $ 26.07.2000 SVS
	   Bugs #??
		 В строках ввода при выделенном блоке нажимаем BS и вместо
		 ожидаемого удаления блока (как в редакторе) получаем:
		   - символ перед курсором удален
		   - выделение блока снято
	*/
	if ((((Key == KEY_BS || Key == KEY_DEL || Key == KEY_NUMDEL) && soFlags.Check(FEDITLINE_DELREMOVESBLOCKS))
				|| Key == KEY_CTRLD)
			&& !soFlags.Check(FEDITLINE_EDITORMODE) && m_SelStart != -1 && m_SelStart < m_SelEnd) {
		DeleteBlock();
		Show();
		return TRUE;
	}

	bool _Macro_IsExecuting = CtrlObject->Macro.IsExecuting();

	// $ 04.07.2000 IG - добавлена проверка на запуск макроса (00025.edit.cpp.txt)
	if (!ShiftPressed && (!_Macro_IsExecuting || IsNavKey(Key)) && !IsShiftKey(Key)
			&& !Recurse && Key != KEY_SHIFT && Key != KEY_CTRL && Key != KEY_ALT && Key != KEY_RCTRL
			&& Key != KEY_RALT && Key != KEY_NONE && Key != KEY_INS && Key != KEY_KILLFOCUS
			&& Key != KEY_GOTFOCUS
			&& ((Key & (~KEY_CTRLMASK)) != KEY_LWIN && (Key & (~KEY_CTRLMASK)) != KEY_RWIN
					&& (Key & (~KEY_CTRLMASK)) != KEY_APPS))
	{
		soFlags.Clear(FEDITLINE_MARKINGBLOCK);    // хмм... а это здесь должно быть?

		if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS) && !(Key == KEY_CTRLINS || Key == KEY_CTRLNUMPAD0)
				&& !(Key == KEY_SHIFTDEL || Key == KEY_SHIFTNUMDEL || Key == KEY_SHIFTDECIMAL) && !soFlags.Check(FEDITLINE_EDITORMODE)
				&& Key != KEY_CTRLQ && !(Key == KEY_SHIFTINS || Key == KEY_SHIFTNUMPAD0))    // Key != KEY_SHIFTINS) //??
		{
			/* $ 12.11.2002 DJ
			   зачем рисоваться, если ничего не изменилось?
			*/
			if (m_SelStart != -1 || m_SelEnd) {
				PrevSelStart = m_SelStart;
				PrevSelEnd = m_SelEnd;
				Select(-1, 0);
				Show();
			}
		}
	}

	/* $ 11.09.2000 SVS
	   если Opt.DlgEULBsClear = 1, то BS в диалогах для UnChanged строки
	   удаляет такую строку также, как и Del
	*/
	if (((Opt.Dialogs.EULBsClear && Key == KEY_BS) || Key == KEY_DEL || Key == KEY_NUMDEL)
			&& soFlags.Check(FEDITLINE_CLEARFLAG) && m_CurPos >= StrSize())
		Key = KEY_CTRLY;

	/* $ 15.09.2000 SVS
	   Bug - Выделяем кусочек строки -> Shift-Del удяляет всю строку
			 Так должно быть только для UnChanged состояния
	*/
	if ((Key == KEY_SHIFTDEL || Key == KEY_SHIFTNUMDEL || Key == KEY_SHIFTDECIMAL)
			&& soFlags.Check(FEDITLINE_CLEARFLAG) && m_CurPos >= StrSize() && m_SelStart == -1) {
		m_SelStart = 0;
		m_SelEnd = StrSize();
	}

	if (soFlags.Check(FEDITLINE_CLEARFLAG) && !soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX)
			&& ((Key <= 0xFFFF && Key != KEY_BS) || Key == KEY_CTRLBRACKET || Key == KEY_CTRLBACKBRACKET
					|| Key == KEY_CTRLSHIFTBRACKET || Key == KEY_CTRLSHIFTBACKBRACKET || Key == KEY_SHIFTENTER
					|| Key == KEY_SHIFTNUMENTER)) {
		m_LeftPos = 0;
		DisableCallback DC(soFlags);
		SetString(L"");    // mantis#0001722
		DC.Restore();
		Show();
	}

	// Здесь - вызов функции вставки путей/файлов
	if (ProcessInsPath(Key, PrevSelStart, PrevSelEnd)) {
		Show();
		return TRUE;
	}

	if (Key != KEY_NONE && Key != KEY_IDLE && Key != KEY_SHIFTINS && Key != KEY_SHIFTNUMPAD0 && Key != KEY_CTRLINS
			&& !(Key & (KEY_ALT | KEY_RALT)) && (Key < KEY_F1 || Key > KEY_F12) && Key != KEY_ALT
			&& Key != KEY_SHIFT && Key != KEY_CTRL && Key != KEY_RALT && Key != KEY_RCTRL
			&& (Key < KEY_ALT_BASE || Key > KEY_ALT_BASE + 0xFFFF) &&    // ???? 256 ???
			!((Key >= KEY_MACRO_BASE && Key <= KEY_MACRO_ENDBASE)
					|| (Key >= KEY_OP_BASE && Key <= KEY_OP_ENDBASE))
			&& Key != KEY_CTRLQ) {
		soFlags.Clear(FEDITLINE_CLEARFLAG);
		Show();
	}

	switch (Key) {
		case KEY_CTRLA:
			Select(0, StrSize());
			Show();
			return FALSE;

		case KEY_CTRLU:
			SetClearFlag(false);
			Select(-1, 0);
			Show();
			return FALSE;

		case KEY_SHIFTLEFT:
		case KEY_SHIFTNUMPAD4: {
			if (m_CurPos > 0) {
				RecurseProcessKey(KEY_LEFT);

				if (!soFlags.Check(FEDITLINE_MARKINGBLOCK)) {
					Select(-1, 0);
					soFlags.Set(FEDITLINE_MARKINGBLOCK);
				}

				if (m_SelStart != -1 && m_SelStart <= m_CurPos)
					Select(m_SelStart, m_CurPos);
				else {
					int EndPos = CalcPosFwd(HasMask() ? CalcRTrimmedStrSize() : -1);
					int NewStartPos = m_CurPos;

					EndPos = Min(EndPos, StrSize());
					NewStartPos = Min(NewStartPos, StrSize());
					AddSelect(NewStartPos, EndPos);
				}

				Show();
			}

			return TRUE;
		}

		case KEY_SHIFTRIGHT:
		case KEY_SHIFTNUMPAD6: {
			if (!soFlags.Check(FEDITLINE_MARKINGBLOCK)) {
				Select(-1, 0);
				soFlags.Set(FEDITLINE_MARKINGBLOCK);
			}

			if ((m_SelStart != -1 && m_SelEnd == -1) || m_SelEnd > m_CurPos) {
				if (CalcPosFwd() == m_SelEnd)
					Select(-1, 0);
				else
					Select(CalcPosFwd(), m_SelEnd);
			} else
				AddSelect(m_CurPos, CalcPosFwd());

			RecurseProcessKey(KEY_RIGHT);
			return TRUE;
		}

		case KEY_CTRLSHIFTLEFT:
		case KEY_CTRLSHIFTNUMPAD4: {
			if (m_CurPos > StrSize()) {
				SetPrevCurPos(m_CurPos);
				m_CurPos = StrSize();
			}

			if (m_CurPos > 0)
				RecurseProcessKey(KEY_SHIFTLEFT);

			while (m_CurPos > 0 && (IsWordDivX(m_CurPos) || !IsWordDivX(m_CurPos - 1) || IsSpaceX(m_CurPos)))
			{
				if (!IsSpaceX(m_CurPos) && (IsSpaceX(m_CurPos - 1) || IsWordDivX(m_CurPos - 1)))
					break;

				RecurseProcessKey(KEY_SHIFTLEFT);
			}

			Show();
			return TRUE;
		}

		case KEY_CTRLSHIFTRIGHT:
		case KEY_CTRLSHIFTNUMPAD6: {
			if (m_CurPos >= StrSize())
				return FALSE;

			RecurseProcessKey(KEY_SHIFTRIGHT);

			const int MaxLength = GetMaxLength();
			while (m_CurPos < StrSize() && (!IsWordDivX(m_CurPos) || IsWordDivX(m_CurPos - 1))) {
				if (!IsSpaceX(m_CurPos) && (IsSpaceX(m_CurPos - 1) || IsWordDivX(m_CurPos - 1)))
					break;

				RecurseProcessKey(KEY_SHIFTRIGHT);

				if (MaxLength != -1 && m_CurPos == MaxLength - 1)
					break;
			}

			Show();
			return TRUE;
		}

		case KEY_SHIFTHOME:
		case KEY_SHIFTNUMPAD7: {
			Lock();

			while (m_CurPos > 0)
				RecurseProcessKey(KEY_SHIFTLEFT);

			Unlock();
			Show();
			return TRUE;
		}

		case KEY_SHIFTEND:
		case KEY_SHIFTNUMPAD1: {
			Lock();
			int Len = HasMask() ? CalcRTrimmedStrSize() : StrSize();

			int LastCurPos = m_CurPos;

			while (m_CurPos < Len) {
				RecurseProcessKey(KEY_SHIFTRIGHT);

				if (LastCurPos == m_CurPos)
					break;

				LastCurPos = m_CurPos;
			}

			Unlock();
			Show();
			return TRUE;
		}

		case KEY_BS: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			if (m_CurPos <= 0)
				return FALSE;

			SetPrevCurPos(m_CurPos);
			m_CurPos = CalcPosBwd();

			while (m_LeftPos > 0 && RealPosToCell(m_CurPos) <= m_LeftPos) {
				m_LeftPos-= 15;
				if (m_LeftPos > 0)
					m_LeftPos = RealPosToCell(CellPosToReal(m_LeftPos));
				else
					m_LeftPos = 0;
			}

			if (!RecurseProcessKey(KEY_DEL))
				Show();

			return TRUE;
		}

		case KEY_CTRLSHIFTBS: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			DisableCallback DC(soFlags);

			// BUGBUG
			for (int i = m_CurPos; i >= 0; i--) {
				RecurseProcessKey(KEY_BS);
			}
			DC.Restore();
			Changed(true);
			Show();
			return TRUE;
		}

		case KEY_CTRLBS: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			if (m_CurPos > StrSize()) {
				SetPrevCurPos(m_CurPos);
				m_CurPos = StrSize();
			}

			Lock();

			DisableCallback DC(soFlags);

			// BUGBUG
			for (;;) {
				bool StopDelete = false;

				if (m_CurPos > 1 && IsSpaceX(m_CurPos - 1) != IsSpaceX(m_CurPos - 2))
					StopDelete = true;

				RecurseProcessKey(KEY_BS);

				if (!m_CurPos || StopDelete)
					break;

				if (IsWordDivX(m_CurPos - 1))
					break;
			}

			Unlock();
			DC.Restore();
			Changed(true);
			Show();
			return TRUE;
		}

		case KEY_CTRLQ: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			Lock();

			if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS)
					&& (m_SelStart != -1 || soFlags.Check(FEDITLINE_CLEARFLAG)))
				RecurseProcessKey(KEY_DEL);

			ProcessCtrlQ();
			Unlock();
			Show();
			return TRUE;
		}

		case KEY_OP_SELWORD: {
			int OldCurPos = m_CurPos;
			PrevSelStart = m_SelStart;
			PrevSelEnd = m_SelEnd;
#if defined(MOUSEKEY)

			if (m_CurPos >= m_SelStart && m_CurPos <= m_SelEnd) {    // выделяем ВСЮ строку при повторном двойном клике
				Select(0, StrSize());
			} else
#endif
			{
				int SStart, SEnd;

				if (CalcWordFromString(m_Str, m_CurPos, &SStart, &SEnd, GetWordDiv()))
					Select(SStart, SEnd + (SEnd < StrSize() ? 1 : 0));
			}

			m_CurPos = OldCurPos;    // возвращаем обратно
			Show();
			return TRUE;
		}

		case KEY_OP_PLAINTEXT: {
			if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS)) {
				if (m_SelStart != -1 || soFlags.Check(FEDITLINE_CLEARFLAG))    // BugZ#1053 - Неточности в $Text
					RecurseProcessKey(KEY_DEL);
			}

			ProcessInsPlainText(CtrlObject->Macro.GetStringToPrint());
			Show();
			return TRUE;
		}

		case KEY_CTRLT:
		case KEY_CTRLDEL:
		case KEY_CTRLNUMDEL:
		case KEY_CTRLDECIMAL: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			if (m_CurPos >= StrSize())
				return FALSE;

			Lock();
			DisableCallback DC(soFlags);
			if (HasMask()) {
				const FARString &Mask = m_Extra->Mask;
				int Limit = Min(static_cast<int>(StrLength(Mask)), StrSize());
				int ptr = m_CurPos;

				while (ptr < Limit) {
					ptr++;

					if (ptr >= Limit || !CheckCharMask(Mask[ptr])
							|| (IsSpaceX(ptr) && (ptr + 1 >= Limit || !IsSpaceX(ptr + 1))) || IsWordDivX(ptr))
						break;
				}

				// BUGBUG
				for (int i = 0; i < ptr - m_CurPos; i++)
					RecurseProcessKey(KEY_DEL);
			}
			else {
				for (;;) {
					bool StopDelete = (m_CurPos < StrSize() - 1) && IsSpaceX(m_CurPos) && !IsSpaceX(m_CurPos + 1);

					RecurseProcessKey(KEY_DEL);

					if (m_CurPos >= StrSize() || StopDelete)
						break;

					if (IsWordDivX(m_CurPos))
						break;
				}
			}

			Unlock();
			DC.Restore();
			Changed(true);
			Show();
			return TRUE;
		}

		case KEY_CTRLY: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			SetPrevCurPos(m_CurPos);
			m_LeftPos = m_CurPos = 0;
			m_Str.Clear();
			Select(-1, 0);
			Changed();
			Show();
			return TRUE;
		}

		case KEY_CTRLK: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			if (m_CurPos >= StrSize())
				return FALSE;

			if (!soFlags.Check(FEDITLINE_EDITBEYONDEND)) {
				m_SelEnd = Min(m_SelEnd, m_CurPos);

				if (m_SelEnd < m_SelStart && m_SelEnd != -1) {
					m_SelEnd = 0;
					m_SelStart = -1;
				}
			}

			m_Str.Truncate(m_CurPos);
			Changed();
			Show();
			return TRUE;
		}
		case KEY_HOME:
		case KEY_NUMPAD7:
		case KEY_CTRLHOME:
		case KEY_CTRLNUMPAD7: {
			SetPrevCurPos(m_CurPos);
			m_CurPos = 0;
			Show();
			return TRUE;
		}

		case KEY_END:
		case KEY_NUMPAD1:
		case KEY_CTRLEND:
		case KEY_CTRLNUMPAD1:
		case KEY_CTRLSHIFTEND:
		case KEY_CTRLSHIFTNUMPAD1: {
			SetPrevCurPos(m_CurPos);
			m_CurPos = HasMask() ? CalcRTrimmedStrSize() : StrSize();
			Show();
			return TRUE;
		}

		case KEY_LEFT:
		case KEY_NUMPAD4:
		case KEY_MSWHEEL_LEFT:
		case KEY_CTRLS: {
			if (m_CurPos > 0) {
				SetPrevCurPos(m_CurPos);
				m_CurPos = CalcPosBwd();
				Show();
			}

			return TRUE;
		}

		case KEY_RIGHT:
		case KEY_NUMPAD6:
		case KEY_MSWHEEL_RIGHT:
		case KEY_CTRLD: {
			SetPrevCurPos(m_CurPos);
			m_CurPos = CalcPosFwd(HasMask() ? CalcRTrimmedStrSize() : -1);
			Show();
			return TRUE;
		}

		case KEY_INS:
		case KEY_NUMPAD0: {
			soFlags.Swap(FEDITLINE_OVERTYPE);
			Show();
			return TRUE;
		}

		case KEY_NUMDEL:
		case KEY_DEL: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			if (m_CurPos >= StrSize())
				return FALSE;

			const int DelCount = HasMask() ? 1 : Max(0, CalcPosFwd() - m_CurPos);

			if (m_SelStart != -1 && DelCount > 0) {
				if (m_SelEnd != -1 && m_CurPos < m_SelEnd)
					m_SelEnd -= Min(DelCount, m_SelEnd - m_CurPos);

				if (m_CurPos < m_SelStart)
					m_SelStart -= Min(DelCount, m_SelStart - m_CurPos);

				if (m_SelEnd != -1 && m_SelEnd <= m_SelStart) {
					m_SelStart = -1;
					m_SelEnd = 0;
				}
			}

			if (HasMask()) {
				const FARString &Mask = m_Extra->Mask;
				const size_t Limit = Min(wcslen(Mask), static_cast<size_t>(StrSize()));
				size_t j = m_CurPos;
				for (size_t i = m_CurPos; i + 1 < Limit; ++i) {
					if (CheckCharMask(Mask[i + 1])) {
						while (j < Limit && !CheckCharMask(Mask[j]))
							j++;

						if (j >= Limit || !CharInMask(m_Str[i + 1], Mask[j]))
							break;

						m_Str.ReplaceChar(j, m_Str[i + 1]);
						j++;
					}
				}

				if (j < Limit && CheckCharMask(Mask[j]))
					m_Str.ReplaceChar(j, L' ');
			} else if (DelCount > 0) {
				m_Str.Replace(m_CurPos, DelCount, L"", 0);
			}

			Changed(true);
			Show();
			return TRUE;
		}

		case KEY_CTRLLEFT:
		case KEY_CTRLNUMPAD4: {
			SetPrevCurPos(m_CurPos);

			const auto pos = Min(m_CurPos, StrSize());
			m_CurPos = CalcPosBwdTo(pos);

			while (m_CurPos > 0 && (IsWordDivX(m_CurPos) || !IsWordDivX(m_CurPos - 1) || IsSpaceX(m_CurPos)))
			{
				if (!IsSpaceX(m_CurPos) && IsSpaceX(m_CurPos - 1))
					break;

				m_CurPos--;
			}

			Show();
			return TRUE;
		}

		case KEY_CTRLRIGHT:
		case KEY_CTRLNUMPAD6: {
			if (m_CurPos >= StrSize())
				return FALSE;

			SetPrevCurPos(m_CurPos);
			int Len;

			if (HasMask()) {
				Len = CalcRTrimmedStrSize();
				m_CurPos = CalcPosFwd(Len);
			}
			else {
				Len = StrSize();
				m_CurPos = CalcPosFwd();
			}

			while (m_CurPos < Len /*StrSize()*/ && (!IsWordDivX(m_CurPos) || IsWordDivX(m_CurPos - 1))) {
				if (!IsSpaceX(m_CurPos) && IsSpaceX(m_CurPos - 1))
					break;

				m_CurPos++;
			}

			Show();
			return TRUE;
		}

		case KEY_SHIFTNUMDEL:
		case KEY_SHIFTDECIMAL:
		case KEY_SHIFTDEL: {
			if (m_SelStart == -1 || m_SelStart >= m_SelEnd)
				return FALSE;

			RecurseProcessKey(KEY_CTRLINS);
			DeleteBlock();
			Show();
			return TRUE;
		}

		case KEY_CTRLINS:
		case KEY_CTRLNUMPAD0: {
			if (!soFlags.Check(FEDITLINE_PASSWORDMODE)) {
				if (m_SelStart == -1 || m_SelStart >= m_SelEnd) {
					if (HasMask()) {
						CopyToClipboard(m_Str.CPtr(), CalcRTrimmedStrSize());
					}
					else {
						CopyToClipboard(m_Str.CPtr(), m_Str.GetLength());
					}
				} else if (m_SelEnd <= StrSize()) // TODO: если в начало условия добавить "StrSize() &&", то пропадет баг "Ctrl-Ins в пустой строке очищает клипборд"
				{
					CopyToClipboard(m_Str.CPtr() + m_SelStart, m_SelEnd - m_SelStart);
				}
			}

			return TRUE;
		}

		case KEY_SHIFTINS:
		case KEY_SHIFTNUMPAD0: {
			if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
				return TRUE;

			size_t ClipLen = 0;
			wchar_t *ClipText = PasteFromClipboardEx(ClipLen, GetMaxLength());

			if (!ClipText)
				return TRUE;

			if (!soFlags.Check(FEDITLINE_EDITORMODE)) {
				ClipLen = wcsnlen(ClipText, ClipLen);
				ClipText[ClipLen] = L'\0';
			}

			if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS)) {
				DisableCallback DC(soFlags);
				DeleteBlock();
			}

			for (int i = StrSize() - 1; i >= 0 && IsEolX(i); i--)
				m_Str.Truncate(i);

			for (size_t i = 0; i < ClipLen; i++) {
				if (IsEol(ClipText[i])) {
					if (i + 1 < ClipLen && IsEol(ClipText[i + 1])) {
						wmemmove(&ClipText[i], &ClipText[i + 1], ClipLen - i);
						--ClipLen;
					}

					if (i + 1 == ClipLen) {
						--ClipLen;
						ClipText[ClipLen] = L'\0';
					}
					else {
						ClipText[i] = L' ';
					}
				}
			}

			if (soFlags.Check(FEDITLINE_CLEARFLAG)) {
				m_LeftPos = 0;
				soFlags.Clear(FEDITLINE_CLEARFLAG);
				SetBinaryString(ClipText, static_cast<int>(ClipLen));
			}
			else {
				InsertBinaryString(ClipText, static_cast<int>(ClipLen));
			}

			free(ClipText);
			Show();
			return TRUE;
		}

		case KEY_SHIFTTAB: {
			SetPrevCurPos(m_CurPos);
			int CursorPos = GetCellCurPos();
			if (CursorPos > 0)
				CursorPos-= (CursorPos - 1) % m_TabSize + 1;

			SetCellCurPos(CursorPos);
			Show();
			return TRUE;
		}

		case KEY_SHIFTSPACE:
			Key = KEY_SPACE;
			[[fallthrough]];

		default: {
			// D(SysLog(L"Key=0x%08X",Key));
			if (Key == KEY_ENTER || !IS_KEY_NORMAL(Key))    // KEY_NUMENTER,KEY_IDLE,KEY_NONE covered by !IS_KEY_NORMAL
				break;

			if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS)) {
				if (PrevSelStart != -1) {
					m_SelStart = PrevSelStart;
					m_SelEnd = PrevSelEnd;
				}
				DisableCallback DC(soFlags);
				DeleteBlock();
			}

			if (InsertKey(Key))
				Show();

			return TRUE;
		}
	}

	return FALSE;
}

// обработка Ctrl-Q
int Edit::ProcessCtrlQ()
{
	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return TRUE;

	INPUT_RECORD rec{};
	FarKey Key;

	for (;;) {
		Key = GetInputRecord(&rec);

		if (Key != KEY_NONE && Key != KEY_IDLE
				&& rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown
				&& rec.Event.KeyEvent.uChar.UnicodeChar)
			break;

		if (Key == KEY_CONSOLE_BUFFER_RESIZE) {
			//      int Dis=EditOutDisabled;
			//      EditOutDisabled=0;
			Show();
			//      EditOutDisabled=Dis;
		}
	}

	/*
	  EditOutDisabled++;
	  if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS))
	  {
		DeleteBlock();
	  }
	  else
		soFlags.Clear(FEDITLINE_CLEARFLAG);
	  EditOutDisabled--;
	*/
	WCHAR ch = rec.Event.KeyEvent.uChar.UnicodeChar;
	if (rec.Event.KeyEvent.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) {
		if (ch >= L'A' && ch <= L'Z')
			ch -= (L'A' - 1); // convert to binary
		else if (ch >= L'a' && ch <= L'z')
			ch -= (L'a' - 1); // convert to binary
	}
	return InsertKey(static_cast<FarKey>(ch));
}

bool Edit::ProcessInsPlainText(const wchar_t *str)
{
	if (*str) {
		InsertString(str);
		return true;
	}

	return false;
}

bool Edit::InsertKey(FarKey Key)
{
	bool changed = false;

	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return true;

	if (Key == KEY_TAB && soFlags.Check(FEDITLINE_OVERTYPE)) {
		SetPrevCurPos(m_CurPos);
		int CursorPos = GetCellCurPos();
		CursorPos+= m_TabSize - (CursorPos % m_TabSize);
		SetCellCurPos(CursorPos);
		return true;
	}

	if (HasMask()) {
		const FARString &Mask = m_Extra->Mask;
		int MaskLen = Min(static_cast<int>(StrLength(Mask)), StrSize());

		if (m_CurPos >= 0 && m_CurPos < MaskLen) {
			if (KeyMatchedMask(Key)) {
				if (!soFlags.Check(FEDITLINE_OVERTYPE)) {
					int i = MaskLen - 1;

					while (i > m_CurPos && !CheckCharMask(Mask[i]))
						i--;

					for (int j = i; i > m_CurPos; i--) {
						if (CheckCharMask(Mask[i])) {
							while (j > m_CurPos && !CheckCharMask(Mask[j - 1]))
								j--;

							if (j <= m_CurPos)
								break;

							m_Str.ReplaceChar(i, m_Str[j - 1]);
							j--;
						}
					}
				}

				SetPrevCurPos(m_CurPos);
				m_Str.ReplaceChar(m_CurPos++, Key);
				changed = true;
			}
			else {
				// Здесь вариант для "ввели символ из маски", например для SetAttr - ввесли '.'
				;    // char *Ptr=strchr(m_Mask+m_CurPos,Key);
			}
		} else if (m_CurPos < StrSize()) {
			SetPrevCurPos(m_CurPos);
			m_Str.ReplaceChar(m_CurPos++, Key);
			changed = true;
		}
	}
	else {
		const int MaxLength = GetMaxLength();
		if (MaxLength == -1 || StrSize() < MaxLength) {
			if (m_CurPos > StrSize()) {
				m_Str.Replace(StrSize(), 0, L' ', m_CurPos - StrSize());
			}

			if (Key == KEY_TAB && (m_TabExpandMode == EXPAND_NEWTABS || m_TabExpandMode == EXPAND_ALLTABS)) {
				InsertTab();
				return true;
			}

			if (!soFlags.Check(FEDITLINE_OVERTYPE)) {
				if (m_SelStart != -1) {
					if (m_SelEnd != -1 && m_CurPos < m_SelEnd)
						m_SelEnd++;

					if (m_CurPos < m_SelStart)
						m_SelStart++;
				}
				m_Str.Replace(m_CurPos, 0, Key, 1);
			}
			else {
				if (m_CurPos < StrSize())
					m_Str.ReplaceChar(m_CurPos, Key);
				else
					m_Str.Replace(m_CurPos, 0, Key, 1);
			}

			SetPrevCurPos(m_CurPos++);

			wchar_t ch = static_cast<wchar_t>(Key);
			CheckForSpecialWidthChars(&ch, 1);

			changed = true;
		}
		else if (soFlags.Check(FEDITLINE_OVERTYPE)) {
			if (m_CurPos < StrSize()) {
				SetPrevCurPos(m_CurPos);
				m_Str.ReplaceChar(m_CurPos++, Key);
				changed = true;
			}
		}
		/*else
			MessageBeep(MB_ICONHAND);*/
	}

	if (changed)
		Changed();

	return true;
}

uint64_t Edit::GetTextColor() const
{
	if (m_Extra && m_Extra->HasCustomColor)
		return m_Extra->Color;
	return soFlags.Check(FEDITLINE_DEFAULT_ED_COLOR)
			? FarColorToReal(COL_EDITORTEXT)
			: (F_LIGHTGRAY | B_BLACK);
}

uint64_t Edit::GetSelColor() const
{
	if (m_Extra && m_Extra->HasCustomColor)
		return m_Extra->SelColor;
	return soFlags.Check(FEDITLINE_DEFAULT_ED_COLOR)
			? FarColorToReal(COL_EDITORSELECTEDTEXT)
			: (F_WHITE | B_BLACK);
}

uint64_t Edit::GetObjectColorUnChanged() const
{
	if (m_Extra && m_Extra->HasCustomColor)
		return m_Extra->ColorUnChanged;
	return FarColorToReal(COL_DIALOGEDITUNCHANGED);
}

void Edit::SetObjectColor(uint64_t Color, uint64_t SelColor, uint64_t ColorUnChanged)
{
	if (!m_Extra && Color == FarColorToReal(COL_EDITORTEXT)
			&& SelColor == FarColorToReal(COL_EDITORSELECTEDTEXT)
			&& ColorUnChanged == FarColorToReal(COL_DIALOGEDITUNCHANGED)) {
		soFlags.Set(FEDITLINE_DEFAULT_ED_COLOR);
		return;
	}
	auto &ex = EnsureExtra();
	ex.Color = Color;
	ex.SelColor = SelColor;
	ex.ColorUnChanged = ColorUnChanged;
	ex.HasCustomColor = true;
	soFlags.Clear(FEDITLINE_DEFAULT_ED_COLOR);
}

void Edit::GetString(wchar_t *Str, int MaxSize) const
{
	if (!Str || MaxSize <= 0)
		return;

	const auto Len = Min(StrSize(), MaxSize - 1);
	wmemmove(Str, m_Str, Len);
	Str[Len] = 0;
	Str[MaxSize - 1] = 0;
}

void Edit::SetHiString(const wchar_t *Str)
{
	if (soFlags.Check(FEDITLINE_READONLY))
		return;

	FARString NewStr;
	HiText2Str(NewStr, Str);
	Select(-1, 0);
	SetBinaryString(NewStr, NewStr.GetLength());
}

void Edit::SetString(const wchar_t *Str, int Length)
{
	if (soFlags.Check(FEDITLINE_READONLY))
		return;

	Select(-1, 0);
	SetBinaryString(Str, Length == -1 ? (int)StrLength(Str) : Length);
}

void Edit::SetEOL(const wchar_t *EOL)
{
	m_EndType = EOL_NONE;

	if (EOL && *EOL) {
		if (EOL[0] == L'\r')
			if (EOL[1] == L'\n')
				m_EndType = EOL_CRLF;
			else if (EOL[1] == L'\r' && EOL[2] == L'\n')
				m_EndType = EOL_CRCRLF;
			else
				m_EndType = EOL_CR;
		else if (EOL[0] == L'\n')
			m_EndType = EOL_LF;
	}
}

const wchar_t *Edit::GetEOL() const
{
	return EOL_TYPE_CHARS[m_EndType];
}

void Edit::CheckForSpecialWidthChars(const wchar_t *CheckStr, int Length)
{
	if (soFlags.Check(FEDITLINE_HASSPECIALWIDTH)) return;

	if (!CheckStr) {
		CheckStr = m_Str;
		Length = StrSize();
	}

	for (int i = 0; i < Length; ++i) {
		const auto wc = CheckStr[i];
		if (wc == L'\t' || CharClasses::IsFullWidth(wc) || CharClasses::IsXxxfix(wc) ) {
			soFlags.Set(FEDITLINE_HASSPECIALWIDTH);
			return;
		}
	}
}

/* $ 25.07.2000 tran
   примечание:
   в этом методе DropDownBox не обрабатывается
   ибо он вызывается только из SetString и из класса Editor
   в Dialog он нигде не вызывается */
void Edit::SetBinaryString(const wchar_t *Str, int Length)
{
	if (soFlags.Check(FEDITLINE_READONLY))
		return;

	if (!Str || Length < 0) {
		Str = L"";
		Length = 0;
	}

	// коррекция вставляемого размера, если определен m_MaxLength
	const int MaxLength = GetMaxLength();
	if (MaxLength != -1)
		Length = Min(Length, MaxLength);    // ??

	if (Length >= 0 && !soFlags.Check(FEDITLINE_PARENT_SINGLELINE)) {
		if (Length == 0) {
			m_EndType = EOL_NONE;
		}
		else if (Str[Length - 1] == L'\r') {
			m_EndType = EOL_CR;
			Length--;
		}
		else {
			if (Str[Length - 1] == L'\n') {
				Length--;

				if (Length > 0 && Str[Length - 1] == L'\r') {
					Length--;

					if (Length > 0 && Str[Length - 1] == L'\r') {
						Length--;
						m_EndType = EOL_CRCRLF;
					} else
						m_EndType = EOL_CRLF;
				} else
					m_EndType = EOL_LF;
			} else
				m_EndType = EOL_NONE;
		}
	}

	m_CurPos = 0;

	if (HasMask()) {
		const FARString &Mask = m_Extra->Mask;
		RefreshStrByMask(true);
		int maskLen = StrLength(Mask);

		if (Str && Length > 0) {
			for (int i = 0, j = 0; i < maskLen && j < Length;) {
				if (CheckCharMask(Mask[i])) {
					bool goLoop = false;

					if (KeyMatchedMask(Str[j]))
						InsertKey(Str[j]);
					else
						goLoop = true;

					j++;

					if (goLoop)
						continue;
				}
				else {
					SetPrevCurPos(m_CurPos);
					m_CurPos++;
				}

				i++;
			}
		}

		/* Здесь необходимо условие (!Str || !Length), т.к. для очистки строки
		   обычно вводится нечто вроде SetBinaryString("",0)
		   Т.е. таким образом мы добиваемся "инициализации" строки с маской
		*/
		RefreshStrByMask(!Str || !Length);
	}
	else {
		m_Str.Copy(Str, Length);

		if (m_TabExpandMode == EXPAND_ALLTABS)
			ExpandTabs();

		SetPrevCurPos(m_CurPos);
		m_CurPos = StrSize();

		soFlags.Clear(FEDITLINE_HASSPECIALWIDTH);
		CheckForSpecialWidthChars();
	}

	Changed();
}

void Edit::GetBinaryString(const wchar_t **Str, const wchar_t **EOL, int &Length) const
{
	*Str = m_Str;

	if (EOL)
		*EOL = EOL_TYPE_CHARS[m_EndType];

	Length = StrSize();    //???
}

bool Edit::GetSelString(wchar_t *Str, int MaxSize) const
{
	if (!Str || MaxSize <= 0)
		return false;

	if (m_SelStart < 0 || (m_SelEnd != -1 && m_SelEnd <= m_SelStart) || m_SelStart >= StrSize()) {
		*Str = 0;
		return false;
	}

	int CopyLength;

	if (m_SelEnd == -1)
		CopyLength = Min(MaxSize - 1, StrSize() - m_SelStart);
	else
		CopyLength = Min(MaxSize - 1, Min(m_SelEnd, StrSize()) - m_SelStart);

	if (CopyLength > 0) {
		wmemmove(Str, m_Str.CPtr() + m_SelStart, CopyLength);
	}
	Str[Max(CopyLength, 0)] = 0;
	return true;
}

bool Edit::GetSelString(FARString &Str) const
{
	if (m_SelStart == -1 || (m_SelEnd != -1 && m_SelEnd <= m_SelStart) || m_SelStart >= StrSize()) {
		Str.Clear();
		return false;
	}

	int CopyLength = (m_SelEnd == -1) ? (StrSize() - m_SelStart) : (Min(m_SelEnd, StrSize()) - m_SelStart);
	Str.Copy(m_Str.CPtr() + m_SelStart, CopyLength);
	return true;
}

void Edit::InsertString(const wchar_t *Str)
{
	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return;

	if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS))
		DeleteBlock();

	InsertBinaryString(Str, StrLength(Str));
}

void Edit::InsertBinaryString(const wchar_t *Str, int Length)
{
	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return;

	if (Length < 0)
		return;

	if (!Str) {
		Str = L"";
		Length = 0;
	}

	soFlags.Clear(FEDITLINE_CLEARFLAG);

	if (HasMask()) {
		const FARString &Mask = m_Extra->Mask;
		int Pos = m_CurPos;
		int MaskLen = StrLength(Mask);

		if (Str && Length > 0 && Pos >= 0 && Pos < MaskLen) {
			//_SVS(SysLog(L"InsertBinaryString ==> m_Str='%ls' (Length=%d) m_Mask='%ls'",m_Str,Length,m_Mask+Pos));

			/* $ 15.11.2000 KM
			   Внесены исправления для правильной работы PasteFromClipboard
			   в строке с маской
			*/
			for (int i = Pos, j = 0; i < MaskLen && j < Length;) {
				if (CheckCharMask(Mask[i])) {
					bool goLoop = false;

					if (KeyMatchedMask(Str[j])) {
						InsertKey(Str[j]);
						//_SVS(SysLog(L"InsertBinaryString ==> InsertKey(m_Str[%d]='%c');",j,m_Str[j]));
					} else
						goLoop = true;

					j++;

					if (goLoop)
						continue;
				}
				else {
					if (Mask[i] == Str[j]) {
						j++;
					}
					SetPrevCurPos(m_CurPos);
					m_CurPos++;
				}

				i++;
			}
		}

		RefreshStrByMask();
		//_SVS(SysLog(L"InsertBinaryString ==> this->m_Str='%ls'",this->m_Str));
	}
	else {
		const int MaxLength = GetMaxLength();
		if (MaxLength != -1 && StrSize() + Length > MaxLength) {
			// коррекция вставляемого размера, если определен m_MaxLength
			if (StrSize() < MaxLength) {
				Length = MaxLength - StrSize();
			}
		}

		if (MaxLength == -1 || StrSize() + Length <= MaxLength) {
			if (m_CurPos > StrSize()) {
				m_Str.Replace(StrSize(), 0, L' ', m_CurPos - StrSize());
			}

			m_Str.Replace(m_CurPos, 0, Str, Length);
			SetPrevCurPos(m_CurPos);
			m_CurPos+= Length;

			if (m_TabExpandMode == EXPAND_ALLTABS)
				ExpandTabs();

			CheckForSpecialWidthChars(Str, Length);
			Changed();
		}
		/*else
			MessageBeep(MB_ICONHAND);*/
	}
}

int Edit::GetLength() const
{
	return StrSize();
}

// Функция установки маски ввода в объект Edit
void Edit::SetInputMask(const wchar_t *InputMask)
{
	if (InputMask && *InputMask) {
		EnsureExtra().Mask = InputMask;
		RefreshStrByMask(true);
	} else if (m_Extra)
		m_Extra->Mask.Clear();
}

// Функция обновления состояния строки ввода по содержимому m_Mask
void Edit::RefreshStrByMask(bool InitMode)
{
	if (HasMask()) {
		const FARString &Mask = m_Extra->Mask;
		int MaskLen = StrLength(Mask);

		if (StrSize() > MaskLen)
			m_Str.Truncate(MaskLen);
		else
			m_Str.Replace(StrSize(), 0, L' ', MaskLen - StrSize());

		for (int i = 0; i < MaskLen; i++) {
			if (!CheckCharMask(Mask[i]))
				m_Str.ReplaceChar(i, Mask[i]);
			else if (InitMode)
				m_Str.ReplaceChar(i, L' ');
		}
	}
}

int Edit::ProcessMouse(MOUSE_EVENT_RECORD *MouseEvent)
{
	if (!(MouseEvent->dwButtonState & 3))
		return FALSE;

	if (MouseEvent->dwMousePosition.X < X1 || MouseEvent->dwMousePosition.X > X2
			|| MouseEvent->dwMousePosition.Y != Y1)
		return FALSE;

	// SetClearFlag(false); // пусть едитор сам заботится о снятии клеар-текста?
	SetCellCurPos(MouseEvent->dwMousePosition.X - X1 + m_LeftPos);

	if (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS))
		Select(-1, 0);

	if (MouseEvent->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) {
		static DWORD PrevDoubleClick = 0;
		static COORD PrevPosition = {0, 0};

		if (WINPORT(GetTickCount)() - PrevDoubleClick <= WINPORT(GetDoubleClickTime)()
				&& MouseEvent->dwEventFlags != MOUSE_MOVED && PrevPosition.X == MouseEvent->dwMousePosition.X
				&& PrevPosition.Y == MouseEvent->dwMousePosition.Y) {
			Select(0, StrSize());
			PrevDoubleClick = 0;
			PrevPosition.X = 0;
			PrevPosition.Y = 0;
		}

		if (MouseEvent->dwEventFlags == DOUBLE_CLICK) {
			ProcessKey(KEY_OP_SELWORD);
			PrevDoubleClick = WINPORT(GetTickCount)();
			PrevPosition = MouseEvent->dwMousePosition;
		}
		else {
			PrevDoubleClick = 0;
			PrevPosition.X = 0;
			PrevPosition.Y = 0;
		}
	}

	Show();
	return TRUE;
}

/* $ 03.08.2000 KM
   Немного изменён алгоритм из-за необходимости
   добавления поиска целых слов.
*/
bool Edit::Search(const FARString &Str, FARString &ReplaceStr, int Position, int Case,
		int WholeWords, int Reverse, RegExp *Re, int& SearchLength)
{
	return SearchString(m_Str, StrSize(), Str, ReplaceStr, m_CurPos, Position, Case, WholeWords,
			Reverse, Re, SearchLength, GetWordDiv());
}

void Edit::InsertTab()
{
	if (soFlags.Check(FEDITLINE_READONLY))
		return;

	const int Pos = m_CurPos;
	int S = m_TabSize - (Pos % m_TabSize);
	const int MaxLength = GetMaxLength();
	if (MaxLength != -1) {
		S = Min(S, MaxLength - StrSize());
		if (S <= 0)
			return;
	}

	if (m_SelStart != -1) {
		if (Pos < m_SelStart) {
			m_SelStart+= S;
		}

		if (m_SelEnd != -1 && Pos < m_SelEnd) {
			m_SelEnd+= S;
		}
	}

	SetPrevCurPos(m_CurPos);
	m_CurPos+= S;
	m_Str.Replace(Pos, 0, L' ', S);
	Changed();
}

void Edit::ExpandTabs()
{
	if (soFlags.Check(FEDITLINE_READONLY))
		return;

	wchar_t *TabPtr;
	int Pos = 0;
	bool changed = false;

	const int MaxLength = GetMaxLength();
	while ((TabPtr = (wchar_t *)wmemchr(m_Str + Pos, L'\t', StrSize() - Pos))) {
		changed = true;
		Pos = (int)(TabPtr - m_Str);
		int S = m_TabSize - (Pos % m_TabSize);
		if (MaxLength != -1)
			S = Min(S, Max(1, MaxLength - StrSize() + 1));

		if (m_SelStart != -1) {
			if (Pos < m_SelStart) {
				m_SelStart+= S - 1;
			}

			if (m_SelEnd != -1 && Pos < m_SelEnd) {
				m_SelEnd+= S - 1;
			}
		}

		if (m_CurPos > Pos)
			m_CurPos+= S - 1;

		m_Str.Replace(Pos, 1, L' ', S);
		Pos+= S;
	}

	if (changed)
		Changed();
}

int Edit::GetCellCurPos() const
{
	return RealPosToCell(m_CurPos);
}

void Edit::SetCellCurPos(int NewPos)
{
	if (HasMask()) {
		int NewPosLimit = CalcRTrimmedStrSize();
		NewPos = Min(NewPos, NewPosLimit);
	}

	m_CurPos = CellPosToReal(NewPos);
}

int Edit::RealPosToCell(int Pos) const
{
	return RealPosToCell(0, 0, Pos, nullptr);
}

int Edit::RealPosToCell(int PrevLength, int PrevPos, int Pos, int *CorrectPos) const
{
	// Корректировка табов
	if (CorrectPos)
		*CorrectPos = 0;

	// Инциализируем результирующую длину предыдущим значением
	int TabPos = PrevLength;

	// Если предыдущая позиция за концом строки, то табов там точно нет и
	// вычислять особо ничего не надо, иначе производим вычисление
	if (PrevPos >= StrSize() || !soFlags.Check(FEDITLINE_HASSPECIALWIDTH))
		TabPos+= Pos - PrevPos;
	else {
		// Начинаем вычисление с предыдущей позиции
		int Index = PrevPos;
		bool joining = false;
		// Проходим по всем символам до позиции поиска, если она ещё в пределах строки,
		// либо до конца строки, если позиция поиска за пределами строки
		for (; Index < Min(Pos, StrSize()); Index++)

			// Обрабатываем табы
			if (m_Str[Index] == L'\t' && m_TabExpandMode != EXPAND_ALLTABS) {
				// Если есть необходимость делать корректировку табов и эта корректировка
				// ещё не проводилась, то увеличиваем длину обрабатываемой строки на единицу
				if (CorrectPos) {
					++Pos;
					*CorrectPos = 1;
					CorrectPos = nullptr;
				}

				// Расчитываем длину таба с учётом настроек и текущей позиции в строке
				TabPos+= m_TabSize - (TabPos % m_TabSize);
				joining = false;
			}
			// Обрабатываем все остальные символы
			else {
				if (m_Str[Index] == CharClasses::ZERO_WIDTH_JOINER)
				{
					joining = true;
					continue;
				}
				if (CharClasses::IsXxxfix(m_Str[Index]))
					continue;
				if (joining)
				{
					joining = false;
					continue;
				}

				TabPos += CharClasses::IsFullWidth(&m_Str[Index]) ? 2 : 1;
			}

		// Если позиция находится за пределами строки, то там точно нет табов и всё просто
		if (Pos >= StrSize())
			TabPos+= Pos - Index;
	}
	return TabPos;
}

int Edit::CellPosToReal(int Pos) const
{
	if (Pos < 0)
		return 0;

	if (!soFlags.Check(FEDITLINE_HASSPECIALWIDTH))
		return Pos;

	int Index = 0;
	bool joining = false;
	for (int CellPos = 0; CellPos < Pos || joining; Index++) {
		if (Index >= StrSize()) {
			Index+= Pos - CellPos;
			break;
		}

		if (m_Str[Index] == L'\t' && m_TabExpandMode != EXPAND_ALLTABS) {
			int NewCellPos = CellPos + m_TabSize - (CellPos % m_TabSize);

			if (NewCellPos > Pos)
				break;

			CellPos = NewCellPos;
			joining = false;
		}
		else {
			if (m_Str[Index] == CharClasses::ZERO_WIDTH_JOINER)
			{
				joining = true;
				continue;
			}

			if (CharClasses::IsXxxfix(m_Str[Index]))
				continue;

			if (!joining)
				CellPos += CharClasses::IsFullWidth(&m_Str[Index]) ? 2 : 1;

			joining = false;
			while (Index + 1 < StrSize() && CharClasses::IsXxxfix(m_Str[Index + 1])) {
				if (m_Str[Index + 1] == CharClasses::ZERO_WIDTH_JOINER)
					joining = true;
				Index++;
			}
		}
	}
	return Index;
}

void Edit::SanitizeSelectionRange()
{
	if (soFlags.Check(FEDITLINE_HASSPECIALWIDTH) && m_SelEnd >= m_SelStart && m_SelStart >= 0) {
		bool joining = false;
		for ( ; m_SelStart > 0 && m_SelStart < StrSize(); m_SelStart--) {
			if (m_Str[m_SelStart] == CharClasses::ZERO_WIDTH_JOINER) {
				joining = true;
			} else if (CharClasses::IsXxxfix(m_Str[m_SelStart])) {
				continue;
			} else if (joining) {
				joining = false;
			}
			else {
				break;
			}
		}

		joining = false;
		for ( ; m_SelEnd < StrSize(); m_SelEnd++) {
			if (m_Str[m_SelEnd] == CharClasses::ZERO_WIDTH_JOINER) {
				joining = true;
			} else if (CharClasses::IsXxxfix(m_Str[m_SelEnd])) {
				continue;
			} else if (joining) {
				joining = false;
			}
			else {
				break;
			}
		}
	}

	/*
		$ 24.06.2002 SKV
		Если начало выделения за концом строки, надо выделение снять.
		17.09.2002 возвращаю обратно. Глюкодром.
	*/
	if (m_SelEnd < m_SelStart && m_SelEnd != -1) {
		m_SelStart = -1;
		m_SelEnd = 0;
	}

	if (m_SelStart == -1 && m_SelEnd == -1) {
		m_SelEnd = 0;
	}
}

void Edit::Select(int Start, int End)
{
	m_SelStart = Start;
	m_SelEnd = End;

	SanitizeSelectionRange();
}

void Edit::AddSelect(int Start, int End)
{
	if (Start < m_SelStart || m_SelStart == -1)
		m_SelStart = Start;

	if (End == -1 || (End > m_SelEnd && m_SelEnd != -1))
		m_SelEnd = End;

	m_SelEnd = Min(m_SelEnd, StrSize());

	SanitizeSelectionRange();
}

void Edit::GetSelection(int &Start, int &End) const
{
	Start = m_SelStart;
	End = m_SelEnd;

	if (End > StrSize())
		End = -1;

	Start = Min(Start, StrSize());
}

void Edit::GetRealSelection(int &Start, int &End) const
{
	Start = m_SelStart;
	End = m_SelEnd;
}

void Edit::DeleteBlock()
{
	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return;

	if (m_SelStart == -1 || m_SelStart >= m_SelEnd)
		return;

	SetPrevCurPos(m_CurPos);

	if (HasMask()) {
		const FARString &Mask = m_Extra->Mask;
		const int From = Max(m_SelStart, 0);
		const int To = Min(m_SelEnd, Min(StrSize(), static_cast<int>(StrLength(Mask))));
		for (int i = From; i < To; i++) {
			if (CheckCharMask(Mask[i]))
				m_Str.ReplaceChar(i, L' ');
		}

		m_CurPos = From;
	}
	else {
		int From = Min(m_SelStart, StrSize());
		int To = Min(m_SelEnd, StrSize());

		m_Str.Replace(From, To - From, L"", 0);

		if (m_CurPos > From) {
			if (m_CurPos < To)
				m_CurPos = From;
			else
				m_CurPos-= To - From;
		}
	}

	m_SelStart = -1;
	m_SelEnd = 0;
	soFlags.Clear(FEDITLINE_MARKINGBLOCK);

	// OT: Проверка на корректность поведени строки при удалении и вставки
	if (soFlags.Check((FEDITLINE_PARENT_SINGLELINE | FEDITLINE_PARENT_MULTILINE))) {
		m_LeftPos = Min(m_LeftPos, m_CurPos);
	}

	Changed(true);
}

void Edit::AddColor(const ColorItem *col)
{
	if (!m_ColorList)
		m_ColorList.reset(new std::vector<ColorItem>);

	if (m_ColorList->empty() || m_ColorList->back().Priority <= col->Priority) {
		m_ColorList->emplace_back(*col);
		return;
	}

	auto it = std::upper_bound(m_ColorList->begin(), m_ColorList->end(), *col);
	m_ColorList->insert(it, *col);
}

size_t Edit::DeleteColor(int ColorPos, uint32_t Owner)
{
	if (!m_ColorList || m_ColorList->empty())
		return 0;

	size_t Dest = 0;
	auto &ColorList = *m_ColorList;
	for (const auto &Item : ColorList) {
		const bool match = (Item.Owner == Owner) && (ColorPos == -1 || Item.StartPos == ColorPos);
		if (!match) {
			if (&ColorList[Dest] != &Item)
				ColorList[Dest] = Item;
			++Dest;
		}
	}

	const size_t DelCount = ColorList.size() - Dest;
	if (Dest == 0)
		m_ColorList.reset();
	else
		ColorList.resize(Dest);

	return DelCount;
}

bool Edit::GetColor(ColorItem &col_item, int Index) const
{
	if (m_ColorList && Index >= 0 && Index < (int)m_ColorList->size()) {
		col_item = (*m_ColorList)[Index];
		return true;
	}
	return false;
}

void Edit::ApplyColor()
{
	if (!m_ColorList || m_ColorList->empty())
		return;

	const uint64_t SelColor = GetSelColor();
	// Для оптимизации сохраняем вычисленные позиции между итерациями цикла
	int xPos = INT_MIN, xTabPos = INT_MIN, xTabEditorPos = INT_MIN;

	// Обрабатываем элементы ракраски
	for (auto &CurItem : *m_ColorList) {
		// Пропускаем элементы у которых начало больше конца
		const int StartPos = Max(CurItem.StartPos, 0);
		if (StartPos > CurItem.EndPos)
			continue;

		// Получаем начальную позицию
		int RealStart, Start;

		/*
			Если предыдущая позиция равна текущей, то ничего не вычисляем
			и сразу берём ранее вычисленное значение
		*/
		if (xPos == StartPos) {
			RealStart = xTabPos;
			Start = xTabEditorPos;
		}
		/*
			Если вычисление идёт первый раз или предыдущая позиция больше текущей,
			то производим вычисление с начала строки
		*/
		else if (xPos == INT_MIN || StartPos < xPos) {
			RealStart = RealPosToCell(StartPos);
			Start = RealStart - m_LeftPos;
		}
		// Для оптимизации делаем вычисление относительно предыдущей позиции
		else {
			RealStart = RealPosToCell(xTabPos, xPos, StartPos, nullptr);
			Start = RealStart - m_LeftPos;
		}

		// Запоминаем вычисленные значения для их дальнейшего повторного использования
		xPos = StartPos;
		xTabPos = RealStart;
		xTabEditorPos = Start;

		// Пропускаем элементы раскраски у которых начальная позиция за экраном
		if (Start > ObjWidth - 1)
			continue;

		// Корректировка относительно табов (отключается, если присутствует флаг ECF_TAB1)
		DWORD64 Attr = CurItem.Color;
		int CorrectPos = (CurItem.Flags & ECF_TAB1) ? 0 : 1;

		// Получаем конечную позицию
		int EndPos = CurItem.EndPos;
		int RealEnd, End;

		/*
			Обрабатываем случай, когда предыдущая позиция равна текущей, то есть
			длина раскрашиваемой строки равна 1
		*/
		if (xPos == EndPos) {
			/*
				Если необходимо делать корректировку относительно табов, и единственный
				символ строки -- это таб, то делаем расчёт с учётом корректировки,
				иначе ничего не вычисляем и берём старые значения
			*/
			if (CorrectPos && EndPos < StrSize() && m_Str[EndPos] == L'\t') {
				RealEnd = RealPosToCell(xTabPos, xPos, ++EndPos, nullptr);
				End = RealEnd - m_LeftPos;
			}
			else {
				RealEnd = xTabPos;
				CorrectPos = 0;
				End = xTabEditorPos;
			}
		}
		/*
			Для оптимизации делаем вычисление относительно предыдущей позиции (с учётом
			корректировки относительно табов)
		*/
		else {
			RealEnd = RealPosToCell(xTabPos, xPos, EndPos, &CorrectPos);
			EndPos+= CorrectPos;
			End = RealEnd - m_LeftPos;
		}

		// Запоминаем вычисленные значения для их дальнейшего повторного использования
		xPos = EndPos;
		xTabPos = RealEnd;
		xTabEditorPos = End;

		Start = Max(Start, 0);
		End = Min(End - CorrectPos, ObjWidth - 1);

		// Устанавливаем длину раскрашиваемого элемента
		int Length = End - Start + 1;

		if (Length > 0) {
			ScrBuf.ApplyColor(X1 + Start, Y1, X1 + Start + Length - 1, Y1, Attr, SelColor);
			// Не раскрашиваем выделение
			// m_SelColor >= COL_FIRSTPALETTECOLOR ? Palette[m_SelColor - COL_FIRSTPALETTECOLOR] : m_SelColor);
		}
	}
}

/* $ 24.09.2000 SVS $
  Функция Xlat - перекодировка по принципу QWERTY <-> ЙЦУКЕН
*/
void Edit::Xlat(bool All)
{
	if (soFlags.Check(FEDITLINE_READONLY | FEDITLINE_DROPDOWNBOX))
		return;

	const int Len = StrSize();
	if (Len <= 0)
		return;

	//   Для CmdLine - если нет выделения, преобразуем всю строку
	if (All && m_SelStart == -1 && !m_SelEnd) {
		auto Buf = m_Str.GetBuffer();
		::Xlat(Buf, 0, Len, Opt.XLat.Flags);
		m_Str.ReleaseBuffer(Len);
		Changed();
		Show();
		return;
	}

	if (m_SelStart != -1 && m_SelStart != m_SelEnd) {
		const int StartPos = Max(m_SelStart, 0);
		const int EndPos = (m_SelEnd == -1 || m_SelEnd > Len) ? Len : m_SelEnd;

		if (StartPos < EndPos) {
			auto Buf = m_Str.GetBuffer();
			::Xlat(Buf, StartPos, EndPos, Opt.XLat.Flags);
			m_Str.ReleaseBuffer(Len);
			Changed();
			Show();
		}
	}
	/* $ 25.11.2000 IS
	 Если нет выделения, то обработаем текущее слово. Слово определяется на
	 основе специальной группы разделителей.
	*/
	else {
		/* $ 10.12.2000 IS
		   Обрабатываем только то слово, на котором стоит курсор, или то слово, что
		   находится левее позиции курсора на 1 символ
		*/
		int start = m_CurPos, end;
		if (start < 0 || start > Len)
			return;

		bool DoXlat = false;

		if (start == Len || IsWordDiv(Opt.XLat.strWordDivForXlat, m_Str[start])) {
			if (start > 0) {
				start--;
				DoXlat = !IsWordDiv(Opt.XLat.strWordDivForXlat, m_Str[start]);
			}
		}
		else {
			DoXlat = true;
		}

		if (DoXlat) {
			while (start >= 0 && !IsWordDiv(Opt.XLat.strWordDivForXlat, m_Str[start]))
				start--;

			start++;
			end = start + 1;

			while (end < Len && !IsWordDiv(Opt.XLat.strWordDivForXlat, m_Str[end]))
				end++;

			auto Buf = m_Str.GetBuffer();
			::Xlat(Buf, start, end, Opt.XLat.Flags);
			m_Str.ReleaseBuffer(Len);
			Changed();
			Show();
		}
	}
}

/* $ 15.11.2000 KM
   Проверяет: попадает ли символ в разрешённый
   диапазон символов, пропускаемых маской
*/
bool Edit::KeyMatchedMask(int Key) const
{
	if (!HasMask() || m_CurPos < 0 || m_CurPos >= static_cast<int>(m_Extra->Mask.GetLength()))
		return false;

	return CharInMask(Key, m_Extra->Mask[m_CurPos]);
}

bool Edit::CharInMask(wchar_t Char, wchar_t Mask)
{
	switch (Mask) {
		case EDMASK_ANY:     return true;
		case EDMASK_ALPHA:   return IsAlpha(Char);
		case EDMASK_DSS:     return std::iswdigit(Char) || Char == L' ' || Char == L'-';
		case EDMASK_DIGITS:  return std::iswdigit(Char) || Char == L' ';
		case EDMASK_DIGIT:   return std::iswdigit(Char);
		case EDMASK_HEX:     return std::iswxdigit(Char);
		default:             return false;
	}
}

bool Edit::CheckCharMask(wchar_t Chr)
{
	return (Chr == EDMASK_ANY || Chr == EDMASK_DIGIT || Chr == EDMASK_DIGITS || Chr == EDMASK_DSS
				   || Chr == EDMASK_ALPHA || Chr == EDMASK_HEX);
}

void Edit::SetDialogParent(DWORD Sets)
{
	if ((Sets & (FEDITLINE_PARENT_SINGLELINE | FEDITLINE_PARENT_MULTILINE))
					== (FEDITLINE_PARENT_SINGLELINE | FEDITLINE_PARENT_MULTILINE)
			|| !(Sets & (FEDITLINE_PARENT_SINGLELINE | FEDITLINE_PARENT_MULTILINE)))
		soFlags.Clear(FEDITLINE_PARENT_SINGLELINE | FEDITLINE_PARENT_MULTILINE);
	else if (Sets & FEDITLINE_PARENT_SINGLELINE) {
		soFlags.Clear(FEDITLINE_PARENT_MULTILINE);
		soFlags.Set(FEDITLINE_PARENT_SINGLELINE);
	} else if (Sets & FEDITLINE_PARENT_MULTILINE) {
		soFlags.Clear(FEDITLINE_PARENT_SINGLELINE);
		soFlags.Set(FEDITLINE_PARENT_MULTILINE);
	}
}

void Edit::Changed(bool DelBlock)
{
	if (IsCallbackActive() && m_Extra && m_Extra->Cb.m_Callback) {
		m_Extra->Cb.m_Callback(m_Extra->Cb.m_Param);
	}
}

void Edit::AutoDeleteColors()
{
	if (!m_ColorList)
		return;

	auto &ColorList = *m_ColorList;
	size_t Dest = 0;
	for (size_t Src = 0; Src < ColorList.size(); Src++) {
		if (!(ColorList[Src].Flags & ECF_AUTODELETE)) {
			if (Dest != Src)
				ColorList[Dest] = ColorList[Src];

			Dest++;
		}
	}
	if (Dest == 0)
		m_ColorList.reset();
	else
		ColorList.resize(Dest);
}

EditControl::EditControl(ScreenObject *pOwner, Callback *aCallback, History *iHistory,
		FarList *iList, DWORD iFlags)
	:
	Edit(pOwner, aCallback),
	pCustomCompletionList(nullptr),
	pHistory(iHistory),
	pList(iList),
	Selection(false),
	SelectionStart(-1),
	ECFlags(iFlags)

{
	ACState = ECFlags.Check(EC_ENABLEAUTOCOMPLETE);
}

void EditControl::Show()
{
	if (X2 - X1 + 1 > StrSize()) {
		SetLeftPos(0);
	}
	Edit::Show();
}

void EditControl::Changed(bool DelBlock)
{
	if (IsCallbackActive()) {
		Edit::Changed();
		AutoComplete(false, DelBlock);
	}
}

void EditControl::SetMenuPos(VMenu &menu)
{
	if (ScrY - Y1 < Min(Opt.Dialogs.CBoxMaxHeight, menu.GetItemCount()) + 2 && Y1 > ScrY / 2) {
		menu.SetPosition(X1, Max(0, Y1 - 1 - Min(Opt.Dialogs.CBoxMaxHeight, menu.GetItemCount()) - 1),
				Min(ScrX - 2, X2), Y1 - 1);
	}
	else {
		menu.SetPosition(X1, Y1 + 1, X2, 0);
	}
}

static void FilteredAddToMenu(VMenu &menu, const FARString &filter, const FARString &text)
{
	if (!StrCmpNI(text, filter, static_cast<int>(filter.GetLength())) && StrCmp(text, filter)) {
		menu.AddItem(text);
	}
}

void EditControl::PopulateCompletionMenu(VMenu &ComplMenu, const FARString &strFilter)
{
	SudoSilentQueryRegion ssqr;
	if (pCustomCompletionList) {
		for (const auto &possibility : *pCustomCompletionList)
			FilteredAddToMenu(ComplMenu, strFilter, FARString(possibility));

		if (ComplMenu.GetItemCount() < 10)
			ComplMenu.AssignHighlights(false);
	}
	else {
		if (pHistory) {
			pHistory->GetAllSimilar(ComplMenu, strFilter);
		} else if (pList) {
			for (int i = 0; i < pList->ItemsNumber; i++)
				FilteredAddToMenu(ComplMenu, strFilter, pList->Items[i].Text);
		}
		if (ECFlags.Check(EC_ENABLEFNCOMPLETE)) {
			if (!m_pSuggestor)
				m_pSuggestor.reset(new MenuFilesSuggestor);

			m_pSuggestor->Suggest(strFilter, ComplMenu, ECFlags.Check(EC_ENABLEFNCOMPLETE_ESCAPED));
		}
	}
}

void EditControl::RemoveSelectedCompletionMenuItem(VMenu &ComplMenu)
{
	int CurPos = ComplMenu.GetSelectPos();
	if (CurPos >= 0 && !pCustomCompletionList && pHistory) {
		FARString strName = ComplMenu.GetItemPtr(CurPos)->strName;
		if (pHistory->DeleteMatching(strName)) {
			ComplMenu.DeleteItem(CurPos, 1);
			ComplMenu.FastShow();
		}
	}
}

void EditControl::AutoCompleteProcMenu(int &Result, bool Manual, bool DelBlock, FarKey &BackKey)
{
	VMenu ComplMenu(nullptr, nullptr, 0, 0);
	FARString strTemp = m_Str;
	PopulateCompletionMenu(ComplMenu, strTemp);
	ComplMenu.SetBottomTitle(((!pCustomCompletionList && pHistory)
					? Msg::EditControlHistoryFooter
					: Msg::EditControlHistoryFooterNoDel));

	if (ComplMenu.GetItemCount() > 1
			|| (ComplMenu.GetItemCount() == 1 && StrCmpI(strTemp, ComplMenu.GetItemPtr(0)->strName))) {
		ComplMenu.SetFlags(VMENU_WRAPMODE | VMENU_NOTCENTER | VMENU_SHOWAMPERSAND);

		if (!DelBlock && Opt.AutoComplete.AppendCompletion
				&& (!soFlags.Check(FEDITLINE_PERSISTENTBLOCKS) || Opt.AutoComplete.ShowList)) {
			int SelStart = GetLength();

			// magic
			if (SelStart >= 2 && IsSlash(m_Str[SelStart - 1]) && m_Str[SelStart - 2] == L'"'
					&& ComplMenu.GetItemPtr(0)->strName.GetLength() > static_cast<size_t>(SelStart - 2)
					&& IsSlash(ComplMenu.GetItemPtr(0)->strName.At(SelStart - 2))) {
				m_Str.ReplaceChar(SelStart - 2, m_Str[SelStart - 1]);
				m_Str.Truncate(StrSize() - 1);
				SelStart--;
				if (m_CurPos > 0)
					m_CurPos--;
			}

			InsertString(ComplMenu.GetItemPtr(0)->strName.SubStr(m_SelStart));
			Select(m_SelStart, GetLength());
			Show();
		}
		if (Opt.AutoComplete.ShowList) {
			auto Area = GetOwner() == CtrlObject->Cp()
					? MACROAREA_SHELLAUTOCOMPLETION
					: MACROAREA_DIALOGAUTOCOMPLETION;
			SCOPED_ACTION(ChangeMacroArea)(Area);
			MenuItemEx EmptyItem;
			ComplMenu.AddItem(&EmptyItem, 0);
			SetMenuPos(ComplMenu);
			ComplMenu.SetSelectPos(0, 0);
			ComplMenu.SetBoxType(SHORT_SINGLE_BOX);
			ComplMenu.ClearDone();
			ComplMenu.Show();
			Show();
			int PrevPos = 0;

			while (!ComplMenu.Done()) {
				INPUT_RECORD ir;
				ComplMenu.ReadInput(&ir);
				if (!Opt.AutoComplete.ModalList) {
					int CurPos = ComplMenu.GetSelectPos();
					if (CurPos >= 0 && PrevPos != CurPos) {
						PrevPos = CurPos;
						if (CurPos)
							SetString(ComplMenu.GetItemPtr(CurPos)->strName);
						else
							SetString(strTemp.CPtr(), strTemp.GetLength());
						Show();
					}
				}
				if (ir.EventType == WINDOW_BUFFER_SIZE_EVENT) {
					SetMenuPos(ComplMenu);
					ComplMenu.Show();
				} else if (ir.EventType == KEY_EVENT) {
					FarKey MenuKey = InputRecordToKey(&ir);

					// ввод
					if ((MenuKey >= int(L' ') && MenuKey <= MAX_VKEY_CODE) || MenuKey == KEY_BS
							|| MenuKey == KEY_DEL || MenuKey == KEY_NUMDEL) {
						FARString strPrev = GetString();
						DeleteBlock();
						ProcessKey(MenuKey);
						strTemp = GetString();
						if (StrCmp(strPrev, strTemp)) {
							ComplMenu.DeleteItems();
							PrevPos = 0;
							if (!strTemp.IsEmpty()) {
								PopulateCompletionMenu(ComplMenu, strTemp);
							}
							if (ComplMenu.GetItemCount() > 1
									|| (ComplMenu.GetItemCount() == 1
											&& StrCmpI(strTemp, ComplMenu.GetItemPtr(0)->strName))) {
								if (MenuKey != KEY_BS && MenuKey != KEY_DEL && MenuKey != KEY_NUMDEL
										&& Opt.AutoComplete.AppendCompletion) {
									int SelStart = GetLength();

									// magic
									if (SelStart >= 2 && IsSlash(m_Str[SelStart - 1]) && m_Str[SelStart - 2] == L'"'
											&& ComplMenu.GetItemPtr(0)->strName.GetLength() > static_cast<size_t>(SelStart - 2)
											&& IsSlash(ComplMenu.GetItemPtr(0)->strName.At(SelStart - 2))) {
										m_Str.ReplaceChar(SelStart - 2, m_Str[SelStart - 1]);
										m_Str.Truncate(StrSize() - 1);
										SelStart--;
										if (m_CurPos > 0)
											m_CurPos--;
									}

									DisableCallback DC(soFlags);
									InsertString(ComplMenu.GetItemPtr(0)->strName.SubStr(SelStart));
									if (X2 - X1 > GetLength())
										SetLeftPos(0);
									Select(SelStart, GetLength());
								}
								ComplMenu.AddItem(&EmptyItem, 0);
								SetMenuPos(ComplMenu);
								ComplMenu.SetSelectPos(0, 0);
								ComplMenu.Redraw();
							}
							else {
								ComplMenu.SetExitCode(-1);
							}
							Show();
						}
					}
					else {
						switch (MenuKey) {
							// "классический" перебор
							case KEY_CTRLEND: {
								ComplMenu.ProcessKey(KEY_DOWN);
								break;
							}

							// навигация по строке ввода
							case KEY_LEFT:
							case KEY_NUMPAD4:
							case KEY_CTRLS:
							case KEY_RIGHT:
							case KEY_NUMPAD6:
							case KEY_CTRLD:
							case KEY_CTRLLEFT:
							case KEY_CTRLRIGHT:
							case KEY_CTRLHOME: {
								if (MenuKey == KEY_LEFT || MenuKey == KEY_NUMPAD4) {
									MenuKey = KEY_CTRLS;
								} else if (MenuKey == KEY_RIGHT || MenuKey == KEY_NUMPAD6) {
									MenuKey = KEY_CTRLD;
								}
								if (pOwner)
									pOwner->ProcessKey(MenuKey);
								break;
							}

							// навигация по списку
							case KEY_HOME:
							case KEY_NUMPAD7:
							case KEY_END:
							case KEY_NUMPAD1:
							case KEY_IDLE:
							case KEY_NONE:
							case KEY_ESC:
							case KEY_F10:
							case KEY_ALTF9:
							case KEY_UP:
							case KEY_NUMPAD8:
							case KEY_DOWN:
							case KEY_NUMPAD2:
							case KEY_PGUP:
							case KEY_NUMPAD9:
							case KEY_PGDN:
							case KEY_NUMPAD3:
							case KEY_ALTLEFT:
							case KEY_ALTRIGHT:
							case KEY_ALTHOME:
							case KEY_ALTEND:
							case KEY_MSWHEEL_UP:
							case KEY_MSWHEEL_DOWN:
							case KEY_MSWHEEL_LEFT:
							case KEY_MSWHEEL_RIGHT: {
								ComplMenu.ProcessInput();
								break;
							}

							case KEY_SHIFTNUMDEL:
							case KEY_SHIFTDEL: {
								RemoveSelectedCompletionMenuItem(ComplMenu);
								break;
							}

							case KEY_ENTER:
							case KEY_NUMENTER: {
								if (Opt.AutoComplete.ModalList) {
									ComplMenu.ProcessInput();
									break;
								}
								[[fallthrough]];
							}

							// всё остальное закрывает список и идёт владельцу
							default: {
								ComplMenu.Hide();
								ComplMenu.SetExitCode(-1);
								BackKey = MenuKey;
								Result = 1;
							}
						}
					}
				}
				else {
					ComplMenu.ProcessInput();
				}
			}
			if (Opt.AutoComplete.ModalList) {
				int ExitCode = ComplMenu.GetExitCode();
				if (ExitCode > 0) {
					SetString(ComplMenu.GetItemPtr(ExitCode)->strName);
				}
			}
		}
	}
}

int EditControl::AutoCompleteProc(bool Manual, bool DelBlock, FarKey &BackKey)
{
	int Result = 0;
	static int Reenter = 0;

	if (ECFlags.Check(EC_ENABLEAUTOCOMPLETE) && !m_Str.IsEmpty() && !Reenter
			&& (Manual || CtrlObject->Macro.GetState() == MACROSTATE_NOMACRO)) {
		Reenter++;
		AutoCompleteProcMenu(Result, Manual, DelBlock, BackKey);
		Reenter--;
	}
	return Result;
}

void EditControl::AutoComplete(bool Manual, bool DelBlock)
{
	FarKey Key = 0;
	if (AutoCompleteProc(Manual, DelBlock, Key)) {
		// BUGBUG, hack
		auto Wait = WaitInMainLoop;
		WaitInMainLoop = true;
		if (!CtrlObject->Macro.ProcessKey(Key) && pOwner)
			pOwner->ProcessKey(Key);
		WaitInMainLoop = Wait;
		Show();
	}
}

int EditControl::ProcessMouse(MOUSE_EVENT_RECORD *MouseEvent)
{
	if (Edit::ProcessMouse(MouseEvent)) {
		while (IsMouseButtonPressed() == FROM_LEFT_1ST_BUTTON_PRESSED) {
			soFlags.Clear(FEDITLINE_CLEARFLAG);
			SetCellCurPos(MouseX - X1 + m_LeftPos);
			if (MouseEventFlags & MOUSE_MOVED) {
				if (!Selection) {
					Selection = true;
					SelectionStart = -1;
					Select(SelectionStart, 0);
				}
				else {
					if (SelectionStart == -1) {
						SelectionStart = m_CurPos;
					}
					Select(Min(SelectionStart, m_CurPos), Min(StrSize(), Max(SelectionStart, m_CurPos)));
					Show();
				}
			}
		}
		Selection = false;
		return TRUE;
	}
	return FALSE;
}

void EditControl::EnableAC(bool Permanent)
{
	ACState = Permanent || ECFlags.Check(EC_ENABLEAUTOCOMPLETE);
	ECFlags.Set(EC_ENABLEAUTOCOMPLETE);
}

void EditControl::DisableAC(bool Permanent)
{
	ACState = !Permanent && ECFlags.Check(EC_ENABLEAUTOCOMPLETE);
	ECFlags.Clear(EC_ENABLEAUTOCOMPLETE);
}

void EditControl::ShowCustomCompletionList(const std::vector<std::string> &list)
{
	pCustomCompletionList = &list;
	AutoComplete(true, false);
	pCustomCompletionList = nullptr;
}
