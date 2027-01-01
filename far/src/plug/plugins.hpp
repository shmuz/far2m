#pragma once

/*
plugins.hpp

Работа с плагинами (низкий уровень, кое-что повыше в flplugin.cpp)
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

#include "bitflags.hpp"
#include <farplug-wide.h>
#include "plclass.hpp"
#include "PluginA.hpp"
#include "PluginW.hpp"
#include <string>
#include <list>
#include <map>
#include <unordered_map>
#include <mutex>

extern const char *FmtDiskMenuStringD;
extern const char *FmtPluginMenuStringD;
extern const char *FmtPluginConfigStringD;
extern const char *FmtDiskMenuGuidD;
extern const char *FmtPluginMenuGuidD;
extern const char *FmtPluginConfigGuidD;


class SaveScreen;
class Editor;
class FileEditor;
class Viewer;
class Panel;
struct FileListItem;

enum
{
	PLUGIN_FARGETFILE,
	PLUGIN_FARGETFILES,
	PLUGIN_FARPUTFILES,
	PLUGIN_FARDELETEFILES,
	PLUGIN_FARMAKEDIRECTORY,
	PLUGIN_FAROTHER
};

// флаги для поля Plugin.WorkFlags
enum PLUGINITEMWORKFLAGS
{
	PIWF_CACHED        = 0x00000001, // кешируется
	PIWF_PRELOADED     = 0x00000002, //
	PIWF_DONTLOADAGAIN = 0x00000004, // не загружать плагин снова, ставится в
	//   результате проверки требуемой версии фара
};

// флаги для поля PluginManager.Flags
enum PLUGINSETFLAGS
{
	PSIF_ENTERTOOPENPLUGIN        = 0x00000001, // ввалились в плагин OpenPlugin
	PSIF_DIALOG                   = 0x00000002, // была бадяга с диалогом
	PSIF_PLUGINSLOADED            = 0x80000000, // плагины загружены
};

enum OPENFILEPLUGINTYPE
{
	OFP_NORMAL,
	OFP_ALTERNATIVE,
	OFP_SEARCH,
	OFP_SHORTCUT,
	OFP_CREATE,
	OFP_EXTRACT,
	OFP_COMMANDS,
};

struct PanelHandle
{
	HANDLE hPanel;
	Plugin *pPlugin;
	unsigned int RefCnt;
	PluginActivity Activity;

	PanelHandle() : hPanel(nullptr), pPlugin(nullptr), RefCnt(1) {}
	PanelHandle(HANDLE panel, Plugin *plugin)
		: hPanel(panel), pPlugin(plugin), RefCnt(1),
		  Activity(plugin ? plugin->KeepActivity() : PluginActivity()) {}

	void RetainPanel() { ++RefCnt; }
};

typedef PanelHandle * PHPTR;

// параметры вызова макрофункций Plugin.Menu и т.п.
enum CALLPLUGINFLAGS
{
	CPT_MENU,
	CPT_CONFIGURE,
	CPT_CMDLINE,
};

enum MENUTYPE
{
	MTYPE_COMMANDSMENU,
	MTYPE_CONFIGSMENU,
	MTYPE_DISKSMENU,
};

class PluginManager
{
	private:

		std::list<Plugin*> PluginsData;
		size_t m_PendingRemoveCount = 0;
		size_t m_IterDepth = 0;
		struct BackgroundTasks : std::map<std::wstring, unsigned int>, std::mutex {} BgTasks;
		std::unordered_map<DWORD, Plugin*> SysIdMap;
		BitFlags m_Flags;      // флаги манагера плагинов

		struct SafePluginsRange
		{
			PluginManager &m_Mgr;
			std::list<Plugin*> m_Snapshot;

			explicit SafePluginsRange(PluginManager &mgr)
				: m_Mgr(mgr), m_Snapshot(mgr.PluginsData)
			{
				++m_Mgr.m_IterDepth;
			}
			~SafePluginsRange()
			{
				if (--m_Mgr.m_IterDepth == 0)
					m_Mgr.CheckUnloadedPlugins();
			}
			SafePluginsRange(const SafePluginsRange&) = delete;
			SafePluginsRange& operator=(const SafePluginsRange&) = delete;

			auto begin() const { return m_Snapshot.begin(); }
			auto end() const { return m_Snapshot.end(); }
		};

	public:

		struct CallPluginInfo
		{
			CALLPLUGINFLAGS CallFlags;
			bool IsItemSpecified;
			FARString Command;
			intptr_t ItemNumber;
			GUID ItemUuid;
		};

		FileEditor *CurEditor;
		Viewer *CurViewer;
		Editor *CurDialogEditor;

	private:

		void LoadIfCacheAbsent();
		void ReadUserBackground(SaveScreen *SaveScr);

		Plugin* LoadPlugin(const FARString &strModuleName, bool LoadUncached);

		bool RemovePlugin(Plugin *pPlugin);
		void FinalizePlugin(Plugin *pPlugin);

		void LoadPluginsFromCache();
		bool SetNewPanel(PHPTR panelHandle);

	public:

		PluginManager();
		~PluginManager();

	public:
		const std::list<Plugin*> &GetPlugins() const { return PluginsData; };

		bool CacheForget(const wchar_t *lpwszModuleName);
		Plugin* LoadPluginExternal(const wchar_t *ModuleName, bool LoadToMem);

		int UnloadPlugin(Plugin *pPlugin, DWORD dwException, bool bRemove = false);
		int UnloadPluginExternal(const wchar_t *lpwszModuleName);
		int UnloadPluginExternal(Plugin* pPlugin);
		void CheckUnloadedPlugins();

		size_t GetPluginInformation(Plugin *pPlugin, FarGetPluginInformation *pInfo, size_t BufferSize);

		void LoadPlugins();
		void ShowPluginInfo(Plugin *pPlugin, int nItem, const GUID &Guid);

		Plugin *FindPlugin(const wchar_t *lpwszModuleName);
		Plugin *FindPlugin(DWORD SysID);
		bool FindPlugin(Plugin *pPlugin);

		size_t GetPluginsCount() const { return PluginsData.size(); }

		bool IsPluginsLoaded() { return m_Flags.Check(PSIF_PLUGINSLOADED); }

		void Configure(int StartPos=0);
		void ConfigureCurrent(Plugin *pPlugin, int INum, const GUID *Guid);
		int CommandsMenu(int ModalType, const wchar_t *HistoryName = nullptr, int StartPos = 0);
		bool GetDiskMenuItem(Plugin *pPlugin, int PluginItem, wchar_t& PluginHotkey, FARString &strPluginText, GUID &Guid);

		bool UseFarCommand(PHPTR ph, int CommandType);
		void ReloadLanguage();
		void DiscardCache();
		bool ProcessCommandLine(const wchar_t *Command, Panel *Target=nullptr);

		bool SetHotKeyDialog(const wchar_t *DlgPluginTitle, Plugin *pPlugin, int ItemNumber, const GUID *Guids, MENUTYPE MenuType);

		// $ .09.2000 SVS - Функция CallPlugin - найти плагин по ID и запустить OpenFrom = OPEN_*
		bool CallPlugin(DWORD SysID, int OpenFrom, void *Data);
		bool CallPluginItemCheck(Plugin *pPlugin, CallPluginInfo* Data);
		bool CallPluginItemExecute(Plugin *pPlugin, CallPluginInfo* Data);
		bool CallMacroPlugin(OpenMacroPluginInfo *Info);
		void* CallPluginFromMacro(DWORD SysID, OpenMacroInfo *Info);

//api functions

	public:
		void  ClosePanel(PHPTR ph); // decreases refcnt and actually closes plugin if refcnt reached zero
		int   Compare(PHPTR ph, const PluginPanelItem *Item1, const PluginPanelItem *Item2, unsigned int Mode);
		bool  DeleteFiles(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber, OPERATION_MODES OpMode);
		void  FreeFindData(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber);
		void  FreeVirtualFindData(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber);
		void  GetCustomData(FileListItem *ListItem);
		bool  GetFile(PHPTR ph, PluginPanelItem *PanelItem, const wchar_t *DestPath, FARString &strResultName, OPERATION_MODES OpMode);
		int   GetFiles(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber, bool Move, const wchar_t **DestPath, OPERATION_MODES OpMode);
		bool  GetFindData(PHPTR ph, PluginPanelItem **pPanelItem, int *pItemsNumber, OPERATION_MODES OpMode);
		bool  GetLinkTarget(PHPTR ph, PluginPanelItem *PanelItem, FARString &result, OPERATION_MODES OpMode);
		void  GetOpenPluginInfo(PHPTR ph, OpenPluginInfo *Info);
		FARString GetPluginModuleName(PHPTR ph);
		bool  GetVirtualFindData(PHPTR ph, PluginPanelItem **pPanelItem, int *pItemsNumber, const wchar_t *Path);
		int   MakeDirectory(PHPTR ph, const wchar_t **Name, OPERATION_MODES OpMode);
		bool  MayExitFar();
		PHPTR OpenFilePlugin(const wchar_t *Name, OPERATION_MODES OpMode, OPENFILEPLUGINTYPE Type,
				bool *StopProcessingPtr = nullptr, Plugin *pDesiredPlugin = nullptr);
		PHPTR OpenFindListPlugin(const PluginPanelItem *PanelItem, int ItemsNumber);
		PHPTR OpenPlugin(Plugin *pPlugin, int OpenFrom, const void *Item);
		int   ProcessConsoleInput(INPUT_RECORD *Rec);
		int   ProcessDialogEvent(int Event, void *Param);
		int   ProcessEditorEvent(int Event, void *Param, Editor *EditorInstance);
		int   ProcessEditorInput(INPUT_RECORD *Rec);
		int   ProcessEvent(PHPTR ph, int Event, void *Param);
		int   ProcessHostFile(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber, OPERATION_MODES OpMode);
		int   ProcessKey(PHPTR ph, int Key, unsigned int ControlState);
		int   ProcessSynchroEvent(int Event, void* Param);
		int   ProcessViewerEvent(int Event, int ViewerId);
		int   PutFiles(PHPTR ph, PluginPanelItem *PanelItem, int ItemsNumber, bool Move, OPERATION_MODES OpMode);
		bool  SetDirectory(PHPTR ph, const wchar_t *Dir, OPERATION_MODES OpMode);

		void BackgroundTaskStarted(const wchar_t *Info);
		void BackgroundTaskFinished(const wchar_t *Info);
		bool HasBackgroundTasks();
		std::map<std::wstring, unsigned int> BackgroundTasks();
};

const char *PluginsIni();
