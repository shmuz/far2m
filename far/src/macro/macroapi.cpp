/*
macroapi.cpp

Macro API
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

#include "cddrv.hpp"
#include "clipboard.hpp"
#include "cmdline.hpp"
#include "ConfigOpt.hpp"
#include "console.hpp"
#include "ctrlobj.hpp"
#include "datetime.hpp"
#include "dialog.hpp"
#include "dirmix.hpp"
#include "dlgedit.hpp"
#include "fileedit.hpp"
#include "filelist.hpp"
#include "filepanels.hpp"
#include "history.hpp"
#include "interf.hpp"
#include "keyboard.hpp"
#include "macro.hpp"
#include "macroopcode.hpp"
#include "macrovalues.hpp"
#include "panelmix.hpp"
#include "pathmix.hpp"
#include "plugapi.hpp"
#include "scrbuf.hpp"
#include "stddlg.hpp"
#include "treelist.hpp"
#include "tvar.hpp"
#include "udlist.hpp"
#include "viewer.hpp"
#include "xlat.hpp"

FarMacroValue::FarMacroValue(const FARString& Str)
{
	Type = FMVT_STRING;
	String = Str.CPtr();
}

static Frame* GetTopModal()
{
	return FrameManager->GetTopModal();
}

Panel* SelectPanel(int Which)
{
	if (CtrlObject->Cp()) {
		Panel* ActivePanel = CtrlObject->Cp()->ActivePanel;
		if (ActivePanel) {
			switch(Which) {
				case 0: return ActivePanel;
				case 1: return CtrlObject->Cp()->GetAnotherPanel(ActivePanel);
			}
		}
	}
	return nullptr;
}

static bool ToDouble(long long v, double *d)
{
	long long Limit = 1LL << 52;
	if ((v < Limit) && (v >= -Limit))
	{
		*d = (double)v;
		return true;
	}
	return false;
}

static TVar Convert2TVar(const FarMacroValue &val)
{
	switch (val.Type)
	{
		case FMVT_INTEGER: return TVar(val.Integer);
		case FMVT_BOOLEAN: return TVar(val.Boolean);
		case FMVT_DOUBLE:  return TVar(val.Double);
		case FMVT_STRING:  return TVar(val.String);
		case FMVT_POINTER: return TVar((int64_t)(intptr_t)val.Pointer);
		case FMVT_TABLE: {
			TVar tv(val.Integer);
			tv.SetType(TVarType::vtTable);
			return tv;
		}
		default: return TVar();
	}
}

class FarMacroApi
{
public:
	FarMacroApi(const FarMacroCall* Data) : mData(Data) {}

	std::vector<TVar> parseParams(size_t Count);

	void PushBoolean(bool Param)             { SendValue(Param); }
	void PushInteger(int64_t Param)          { SendValue(Param); }
	void PushNumber(double Param)            { SendValue(Param); }
	void PushPointer(void* Param)            { SendValue(Param); }
	void PushString(const char* Param)       { SendValue(Param ? Param : ""); }
	void PushString(const wchar_t* Param)    { SendValue(Param ? Param : L""); }
	void PushString(const FARString& Param)  { SendValue(Param.CPtr()); }
	void PushString(const std::wstring& Par) { SendValue(Par.c_str()); }
	void PushNil()                           { SendValue(FMVT_NIL); }
	void PushTable()                         { SendValue(FMVT_NEWTABLE); }
	void SetTable()                          { SendValue(FMVT_SETTABLE); }
	void StackSetTop(int top)                { SendValue(FarMacroValue(FMVT_STACKSETTOP, top)); }
	void StackPop(int count)                 { SendValue(FarMacroValue(FMVT_STACKPOP, count)); }
	void StackPushValue(int pos)             { SendValue(FarMacroValue(FMVT_STACKPUSHVALUE, pos)); }

	void PushArray(FarMacroValue *values, size_t count);
	void PushBinary(const void* data, size_t size);
	void PushError(const wchar_t* str);
	void PushValue(const TVar& Var);
	void SetField(const FarMacroValue &Key, const FarMacroValue &Value, int Pos = -3);
	int  StackGetTop();
	TVar GetTable(int pos, const TVar &Key);

	void absFunc();
	void ascFunc();
	void atoiFunc();
	void beepFunc();
	void chrFunc();                 //implemented in Lua
	void clipFunc();
	void dateFunc();
	void dlggetvalueFunc();
	void dlgsetfocusFunc();
	void editordellineFunc();       //implemented in Lua
	void editorinsstrFunc();        //implemented in Lua
	void editorposFunc();
	void editorselFunc();
	void editorsetFunc();
	void editorsetstrFunc();        //implemented in Lua
	void editorsettitleFunc();
	void editorundoFunc();
	void environFunc();             //implemented in Lua
	void fargetconfigFunc();
	void fargetinfoFunc();
	void farsetconfigFunc();
	void fattrFunc();
	void fexistFunc();
	void floatFunc();
	void flockFunc();
	void fmatchFunc();
	void fsplitFunc();
	void indexFunc();
	void intFunc();
	void itowFunc();
	void kbdLayoutFunc();
	void keyFunc();
	void keybarshowFunc();
	void lcaseFunc();
	void lenFunc();
	void maxFunc();
	void menushowFunc();
	void minFunc();
	void modFunc();
	void msgBoxFunc();
	void panelfattrFunc();
	void panelfexistFunc();
	void panelitemFunc();
	void panelselectFunc();
	void panelsetpathFunc();
	void panelsetposFunc();
	void panelsetposidxFunc();
	void pluginexistFunc();
	void pluginloadFunc();          //implemented in Lua
	void pluginunloadFunc();        //implemented in Lua
	void promptFunc();
	void replaceFunc();
	void rindexFunc();
	void size2strFunc();            //implemented in Lua
	void sleepFunc();
	void stringFunc();
	void strpadFunc();              //implemented in Lua
	void strwrapFunc();
	void substrFunc();
	void testfolderFunc();
	void trimFunc();
	void ucaseFunc();
	void waitkeyFunc();
	void windowscrollFunc();
	void xlatFunc();
	void udlSplitFunc();

private:
	void SendValue(const FarMacroValue &Value);
	void fattrFuncImpl(int Type);
	void panelsetpathFuncImpl(bool IsPlugin);
	int get_config_index(const wchar_t *FuncName);

	const FarMacroCall* mData;
};

void FarMacroApi::SendValue(const FarMacroValue &Value)
{
	mData->Callback(mData->CallbackData, const_cast<FarMacroValue*>(&Value), 1);
}

void FarMacroApi::PushError(const wchar_t *str)
{
	FarMacroValue val(FMVT_ERROR);
	val.String = NullToEmpty(str);
	SendValue(val);
}

void FarMacroApi::PushValue(const TVar& Var)
{
	FarMacroValue val;
	double dd;

	if (Var.isDouble())
		val = Var.asDouble();
	else if (Var.isString())
		val = Var.s();
	else if (ToDouble(Var.asInteger(), &dd))
		val = dd;
	else
		val = Var.asInteger();

	SendValue(val);
}

void FarMacroApi::PushBinary(const void* data, size_t size)
{
	FarMacroValue val(FMVT_BINARY);
	val.Binary.Data = data;
	val.Binary.Size = size;
	SendValue(val);
}

void FarMacroApi::PushArray(FarMacroValue *values, size_t count)
{
	FarMacroValue arr(values, count);
	SendValue(arr);
}

void FarMacroApi::SetField(const FarMacroValue &Key, const FarMacroValue &Value, int Pos)
{
	SendValue(Key);
	SendValue(Value);
	SendValue(FarMacroValue(FMVT_SETTABLE, Pos));
}

int FarMacroApi::StackGetTop()
{
	FarMacroValue val(FMVT_STACKGETTOP); //[IN,OUT]
	SendValue(val);
	return val.Integer;
}

TVar FarMacroApi::GetTable(int pos, const TVar &Key)
{
	pos = pos > 0 ? pos : StackGetTop() + 1 + pos;
	FarMacroValue Res(FMVT_GETTABLE, pos);
	PushValue(Key);
	SendValue(Res);
	StackPop(1);
	return Convert2TVar(Res);
}

std::vector<TVar> FarMacroApi::parseParams(size_t Count)
{
	const auto argNum = std::min(mData->Count, Count);
	std::vector<TVar> Params;
	Params.reserve(Count);
	for (size_t i=0; i<argNum; i++)
	{
		Params.emplace_back(Convert2TVar(mData->Values[i]));
	}
	Params.resize(Count);
	return Params;
}

class LockOutput
{
public:
	LockOutput(bool Lock): m_Lock(Lock) { if (m_Lock) ScrBuf.Lock(); }
	~LockOutput() { if (m_Lock) ScrBuf.Unlock(); }

private:
	const bool m_Lock;
};

static FileEditor* GetActiveEditor(Editor** MemoEdit)
{
	Dialog *Dlg = dynamic_cast<Dialog*>(FrameManager->GetTopModal());
	*MemoEdit = Dlg ? Dlg->GetMemoEdit() : nullptr;

	if (*MemoEdit == nullptr && CtrlObject->Macro.GetArea() == MACROAREA_EDITOR)
	{
		FileEditor *CurEditor = CtrlObject->Plugins.CurEditor;
		return (CurEditor && CurEditor->IsVisible()) ? CurEditor : nullptr;
	}
	return nullptr;
}

void KeyMacro::CallFar(int CheckCode, const FarMacroCall* Data)
{
	int64_t Ret=0;
	DWORD FileAttr = INVALID_FILE_ATTRIBUTES;
	FarMacroApi api(Data);
	FARString tmpStr;

	const auto ActivePanel = SelectPanel(0);
	const auto PassivePanel = SelectPanel(1);
	Panel *SelPanel = nullptr;

	auto CurrentWindow = FrameManager->GetCurrentFrame();

	switch (CheckCode)
	{
		case MCODE_C_MSX:             return api.PushInteger(GetMacroConst(constMsX));
		case MCODE_C_MSY:             return api.PushInteger(GetMacroConst(constMsY));
		case MCODE_C_MSBUTTON:        return api.PushInteger(GetMacroConst(constMsButton));
		case MCODE_C_MSCTRLSTATE:     return api.PushInteger(GetMacroConst(constMsCtrlState));
		case MCODE_C_MSEVENTFLAGS:    return api.PushInteger(GetMacroConst(constMsEventFlags));
		case MCODE_C_MSLASTCTRLSTATE: return api.PushInteger(GetMacroConst(constMsLastCtrlState));

		case MCODE_V_FAR_WIDTH:
			return api.PushInteger(ScrX + 1);

		case MCODE_V_FAR_HEIGHT:
			return api.PushInteger(ScrY + 1);

		case MCODE_V_FAR_TITLE:
			Console.GetTitle(tmpStr);
			return api.PushString(tmpStr);

		case MCODE_V_FAR_PID:
			return api.PushInteger(WINPORT(GetCurrentProcessId)());

		case MCODE_V_FAR_UPTIME:
			return api.PushInteger(GetProcessUptimeMSec());

		case MCODE_V_MACRO_AREA:
			return api.PushInteger(GetArea());

		case MCODE_C_FULLSCREENMODE: // Fullscreen?
			return api.PushBoolean(false);

		case MCODE_C_ISUSERADMIN:
			return api.PushBoolean(Opt.IsUserAdmin);

		case MCODE_V_DRVSHOWPOS:
			return api.PushInteger(Macro_DskShowPosType);

		case MCODE_V_DRVSHOWMODE: // Drv.ShowMode
			return api.PushInteger(Opt.ChangeDriveMode);

		case MCODE_C_CMDLINE_BOF:              // CmdLine.Bof - курсор в начале cmd-строки редактирования?
		case MCODE_C_CMDLINE_EOF:              // CmdLine.Eof - курсор в конце cmd-строки редактирования?
		case MCODE_C_CMDLINE_EMPTY:            // CmdLine.Empty
		case MCODE_C_CMDLINE_SELECTED:         // CmdLine.Selected
		{
			return api.PushBoolean(CtrlObject->CmdLine && CtrlObject->CmdLine->VMProcess(CheckCode));
		}

		case MCODE_V_CMDLINE_ITEMCOUNT:        // CmdLine.ItemCount
		case MCODE_V_CMDLINE_CURPOS:           // CmdLine.CurPos
		{
			auto ret = CtrlObject->CmdLine ? CtrlObject->CmdLine->VMProcess(CheckCode) : -1;
			return api.PushInteger(ret);
		}

		case MCODE_V_CMDLINE_VALUE:            // CmdLine.Value
		{
			if (CtrlObject->CmdLine)
				CtrlObject->CmdLine->GetString(tmpStr);
			return api.PushString(tmpStr);
		}

		case MCODE_C_APANEL_ROOT:  // APanel.Root
		case MCODE_C_PPANEL_ROOT:  // PPanel.Root
		{
			SelPanel = (CheckCode == MCODE_C_APANEL_ROOT) ? ActivePanel:PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->VMProcess(MCODE_C_ROOTFOLDER));
		}

		case MCODE_C_APANEL_BOF:
		case MCODE_C_PPANEL_BOF:
		case MCODE_C_APANEL_EOF:
		case MCODE_C_PPANEL_EOF:
		{
			SelPanel = (CheckCode == MCODE_C_APANEL_BOF || CheckCode == MCODE_C_APANEL_EOF)?ActivePanel:PassivePanel;
			if (SelPanel)
				Ret=SelPanel->VMProcess(CheckCode==MCODE_C_APANEL_BOF || CheckCode==MCODE_C_PPANEL_BOF?MCODE_C_BOF:MCODE_C_EOF);
			return api.PushBoolean(Ret);
		}

		case MCODE_C_SELECTED:    // Selected?
		{
			int NeedType = m_Area == MACROAREA_EDITOR ? MODALTYPE_EDITOR :
				(m_Area == MACROAREA_VIEWER ? MODALTYPE_VIEWER :
				(m_Area == MACROAREA_DIALOG ? MODALTYPE_DIALOG : MODALTYPE_PANELS));

			if (!(m_Area == MACROAREA_USERMENU || m_Area == MACROAREA_MAINMENU || m_Area == MACROAREA_MENU)
				&& CurrentWindow && CurrentWindow->GetType()==NeedType)
			{
				auto CurSelected = (m_Area==MACROAREA_SHELL && CtrlObject->CmdLine && CtrlObject->CmdLine->IsVisible())
						? CtrlObject->CmdLine->VMProcess(CheckCode)
						: CurrentWindow->VMProcess(CheckCode);
				return api.PushBoolean(CurSelected);
			}
			else
			{
				if (auto f = GetTopModal())
					Ret = f->VMProcess(CheckCode);
			}
			return api.PushBoolean(Ret);
		}

		case MCODE_C_EMPTY:   // Empty
		case MCODE_C_BOF:
		case MCODE_C_EOF:
		{
			if (!(m_Area == MACROAREA_USERMENU || m_Area == MACROAREA_MAINMENU || m_Area == MACROAREA_MENU)
				&& CurrentWindow && CurrentWindow->GetType() == MODALTYPE_PANELS
				&& !(m_Area == MACROAREA_INFOPANEL || m_Area == MACROAREA_QVIEWPANEL || m_Area == MACROAREA_TREEPANEL))
			{
				if (CtrlObject->CmdLine)
				{
					if (CheckCode == MCODE_C_EMPTY)
						Ret = CtrlObject->CmdLine->GetLength() ? 0 : 1;
					else
						Ret = CtrlObject->CmdLine->VMProcess(CheckCode);
				}
			}
			else
			{
				if (auto f = GetTopModal())
					Ret = f->VMProcess(CheckCode);
			}
			return api.PushBoolean(Ret);
		}

		case MCODE_F_KEYMACRO:
			if (Data->Count && IsNum(Data->Values[0]))
			{
				switch (ToInt(Data->Values[0]))
				{
					case IMP_RESTORE_MACROCHAR:
						RestoreMacroChar();
						break;
					case IMP_SCRBUF_LOCK:
						ScrBuf.Lock();
						break;
					case IMP_SCRBUF_UNLOCK:
						ScrBuf.Unlock();
						break;
					case IMP_SCRBUF_RESETLOCKCOUNT:
						ScrBuf.ResetLockCount();
						break;
					case IMP_SCRBUF_GETLOCKCOUNT:
						api.PushNumber(ScrBuf.GetLockCount());
						break;
					case IMP_SCRBUF_SETLOCKCOUNT:
						if (Data->Count > 1 && IsNum(Data->Values[1]))
							ScrBuf.SetLockCount(ToInt(Data->Values[1]));
						break;
					case IMP_GET_USEINTERNALCLIPBOARD:
						api.PushBoolean(Clipboard::GetUseInternalClipboardState());
						break;
					case IMP_SET_USEINTERNALCLIPBOARD:
						if (Data->Count > 1 && Data->Values[1].Type == FMVT_BOOLEAN)
							Clipboard::SetUseInternalClipboardState(Data->Values[1].Boolean != 0);
						break;
					case IMP_KEYNAMETOKEY:
						if (Data->Count > 1 && IsStr(Data->Values[1]))
							api.PushNumber(KeyNameToKey(Data->Values[1].String));
						break;
					case IMP_KEYTOTEXT:
						if (Data->Count > 1 && IsNum(Data->Values[1]))
						{
							KeyToText(ToInt(Data->Values[1]), tmpStr);
							api.PushString(tmpStr);
						}
						break;
				}
			}
			break;

		case MCODE_V_DLGITEMCOUNT: // Dlg.ItemCount
		case MCODE_V_DLGCURPOS:    // Dlg.CurPos
		case MCODE_V_DLGITEMTYPE:  // Dlg.ItemType
		case MCODE_V_DLGPREVPOS:   // Dlg.PrevPos
		case MCODE_V_DLGINFOOWNER: // Dlg.Owner
		{
			if (CurrentWindow && CurrentWindow->GetType()==MODALTYPE_DIALOG) // ?? Mode == MACROAREA_DIALOG ??
				return api.PushInteger(CurrentWindow->VMProcess(CheckCode));
			return api.PushInteger(0);
		}

		case MCODE_V_DLGINFOID:      // Dlg->Info.Id
			if (CurrentWindow && CurrentWindow->GetType()==MODALTYPE_DIALOG) // ?? Mode == MACROAREA_DIALOG ??
			{
				return api.PushString( reinterpret_cast<LPCWSTR>(CurrentWindow->VMProcess(CheckCode)) );
			}
			return api.PushString(L"");

		case MCODE_C_APANEL_VISIBLE:  // APanel.Visible
		case MCODE_C_PPANEL_VISIBLE:  // PPanel.Visible
		{
			SelPanel = CheckCode == MCODE_C_APANEL_VISIBLE?ActivePanel:PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->IsVisible());
		}

		case MCODE_C_APANEL_ISEMPTY: // APanel.Empty
		case MCODE_C_PPANEL_ISEMPTY: // PPanel.Empty
		{
			SelPanel = CheckCode==MCODE_C_APANEL_ISEMPTY ? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				SelPanel->GetFileName(tmpStr,SelPanel->GetCurrentPos(),FileAttr);
				size_t GetFileCount=SelPanel->GetFileCount();
				Ret=(!GetFileCount || (GetFileCount == 1 && TestParentFolderName(tmpStr)));
			}
			return api.PushBoolean(Ret);
		}

		case MCODE_C_APANEL_FILTER:
		case MCODE_C_PPANEL_FILTER:
		{
			SelPanel = (CheckCode == MCODE_C_APANEL_FILTER)?ActivePanel:PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->VMProcess(MCODE_C_APANEL_FILTER));
		}

		case MCODE_C_APANEL_LEFT: // APanel.Left
		case MCODE_C_PPANEL_LEFT: // PPanel.Left
		{
			SelPanel = CheckCode == MCODE_C_APANEL_LEFT ? ActivePanel : PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel==CtrlObject->Cp()->LeftPanel);
		}

		case MCODE_C_APANEL_FILEPANEL: // APanel.FilePanel
		case MCODE_C_PPANEL_FILEPANEL: // PPanel.FilePanel
		{
			SelPanel = CheckCode == MCODE_C_APANEL_FILEPANEL ? ActivePanel : PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->GetType() == FILE_PANEL);
		}

		case MCODE_C_APANEL_PLUGIN: // APanel.Plugin
		case MCODE_C_PPANEL_PLUGIN: // PPanel.Plugin
		{
			SelPanel = CheckCode == MCODE_C_APANEL_PLUGIN?ActivePanel:PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->GetMode() == PLUGIN_PANEL);
		}

		case MCODE_C_APANEL_FOLDER: // APanel.Folder
		case MCODE_C_PPANEL_FOLDER: // PPanel.Folder
		{
			SelPanel = CheckCode == MCODE_C_APANEL_FOLDER?ActivePanel:PassivePanel;
			if (SelPanel)
			{
				SelPanel->GetFileName(tmpStr, SelPanel->GetCurrentPos(), FileAttr);

				if (FileAttr != INVALID_FILE_ATTRIBUTES)
					Ret=(FileAttr&FILE_ATTRIBUTE_DIRECTORY)?1:0;
			}
			return api.PushBoolean(Ret);
		}

		case MCODE_C_APANEL_SELECTED: // APanel.Selected
		case MCODE_C_PPANEL_SELECTED: // PPanel.Selected
		{
			SelPanel = CheckCode == MCODE_C_APANEL_SELECTED?ActivePanel:PassivePanel;
			return api.PushBoolean(SelPanel && SelPanel->GetRealSelCount() > 0);
		}

		case MCODE_V_APANEL_CURRENT: // APanel.Current
		case MCODE_V_PPANEL_CURRENT: // PPanel.Current
		{
			SelPanel = CheckCode == MCODE_V_APANEL_CURRENT ? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				SelPanel->GetFileName(tmpStr, SelPanel->GetCurrentPos(), FileAttr);
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_APANEL_SELCOUNT: // APanel.SelCount
		case MCODE_V_PPANEL_SELCOUNT: // PPanel.SelCount
		{
			SelPanel = CheckCode == MCODE_V_APANEL_SELCOUNT ? ActivePanel : PassivePanel;
			return api.PushInteger(SelPanel ? SelPanel->GetRealSelCount() : 0);
		}

		case MCODE_V_APANEL_COLUMNCOUNT:       // APanel.ColumnCount - активная панель:  количество колонок
		case MCODE_V_PPANEL_COLUMNCOUNT:       // PPanel.ColumnCount - пассивная панель: количество колонок
		{
			SelPanel = CheckCode == MCODE_V_APANEL_COLUMNCOUNT ? ActivePanel : PassivePanel;
			return api.PushInteger(SelPanel ? SelPanel->GetColumnsCount() : 0);
		}

		case MCODE_V_APANEL_WIDTH: // APanel.Width
		case MCODE_V_PPANEL_WIDTH: // PPanel.Width
		case MCODE_V_APANEL_HEIGHT: // APanel.Height
		case MCODE_V_PPANEL_HEIGHT: // PPanel.Height
		{
			SelPanel = CheckCode == MCODE_V_APANEL_WIDTH || CheckCode == MCODE_V_APANEL_HEIGHT? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				int X1, Y1, X2, Y2;
				SelPanel->GetPosition(X1,Y1,X2,Y2);

				if (CheckCode == MCODE_V_APANEL_HEIGHT || CheckCode == MCODE_V_PPANEL_HEIGHT)
					Ret = Y2-Y1+1;
				else
					Ret = X2-X1+1;
			}
			return api.PushInteger(Ret);
		}

		case MCODE_V_APANEL_OPIFLAGS:  // APanel.OPIFlags
		case MCODE_V_PPANEL_OPIFLAGS:  // PPanel.OPIFlags
		case MCODE_V_APANEL_HOSTFILE:  // APanel.HostFile
		case MCODE_V_PPANEL_HOSTFILE:  // PPanel.HostFile
		case MCODE_V_APANEL_FORMAT:    // APanel.Format
		case MCODE_V_PPANEL_FORMAT:    // PPanel.Format
		{
			SelPanel =
				CheckCode == MCODE_V_APANEL_OPIFLAGS ||
				CheckCode == MCODE_V_APANEL_HOSTFILE ||
				CheckCode == MCODE_V_APANEL_FORMAT? ActivePanel : PassivePanel;

			if (SelPanel && SelPanel->GetMode() == PLUGIN_PANEL)
			{
				OpenPluginInfo Info={};
				Info.StructSize=sizeof(OpenPluginInfo);
				SelPanel->GetOpenPluginInfo(&Info);
				switch (CheckCode)
				{
					case MCODE_V_APANEL_OPIFLAGS:
					case MCODE_V_PPANEL_OPIFLAGS:
						return api.PushInteger(Info.Flags);
					case MCODE_V_APANEL_HOSTFILE:
					case MCODE_V_PPANEL_HOSTFILE:
						return api.PushString(Info.HostFile);
					case MCODE_V_APANEL_FORMAT:
					case MCODE_V_PPANEL_FORMAT:
						return api.PushString(Info.Format);
				}
			}

			return CheckCode == MCODE_V_APANEL_OPIFLAGS || CheckCode == MCODE_V_PPANEL_OPIFLAGS ?
				api.PushInteger(0) : api.PushString(L"");
		}

		case MCODE_V_APANEL_PREFIX:           // APanel.Prefix
		case MCODE_V_PPANEL_PREFIX:           // PPanel.Prefix
		{
			SelPanel = CheckCode == MCODE_V_APANEL_PREFIX ? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				PluginInfo PInfo = {sizeof(PInfo)};
				if (SelPanel->VMProcess(MCODE_V_APANEL_PREFIX,&PInfo))
					return api.PushString(PInfo.CommandPrefix);
			}
			return api.PushString(L"");
		}

		case MCODE_V_APANEL_PATH0:           // APanel.Path0
		case MCODE_V_PPANEL_PATH0:           // PPanel.Path0
		{
			SelPanel = CheckCode == MCODE_V_APANEL_PATH0? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				SelPanel->GetCurDir(tmpStr);
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_APANEL_PATH: // APanel.Path
		case MCODE_V_PPANEL_PATH: // PPanel.Path
		{
			SelPanel = CheckCode == MCODE_V_APANEL_PATH? ActivePanel : PassivePanel;
			if (SelPanel)
			{
				if (SelPanel->GetMode() == PLUGIN_PANEL)
				{
					OpenPluginInfo Info={};
					Info.StructSize=sizeof(OpenPluginInfo);
					SelPanel->GetOpenPluginInfo(&Info);
					tmpStr = NullToEmpty(Info.CurDir);
				}
				else
					SelPanel->GetCurDir(tmpStr);

				DeleteEndSlash(tmpStr); // - чтобы у корня диска было C:, тогда можно писать так: APanel.Path + "\\file"
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_APANEL_UNCPATH: // APanel.UNCPath
		case MCODE_V_PPANEL_UNCPATH: // PPanel.UNCPath
		{
			auto ptr = L"";
			auto key = CheckCode == MCODE_V_APANEL_UNCPATH ? KEY_ALTSHIFTBRACKET : KEY_ALTSHIFTBACKBRACKET;
			if (_MakePath1(key, tmpStr))
			{
				UnquoteExternal(tmpStr);
				DeleteEndSlash(tmpStr);
				ptr = tmpStr.CPtr();
			}
			return api.PushString(ptr);
		}

		//FILE_PANEL,TREE_PANEL,QVIEW_PANEL,INFO_PANEL
		case MCODE_V_APANEL_TYPE: // APanel.Type
		case MCODE_V_PPANEL_TYPE: // PPanel.Type
		{
			SelPanel = CheckCode == MCODE_V_APANEL_TYPE ? ActivePanel : PassivePanel;
			return api.PushInteger(SelPanel? SelPanel->GetType() : FILE_PANEL);
		}

		case MCODE_V_APANEL_DRIVETYPE: // APanel.DriveType - активная панель: тип привода
		case MCODE_V_PPANEL_DRIVETYPE: // PPanel.DriveType - пассивная панель: тип привода
		{
			SelPanel = CheckCode == MCODE_V_APANEL_DRIVETYPE ? ActivePanel : PassivePanel;
			Ret=-1;

			if (SelPanel  && SelPanel->GetMode() != PLUGIN_PANEL)
			{
				SelPanel->GetCurDir(tmpStr);
				UINT DriveType=FAR_GetDriveType(tmpStr, 0);
				Ret = DriveType;
			}
			return api.PushInteger(Ret);
		}

		case MCODE_V_APANEL_ITEMCOUNT: // APanel.ItemCount
		case MCODE_V_PPANEL_ITEMCOUNT: // PPanel.ItemCount
		{
			SelPanel = CheckCode == MCODE_V_APANEL_ITEMCOUNT ? ActivePanel : PassivePanel;
			return api.PushInteger(SelPanel ? SelPanel->GetFileCount() : 0);
		}

		case MCODE_V_APANEL_CURPOS: // APanel.CurPos
		case MCODE_V_PPANEL_CURPOS: // PPanel.CurPos
		{
			SelPanel = CheckCode == MCODE_V_APANEL_CURPOS ? ActivePanel : PassivePanel;
			return api.PushInteger(SelPanel ? SelPanel->GetCurrentPos()+(SelPanel->GetFileCount()>0?1:0) : 0);
		}

		case MCODE_V_TITLE: // Title
		{
			if (auto *f = GetTopModal())
			{
				if (CtrlObject->Cp() == f)
				{
					if (ActivePanel)
						ActivePanel->GetTitle(tmpStr);
				}
				else
				{
					FARString strType;
					switch (f->GetTypeAndName(strType,tmpStr))
					{
						case MODALTYPE_EDITOR:
						case MODALTYPE_VIEWER:
							f->GetTitle(tmpStr);
							break;
					}
				}
				RemoveExternalSpaces(tmpStr);
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_HEIGHT:  // Height - высота текущего объекта
		case MCODE_V_WIDTH:   // Width - ширина текущего объекта
		{
			if (auto *f = GetTopModal())
			{
				int X1, Y1, X2, Y2;
				f->GetPosition(X1,Y1,X2,Y2);

				if (CheckCode == MCODE_V_HEIGHT)
					Ret = Y2-Y1+1;
				else
					Ret = X2-X1+1;
			}

			return api.PushInteger(Ret);
		}

		case MCODE_V_MENU_VALUE: // Menu.Value
		{
			auto CurArea = GetArea();
			auto f = GetTopModal();

			if (f && (IsMenuArea(CurArea) || CurArea == MACROAREA_DIALOG))
			{
				FARString NewStr;
				if (f->VMProcess(CheckCode,&NewStr))
				{
					HiText2Str(tmpStr, NewStr);
					RemoveExternalSpaces(tmpStr);
				}
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_MENUINFOID: // Menu.Id
		{
			if (auto f = dynamic_cast<VMenu*>(GetTopModal()))
			{
				if (const auto *Id = reinterpret_cast<GUID*> (f->VMProcess(CheckCode)))
				{
					const auto &strGuid = GuidToString(*Id);
					return api.PushString(strGuid.c_str());
				}
			}
			return api.PushString(L"");
		}

		case MCODE_V_ITEMCOUNT: // ItemCount - число элементов в текущем объекте
		case MCODE_V_CURPOS: // CurPos - текущий индекс в текущем объекте
		{
			if (auto f = GetTopModal())
			{
				Ret=f->VMProcess(CheckCode);
			}
			return api.PushInteger(Ret);
		}

		case MCODE_V_EDITORCURLINE: // Editor.CurLine - текущая линия в редакторе (в дополнении к Count)
		case MCODE_V_EDITORSTATE:   // Editor.State
		case MCODE_V_EDITORLINES:   // Editor.Lines
		case MCODE_V_EDITORCURPOS:  // Editor.CurPos
		case MCODE_V_EDITORREALPOS: // Editor.RealPos
		case MCODE_V_EDITORFILENAME: // Editor.FileName
		case MCODE_V_EDITORSELVALUE: // Editor.SelValue
		{
			Editor *Memo;
			FileEditor *CurEditor = GetActiveEditor(&Memo);

			if (CurEditor || Memo)
			{
				if (CheckCode == MCODE_V_EDITORFILENAME)
				{
					if (!Memo)
					{
						FARString strType;
						CurEditor->GetTypeAndName(strType, tmpStr);
						return api.PushString(tmpStr);
					}
				}
				else if (CheckCode == MCODE_V_EDITORSELVALUE)
				{
					if (Memo) Memo->VMProcess(CheckCode,&tmpStr);
					else CurEditor->VMProcess(CheckCode,&tmpStr);
					return api.PushString(tmpStr);
				}
				else
				{
					if (Memo) return api.PushInteger(Memo->VMProcess(CheckCode));
					else return api.PushInteger(CurEditor->VMProcess(CheckCode));
				}
			}
			return (CheckCode == MCODE_V_EDITORFILENAME || CheckCode == MCODE_V_EDITORSELVALUE) ?
				api.PushString(L"") : api.PushInteger(0);
		}

		case MCODE_V_HELPFILENAME:  // Help.FileName
		case MCODE_V_HELPTOPIC:     // Help.Topic
		case MCODE_V_HELPSELTOPIC:  // Help.SelTopic
		{
			if (GetArea() == MACROAREA_HELP)
			{
				if (auto *frame = FrameManager->GetCurrentFrame())
					frame->VMProcess(CheckCode, &tmpStr, 0);
			}
			return api.PushString(tmpStr);
		}

		case MCODE_V_VIEWERFILENAME: // Viewer.FileName
		case MCODE_V_VIEWERSTATE: // Viewer.State
		{
			if ((GetArea()==MACROAREA_VIEWER || GetArea()==MACROAREA_QVIEWPANEL) &&
				CtrlObject->Plugins.CurViewer && CtrlObject->Plugins.CurViewer->IsVisible())
			{
				if (CheckCode == MCODE_V_VIEWERFILENAME)
				{
					CtrlObject->Plugins.CurViewer->GetFileName(tmpStr);
					return api.PushString(tmpStr);
				}
				else
					return api.PushInteger(CtrlObject->Plugins.CurViewer->VMProcess(MCODE_V_VIEWERSTATE));
			}
			return (CheckCode == MCODE_V_VIEWERFILENAME) ? api.PushString(tmpStr) : api.PushInteger(0);
		}

		//case MCODE_F_BEEP:             not_implemented;
		//case MCODE_F_EDITOR_DELLINE:   implemented_in_lua;
		//case MCODE_F_EDITOR_INSSTR:    implemented_in_lua;
		//case MCODE_F_EDITOR_SETSTR:    implemented_in_lua;
		//case MCODE_F_MENU_SHOW:        implemented_in_lua_partially;

		case MCODE_F_USERMENU:
			return ShowUserMenu(Data->Count, Data->Values);

		case MCODE_F_FAR_GETCONFIG:        return api.fargetconfigFunc();
		case MCODE_F_FAR_SETCONFIG:        return api.farsetconfigFunc();

		case MCODE_F_SETCUSTOMSORTMODE:
			if (Data->Count>=3 && IsNum(Data->Values[0]) && IsNum(Data->Values[1])
					&& Data->Values[2].Type==FMVT_BOOLEAN)
			{
				auto panel = SelectPanel(ToInt(Data->Values[0]));
				if (panel)
				{
					int SortMode = ToInt(Data->Values[1]);
					bool InvertByDefault = Data->Values[2].Boolean != 0;
					sort_order Order = sort_order::first;
					if (Data->Count>=4 && IsNum(Data->Values[3]))
					{
						switch (ToInt(Data->Values[3]))
						{
							default:
							case 0: Order = sort_order::first;   break;
							case 1: Order = sort_order::keep;    break;
							case 2: Order = sort_order::ascend;  break;
							case 3: Order = sort_order::descend; break;
						}
					}
					panel->SetCustomSortMode(SortMode, Order, InvertByDefault);
				}
			}
			break;

		case MCODE_F_CHECKALL:
		{
			bool Result = false;
			if (Data->Count >= 2 && IsNum(Data->Values[0]) && IsNum(Data->Values[1]))
			{
				auto Area = static_cast<FARMACROAREA>(ToInt(Data->Values[0]));
				DWORD Flags = ToInt(Data->Values[1]);
				auto Callback = (Data->Count >= 3 && Data->Values[2].Type == FMVT_POINTER) ?
					reinterpret_cast<FARMACROCALLBACK>(Data->Values[2].Pointer) : nullptr;
				auto CallbackId = (Data->Count >= 4 && Data->Values[3].Type == FMVT_POINTER) ?
					Data->Values[3].Pointer : nullptr;
				Result = CheckAll(Area, Flags) && (!Callback || Callback(CallbackId, AKMFLAGS_NONE));
			}
			return api.PushBoolean(Result);
		}

		case MCODE_F_MACROSETTINGS:
			if (Data->Count>=4 && IsStr(Data->Values[0]) && IsNum(Data->Values[1])
					&& IsStr(Data->Values[2]) && IsStr(Data->Values[3]))
			{
				const auto Key = KeyNameToKey(Data->Values[0].String);
				DWORD Flags = ToInt(Data->Values[1]);
				const auto Src = Data->Values[2].String;
				const auto Descr = Data->Values[3].String;
				if (Key && GetMacroSettings(Key, Flags, Src, Descr))
				{
					api.PushNumber(Flags);
					api.PushString(m_RecCode);
					api.PushString(m_RecDescription);
					return;
				}
			}
			api.PushBoolean(false);
			break;

		case MCODE_F_PLUGIN_CALL:
			if(Data->Count>=2 && Data->Values[0].Type==FMVT_BOOLEAN && IsNum(Data->Values[1]))
			{
				bool SyncCall = (Data->Values[0].Boolean == 0);
				DWORD SysID = ToInt(Data->Values[1]);
				if (CtrlObject->Plugins.FindPlugin(SysID))
				{
					FarMacroValue *Values = Data->Count>2 ? Data->Values+2:nullptr;
					OpenMacroInfo info={sizeof(OpenMacroInfo),Data->Count-2,Values};

					if (SyncCall) m_InternalInput++;

					void *Result = CtrlObject->Plugins.CallPluginFromMacro(SysID, &info);

					if (SyncCall) m_InternalInput--;

					if (IsPointer(Result))
						api.PushPointer(Result);
					else
						api.PushBoolean(Result != nullptr);

					return;
				}
			}
			return api.PushBoolean(false);

		case MCODE_F_PLUGIN_EXIST:       return api.pluginexistFunc();
		case MCODE_F_ABS:                return api.absFunc();
		case MCODE_F_ASC:                return api.ascFunc();
		case MCODE_F_ATOI:               return api.atoiFunc();
		case MCODE_F_CLIP:               return api.clipFunc();
		case MCODE_F_DATE:               return api.dateFunc();
		case MCODE_F_DLG_GETVALUE:       return api.dlggetvalueFunc();
		case MCODE_F_DLG_SETFOCUS:       return api.dlgsetfocusFunc();
		case MCODE_F_EDITOR_POS:
		{
			SCOPED_ACTION(LockOutput)(IsTopMacroOutputDisabled());
			return api.editorposFunc();
		}
		case MCODE_F_EDITOR_SEL:         return api.editorselFunc();
		case MCODE_F_EDITOR_SET:         return api.editorsetFunc();
		case MCODE_F_EDITOR_SETTITLE:    return api.editorsettitleFunc();
		case MCODE_F_EDITOR_UNDO:        return api.editorundoFunc();
		case MCODE_F_FATTR:              return api.fattrFunc();
		case MCODE_F_FEXIST:             return api.fexistFunc();
		case MCODE_F_FLOAT:              return api.floatFunc();
		case MCODE_F_FLOCK:              return api.flockFunc();
		case MCODE_F_FMATCH:             return api.fmatchFunc();
		case MCODE_F_FSPLIT:             return api.fsplitFunc();
		case MCODE_F_INDEX:              return api.indexFunc();
		case MCODE_F_INT:                return api.intFunc();
		case MCODE_F_ITOA:               return api.itowFunc();
		case MCODE_F_KBDLAYOUT:          return api.kbdLayoutFunc();
		case MCODE_F_KEY:                return api.keyFunc();
		case MCODE_F_KEYBAR_SHOW:        return api.keybarshowFunc();
		case MCODE_F_LCASE:              return api.lcaseFunc();
		case MCODE_F_LEN:                return api.lenFunc();
		case MCODE_F_MAX:                return api.maxFunc();
		case MCODE_F_MENU_SHOW:          return api.menushowFunc();
		case MCODE_F_MIN:                return api.minFunc();
		case MCODE_F_MOD:                return api.modFunc();
		case MCODE_F_MSGBOX:             return api.msgBoxFunc();
		case MCODE_F_PANEL_FATTR:        return api.panelfattrFunc();
		case MCODE_F_PANEL_FEXIST:       return api.panelfexistFunc();
		case MCODE_F_PANELITEM:          return api.panelitemFunc();
		case MCODE_F_PANEL_SELECT:       return api.panelselectFunc();
		case MCODE_F_PANEL_SETPATH:      return api.panelsetpathFunc();
		case MCODE_F_PANEL_SETPOS:       return api.panelsetposFunc();
		case MCODE_F_PANEL_SETPOSIDX:    return api.panelsetposidxFunc();
		case MCODE_F_PROMPT:             return api.promptFunc();
		case MCODE_F_REPLACE:            return api.replaceFunc();
		case MCODE_F_RINDEX:             return api.rindexFunc();
		case MCODE_F_SLEEP:              return api.sleepFunc();
		case MCODE_F_STRING:             return api.stringFunc();
		case MCODE_F_STRWRAP:            return api.strwrapFunc();
		case MCODE_F_SUBSTR:             return api.substrFunc();
		case MCODE_F_TESTFOLDER:         return api.testfolderFunc();
		case MCODE_F_TRIM:               return api.trimFunc();
		case MCODE_F_UCASE:              return api.ucaseFunc();
		case MCODE_F_WAITKEY:
		{
			SCOPED_ACTION(LockOutput)(IsTopMacroOutputDisabled());

			++m_WaitKey;
			api.waitkeyFunc();
			--m_WaitKey;
			return;
		}
		case MCODE_F_WINDOW_SCROLL:      return api.windowscrollFunc();
		case MCODE_F_XLAT:               return api.xlatFunc();

		case MCODE_F_BM_ADD:              // N=BM.Add()
		case MCODE_F_BM_CLEAR:            // N=BM.Clear()
		case MCODE_F_BM_NEXT:             // N=BM.Next()
		case MCODE_F_BM_PREV:             // N=BM.Prev()
		case MCODE_F_BM_BACK:             // N=BM.Back()
		case MCODE_F_BM_STAT:             // N=BM.Stat([N])
		case MCODE_F_BM_DEL:              // N=BM.Del([Idx]) - удаляет закладку с указанным индексом (x=1...), 0 - удаляет текущую закладку
		case MCODE_F_BM_GET:              // N=BM.Get(Idx,M) - возвращает координаты строки (M==0) или колонки (M==1) закладки с индексом (Idx=1...)
		case MCODE_F_BM_GOTO:             // N=BM.Goto([n]) - переход на закладку с указанным индексом (0 --> текущую)
		case MCODE_F_BM_PUSH:             // N=BM.Push() - сохранить текущую позицию в виде закладки в конце стека
		case MCODE_F_BM_POP:              // N=BM.Pop() - восстановить текущую позицию из закладки в конце стека и удалить закладку
		{
			auto Params = api.parseParams(2);
			auto& p1 = Params[0];
			auto& p2 = Params[1];

			if (auto f = GetTopModal())
				Ret = f->VMProcess(CheckCode, (void*)(LONG_PTR)p2.getInteger(), p1.getInteger());

			return api.PushInteger(Ret);
		}

		case MCODE_F_MENU_ITEMSTATUS:     // N=Menu.ItemStatus([N])
		case MCODE_F_MENU_GETVALUE:       // S=Menu.GetValue([N])
		case MCODE_F_MENU_GETHOTKEY:      // S=gethotkey([N])
		{
			auto Params = api.parseParams(1);
			const auto ItemPos = Params[0].toInteger() - 1;

			const auto CurArea = GetArea();
			auto TopFrame = GetTopModal();
			auto Out = (CheckCode == MCODE_F_MENU_ITEMSTATUS) ? TVar(-1) : TVar(L"");

			if (TopFrame && (IsMenuArea(CurArea) || CurArea == MACROAREA_DIALOG))
			{
				if (CheckCode == MCODE_F_MENU_GETHOTKEY)
				{
					if (auto Result = TopFrame->VMProcess(CheckCode, nullptr, ItemPos))
					{
						auto HotKey = static_cast<wchar_t>(Result);
						tmpStr.Copy(HotKey);
						Out = tmpStr.CPtr();
					}
				}
				else if (CheckCode == MCODE_F_MENU_GETVALUE)
				{
					FARString NewStr;
					if (TopFrame->VMProcess(CheckCode, &NewStr, ItemPos))
					{
						tmpStr = NewStr;
						HiText2Str(tmpStr, NewStr);
						RemoveExternalSpaces(tmpStr);
						Out = tmpStr.CPtr();
					}
				}
				else // if (CheckCode == MCODE_F_MENU_ITEMSTATUS)
				{
					Out = TopFrame->VMProcess(CheckCode, nullptr, ItemPos);
				}
			}

			return api.PushValue(Out);
		}

		case MCODE_F_MENU_SELECT:      // N=Menu.Select(S[,N[,Dir]])
		case MCODE_F_MENU_CHECKHOTKEY: // N=checkhotkey(S[,N])
		{
			auto Params = api.parseParams(3);
			Ret=-1;
			int64_t tmpDir=0;

			if (CheckCode == MCODE_F_MENU_SELECT)
				tmpDir=Params[2].getInteger();

			int64_t tmpMode=Params[1].getInteger();

			if (CheckCode == MCODE_F_MENU_SELECT)
				tmpMode |= (tmpDir << 8);
			else
			{
				if (tmpMode > 0)
					tmpMode--;
			}

			auto& tmpVar = Params[0];
			auto CurArea = GetArea();

			if (IsMenuArea(CurArea) || CurArea == MACROAREA_DIALOG)
			{
				if (auto f = GetTopModal())
					Ret=f->VMProcess(CheckCode,(void*)tmpVar.toString(),tmpMode);
			}

			return api.PushInteger(Ret);
		}

		case MCODE_F_MENU_FILTER:      // N=Menu.Filter([Action[,Mode]])
		case MCODE_F_MENU_FILTERSTR:   // S=Menu.FilterStr([Action[,S]])
		{
			auto Params = api.parseParams(2);
			bool success=false;
			FARString NewStr;
			TVar& tmpAction(Params[0]);

			TVar tmpVar=Params[1];
			if (tmpAction.isUnknown())
				tmpAction=CheckCode == MCODE_F_MENU_FILTER ? 4 : 0;

			int CurArea = GetArea();

			if (IsMenuArea(CurArea) || CurArea == MACROAREA_DIALOG)
			{
				if (auto *f = GetTopModal())
				{
					if (CheckCode == MCODE_F_MENU_FILTER)
					{
						if (tmpVar.isUnknown())
							tmpVar = -1;
						tmpVar=f->VMProcess(CheckCode,(void*)static_cast<intptr_t>(tmpVar.toInteger()),tmpAction.toInteger());
						success=true;
					}
					else
					{
						if (tmpVar.isString())
							NewStr = tmpVar.toString();
						if (f->VMProcess(CheckCode,&NewStr,tmpAction.toInteger()))
						{
							tmpVar=NewStr.CPtr();
							success=true;
						}
					}
				}
			}

			if (!success)
			{
				if (CheckCode == MCODE_F_MENU_FILTER)
					tmpVar = -1;
				else
					tmpVar = L"";
			}

			return api.PushValue(tmpVar);
		}

		case MCODE_UDLIST_SPLIT:
			return api.udlSplitFunc();

		case MCODE_FAR_GETINFO:
			return api.fargetinfoFunc();
	}
}

/* ------------------------------------------------------------------- */
// S=trim(S[,N])
void FarMacroApi::trimFunc()
{
	auto Params = parseParams(2);
	const auto mode = static_cast<int>(Params[1].asInteger());
	FARString str(Params[0].toString());

	switch (mode)
	{
		case 0: RemoveExternalSpaces(str); break;  // alltrim
		case 1: RemoveLeadingSpaces(str); break;   // ltrim
		case 2: RemoveTrailingSpaces(str); break;  // rtrim
		default: break;
	}
	PushString(str);
}

// S=substr(S,start[,length])
void FarMacroApi::substrFunc()
{
	/*
		TODO: http://bugs.farmanager.com/view.php?id=1480
			если start  >= 0, то вернётся подстрока, начиная со start-символа от начала строки.
			если start  <  0, то вернётся подстрока, начиная со start-символа от конца строки.
			если length >  0, то возвращаемая подстрока будет состоять максимум из length символов исходной строки начиная с start
			если length <  0, то в возвращаемой подстроке будет отсутствовать length символов от конца исходной строки, при том, что она будет начинаться с символа start.
								Или: length - длина того, что берем (если >=0) или отбрасываем (если <0).

			пустая строка возвращается:
				если length = 0
				если ...
	*/
	auto Params = parseParams(3);

	const auto& p = Params[0].toString();
	int start = static_cast<int>(Params[1].asInteger());
	const auto length_str = static_cast<int>(wcslen(p));
	int length = Params[2].isUnknown() ? length_str : static_cast<int>(Params[2].asInteger());

	if (length)
	{
		if (start < 0)
		{
			start=length_str+start;
			if (start < 0)
				start=0;
		}

		if (start >= length_str)
		{
			length=0;
		}
		else
		{
			if (length > 0)
			{
				if (length > length_str - start)
					length = length_str - start;
			}
			else
			{
				length += length_str - start;

				if (length < 0)
				{
					length=0;
				}
			}
		}
	}

	return PushString(length ? FARString(p+start,length).CPtr() : L"");
}

static bool SplitFileName(const wchar_t *lpFullName, FARString &strDest, int nFlags)
{
	enum {
		FLAG_DISK = 0x01,
		FLAG_PATH = 0x02,
		FLAG_NAME = 0x04,
		FLAG_EXT  = 0x08,
	};

	strDest.Clear();

	if (!lpFullName || !*lpFullName)
		return false;

	const wchar_t *s = lpFullName;
	const wchar_t *p = s;
	const wchar_t *es = s + StrLength(s);

	if (p[0] == L'/' && p[1] == L'/')   // share (//server/share)
	{
		p = wcschr(p + 2, L'/');
		if (!p)
			return false; // invalid share (//server)

		p = wcschr(p + 1, L'/');
		if (!p)
			p = es;

		if (nFlags & FLAG_DISK)
			strDest = FARString(s, p - s);
	}
	else if (p[1] == L':')   // drive letter (C:)
	{
		p += 2;
		if (nFlags & FLAG_DISK)
			strDest = FARString(s, p - s);
	}

	s = p;

	if (const wchar_t *slash = wcsrchr(s, L'/'))
	{
		if (nFlags & FLAG_PATH)
			strDest += FARString(s, slash - s + 1);

		s = slash + 1;
	}

	const wchar_t *ext = *s ? wcsrchr(s + 1, L'.') : nullptr;
	if (!ext)
		ext = es;

	if (!strDest.IsEmpty())
		AddEndSlash(strDest);

	if (nFlags & FLAG_NAME)
		strDest += FARString(s, ext - s);

	if (nFlags & FLAG_EXT)
		strDest += ext;

	return true;
}

// S=fsplit(S,N)
void FarMacroApi::fsplitFunc()
{
	auto Params = parseParams(2);
	FARString strPath;
	if (!SplitFileName(Params[0].toString(), strPath, Params[1].asInteger()))
		strPath.Clear();

	return PushString(strPath);
}

// N=atoi(S[,radix])
void FarMacroApi::atoiFunc()
{
	auto Params = parseParams(2);
	wchar_t *endptr;
	int64_t Ret = 0;
	int radix = static_cast<int>(Params[1].toInteger());
	if (radix == 0 || (radix >= 2 && radix <= 36))
	{
		Ret = _wcstoi64(Params[0].toString(), &endptr, radix);
	}
	return PushInteger(Ret);
}

// N=Window.Scroll(Lines[,Axis])
void FarMacroApi::windowscrollFunc()
{
	auto Params = parseParams(2);
	bool Ret = false;

	if (Opt.WindowMode)
	{
		int Lines = static_cast<int>(Params[0].asInteger()), Columns = 0;
		if (Params[1].asInteger())
		{
			Columns=Lines;
			Lines=0;
		}

		if (Console.ScrollWindow(Lines, Columns))
		{
			Ret=true;
		}
	}

	return PushBoolean(Ret);
}

// S=itoa(N[,radix])
void FarMacroApi::itowFunc()
{
	auto Params = parseParams(2);

	if (Params[0].isInteger() || Params[0].isDouble())
	{
		wchar_t value[80];
		int Radix = static_cast<int>(Params[1].toInteger());

		if (Radix < 2 || Radix > 36)
			Radix = 10;

		Params[0]=TVar(_i64tow(Params[0].toInteger(),value,Radix));
	}

	return PushValue(Params[0]);
}

// os::chrono::sleep_for(Nms)
void FarMacroApi::sleepFunc()
{
	const auto Params = parseParams(1);
	const auto Period = Params[0].asInteger();
	int Ret = 0;

	if (Period > 0)
	{
		WINPORT(Sleep)(Period);
		Ret = 1;
	}
	return PushInteger(Ret);
}

// N=KeyBar.Show([N])
void FarMacroApi::keybarshowFunc()
{
	/*
	Mode:
		0 - visible?
			ret: 0 - hide, 1 - show, -1 - KeyBar not found
		1 - show
		2 - hide
		3 - swap
		ret: prev mode or -1 - KeyBar not found
    */
	auto Params = parseParams(1);
	const auto f = GetTopModal();

	PushInteger(f ? f->VMProcess(MCODE_F_KEYBAR_SHOW,nullptr,Params[0].asInteger())-1 : -1);
}

// S=key(V)
void FarMacroApi::keyFunc()
{
	auto Params = parseParams(1);
	FARString strKeyText;

	if (Params[0].isInteger() || Params[0].isDouble())
	{
		if (Params[0].asInteger())
			KeyToText(static_cast<int>(Params[0].asInteger()), strKeyText);
	}
	else
	{
		// Проверим...
		if (mData->Count > 0 && IsStr(mData->Values[0]))
		{
			if (KeyNameToKey(mData->Values[0].String) != KEY_INVALID)
				strKeyText = mData->Values[0].String;
		}
	}

	return PushString(strKeyText);
}

// V=waitkey([N,[T]])
void FarMacroApi::waitkeyFunc()
{
	auto Params = parseParams(2);
	const auto Period = static_cast<long>(Params[0].asInteger());
	const auto Type = static_cast<long>(Params[1].asInteger());
	auto Key = WaitKey(KEY_INVALID, Period, true, false);

	if (!Type)
	{
		FARString strKeyText;

		if (Key != KEY_NONE)
			KeyToText(Key, strKeyText);

		return PushString(strKeyText);
	}

	PushInteger(Key == KEY_NONE ? KEY_INVALID : Key);
}

// n=min(n1,n2)
void FarMacroApi::minFunc()
{
	const auto Params = parseParams(2);

	PushValue(std::min(Params[0], Params[1], [](TVar const& a, TVar const& b)
	{
		if (a.isDouble() || b.isDouble())
			return a.asDouble() < b.asDouble();

		return a.asInteger() < b.asInteger();
	}));
}

// n=max(n1,n2)
void FarMacroApi::maxFunc()
{
	const auto Params = parseParams(2);

	PushValue(std::min(Params[0], Params[1], [](TVar const& a, TVar const& b)
	{
		if (a.isDouble() || b.isDouble())
			return a.asDouble() > b.asDouble();

		return a.asInteger() > b.asInteger();
	}));
}

// n=mod(n1,n2)
void FarMacroApi::modFunc()
{
	auto Params = parseParams(2);
	int64_t v0 = Params[0].getInteger();
	int64_t v1 = Params[1].getInteger();

	if (v1 == 0 || (v0 == INT64_MIN && v1 == -1))
		PushNumber(0);
	else
		PushValue(v0 % v1);
}

// N=index(S1,S2[,Mode])
void FarMacroApi::indexFunc()
{
	auto Params = parseParams(3);
	const wchar_t *s = Params[0].toString();
	const wchar_t *p = Params[1].toString();
	const wchar_t *i = !Params[2].getInteger() ? StrStrI(s,p) : StrStr(s,p);
	PushInteger(i ? i-s : -1);
}

// S=rindex(S1,S2[,Mode])
void FarMacroApi::rindexFunc()
{
	auto Params = parseParams(3);
	const wchar_t *s = Params[0].toString();
	const wchar_t *p = Params[1].toString();
	const wchar_t *i = !Params[2].getInteger() ? RevStrStrI(s,p) : RevStrStr(s,p);
	PushInteger(i ? i-s : -1);
}

// S=date([S])
void FarMacroApi::dateFunc()
{
	auto Params = parseParams(1);

	if (Params[0].isNumericZero())
		Params[0] = L"";

	FARString strTStr;
	MkStrFTime(strTStr, Params[0].toString());
	return PushString(strTStr);
}

// S=xlat(S[,Flags])
/*
  Flags:
  	XLAT_SWITCHKEYBLAYOUT  = 1
		XLAT_SWITCHKEYBBEEP    = 2
		XLAT_USEKEYBLAYOUTNAME = 4
*/
void FarMacroApi::xlatFunc()
{
	auto Params = parseParams(2);
	std::wstring StrParam = Params[0].toString();
	const auto Flags = Params[1].isNumber()
			? (DWORD) Params[1].getInteger()
			: (DWORD) Opt.XLat.Flags;
	::Xlat(StrParam.data(), 0, StrParam.size(), Flags);
	PushString(StrParam);
}

// S=prompt(["Title"[,"Prompt"[,flags[, "Src"[, "History"]]]]])
void FarMacroApi::promptFunc()
{
	auto Params = parseParams(5);
	const auto Flags = static_cast<DWORD>(Params[2].asInteger());

	const wchar_t* title   = Params[0].isString() ? Params[0].toString() : L"";
	const wchar_t* prompt  = Params[1].isString() ? Params[1].toString() : L"";
	const wchar_t* src     = Params[3].isString() ? Params[3].toString() : L"";
	const wchar_t* history = Params[4].isString() ? Params[4].toString() : L"";

	// Mantis#0001743: Возможность отключения истории
	// если не указан history, то принудительно отключаем историю для ЭТОГО prompt()
	const DWORD oldMask = GetHistoryDisableMask();
	if (!history[0])
		SetHistoryDisableMask(oldMask | (1 << HISTORYTYPE_DIALOG));

	FARString strDest;
	if (GetString(title, prompt, history, src, strDest, {}, (Flags & ~FIB_CHECKBOX) | FIB_ENABLEEMPTY))
		PushString(strDest);
	else
		PushBoolean(false);

	if (!history[0])
		SetHistoryDisableMask(oldMask);
}

// N=msgbox(["Title"[,"Text"[,flags]]])
void FarMacroApi::msgBoxFunc()
{
	auto Params = parseParams(3);
	const wchar_t *title = !Params[0].isNumericZero() ? Params[0].toString() : L"";
	const wchar_t *text  = !Params[1].isNumericZero() ? Params[1].toString() : L"";

	auto Flags = (DWORD)Params[2].getInteger();
	Flags &= ~(FMSG_KEEPBACKGROUND | FMSG_ERRORTYPE);
	Flags |= FMSG_ALLINONE;

	if (!HIWORD(Flags) || HIWORD(Flags) > HIWORD(FMSG_MB_RETRYCANCEL))
		Flags = (Flags & 0xFFFF) | FMSG_MB_OK;

	auto Buf = FARString(title) + L"\n" + text;
	auto Items = reinterpret_cast<const wchar_t* const*>(Buf.CPtr());
	PushInteger(1 + FarMessageFn(-1, Flags, nullptr, Items, 0, 0));
}

//S=Menu.Show(Items[,Title[,Flags[,FindOrFilter[,X[,Y]]]]])
//Flags:
//0x001 - BoxType
//0x002 - BoxType
//0x004 - BoxType
//0x008 - возвращаемый результат - индекс или строка
//0x010 - разрешена отметка нескольких пунктов
//0x020 - отсортировать (без учёта регистра)
//0x040 - убирать дублирующиеся пункты
//0x080 - автоматически назначать хоткеи |= VMENU_AUTOHIGHLIGHT
//0x100 - FindOrFilter - найти или отфильтровать
//0x200 - автоматическая нумерация строк
//0x400 - однократное выполнение цикла меню
//0x800 -
void FarMacroApi::menushowFunc()
{
	auto Params = parseParams(6);
	auto& VY = Params[5];
	auto& VX = Params[4];
	auto& VFindOrFilter = Params[3];
	const auto Flags = static_cast<DWORD>(Params[2].asInteger());
	auto& Title = Params[1];

	if (Title.isUnknown())
		Title = L"";

	const auto ReplaceCRLF = [](std::wstring& Str)
	{
		size_t Pos = 0;
		while ((Pos = Str.find(L"\r\n", Pos)) != std::wstring::npos)
		{
			Str.erase(Pos, 1);
			++Pos;
		}
	};

	std::wstring strTitle = Title.toString();
	std::wstring strBottom;
	std::wstring strItems = Params[0].toString();
	ReplaceCRLF(strItems);

	if (strItems.empty() || strItems.back() != L'\n')
		strItems += L'\n';

	TVar Result(-1);
	int BoxType = (Flags & 0x7) ? (Flags & 0x7) - 1 : 3;
	bool bResultAsIndex = (Flags & 0x08) != 0;
	bool bMultiSelect = (Flags & 0x010) != 0;
	bool bSorting = (Flags & 0x20) != 0;
	bool bPacking = (Flags & 0x40) != 0;
	bool bAutohighlight = (Flags & 0x80) != 0;
	bool bSetMenuFilter = (Flags & 0x100) != 0;
	bool bAutoNumbering = (Flags & 0x200) != 0;
	bool bExitAfterNavigate = (Flags & 0x400) != 0;
	int X = -1;
	int Y = -1;
	DWORD MenuFlags = VMENU_WRAPMODE;

	int nLeftShift = 0;
	if (bAutoNumbering)
	{
		for (auto numlines = std::count(strItems.begin(), strItems.end(), L'\n'); numlines; numlines /= 10)
		{
			nLeftShift++;
		}
		nLeftShift += 3;
	}

	if (!VX.isUnknown())
		X = static_cast<int>(VX.toInteger());

	if (!VY.isUnknown())
		Y = static_cast<int>(VY.toInteger());

	if (bAutohighlight)
		MenuFlags |= VMENU_AUTOHIGHLIGHT;

	ReplaceCRLF(strTitle);
	if (const auto PosLF = strTitle.find(L'\n'); PosLF != std::wstring::npos)
	{
		strBottom = strTitle.substr(PosLF + 1);
		strTitle.resize(PosLF);
	}

	struct LocalItem
	{
		DWORD Flags = 0;
		std::wstring Name;
	};

	std::vector<LocalItem> MenuItems;
	size_t CurrentPos = 0;
	for (auto PosLF = strItems.find(L'\n'); PosLF != std::wstring::npos; PosLF = strItems.find(L'\n', CurrentPos))
	{
		LocalItem NewItem;
		const size_t SubstrLen = PosLF - CurrentPos;

		if (SubstrLen > 0)
		{
			NewItem.Name = strItems.substr(CurrentPos, SubstrLen);

			const auto CharToFlag = [](wchar_t c) -> DWORD
			{
				switch (c)
				{
				case L'\x1': return LIF_SEPARATOR;
				case L'\x2': return LIF_CHECKED;
				case L'\x3': return LIF_DISABLE;
				case L'\x4': return LIF_GRAYED;
				default:     return 0;
				}
			};

			const auto NewBegin = std::find_if(NewItem.Name.begin(), NewItem.Name.end(), [&](wchar_t c)
			{
				const DWORD Flag = CharToFlag(c);
				NewItem.Flags |= Flag;
				return !Flag;
			});
			NewItem.Name.erase(NewItem.Name.begin(), NewBegin);
		}

		MenuItems.emplace_back(std::move(NewItem));
		CurrentPos = PosLF + 1;
	}

	if (bSorting)
	{
		const auto IsSeparator = [](const LocalItem& Item)
		{
			return (Item.Flags & LIF_SEPARATOR) != 0;
		};

		const auto Less = [](const LocalItem& a, const LocalItem& b)
		{
			FARString src1(a.Name.c_str()), src2(b.Name.c_str());
			FARString strName1, strName2;
			HiText2Str(strName1, src1);
			HiText2Str(strName2, src2);
			return NumStrCmpI(strName1, strName2) < 0;
		};

		for (auto It = MenuItems.begin(); It != MenuItems.end(); )
		{
			It = std::find_if_not(It, MenuItems.end(), IsSeparator);
			const auto End = std::find_if(It, MenuItems.end(), IsSeparator);
			std::stable_sort(It, End, Less);
			It = End;
		}
	}

	if (bPacking)
	{
		std::unordered_set<std::wstring> Seen;
		std::vector<LocalItem> Packed;
		Packed.reserve(MenuItems.size());

		for (auto& Item : MenuItems)
		{
			if ((Item.Flags & LIF_SEPARATOR) || Seen.insert(Item.Name).second)
				Packed.emplace_back(std::move(Item));
		}

		MenuItems = std::move(Packed);
	}

	if (bAutoNumbering)
	{
		int LineCount = 0;
		FARString strFormatted;

		for (auto& Item : MenuItems)
		{
			if (!(Item.Flags & LIF_SEPARATOR))
			{
				LineCount++;
				strFormatted.Format(L"%*d - %ls", nLeftShift - 3, LineCount, Item.Name.c_str());
				Item.Name = strFormatted.CPtr();
			}
		}
	}

	VMenu Menu(strTitle.c_str(), nullptr, 0, ScrY - 4, MenuFlags);
	Menu.SetBottomTitle(strBottom.c_str());
	Menu.SetPosition(X, Y, 0, 0);
	Menu.SetBoxType(BoxType);

	for (const auto& Item : MenuItems)
	{
		MenuItemEx NewItem;
		NewItem.Flags = Item.Flags;
		NewItem.strName = Item.Name.c_str();
		Menu.AddItem(&NewItem);
	}

	if (!VFindOrFilter.isUnknown() && !bSetMenuFilter)
	{
		if (VFindOrFilter.isInteger() || VFindOrFilter.isDouble())
		{
			const int Pos = static_cast<int>(VFindOrFilter.toInteger());
			if (Pos - 1 >= 0)
				Menu.SetSelectPos(Pos - 1, 1);
			else
				Menu.SetSelectPos(Menu.GetItemCount() + Pos, 1);
		}
		else if (VFindOrFilter.isString())
		{
			Menu.SetSelectPos(std::max(0, Menu.FindItem(0, VFindOrFilter.toString())), 1);
		}
	}

	Menu.Show();

	if (bSetMenuFilter && !VFindOrFilter.isUnknown())
	{
		FARString NewStr = VFindOrFilter.toString();
		Menu.VMProcess(MCODE_F_MENU_FILTERSTR, &NewStr, 1);
	}

	int SelectedPos = Menu.GetSelectPos();
	int PrevSelectedPos = SelectedPos;
	FarKey LastKey = 0;

	while (!Menu.Done())
	{
		const FarKey Key = Menu.ReadInput();
		SelectedPos = Menu.GetSelectPos();
		LastKey = Key;

		switch (Key)
		{
			case KEY_NUMPAD0:
			case KEY_INS:
				if (bMultiSelect)
				{
					if (const auto* Item = Menu.GetItemPtr(SelectedPos); Item && !(Item->Flags & LIF_SEPARATOR))
					{
						Menu.SetCheck(Menu.GetCheck(SelectedPos) ? 0 : 1, SelectedPos);
						Menu.FastShow();
					}
				}
				break;

			case KEY_CTRLADD:
			case KEY_CTRLSUBTRACT:
			case KEY_CTRLMULTIPLY:
				if (bMultiSelect)
				{
					for (int i = 0, Count = Menu.GetItemCount(); i < Count; ++i)
					{
						const auto* Item = Menu.GetItemPtr(i);
						if (!Item || !Item->IsVisible() || (Item->Flags & LIF_SEPARATOR))
							continue;

						if (Key == KEY_CTRLADD || (Key == KEY_CTRLMULTIPLY && !Menu.GetCheck(i)))
							Menu.SetCheck(1, i);
						else
							Menu.SetCheck(0, i);
					}
					Menu.FastShow();
				}
				break;

			case KEY_CTRLA:
			{
				int ItemCount = Menu.GetShowItemCount();
				if (ItemCount > ScrY - 4)
					ItemCount = ScrY - 4;
				Menu.SetMaxHeight(ItemCount);
				Menu.Show();
				break;
			}

			case KEY_BREAK:
				Menu.SetExitCode(-1);
				break;

			default:
				Menu.ProcessInput();
				break;
		}

		SelectedPos = Menu.GetSelectPos();
		if (bExitAfterNavigate && !Menu.Done() && PrevSelectedPos != SelectedPos)
		{
			Menu.SetExitCode(-1);
			break;
		}

		PrevSelectedPos = SelectedPos;
	}

	if (Menu.GetExitCode() >= 0)
	{
		const auto GetItemName = [&](int Index) -> const wchar_t*
		{
			const auto* Item = Menu.GetItemPtr(Index);
			if (!Item)
				return L"";

			const wchar_t* Name = Item->strName.CPtr();
			if (!(Item->Flags & LIF_SEPARATOR) && nLeftShift > 0 && static_cast<int>(wcslen(Name)) >= nLeftShift)
				return Name + nLeftShift;

			return Name;
		};

		SelectedPos = Menu.GetExitCode();
		if (bMultiSelect)
		{
			std::wstring StrResult;

			for (int i = 0, Count = Menu.GetItemCount(); i < Count; ++i)
			{
				if (Menu.GetCheck(i))
				{
					if (bResultAsIndex)
						StrResult += std::to_wstring(i + 1);
					else
						StrResult += GetItemName(i);

					StrResult += L'\n';
				}
			}

			if (!StrResult.empty())
			{
				Result = StrResult.c_str();
			}
			else if (bResultAsIndex)
			{
				Result = std::to_wstring(SelectedPos + 1).c_str();
			}
			else
			{
				Result = GetItemName(SelectedPos);
			}
		}
		else if (!bResultAsIndex)
		{
			Result = GetItemName(SelectedPos);
		}
		else
		{
			Result = SelectedPos + 1;
		}
	}
	else if (bExitAfterNavigate)
	{
		if (LastKey == KEY_ESC || LastKey == KEY_F10 || LastKey == KEY_BREAK)
			Result = -(SelectedPos + 1);
		else
			Result = SelectedPos + 1;
	}
	else if (bResultAsIndex)
	{
		Result = 0;
	}
	else
	{
		Result = L"";
	}

	PushValue(Result);
}

// V=Panel.Select(panelType,Action[,Mode[,Items]])
void FarMacroApi::panelselectFunc()
{
	auto Params = parseParams(4);

	int typePanel  = Params[0].getInt32();
	int Action     = (int)Params[1].getInteger();
	int Mode       = Params[2].getInt32();
	auto& ValItems = Params[3];
	int64_t Result = -1;

	Panel *SelPanel = SelectPanel(typePanel);
	if (SelPanel)
	{
		int64_t Index=-1;
		if (Mode == 1)
		{
			Index=ValItems.getInteger();
			if (!Index)
				Index=SelPanel->GetCurrentPos();
			else
				Index--;
		}

		FARString strStr;
		if (Mode == 2 || Mode == 3)
		{
			strStr=ValItems.s();
			ReplaceStrings(strStr, L"\r", L"\n");
			ReplaceStrings(strStr, L"\n\n", L"\n");
		}

		MacroPanelSelect mps;
		mps.Action      = Action;
		mps.Mode        = Mode;
		mps.Index       = Index;
		mps.Item        = strStr.CPtr();
		Result=SelPanel->VMProcess(MCODE_F_PANEL_SELECT,&mps,0);
	}

	PushInteger(Result < 0 ? 0 : Result);
}

// N=panel.SetPath       (panelType,pathName[,fileName])
void FarMacroApi::panelsetpathFunc()
{
	auto Params = parseParams(3);
	int typePanel     = Params[0].getInt32();
	auto& Val         = Params[1];
	auto& ValFileName = Params[2];
	bool Ret = false;
	Panel *SelPanel = SelectPanel(typePanel);

	if (SelPanel && Val.isString())
	{
		const wchar_t *pathName=Val.s();
		const wchar_t *fileName=ValFileName.isString() ? ValFileName.s() : L"";

		FARString strPath;
		if (apiExpandEnvironmentStrings(pathName, strPath))
			pathName = strPath.CPtr();

		Ret = SelPanel->SetCurDir(pathName, false, false);

		if (Ret)
		{
			//восстановим текущую папку из активной панели.
			CtrlObject->Cp()->ActivePanel->SetCurPath();
			// Need PointToName()?
			if (*fileName)
				SelPanel->GoToFile(fileName);
			//SelPanel->Show();
			// <Mantis#0000289> - грозно, но со вкусом :-)
			//ShellUpdatePanels(SelPanel);
			SelPanel->UpdateIfChanged(UIC_UPDATE_NORMAL);
			FrameManager->RefreshFrame(GetTopModal());
			// </Mantis#0000289>
		}
	}

	PushBoolean(Ret);
}

enum
{
	f_fattr_fs,
	f_pattr_panel,
	f_fexist_fs,
	f_fexist_panel,
};

void FarMacroApi::fattrFuncImpl(int Type)
{
	DWORD FileAttr=INVALID_FILE_ATTRIBUTES;
	long Pos=-1;

	if (Type == f_fattr_fs || Type == f_fexist_fs)
	{
		auto Params = parseParams(1);
		FAR_FIND_DATA_EX FindData;
		if (apiGetFindDataEx(Params[0].toString(), FindData))
			FileAttr = FindData.dwFileAttributes;
	}
	else
	{
		auto Params = parseParams(2);
		int typePanel = Params[0].getInt32();
		const wchar_t *Str = Params[1].toString();

		Panel *SelPanel = SelectPanel(typePanel);
		if (SelPanel)
		{
			if (FindAnyOfChars(Str, L"*?") )
				Pos=SelPanel->FindFirst(Str);
			else
				Pos=SelPanel->FindFile(Str, !FindAnyOfChars(Str, L"/"));

			if (Pos >= 0)
			{
				FARString strFileName;
				SelPanel->GetFileName(strFileName,Pos,FileAttr);
			}
		}
	}

	if (Type == f_fexist_fs)
	{
		return PushBoolean(FileAttr!=INVALID_FILE_ATTRIBUTES);
	}

	if (Type == f_fexist_panel)
		FileAttr=(DWORD)Pos+1;

	auto Ret = (FileAttr == INVALID_FILE_ATTRIBUTES) ? -1 : static_cast<int64_t>(FileAttr);
	PushInteger(Ret);
}

// N=fattr(S)
void FarMacroApi::fattrFunc()
{
	return fattrFuncImpl(f_fattr_fs);
}

// N=fexist(S)
void FarMacroApi::fexistFunc()
{
	return fattrFuncImpl(f_fexist_fs);
}

// N=panel.fattr(S)
void FarMacroApi::panelfattrFunc()
{
	return fattrFuncImpl(f_pattr_panel);
}

// N=panel.fexist(S)
void FarMacroApi::panelfexistFunc()
{
	return fattrFuncImpl(f_fexist_panel);
}

// N=FLock(Nkey,NState)
/*
  Nkey:
     0 - NumLock
     1 - CapsLock
     2 - ScrollLock

  State:
    -1 get state
     0 off
     1 on
     2 flip
*/
void FarMacroApi::flockFunc()
{
	auto Params = parseParams(2);
	int64_t Ret = -1;
	const auto stateFLock = static_cast<int>(Params[1].asInteger());
	auto vkKey = static_cast<unsigned>(Params[0].asInteger());

	switch (vkKey)
	{
		case 0:
			vkKey=VK_NUMLOCK;
			break;
		case 1:
			vkKey=VK_CAPITAL;
			break;
		case 2:
			vkKey=VK_SCROLL;
			break;
		default:
			vkKey=0;
			break;
	}

	if (vkKey)
		Ret=SetFLockState(vkKey,stateFLock);

	PushInteger(Ret);
}

// N=Dlg->SetFocus([ID])
void FarMacroApi::dlgsetfocusFunc()
{
	auto Params = parseParams(1);
	TVar Ret(-1);
	const auto Index = static_cast<unsigned>(Params[0].asInteger()) - 1;

	auto Dlg = dynamic_cast<Dialog*>(FrameManager->GetCurrentFrame());
	if (Dlg && CtrlObject->Macro.GetArea() == MACROAREA_DIALOG)
	{
		Ret = Dlg->VMProcess(MCODE_V_DLGCURPOS);
		if (static_cast<int>(Index) >= 0)
		{
			if (!SendDlgMessage(Dlg, DM_SETFOCUS, Index))
				Ret = 0;
		}
	}
	return PushValue(Ret);
}

int FarMacroApi::get_config_index(const wchar_t *FuncName)
{
	int Index = -1;
	FARString str;

	if (mData->Count) {
		const auto &Val = mData->Values[0];

		if (IsNum(Val)) {
			Index = ToInt(Val) - 1;
			if (Index < 0 || Index >= (int)ConfigOptGetSize()) {
				str.Format(L"%ls: numeric index out of range", FuncName);
				PushError(str);
				return -1;
			}
		}
		else if (IsStr(Val)) {
			Index = ConfigOptGetIndex(Val.String);
		}
	}

	if (Index < 0) {
		str.Format(L"%ls: invalid parameter specification", FuncName);
		PushError(str);
	}

	return Index;
}

// val,type,val0,key,name,saved = Far.GetConfig(Index)
//   where Index may be integer or string (Key.Name)
void FarMacroApi::fargetconfigFunc()
{
	if (mData->Count && IsStr(mData->Values[0]) && !wcscmp(L"#", mData->Values[0].String)) {
		return PushNumber(ConfigOptGetSize());
	}

	int Index = get_config_index(L"GetConfig");
	if (Index < 0)
		return;  // PushError was already called

	GetConfig Data;
	ConfigOptGetValue(Index, Data);

	switch(Data.ValType) {
		case OPT_DWORD:
			PushNumber(Data.dwValue);
			PushString(L"integer");
			PushNumber(Data.dwDefault);
			break;

		case OPT_BOOLEAN:
		case OPT_REALBOOLEAN:
			PushBoolean(Data.dwValue);
			PushString(L"boolean");
			PushBoolean(Data.dwDefault);
			break;

		case OPT_3STATE:
			switch (Data.dwValue % 3) {
				case 0: PushBoolean(0); break;
				case 1: PushBoolean(1); break;
				default: PushNumber(2); break;
			}
			PushString(L"3-state");
			switch (Data.dwDefault % 3) {
				case 0: PushBoolean(0); break;
				case 1: PushBoolean(1); break;
				default: PushNumber(2); break;
			}
			break;

		case OPT_SZ:
			PushString(Data.strValue);
			PushString(L"string");
			PushString(Data.strDefault);
			break;

		case OPT_BINARY:
			PushBinary(Data.binData, Data.binSize);
			PushString(L"binary");
			if (Data.binDefault != nullptr)
				PushBinary(Data.binDefault, Data.binSize);
			else
				PushNil();
			break;
	}

	PushString(Data.KeyName);
	PushString(Data.ValName);
	PushBoolean(Data.SaveType); //### in fact, it's an int
}

static bool _SetConfig(int Index, const FarMacroValue &Value)
{
	GetConfig Data;
	ConfigOptGetValue(Index, Data);

	DWORD dword;

	switch (Data.ValType) {
		case OPT_DWORD:
			if (IsNum(Value)) {
				dword = ToInt(Value);
				return ConfigOptSetInteger(Index, dword);
			}
			return false;

		case OPT_BOOLEAN:
		case OPT_REALBOOLEAN:
			if (IsNum(Value)) dword = ToInt(Value) ? 1 : 0;
			else if (Value.Type == FMVT_BOOLEAN) dword = Value.Boolean ? 1 : 0;
			else if (Value.Type == FMVT_NIL) dword = 0;
			else return false;
			return ConfigOptSetInteger(Index, dword);

		case OPT_3STATE:
			if (IsNum(Value) && ToInt(Value) >= 0) dword = ToInt(Value) % 3;
			else if (Value.Type == FMVT_BOOLEAN) dword = Value.Boolean ? 1 : 0;
			else if (Value.Type == FMVT_NIL) dword = 0;
			else return false;
			return ConfigOptSetInteger(Index, dword);

		case OPT_SZ:
			return IsStr(Value) ?  ConfigOptSetString(Index, Value.String) : false;

		case OPT_BINARY:
			return (Value.Type == FMVT_BINARY) ?
					ConfigOptSetBinary(Index, Value.Binary.Data, Value.Binary.Size) : false;
	}
	return false;
}

// Ok = Far.SetConfig(Index, Value)
//   where Index may be integer or string (Key.Name)
void FarMacroApi::farsetconfigFunc()
{
	int Index = get_config_index(L"SetConfig");
	if (Index < 0)
		return;  // PushError was already called

	bool Res = false;

	if (mData->Count >= 2) {
		Res = _SetConfig(Index, mData->Values[1]);
		if (Res)
			FarAdvControl(0, ACTL_REDRAWALL, nullptr, nullptr);
	}

	PushBoolean(Res);
}

// V=Dlg.GetValue([Pos[,Type]])
void FarMacroApi::dlggetvalueFunc()
{
	auto Params = parseParams(2);
	TVar Ret(-1);
	int Index = (int)Params[0].getInteger() - 1;
	int InfoID = Params[1].getInt32();
	auto Dlg = dynamic_cast<Dialog*>(FrameManager->GetCurrentFrame());

	if (Dlg && CtrlObject->Macro.GetArea() == MACROAREA_DIALOG)
	{
		if (Params[0].isUnknown() || ((Params[0].isInteger() || Params[0].isDouble()) && Index < -1))
			Index = Dlg->GetDlgFocusPos();

		const DialogItemEx *DlgItem = Dlg->GetAllItem();

		if (Index == -1)
		{
			SMALL_RECT Rect;

			if (SendDlgMessage(Dlg, DM_GETDLGRECT, 0, (LONG_PTR)&Rect))
			{
				switch (InfoID)
				{
					case 0: Ret = Dlg->ItemCount(); break;
					case 2: Ret = Rect.Left; break;
					case 3: Ret = Rect.Top; break;
					case 4: Ret = Rect.Right; break;
					case 5: Ret = Rect.Bottom; break;
					case 6: Ret = Dlg->GetDlgFocusPos()+1; break;
				}
			}
		}
		else if (Index >= 0 && Index < Dlg->ItemCount())
		{
			const DialogItemEx &Item = DlgItem[Index];
			const auto *CurListPtr = (Item.Type == DI_COMBOBOX || Item.Type == DI_LISTBOX)
					? Item.ListPtr : nullptr;

			if (!InfoID)
			{
				if (Item.Type == DI_CHECKBOX || Item.Type == DI_RADIOBUTTON)
				{
					InfoID = 7;
				}
				else if (CurListPtr)
				{
					FarListGetItem ListItem {};
					ListItem.ItemIndex = CurListPtr->GetSelectPos();

					if (SendDlgMessage(Dlg, DM_LISTGETITEM, Index, (LONG_PTR)&ListItem))
						Ret = ListItem.Item.Text;
					else
						Ret = L"";

					InfoID = -1;
				}
				else
				{
					InfoID = 10;
				}
			}

			switch (InfoID)
			{
				case 1: Ret = Item.Type;  break;
				case 2: Ret = Item.X1;    break;
				case 3: Ret = Item.Y1;    break;
				case 4: Ret = Item.X2;    break;
				case 5: Ret = Item.Y2;    break;
				case 6: Ret = Item.Focus; break;
				case 7:
				{
					if (Item.Type == DI_CHECKBOX || Item.Type == DI_RADIOBUTTON)
					{
						Ret = Item.Selected;
					}
					else if (CurListPtr)
					{
						Ret = CurListPtr->GetSelectPos()+1;
					}
					else
					{
						Ret = 0;
					}
					break;
				}
				case 8: Ret = (int64_t)Item.Flags; break;
				case 9: Ret = Item.DefaultButton; break;
				case 10:
				{
					Ret=Item.strData.CPtr();
					if (FarIsEdit(Item.Type))
					{
						if (Item.EditPtr)
							Ret = Item.EditPtr->GetStringAddr();
					}
					break;
				}
				case 11:
				{
					if (CurListPtr)
					{
						Ret = CurListPtr->GetItemCount();
					}
					break;
				}
			}
		}
	}

	return PushValue(Ret);
}

// N=Editor.Pos(Op,What[,Where])
// Op: 0 - get, 1 - set
void FarMacroApi::editorposFunc()
{
	auto Params = parseParams(3);
	int64_t Ret = -1;
	int Op    = Params[0].getInt32();
	int What  = Params[1].getInt32();
	int Where = Params[2].getInt32();

	Editor *Memo;
	FileEditor *CurEditor = GetActiveEditor(&Memo);
	if (CurEditor || Memo)
	{
		EditorInfo ei { sizeof(ei) };
		if (CurEditor)
			CurEditor->EditorControl(ECTL_GETINFO, &ei);
		else
			Memo->EditorControl(ECTL_GETINFO, &ei);

		switch (Op)
		{
			case 0: // get
			{
				switch (What)
				{
					case 1: // CurLine
						Ret=ei.CurLine+1;
						break;
					case 2: // CurPos
						Ret=ei.CurPos+1;
						break;
					case 3: // CurTabPos
						Ret=ei.CurTabPos+1;
						break;
					case 4: // TopScreenLine
						Ret=ei.TopScreenLine+1;
						break;
					case 5: // LeftPos
						Ret=ei.LeftPos+1;
						break;
					case 6: // Overtype
						Ret=ei.Overtype;
						break;
				}

				break;
			}
			case 1: // set
			{
				EditorSetPosition esp;
				esp.CurLine=-1;
				esp.CurPos=-1;
				esp.CurTabPos=-1;
				esp.TopScreenLine=-1;
				esp.LeftPos=-1;
				esp.Overtype=-1;

				switch (What)
				{
					case 1: // CurLine
						esp.CurLine=Where-1;

						if (esp.CurLine < 0)
							esp.CurLine=-1;

						break;
					case 2: // CurPos
						esp.CurPos=Where-1;

						if (esp.CurPos < 0)
							esp.CurPos=-1;

						break;
					case 3: // CurTabPos
						esp.CurTabPos=Where-1;

						if (esp.CurTabPos < 0)
							esp.CurTabPos=-1;

						break;
					case 4: // TopScreenLine
						esp.TopScreenLine=Where-1;

						if (esp.TopScreenLine < 0)
							esp.TopScreenLine=-1;

						break;
					case 5: // LeftPos
					{
						int Delta=Where-1-ei.LeftPos;
						esp.LeftPos=Where-1;

						if (esp.LeftPos < 0)
							esp.LeftPos=-1;

						esp.CurPos=ei.CurPos+Delta;
						break;
					}
					case 6: // Overtype
						esp.Overtype=Where;
						break;
				}

				if (CurEditor)
				{
					Ret = CurEditor->EditorControl(ECTL_SETPOSITION, &esp);
					if (Ret)
						CurEditor->EditorControl(ECTL_REDRAW, nullptr);
				}
				else if (Memo)
				{
					Ret = Memo->EditorControl(ECTL_SETPOSITION, &esp);
					if (Ret)
						Memo->EditorControl(ECTL_REDRAW, nullptr);
				}
			}
		}
	}

	PushInteger(Ret);
}

// OldVal=Editor.Set(Idx,Val)
void FarMacroApi::editorsetFunc()
{
	auto Params = parseParams(2);
	int Index = Params[0].getInt32();
	TVar Ret(-1);

	Editor *Memo;
	FileEditor *CurEditor = GetActiveEditor(&Memo);
	if (CurEditor == nullptr)
		return PushValue(Ret);

	long Value = -1;
	bool CanSet = false;

	if (mData->Count > 1 && !Params[1].isUnknown())
	{
		if (Index != 12)
		{
			Value = (long)Params[1].toInteger();
			CanSet = (Value != -1);
		}
		else
			CanSet = IsStr(mData->Values[1]);
	}

	EditorOptions EdOpt;
	CurEditor->GetEditorOptions(EdOpt);

	switch (Index)
	{
		case 0:
			Ret = EdOpt.TabSize;
			EdOpt.TabSize = Value;
			break;
		case 1:
			Ret = EdOpt.ExpandTabs;
			EdOpt.ExpandTabs = Value;
			break;
		case 2:
			Ret = EdOpt.PersistentBlocks;
			EdOpt.PersistentBlocks = Value;
			break;
		case 3:
			Ret = EdOpt.DelRemovesBlocks;
			EdOpt.DelRemovesBlocks = Value;
			break;
		case 4:
			Ret = EdOpt.AutoIndent;
			EdOpt.AutoIndent = Value;
			break;
		case 5:
			Ret = EdOpt.AutoDetectCodePage;
			EdOpt.AutoDetectCodePage = Value;
			break;
		case 6:
			Ret = (int)EdOpt.DefaultCodePage;
			EdOpt.DefaultCodePage = Value;
			break;
		case 7:
			Ret = EdOpt.CursorBeyondEOL;
			EdOpt.CursorBeyondEOL = Value;
			break;
		case 8:
			Ret = EdOpt.BSLikeDel;
			EdOpt.BSLikeDel = Value;
			break;
		case 9:
			Ret = EdOpt.CharCodeBase;
			EdOpt.CharCodeBase = Value;
			break;
		case 10:
			Ret = EdOpt.SavePos;
			EdOpt.SavePos = Value;
			break;
		case 11:
			Ret = EdOpt.SaveShortPos;
			EdOpt.SaveShortPos = Value;
			break;
		case 12:
			Ret = TVar(EdOpt.strWordDiv);
			if (CanSet)
				EdOpt.strWordDiv = mData->Values[1].String;
			break;
		case 14:
			Ret = EdOpt.AllowEmptySpaceAfterEof;
			EdOpt.AllowEmptySpaceAfterEof = Value;
			break;
		case 15:
			Ret = EdOpt.ShowScrollBar;
			EdOpt.ShowScrollBar = Value;
			break;
		case 16:
			Ret = EdOpt.EditOpenedForWrite;
			EdOpt.EditOpenedForWrite = Value;
			break;
		case 17:
			Ret = EdOpt.SearchSelFound;
			EdOpt.SearchSelFound = Value;
			break;
		case 18:
			Ret = EdOpt.SearchRegexp;
			EdOpt.SearchRegexp = Value;
			break;
		case 19:
			Ret = EdOpt.SearchPickUpWord;
			EdOpt.SearchPickUpWord = Value;
			break;
		case 20:
			Ret = EdOpt.ShowWhiteSpace;
			EdOpt.ShowWhiteSpace = Value;
			break;
		default:
			CanSet = false;
			break;
	}

	if (CanSet)
	{
		CurEditor->SetEditorOptions(EdOpt);
		CurEditor->ShowStatus();
	}

	return PushValue(Ret);
}

// V=Clip(N[,V])
void FarMacroApi::clipFunc()
{
	auto Params = parseParams(2);
	auto& Val = Params[1];
	int cmdType = Params[0].getInt32();

	// принудительно второй параметр ставим AS string
	if (cmdType != 5 && Val.isNumericZero())
	{
		Val=L"";
		Val.toString();
	}

	switch (cmdType)
	{
		case 0: // Get from Clipboard, "S" - ignore
		{
			wchar_t *ClipText=PasteFromClipboard();
			if (ClipText)
			{
				TVar varClip(ClipText);
				free(ClipText);
				return PushValue(varClip);
			}
			break;
		}
		case 1: // Put "S" into Clipboard
		{
			return PushInteger(CopyToClipboard(Val.s()));
		}
		case 2: // Add "S" into Clipboard
		{
			Clipboard clip;
			int64_t Ret = 0;

			if (clip.Open())
			{
				FARString strClip;
				if (wchar_t *CopyData = clip.Paste())
				{
					strClip = CopyData;
					free(CopyData);
				}
				strClip += Val.s();
				Ret = clip.Copy(strClip.CPtr());
				clip.Close();
			}
			return PushInteger(Ret);
		}
		case 3: // Copy Win to internal, "S" - ignore
		case 4: // Copy internal to Win, "S" - ignore
		{

			bool OldUseInternalClipboard=Clipboard::SetUseInternalClipboardState((cmdType-3)?true:false);
			TVar varClip(L"");
			wchar_t *ClipText=PasteFromClipboard();

			if (ClipText)
			{
				varClip=ClipText;
				free(ClipText);
			}

			Clipboard::SetUseInternalClipboardState(!Clipboard::GetUseInternalClipboardState());
			int64_t Ret = CopyToClipboard(varClip.s());

			Clipboard::SetUseInternalClipboardState(OldUseInternalClipboard);
			return PushInteger(Ret); // 0!  ???
		}
		case 5: // ClipMode
		{
			// 0 - flip, 1 - виндовый буфер, 2 - внутренний, -1 - что сейчас?
			int Action = Val.getInt32();
			bool prev_mode = Clipboard::GetUseInternalClipboardState();
			if (Action >= 0 && Action <= 2)
			{
				bool mode = false;
				switch (Action)
				{
					case 0: mode=!prev_mode; break;
					case 1: mode=false; break;
					case 2: mode=true;  break;
				}
				Clipboard::SetUseInternalClipboardState(mode);
			}
			return PushInteger(prev_mode ? 2 : 1);
		}
	}

	PushInteger(0);
}

// N=Panel.SetPosIdx(panelType,Idx[,InSelection])
/*
*/
void FarMacroApi::panelsetposidxFunc()
{
	auto Params = parseParams(3);
	int typePanel = Params[0].getInt32();
	long idxItem=(long)Params[1].getInteger();
	int InSelection = Params[2].getInt32();

	Panel *SelPanel = SelectPanel(typePanel);
	int64_t Ret=0;

	if (SelPanel)
	{
		int TypePanel=SelPanel->GetType(); //FILE_PANEL,TREE_PANEL,QVIEW_PANEL,INFO_PANEL

		if (TypePanel == FILE_PANEL || TypePanel ==TREE_PANEL)
		{
			long EndPos=SelPanel->GetFileCount();
			long StartPos=0;
			long idxFoundItem=0;

			if (idxItem) // < 0 || > 0
			{
				EndPos--;
				if ( EndPos >= 0 )
				{
					long Direct=idxItem < 0?-1:1;

					if( Direct < 0 )
						idxItem = -idxItem;
					idxItem--;

					if( Direct < 0 )
					{
						StartPos=EndPos;
						EndPos=0;//InSelection?0:idxItem;
					}
					else
						StartPos=0;//!InSelection?0:idxItem;

					bool found=false;

					for ( long I=StartPos ; ; I+=Direct )
					{
						if (Direct > 0)
						{
							if(I > EndPos)
								break;
						}
						else
						{
							if(I < EndPos)
								break;
						}

						if ( (!InSelection || SelPanel->IsSelected(I)) && SelPanel->FileInFilter(I) )
						{
							if (idxFoundItem == idxItem)
							{
								idxItem=I;
								found=true;
								break;
							}
							idxFoundItem++;
						}
					}

					if (!found)
						idxItem=-1;

					if (idxItem != -1 && SelPanel->GoToFile(idxItem))
					{
						//SelPanel->Show();
						// <Mantis#0000289> - грозно, но со вкусом :-)
						//ShellUpdatePanels(SelPanel);
						SelPanel->UpdateIfChanged(UIC_UPDATE_NORMAL);
						FrameManager->RefreshFrame(GetTopModal());
						// </Mantis#0000289>

						if ( !InSelection )
							Ret = SelPanel->GetCurrentPos()+1;
						else
							Ret = idxFoundItem+1;
					}
				}
			}
			else // = 0 - вернем текущую позицию
			{
				if ( !InSelection )
					Ret = SelPanel->GetCurrentPos()+1;
				else
				{
					long CurPos=SelPanel->GetCurrentPos();
					for ( long I=0 ; I < EndPos ; I++ )
					{
						if ( SelPanel->IsSelected(I) && SelPanel->FileInFilter(I) )
						{
							if (I == CurPos)
							{
								Ret=(int64_t)(idxFoundItem+1);
								break;
							}
							idxFoundItem++;
						}
					}
				}
			}
		}
	}

	PushInteger(Ret);
}

// N=Panel.SetPos(panelType,fileName)
void FarMacroApi::panelsetposFunc()
{
	auto Params = parseParams(2);
	auto& Val = Params[1];
	int typePanel = Params[0].getInt32();
	const wchar_t *fileName = Val.s();

	Panel *SelPanel = SelectPanel(typePanel);
	int64_t Ret=0;

	if (SelPanel)
	{
		int TypePanel=SelPanel->GetType(); //FILE_PANEL,TREE_PANEL,QVIEW_PANEL,INFO_PANEL

		if (TypePanel == FILE_PANEL || TypePanel ==TREE_PANEL)
		{
			// Need PointToName()?
			if (SelPanel->GoToFile(fileName))
			{
				//SelPanel->Show();
				// <Mantis#0000289> - грозно, но со вкусом :-)
				//ShellUpdatePanels(SelPanel);
				SelPanel->UpdateIfChanged(UIC_UPDATE_NORMAL);
				FrameManager->RefreshFrame(GetTopModal());
				// </Mantis#0000289>
				Ret = (int64_t)SelPanel->GetCurrentPos() + 1;
			}
		}
	}

	PushInteger(Ret);
}

// Result=replace(Str,Find,Replace[,Cnt[,Mode]])
/*
Find=="" - return Str
Cnt==0 - return Str
Replace=="" - return Str (с удалением всех подстрок Find)
Str=="" return ""

Mode:
      0 - case insensitive
      1 - case sensitive
*/
void FarMacroApi::replaceFunc()
{
	auto Params = parseParams(5);
	int Mode    = Params[4].getInt32();
	auto& Count = Params[3];
	auto& Repl  = Params[2];
	auto& Find  = Params[1];
	auto& Src   = Params[0];
	// TODO: Здесь нужно проверить в соответствии с УНИХОДОМ!
	int cnt = 0;

	if( StrLength(Find.s()) )
	{
		auto func = Mode ? StrStr : StrStrI;
		if (func(Src.s(), Find.s()) )
			cnt++;
	}

	if (cnt)
	{
		FARString strStr = Src.s();
		cnt = (int)Count.getInteger();

		if (cnt <= 0)
			cnt = -1;

		ReplaceStrings(strStr, Find.s(), Repl.s(), cnt, !Mode);
		PushString(strStr);
	}
	else
		PushString(Src.s());
}

// V=Panel.Item(whichPanel,Index,Property)
void FarMacroApi::panelitemFunc()
{
	auto Params = parseParams(3);
	int whichPanel = Params[0].getInt32();
	const int Index = (int)(Params[1].toInteger()) - 1;
	const int Property = (int)Params[2].toInteger();

	Panel *SelPanel = SelectPanel(whichPanel);
	if (!SelPanel)
		return PushInteger(0);

	if (auto treeList = dynamic_cast<TreeList*>(SelPanel))
	{
		if (Property == 0 || Property == 1)
		{
			if (const TreeItem *treeItem = treeList->GetItem(Index))
				return PushString(treeItem->strName);
		}
		return PushInteger(0);
	}

	else if (auto fileList = dynamic_cast<FileList*>(SelPanel))
	{
		const FileListItem *filelistItem = fileList->GetItem(Index);

		if (filelistItem == nullptr)
			return PushInteger(0);

		const auto FormatDate = [&] (const FILETIME &ft)
		{
			FARString strDate, strTime;
			ConvertDate(ft, strDate, strTime, 8, 1, true);
			strDate += L" ";
			strDate += strTime;
			PushString(strDate);
		};

		switch (Property)
		{
			case 0:  // Name
			case 1:  // ShortName obsolete, use Name
				return PushString(filelistItem->strName);

			case 2:  // FileAttr
				return PushInteger(filelistItem->FileAttr);

			case 3:  // CreationTime
				return FormatDate(filelistItem->CreationTime);

			case 4:  // AccessTime
				return FormatDate(filelistItem->AccessTime);

			case 5:  // WriteTime
				return FormatDate(filelistItem->WriteTime);

			case 6:  // FileSize
				return PushInteger(filelistItem->FileSize);

			case 7:  // PhysicalSize
				return PushInteger(filelistItem->PhysicalSize);

			case 8:  // Selected
				return PushBoolean(filelistItem->Selected);

			case 9:  // NumberOfLinks
				return PushInteger(filelistItem->NumberOfLinks);

			case 10:  // SortGroup
				return PushInteger(filelistItem->SortGroup);

			case 11:  // DizText
				fileList->ReadDiz();
				return PushString(filelistItem->DizText);

			case 12:  // Owner
				return PushString(filelistItem->strOwner);

			case 13:  // CRC32
				return PushInteger(filelistItem->CRC32);

			case 14:  // Position
				return PushInteger(filelistItem->Position);

			case 15:  // CreationTime (FILETIME)
				return PushInteger((int64_t)FileTimeToUI64(&filelistItem->CreationTime));

			case 16:  // AccessTime (FILETIME)
				return PushInteger((int64_t)FileTimeToUI64(&filelistItem->AccessTime));

			case 17:  // WriteTime (FILETIME)
				return PushInteger((int64_t)FileTimeToUI64(&filelistItem->WriteTime));

			case 18: // NumberOfStreams (deprecated)
				return PushInteger((filelistItem->FileAttr & FILE_ATTRIBUTE_DIRECTORY) ? 0 : 1);

			case 19: // StreamsSize (deprecated)
				return PushInteger(0);

			case 20:  // ChangeTime
				return FormatDate(filelistItem->ChangeTime);

			case 21:  // ChangeTime (FILETIME)
				return PushInteger((int64_t)FileTimeToUI64(&filelistItem->ChangeTime));

			default:
				return PushInteger(0);
		}
	}

	return PushInteger(0);
}

// N=len(V)
void FarMacroApi::lenFunc()
{
	auto Params = parseParams(1);
	PushInteger(StrLength(Params[0].toString()));
}

void FarMacroApi::ucaseFunc()
{
	auto Params = parseParams(1);
	std::wstring Val = Params[0].toString();
	StrUpper(Val.data());
	PushString(Val);
}

void FarMacroApi::lcaseFunc()
{
	auto Params = parseParams(1);
	std::wstring Val = Params[0].toString();
	StrLower(Val.data());
	PushString(Val);
}

void FarMacroApi::stringFunc()
{
	auto Params = parseParams(1);
	auto& Val = Params[0];
	Val.toString();
	PushValue(Val);
}

// S=StrWrap(Text,Width[,Break[,Flags]])
void FarMacroApi::strwrapFunc()
{
	auto Params = parseParams(3);
	auto& Text = Params[0];
	const int Width = (int)Params[1].asInteger();
	const auto& Break = Params[2];

	const wchar_t* pBreak = (Break.isString() && *Break.s()) ? Break.s() : L"\n";
	FARString strDest;
	FarFormatText(Text.toString(), Width,strDest, pBreak, FFTM_BREAKLONGWORD);
	PushString(strDest);
}

void FarMacroApi::intFunc()
{
	auto Params = parseParams(1);
	auto& Val = Params[0];
	Val.toInteger();
	PushValue(Val);
}

void FarMacroApi::floatFunc()
{
	auto Params = parseParams(1);
	auto& Val = Params[0];
	Val.toDouble();
	PushValue(Val);
}

void FarMacroApi::absFunc()
{
	auto Params = parseParams(1);

	TVar Result;

	switch(Params[0].type())
	{
	case vtInteger:
		{
			auto i = Params[0].asInteger();
			if (i == INT64_MIN)
				Result = 0;
			else if (i < 0)
				Result = -i;
			else
				Result = Params[0];
		}
		break;

	case vtDouble:
		{
			auto d = Params[0].asDouble();
			if (d < 0)
				Result = -d;
			else
				Result = Params[0];
		}
		break;

	default:
		break;
	}

	PushValue(Result);
}

void FarMacroApi::ascFunc()
{
	auto Params = parseParams(1);
	const auto& Var = Params[0];
	PushInteger(Var.isString() ? *Var.s() : 0);
}

// N=FMatch(S,Mask)
void FarMacroApi::fmatchFunc()
{
	auto Params = parseParams(2);
	auto& Mask(Params[1]);
	auto& S(Params[0]);
	CFileMask FileMask;

	int64_t Ret = FileMask.Set(Mask.toString(), FMF_SILENT) ?
		FileMask.Compare(S.toString(), false) : -1;

	PushInteger(Ret);
}

// V=Editor.Sel(Action[,Opt])
void FarMacroApi::editorselFunc()
{
	/*
	 MCODE_F_EDITOR_SEL
	  Action: 0 = Get Param
	              Opt:  0 = return FirstLine
	                    1 = return FirstPos
	                    2 = return LastLine
	                    3 = return LastPos
	                    4 = return block type (0=nothing 1=stream, 2=column)
	              return: 0 = failure, 1... request value

	          1 = Set Pos
	              Opt:  0 = begin block (FirstLine & FirstPos)
	                    1 = end block (LastLine & LastPos)
	              return: 0 = failure, 1 = success

	          2 = Set Stream Selection Edge
	              Opt:  0 = selection start
	                    1 = selection finish
	              return: 0 = failure, 1 = success

	          3 = Set Column Selection Edge
	              Opt:  0 = selection start
	                    1 = selection finish
	              return: 0 = failure, 1 = success
	          4 = Unmark selected block
	              Opt: ignore
	              return 1
	*/
	auto Params = parseParams(2);
	TVar Ret = 0;
	auto& Opt = Params[1];
	auto& Action = Params[0];
	int Mode=CtrlObject->Macro.GetArea();
	Frame* CurFrame=FrameManager->GetCurrentFrame();
	int NeedType = Mode == MACROAREA_EDITOR ? MODALTYPE_EDITOR :
		Mode == MACROAREA_VIEWER ? MODALTYPE_VIEWER :
		Mode == MACROAREA_DIALOG ? MODALTYPE_DIALOG : MODALTYPE_PANELS; // MACROAREA_SHELL?

	if (CurFrame && CurFrame->GetType() == NeedType)
	{
		if (Mode==MACROAREA_SHELL && CtrlObject->CmdLine && CtrlObject->CmdLine->IsVisible())
			Ret = CtrlObject->CmdLine->VMProcess(MCODE_F_EDITOR_SEL, (void*)Action.toInteger(), Opt.getInteger());
		else
			Ret = CurFrame->VMProcess(MCODE_F_EDITOR_SEL, (void*)Action.toInteger(), Opt.getInteger());
	}

	PushValue(Ret);
}

// V=Editor.Undo(N)
void FarMacroApi::editorundoFunc()
{
	auto Params = parseParams(1);
	auto& Action = Params[0];
	TVar Ret = 0;

	Editor *Memo;
	FileEditor *CurEditor = GetActiveEditor(&Memo);
	if (CurEditor || Memo)
	{
		EditorUndoRedo eur;
		eur.Command = (int)Action.toInteger();
		if (CurEditor)
			Ret = CurEditor->EditorControl(ECTL_UNDOREDO, &eur);
		else
			Ret = Memo->EditorControl(ECTL_UNDOREDO, &eur);
	}

	PushInteger(Ret.i() ? 1:0);
}

// N=Editor.SetTitle([Title])
void FarMacroApi::editorsettitleFunc()
{
	auto Params = parseParams(1);
	auto& Title = Params[0];
	TVar Ret = 0;

	Editor *Memo;
	FileEditor *CurEditor = GetActiveEditor(&Memo);
	if (CurEditor)
	{
		if (Title.isNumericZero())
		{
			Title = L"";
			Title.toString();
		}
		Ret=CurEditor->EditorControl(ECTL_SETTITLE,(void*)Title.s());
	}

	PushInteger(Ret.i() ? 1:0);
}

// N=Plugin.Exist(SysId)
void FarMacroApi::pluginexistFunc()
{
	PushBoolean(mData->Count && IsNum(mData->Values[0])
			&& CtrlObject->Plugins.FindPlugin(ToInt(mData->Values[0])));
}

// N=testfolder(S)
/*
возвращает одно состояний тестируемого каталога:

TSTFLD_NOTFOUND   (2) - нет такого
TSTFLD_NOTEMPTY   (1) - не пусто
TSTFLD_EMPTY      (0) - пусто
TSTFLD_NOTACCESS (-1) - нет доступа
TSTFLD_ERROR     (-2) - ошибка (кривые параметры или нехватило памяти для выделения промежуточных буферов)
*/
void FarMacroApi::testfolderFunc()
{
	auto Params = parseParams(1);
	auto& tmpVar = Params[0];
	int64_t Ret=TSTFLD_ERROR;

	if (tmpVar.isString())
	{
		Ret=TestFolder(tmpVar.s());
		switch(Ret) // перекодируем в значения MacroAPI Far3
		{
			case 0: Ret=1; break;
			case 1: Ret=2; break;
			case 2: Ret=0; break;
		}
	}
	PushInteger(Ret);
}

/*
Res=kbdLayout([N])

Параметр N:
а) конкретика: 0x0409 или 0x0419 или...
б) 1 - следующую системную (по кругу)
в) -1 - предыдущую системную (по кругу)
г) 0 или не указан - вернуть текущую раскладку.

Возвращает предыдущую раскладку (для N=0 текущую)
*/
// N=kbdLayout([N])
void FarMacroApi::kbdLayoutFunc()
{
	//auto Params = parseParams(1);
	//DWORD dwLayout = (DWORD)Params[0].getInteger();

	//BOOL Ret=TRUE;
	//HKL  RetLayout=(HKL)0; //Layout=(HKL)0,

	//PushValue(Ret ? TVar(static_cast<INT64>(reinterpret_cast<INT_PTR>(RetLayout))) : 0);
	PushInteger(0);
}

//### temporary function, for test only
void FarMacroApi::udlSplitFunc()
{
	auto Params = parseParams(3);
	auto Subj = Params[0].toString();
	auto Separ = Params[1].toString();
	auto Flags = (unsigned)Params[2].getInteger();

	UserDefinedList udl(Flags, Separ);
	if (udl.Set(Subj) && udl.Size()) {
		std::vector<FarMacroValue> Values;
		Values.reserve(udl.Size());
		for (size_t i=0; i < udl.Size(); i++) {
			Values.emplace_back(udl.Get(i));
		}
		PushArray(Values.data(), Values.size());
	}
	else {
		PushBoolean(false);
	}
}

void FarMacroApi::fargetinfoFunc()
{
	PushTable();
	SetField("Build", FAR_BUILD);
	SetField("Platform", FAR_PLATFORM);
	SetField("MainLang", Opt.strLanguage);
	SetField("HelpLang", Opt.strHelpLanguage);
	SetField("ConsoleColorPalette", WINPORT(GetConsoleColorPalette)(NULL));

	std::vector<FarMacroValue> values;
	const char *mbStr;
	for (int i=-1; (mbStr = WinPortBackendInfo(i)); i++) {
		values.emplace_back(mbStr);
	}
	SetField("WinPortBackEnd", FarMacroValue(values.data(), values.size()));

	FARString Str;
#if defined (__clang__)
	Str.Format(L"Clang, version %d.%d.%d", __clang_major__, __clang_minor__, __clang_patchlevel__);
#elif defined (__INTEL_COMPILER)
	Str.Format(L"Intel C++ Compiler, version %d.%d.%d",
		__INTEL_COMPILER / 100, __INTEL_COMPILER % 100, __INTEL_COMPILER_UPDATE);
#elif defined (__GNUC__)
	Str.Format(L"GCC, version %d.%d.%d", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
#endif
	SetField("Compiler", Str);
}
