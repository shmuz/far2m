#pragma once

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

#include <farplug-wide.h>
#include "language.hpp"
#include "bitflags.hpp"
#include "FARString.hpp"
#include <string>
#include <utility>

enum
{
	SYSID_FAR               = 0,
	SYSID_PRINTMANAGER      = 0x6E614D50,
	SYSID_NETWORK           = 0x5774654E,
	SYSID_LUAMACRO          = 0x4EBBEFC8,
	SYSID_COLORER           = 0xD2F36B62,
};

typedef void (WINAPI *PLUGINGETGLOBALINFOW)(GlobalInfo *gi);

class PluginActivity;
class PluginManager;

class Plugin
{
	friend class PluginManager;

	void *m_hModule = nullptr;
	void *GetModulePFN(const char *fn);

protected:
	PLUGINGETGLOBALINFOW pGetGlobalInfoW = nullptr;

	PluginManager *m_owner; //BUGBUG

	FARString m_strModuleName;
	std::string m_strSettingsName;
	std::string m_strModuleID;

	BitFlags WorkFlags{};      // рабочие флаги текущего плагина

	bool m_Loaded = false;
	size_t m_Activity = 0;
	bool m_PendingRemove = false;

	/* $ 21.09.2000 SVS
	   поле - системный идентификатор плагина
	   Плагин должен сам задавать, например для
	   Network      = 0x5774654E (NetW)
	   PrintManager = 0x6E614D50 (PMan)  SYSID_PRINTMANAGER
	*/
	DWORD SysID = SYSID_FAR;

	FARString strTitle;
	FARString strDescription;
	FARString strAuthor;
	VersionInfo m_MinFarVersion{};
	VersionInfo m_PlugVersion{};
	bool bUseMenuGuids = false;

	Language Lang;

	bool OpenModule();
	void CloseModule();
	bool GetGlobalInfo();

	template <class TFN>
		void GetModuleFN(TFN &fn, const char *api)
	{
		fn = (TFN)GetModulePFN(api);
	}

	template <typename T, typename Obj>
		void load_ptr(Obj& kfh, const char* key, T& func_ptr)
	{
		func_ptr = reinterpret_cast<T>(static_cast<uintptr_t>(kfh.GetUInt(key, 0)));
	}

public:
	Plugin(PluginManager *owner,
		const FARString &strModuleName,
		const std::string &settingsName,
		const std::string &moduleID);

	virtual ~Plugin();

	virtual bool  CheckWorkFlags(DWORD flags) = 0;
	virtual void  CloseLang() = 0;
	virtual const FARString& GetModuleName() const = 0;
	virtual const char* GetSettingsName() = 0;
	virtual DWORD GetWorkFlags() = 0;
	virtual bool  InitLang(const wchar_t *Path) = 0;
	virtual bool  IsOemPlugin() = 0;
	virtual bool  IsPanelPlugin() = 0;
	virtual bool  Load() = 0;
	virtual bool  LoadFromCache() = 0;
	virtual bool  SaveToCache() = 0;
	virtual int   Unload(bool bExitFAR) = 0;

	virtual bool HasAnalyse() = 0;
	virtual bool HasCloseAnalyse() = 0;
	virtual bool HasClosePlugin() = 0;
	virtual bool HasCompare() = 0;
	virtual bool HasConfigure() = 0;
	virtual bool HasConfigureV3() = 0;
	virtual bool HasDeleteFiles() = 0;
	virtual bool HasExitFAR() = 0;
	virtual bool HasFreeCustomData() = 0;
	virtual bool HasFreeFindData() = 0;
	virtual bool HasFreeVirtualFindData() = 0;
	virtual bool HasGetCustomData() = 0;
	virtual bool HasGetFiles() = 0;
	virtual bool HasGetFindData() = 0;
	virtual bool HasGetLinkTarget() = 0;
	virtual bool HasGetOpenPluginInfo() = 0;
	virtual bool HasGetPluginInfo() = 0;
	virtual bool HasGetVirtualFindData() = 0;
	virtual bool HasMakeDirectory() = 0;
	virtual bool HasMayExitFAR() = 0;
	virtual bool HasOpenFilePlugin() = 0;
	virtual bool HasOpenPlugin() = 0;
	virtual bool HasProcessConsoleInput() = 0;
	virtual bool HasProcessDialogEvent() = 0;
	virtual bool HasProcessEditorEvent() = 0;
	virtual bool HasProcessEditorEventV3() = 0;
	virtual bool HasProcessEditorInput() = 0;
	virtual bool HasProcessEvent() = 0;
	virtual bool HasProcessHostFile() = 0;
	virtual bool HasProcessKey() = 0;
	virtual bool HasProcessSynchroEvent() = 0;
	virtual bool HasProcessViewerEvent() = 0;
	virtual bool HasPutFiles() = 0;
	virtual bool HasSetDirectory() = 0;
	virtual bool HasSetFindList() = 0;
	virtual bool HasSetStartupInfo() = 0;

	virtual HANDLE Analyse(const AnalyseInfo *Info) = 0;
	virtual void   CloseAnalyse(const CloseAnalyseInfo *Info) = 0;
	virtual void   ClosePanel(HANDLE hPanel) = 0;
	virtual int    Compare(HANDLE hPanel, const PluginPanelItem *Item1, const PluginPanelItem *Item2, DWORD Mode) = 0;
	virtual int    Configure(int MenuItem) = 0;
	virtual int    ConfigureV3(const ConfigureInfo *Info) = 0;
	virtual int    DeleteFiles(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber, OPERATION_MODES OpMode) = 0;
	virtual void   ExitFAR() = 0;
	virtual void   FreeCustomData(wchar_t *CustomData) = 0;
	virtual void   FreeFindData(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber) = 0;
	virtual void   FreeVirtualFindData(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber) = 0;
	virtual int    GetCustomData(const wchar_t *FilePath, wchar_t **CustomData) = 0;
	virtual int    GetFiles(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber, bool Move, const wchar_t **DestPath, OPERATION_MODES OpMode) = 0;
	virtual int    GetFindData(HANDLE hPanel, PluginPanelItem **pPanelItem, int *pItemsNumber, OPERATION_MODES OpMode) = 0;
	virtual bool   GetLinkTarget(HANDLE hPanel, PluginPanelItem *PanelItem, FARString &result, OPERATION_MODES OpMode) = 0;
	virtual void   GetOpenPluginInfo(HANDLE hPanel, OpenPluginInfo *Info) = 0;
	virtual bool   GetPluginInfo(PluginInfo *pi) = 0;
	virtual int    GetVirtualFindData(HANDLE hPanel, PluginPanelItem **pPanelItem, int *pItemsNumber, const wchar_t *Path) = 0;
	virtual int    MakeDirectory(HANDLE hPanel, const wchar_t **Name, OPERATION_MODES OpMode) = 0;
	virtual bool   MayExitFAR() = 0;
	virtual HANDLE OpenFilePlugin(const wchar_t *Name, const unsigned char *Data, int DataSize, OPERATION_MODES OpMode) = 0;
	virtual HANDLE OpenPlugin(int OpenFrom, const void *Item) = 0;
	virtual int    ProcessConsoleInput(INPUT_RECORD *D) = 0;
	virtual int    ProcessDialogEvent(int Event, void *Param) = 0;
	virtual int    ProcessEditorEvent(int Event, void *Param) = 0;
	virtual int    ProcessEditorEventV3(const ProcessEditorEventInfo *Info) = 0;
	virtual int    ProcessEditorInput(const INPUT_RECORD *D) = 0;
	virtual int    ProcessEvent(HANDLE hPanel, int Event, void *Param) = 0;
	virtual int    ProcessHostFile(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber, OPERATION_MODES OpMode) = 0;
	virtual int    ProcessKey(HANDLE hPanel, int Key, unsigned int dwControlState) = 0;
	virtual int    ProcessSynchroEvent(int Event, void *Param) = 0;
	virtual int    ProcessViewerEvent(int Event, void *Param) = 0;
	virtual int    PutFiles(HANDLE hPanel, PluginPanelItem *PanelItem, int ItemsNumber, bool Move, OPERATION_MODES OpMode) = 0;
	virtual int    SetDirectory(HANDLE hPanel, const wchar_t *Dir, OPERATION_MODES OpMode) = 0;
	virtual int    SetFindList(HANDLE hPanel, const PluginPanelItem *PanelItem, int ItemsNumber) = 0;
	virtual bool   SetStartupInfo() = 0;

	const wchar_t *GetTitle() const { return strTitle.CPtr(); }
	DWORD GetSysID() const { return SysID; }
	bool IsLoaded() const { return m_hModule != nullptr; }
	bool IsLuamacro() const { return SysID == SYSID_LUAMACRO; }
	bool UseMenuGuids() const { return bUseMenuGuids; }
	void IncActivity() { ++m_Activity; }
	void DecActivity() { --m_Activity; }
	size_t GetActivity() const { return m_Activity; }
	PluginActivity KeepActivity();
	void SetPendingRemove() { m_PendingRemove = true; }
	bool IsPendingRemove() const { return m_PendingRemove; }
	bool CheckMinFarVersion();
};

class PluginActivity
{
	Plugin *m_Plugin = nullptr;

public:
	PluginActivity() = default;
	explicit PluginActivity(Plugin *p) : m_Plugin(p)
	{
		if (m_Plugin)
			m_Plugin->IncActivity();
	}
	PluginActivity(const PluginActivity &other) : m_Plugin(other.m_Plugin)
	{
		if (m_Plugin)
			m_Plugin->IncActivity();
	}
	PluginActivity(PluginActivity &&other) noexcept : m_Plugin(other.m_Plugin)
	{
		other.m_Plugin = nullptr;
	}
	~PluginActivity()
	{
		if (m_Plugin)
			m_Plugin->DecActivity();
	}
	PluginActivity& operator=(PluginActivity other) noexcept
	{
		std::swap(m_Plugin, other.m_Plugin);
		return *this;
	}
};

inline PluginActivity Plugin::KeepActivity() { return PluginActivity(this); }

enum ExceptFunctionsType
{
	EXCEPT_KERNEL = -1,
	EXCEPT_ANALYSE,
	EXCEPT_CLOSEANALYSE,
	EXCEPT_CLOSEPLUGIN,
	EXCEPT_COMPARE,
	EXCEPT_CONFIGURE,
	EXCEPT_CONFIGUREV3,
	EXCEPT_DELETEFILES,
	EXCEPT_EXITFAR,
	EXCEPT_FREECUSTOMDATA,
	EXCEPT_FREEFINDDATA,
	EXCEPT_FREEVIRTUALFINDDATA,
	EXCEPT_GETCUSTOMDATA,
	EXCEPT_GETFILES,
	EXCEPT_GETFINDDATA,
	EXCEPT_GETGLOBALINFO,
	EXCEPT_GETLINKTARGET,
	EXCEPT_GETOPENPLUGININFO,
	EXCEPT_GETPLUGININFO,
	EXCEPT_GETVIRTUALFINDDATA,
	EXCEPT_MAKEDIRECTORY,
	EXCEPT_MAYEXITFAR,
	EXCEPT_MINFARVERSION,
	EXCEPT_OPENFILEPLUGIN,
	EXCEPT_OPENPLUGIN,
	EXCEPT_PROCESSCONSOLEINPUT,
	EXCEPT_PROCESSDIALOGEVENT,
	EXCEPT_PROCESSEDITOREVENT,
	EXCEPT_PROCESSEDITOREVENTV3,
	EXCEPT_PROCESSEDITORINPUT,
	EXCEPT_PROCESSEVENT,
	EXCEPT_PROCESSHOSTFILE,
	EXCEPT_PROCESSKEY,
	EXCEPT_PROCESSSYNCHROEVENT,
	EXCEPT_PROCESSVIEWEREVENT,
	EXCEPT_PROCESSVIEWERINPUT,
	EXCEPT_PUTFILES,
	EXCEPT_SETDIRECTORY,
	EXCEPT_SETFINDLIST,
	EXCEPT_SETSTARTUPINFO,
};

struct ExecuteStruct
{
	ExceptFunctionsType id;
	union
	{
		INT_PTR nResult;
		HANDLE hResult;
		BOOL bResult;
	};

	union
	{
		INT_PTR nDefaultResult;
		HANDLE hDefaultResult;
		BOOL bDefaultResult;
	};

	ExecuteStruct(ExceptFunctionsType ID) : id(ID), nResult(0), nDefaultResult(0) {}
};

#define EXECUTE_FUNCTION(function, es) \
	{ \
		auto _activity = KeepActivity(); \
		function; \
	}

#define EXECUTE_FUNCTION_EX(function, es) \
	{ \
		auto _activity = KeepActivity(); \
		es.nResult = (INT_PTR)function; \
	}

#define EXECUTE_FUNCTION_BOOL(function, es) \
	{ \
		auto _activity = KeepActivity(); \
		es.bResult = (BOOL)function; \
	}
