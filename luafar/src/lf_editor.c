#include <windows.h>

#include <lua.h>
#include <lauxlib.h>

#include "far3parts.h"
#include "lf_flags.h"
#include "lf_service.h"
#include "lf_string.h"
#include "lf_util.h"

void PushEditorSetPosition(lua_State *L, const struct EditorSetPosition *esp)
{
	lua_createtable(L, 0, 6);
	PutIntToTable(L, "CurLine",       esp->CurLine + 1);
	PutIntToTable(L, "CurPos",        esp->CurPos + 1);
	PutIntToTable(L, "CurTabPos",     esp->CurTabPos + 1);
	PutIntToTable(L, "TopScreenLine", esp->TopScreenLine + 1);
	PutIntToTable(L, "LeftPos",       esp->LeftPos + 1);
	PutIntToTable(L, "Overtype",      esp->Overtype);
}

void FillEditorSetPosition(lua_State *L, struct EditorSetPosition *esp)
{
	esp->CurLine   = GetOptIntFromTable(L, "CurLine", 0) - 1;
	esp->CurPos    = GetOptIntFromTable(L, "CurPos", 0) - 1;
	esp->CurTabPos = GetOptIntFromTable(L, "CurTabPos", 0) - 1;
	esp->TopScreenLine = GetOptIntFromTable(L, "TopScreenLine", 0) - 1;
	esp->LeftPos   = GetOptIntFromTable(L, "LeftPos", 0) - 1;
	esp->Overtype  = GetOptIntFromTable(L, "Overtype", -1);
}

static int push_editor_filename(lua_State *L, int Id)
{
	int size = PSInfo.EditorControlV2(Id, ECTL_GETFILENAME, NULL);
	if (size <= 0) return 0;

	wchar_t* fname = (wchar_t*)lua_newuserdata(L, size * sizeof(wchar_t));

	if (size == PSInfo.EditorControlV2(Id, ECTL_GETFILENAME, fname))
	{
		push_utf8_string(L, fname, -1);
		lua_remove(L, -2);
		return 1;
	}

	lua_pop(L,1);
	return 0;
}

static int editor_GetFileName(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);

	if (!push_editor_filename(L, EditorId)) lua_pushnil(L);

	return 1;
}

static int editor_GetInfo(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorInfo ei = { sizeof(ei) };
	if (!PSInfo.EditorControlV2(EditorId, ECTL_GETINFO, &ei))
		return lua_pushnil(L), 1;

	lua_createtable(L, 0, 22);
	PutNumToTable(L, "EditorID", ei.EditorID);

	if (push_editor_filename(L, EditorId))
		lua_setfield(L, -2, "FileName");

	PutNumToTable(L, "WindowSizeX", ei.WindowSizeX);
	PutNumToTable(L, "WindowSizeY", ei.WindowSizeY);
	PutNumToTable(L, "TotalLines", ei.TotalLines);
	PutNumToTable(L, "CurLine", ei.CurLine + 1);
	PutNumToTable(L, "CurPos", ei.CurPos + 1);
	PutNumToTable(L, "CurTabPos", ei.CurTabPos + 1);
	PutNumToTable(L, "TopScreenLine", ei.TopScreenLine + 1);
	PutNumToTable(L, "LeftPos", ei.LeftPos + 1);
	PutNumToTable(L, "Overtype", ei.Overtype);
	PutNumToTable(L, "BlockType", ei.BlockType);
	PutNumToTable(L, "BlockStartLine", ei.BlockStartLine + 1);
	PutNumToTable(L, "Options", ei.Options);
	PutNumToTable(L, "TabSize", ei.TabSize);
	PutNumToTable(L, "BookmarkCount", ei.BookMarkCount);
	PutNumToTable(L, "SessionBookmarkCount", ei.SessionBookmarkCount);
	PutNumToTable(L, "CurState", ei.CurState);
	PutNumToTable(L, "CodePage", ei.CodePage);
	PutRECTToTable(L, "WindowArea", ei.WindowArea);
	PutRECTToTable(L, "ClientArea", ei.ClientArea);
	return 1;
}

/* t-rex:
 * Для тех кому плохо доходит описываю:
 * Редактор в фаре это двух связный список, указатель на текущюю строку
 * изменяется только при ECTL_SETPOSITION, при использовании любой другой
 * ECTL_* для которой нужно задавать номер строки если этот номер не -1
 * (т.е. текущаая строка) то фар должен найти эту строку в списке (а это
 * занимает дофига времени), поэтому если надо делать несколько ECTL_*
 * (тем более когда они делаются на последовательность строк
 * i,i+1,i+2,...) то перед каждым ECTL_* надо делать ECTL_SETPOSITION а
 * сами ECTL_* вызывать с -1.
 */
static BOOL FastGetString(int EditorId, int string_num, struct EditorGetString *egs)
{
	struct EditorSetPosition esp = {};
	esp.CurLine   = string_num;
	esp.CurPos    = -1;
	esp.CurTabPos = -1;
	esp.TopScreenLine = -1;
	esp.LeftPos   = -1;
	esp.Overtype  = -1;

	if (!PSInfo.EditorControlV2(EditorId, ECTL_SETPOSITION, &esp))
		return FALSE;

	egs->StringNumber = string_num;
	return PSInfo.EditorControlV2(EditorId, ECTL_GETSTRING, egs) != 0;
}

// EditorGetString (EditorId, line_num, [mode])
//
//   line_num:  number of line in the Editor, a 1-based integer.
//
//   mode:      0 = returns: table LineInfo;        changes current position: no
//              1 = returns: table LineInfo;        changes current position: yes
//              2 = returns: StringText,StringEOL;  changes current position: yes
//              3 = returns: StringText,StringEOL;  changes current position: no
//              4 = returns: SelStart,SelEnd,StringLength; changes cur. position: no
//
//   return:    either table LineInfo or StringText,StringEOL - depending on `mode` argument.
//
static int _EditorGetString(lua_State *L, int is_wide)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int line_num = luaL_optinteger(L, 2, 0) - 1;
	int mode     = luaL_optinteger(L, 3, 0);
	BOOL res = 0;
	struct EditorGetString egs = {};

	if (mode == 0 || mode == 3 || mode == 4)
	{
		egs.StringNumber = line_num;
		res = PSInfo.EditorControlV2(EditorId, ECTL_GETSTRING, &egs) != 0;
	}
	else if (mode == 1 || mode == 2)
		res = FastGetString(EditorId, line_num, &egs);

	if (res)
	{
		if (mode == 2 || mode == 3)
		{
			if (is_wide)
			{
				push_wcstring(L, egs.StringText, egs.StringLength);
				push_wcstring(L, egs.StringEOL, -1);
			}
			else
			{
				push_utf8_string(L, egs.StringText, egs.StringLength);
				push_utf8_string(L, egs.StringEOL, -1);
			}

			return 2;
		}
		else if (mode == 4)
		{
			lua_pushinteger(L, egs.SelStart+1);
			lua_pushinteger(L, egs.SelEnd);
			lua_pushinteger(L, egs.StringLength);
			return 3;
		}
		else
		{
			lua_createtable(L, 0, 6);
			PutNumToTable(L, "StringNumber", (double)egs.StringNumber+1);
			PutNumToTable(L, "StringLength", (double)egs.StringLength);
			PutNumToTable(L, "SelStart", (double)egs.SelStart+1);
			PutNumToTable(L, "SelEnd", (double)egs.SelEnd);

			if (is_wide)
			{
				push_wcstring(L, egs.StringText, egs.StringLength);
				lua_setfield(L, -2, "StringText");
				push_wcstring(L, egs.StringEOL, -1);
				lua_setfield(L, -2, "StringEOL");
			}
			else
			{
				PutWStrToTable(L, "StringText",  egs.StringText, egs.StringLength);
				PutWStrToTable(L, "StringEOL",   egs.StringEOL, -1);
			}
		}

		return 1;
	}

	return lua_pushnil(L), 1;
}

static int editor_GetString(lua_State *L) { return _EditorGetString(L, 0); }
static int editor_GetStringW(lua_State *L) { return _EditorGetString(L, 1); }

static int _EditorSetString(lua_State *L, int is_wide)
{
	struct EditorSetString ess = {};
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	size_t len;
	ess.StringNumber = luaL_optinteger(L, 2, 0) - 1;

	if (is_wide)
	{
		ess.StringText = check_wcstring(L, 3, &len);
		ess.StringEOL = NULL;

		if (!lua_isnoneornil(L, 4))
		{
			size_t eol_len;
			const char *eol = luaL_checklstring(L, 4, &eol_len);
			eol_len -= eol_len % sizeof(wchar_t);
			lua_pushlstring(L, eol, eol_len);
			lua_pushlstring(L, "\0\0\0\0", sizeof(wchar_t));
			lua_concat(L, 2);
			ess.StringEOL = (wchar_t*) lua_tostring(L, -1);
		}
	}
	else
	{
		ess.StringText = check_utf8_string(L, 3, &len);
		ess.StringEOL = opt_utf8_string(L, 4, NULL);
	}

	ess.StringLength = len;
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_SETSTRING, &ess) != 0);
	return 1;
}

static int editor_SetString(lua_State *L) { return _EditorSetString(L, 0); }
static int editor_SetStringW(lua_State *L) { return _EditorSetString(L, 1); }

static int editor_InsertString(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int indent = lua_toboolean(L, 2);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_INSERTSTRING, &indent));
	return 1;
}

static int editor_DeleteString(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_DELETESTRING, NULL));
	return 1;
}

static int editor_InsertText(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	wchar_t *text = check_utf8_string(L,2,NULL);
	int redraw = lua_toboolean(L,3);
	int res = PSInfo.EditorControlV2(EditorId, ECTL_INSERTTEXT_V2, text);
	if (res && redraw)
		PSInfo.EditorControlV2(EditorId, ECTL_REDRAW, NULL);
	lua_pushboolean(L, res);
	return 1;
}

static int editor_InsertTextW(lua_State *L)
{
	size_t len;
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	const char *str = luaL_checklstring(L, 2, &len);
	int redraw = lua_toboolean(L, 3);
	len -= len % sizeof(wchar_t);
	lua_pushlstring(L, str, len);
	lua_pushlstring(L, "\0\0\0\0", sizeof(wchar_t));
	lua_concat(L, 2);
	int res = PSInfo.EditorControlV2(EditorId, ECTL_INSERTTEXT_V2, (void*)lua_tostring(L,-1));
	if (res && redraw)
		PSInfo.EditorControlV2(EditorId, ECTL_REDRAW, NULL);
	lua_pushboolean(L, res);
	return 1;
}

static int editor_DeleteChar(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_DELETECHAR, NULL));
	return 1;
}

static int editor_DeleteBlock(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_DELETEBLOCK, NULL));
	return 1;
}

static int editor_UndoRedo(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorUndoRedo eur = {};
	eur.Command = check_env_flag(L, 2);
	lua_pushboolean (L, PSInfo.EditorControlV2(EditorId, ECTL_UNDOREDO, &eur));
	return 1;
}

static int editor_SetKeyBar(lua_State *L)
{
	return SetKeyBar(L, TRUE);
}

static int editor_SetParam(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorSetParameter esp = {};
	esp.Type = check_env_flag(L, 2);
	esp.Flags = GetFlagCombination(L, 4, NULL);

	switch(esp.Type)
	{
		case ESPT_GETWORDDIV:
		{
			int size = PSInfo.EditorControlV2(EditorId, ECTL_SETPARAM, &esp);
			if (size > 0)
			{
				esp.Param.wszParam = (wchar_t*)lua_newuserdata(L, (size + 1) * sizeof(wchar_t));
				esp.Size = size + 1;
				if (size == PSInfo.EditorControlV2(EditorId, ECTL_SETPARAM, &esp))
				{
					esp.Param.wszParam[size] = 0;
					lua_pushboolean(L, 1);
					push_utf8_string(L, esp.Param.wszParam, -1);
					return 2;
				}
			}
			lua_pushboolean(L, 0);
			return 1;
		}

		case ESPT_SETWORDDIV:
			esp.Param.wszParam = (wchar_t*)opt_utf8_string(L, 3, NULL);
			break;

		case ESPT_AUTOINDENT:
		case ESPT_CURSORBEYONDEOL:
		case ESPT_EXPANDTABS:
		case ESPT_LOCKMODE:
		case ESPT_SAVEFILEPOSITION:
		case ESPT_SETBOM:
		case ESPT_SHOWWHITESPACE:
			if (lua_isnumber(L, 3))
				esp.Param.iParam = (int)lua_tointeger(L, 3);
			else if (lua_isboolean(L, 3))
				esp.Param.iParam = lua_toboolean(L, 3);
			else
				return luaL_argerror(L, 3, "invalid parameter");
			break;

		case ESPT_CHARCODEBASE:
		case ESPT_CODEPAGE:
		case ESPT_TABSIZE:
			esp.Param.iParam = (int)luaL_checkinteger(L, 3);
			break;

		default:
			return luaL_argerror(L, 2, "invalid parameter");
	}

	int result = PSInfo.EditorControlV2(EditorId, ECTL_SETPARAM, &esp);
	lua_pushboolean(L, result);
	return 1;
}

static int editor_SetPosition(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorSetPosition esp = {};

	if (lua_istable(L, 2))
	{
		lua_settop(L, 2);
		FillEditorSetPosition(L, &esp);
	}
	else
	{
		esp.CurLine   = luaL_optinteger(L,2,0) - 1;
		esp.CurPos    = luaL_optinteger(L,3,0) - 1;
		esp.CurTabPos = luaL_optinteger(L,4,0) - 1;
		esp.TopScreenLine = luaL_optinteger(L,5,0) - 1;
		esp.LeftPos   = luaL_optinteger(L,6,0) - 1;
		esp.Overtype  = luaL_optinteger(L,7,-1);
	}
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_SETPOSITION, &esp));
	return 1;
}

static int editor_Redraw(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_REDRAW, NULL));
	return 1;
}

static int editor_ExpandTabs(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int line_num = luaL_optinteger(L, 2, 0) - 1;
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_EXPANDTABS, &line_num));
	return 1;
}

static int PushBookmarks(lua_State *L, int command)
{
	struct EditorInfo ei = { sizeof(ei) };
	struct EditorBookmarks ebm = {};

	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);

	if (!PSInfo.EditorControlV2(EditorId, ECTL_GETINFO, &ei))
		return lua_pushnil(L), 1;

	size_t Count = command == ECTL_GETBOOKMARKS
			? (size_t)ei.BookMarkCount : (size_t)ei.SessionBookmarkCount;

	if (Count) {
		ebm.Line = (long*)lua_newuserdata(L, Count * 4 * sizeof(long));
		ebm.Cursor     = ebm.Line + Count;
		ebm.ScreenLine = ebm.Cursor + Count;
		ebm.LeftPos    = ebm.ScreenLine + Count;
		if (PSInfo.EditorControlV2(EditorId, command, &ebm)) {
			lua_createtable(L, Count, 0);
			for (size_t i=0; i < Count; i++) {
				lua_createtable(L, 0, 4);
				PutIntToTable (L, "Line", ebm.Line[i] + 1);
				PutIntToTable (L, "Cursor", ebm.Cursor[i] + 1);
				PutIntToTable (L, "ScreenLine", ebm.ScreenLine[i] + 1);
				PutIntToTable (L, "LeftPos", ebm.LeftPos[i] + 1);
				lua_rawseti(L, -2, i + 1);
			}
			return 1;
		}
		return lua_pushnil(L), 1;
	}
	return lua_newtable(L), 1; // make compatible with Far3 behavior
}

static int editor_GetBookmarks(lua_State *L)
{
	return PushBookmarks(L, ECTL_GETBOOKMARKS);
}

static int editor_GetSessionBookmarks(lua_State *L)
{
	return PushBookmarks(L, ECTL_GETSESSIONBOOKMARKS);
}

static int editor_AddSessionBookmark(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_ADDSESSIONBOOKMARK, NULL));
	return 1;
}

static int editor_ClearSessionBookmarks(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushinteger(L, PSInfo.EditorControlV2(EditorId, ECTL_CLEARSESSIONBOOKMARKS, NULL));
	return 1;
}

static int editor_DeleteSessionBookmark(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	intptr_t num = luaL_optinteger(L, 2, 0) - 1;
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_DELETESESSIONBOOKMARK, (void*)num));
	return 1;
}

static int editor_NextSessionBookmark(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_NEXTSESSIONBOOKMARK, NULL));
	return 1;
}

static int editor_PrevSessionBookmark(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_PREVSESSIONBOOKMARK, NULL));
	return 1;
}

static int editor_SetTitle(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	const wchar_t* text = opt_utf8_string(L, 2, NULL);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_SETTITLE, (wchar_t*)text));
	return 1;
}

static int editor_GetTitle(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int size = PSInfo.EditorControlV2(EditorId, ECTL_GETTITLE, NULL);
	if (size > 0)
	{
		wchar_t *buf = (wchar_t*) lua_newuserdata(L, size * sizeof(wchar_t));
		if (size == PSInfo.EditorControlV2(EditorId, ECTL_GETTITLE, buf))
		{
			push_utf8_string(L, buf, -1);
			return 1;
		}
	}
	lua_pushnil(L);
	return 1;
}

static int editor_Quit(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_QUIT, NULL));
	return 1;
}

int FillEditorSelect(lua_State *L, int pos_table, struct EditorSelect *es)
{
	int success;
	pos_table = abs_index(L, pos_table);
	lua_getfield(L, pos_table, "BlockType");
	es->BlockType = (int) get_env_flag(L, -1, &success);
	lua_pop(L,1);

	if (!success)
		return 0;

	lua_pushvalue(L, pos_table);
	es->BlockStartLine = GetOptIntFromTable(L, "BlockStartLine", 0) - 1;
	es->BlockStartPos  = GetOptIntFromTable(L, "BlockStartPos", 0) - 1;
	es->BlockWidth     = GetOptIntFromTable(L, "BlockWidth", -1);
	es->BlockHeight    = GetOptIntFromTable(L, "BlockHeight", -1);
	lua_pop(L, 1);
	return 1;
}

static int editor_Select(lua_State *L)
{
	int success = TRUE;
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorSelect es = {};

	if (lua_istable(L, 2))
		success = FillEditorSelect(L, 2, &es);
	else
	{
		es.BlockType = (int) check_env_flag(L, 2);
		es.BlockStartLine = luaL_optinteger(L, 3, 0) - 1;
		es.BlockStartPos  = luaL_optinteger(L, 4, 0) - 1;
		es.BlockWidth     = luaL_optinteger(L, 5, -1);
		es.BlockHeight    = luaL_optinteger(L, 6, -1);
	}

	lua_pushboolean(L, success && PSInfo.EditorControlV2(EditorId, ECTL_SELECT, &es));
	return 1;
}

static void restore_editor_position(int EditorId, const struct EditorInfo *EI)
{
	// restore current position, since FastGetString() changed it
	struct EditorSetPosition esp = {};
	esp.CurLine       = EI->CurLine;
	esp.CurPos        = EI->CurPos;
	esp.CurTabPos     = EI->CurTabPos;
	esp.TopScreenLine = EI->TopScreenLine;
	esp.LeftPos       = EI->LeftPos;
	esp.Overtype      = EI->Overtype;
	PSInfo.EditorControlV2(EditorId, ECTL_SETPOSITION, &esp);
}

// This function is that long because FAR API does not supply needed
// information directly.
static int editor_GetSelection(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	struct EditorInfo EI = { sizeof(EI) };
	struct EditorGetString egs = {};

	if (!PSInfo.EditorControlV2(EditorId, ECTL_GETINFO, &EI) || EI.BlockType == BTYPE_NONE)
		return lua_pushnil(L), 1;

	if (!FastGetString(EditorId, EI.BlockStartLine, &egs))
	{
		restore_editor_position(EditorId, &EI);
		return lua_pushnil(L), 1;
	}

	lua_createtable(L, 0, 5);
	PutIntToTable(L, "BlockType", EI.BlockType);
	PutIntToTable(L, "StartLine", EI.BlockStartLine + 1);
	PutIntToTable(L, "StartPos", egs.SelStart + 1);

	// Invariant: `from` is selected (`end_pos` holds its SelEnd);
	// `to` is the exclusive upper bound (unselected or EI.TotalLines).
	int from = EI.BlockStartLine;
	int to = EI.TotalLines;
	int end_pos = egs.SelEnd;

	// exponential search for a non-block line
	for (int h = 100; h < to - from; h *= 2)
	{
		int probe = from + h;
		if (!FastGetString(EditorId, probe, &egs))
		{
			restore_editor_position(EditorId, &EI);
			return lua_pushnil(L), 1;
		}

		if (egs.SelStart < 0)
		{
			to = probe;
			break;
		}

		from = probe;
		end_pos = egs.SelEnd;

		if (h > (to - from) / 2)
			break;
	}

	// binary search for the last block line in [from, to)
	while (from + 1 < to)
	{
		int curr = from + (to - from) / 2;

		if (!FastGetString(EditorId, curr, &egs))
		{
			restore_editor_position(EditorId, &EI);
			return lua_pushnil(L), 1;
		}

		if (egs.SelStart < 0)
		{
			to = curr;      // curr was not selected
		}
		else
		{
			from = curr;    // curr was selected
			end_pos = egs.SelEnd;
		}
	}

	PutIntToTable(L, "EndLine", from + 1);
	PutIntToTable(L, "EndPos", end_pos);
	restore_editor_position(EditorId, &EI);
	return 1;
}

static int _EditorTabConvert(lua_State *L, int Operation)
{
	int EditorId = luaL_optinteger(L,1,CURRENT_EDITOR);
	struct EditorConvertPos ecp = {};
	ecp.StringNumber = luaL_optinteger(L,2,0) - 1;
	ecp.SrcPos = luaL_checkinteger(L,3) - 1;

	if (PSInfo.EditorControlV2(EditorId, Operation, &ecp))
		lua_pushinteger(L, ecp.DestPos+1);
	else
		lua_pushnil(L);

	return 1;
}

static int editor_TabToReal(lua_State *L)
{
	return _EditorTabConvert(L, ECTL_TABTOREAL);
}

static int editor_RealToTab(lua_State *L)
{
	return _EditorTabConvert(L, ECTL_REALTOTAB);
}

static int editor_TurnOffMarkingBlock(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	PSInfo.EditorControlV2(EditorId, ECTL_TURNOFFMARKINGBLOCK, NULL);
	return 0;
}

static int editor_AddColor(lua_State *L)
{
	struct EditorColorV2 ec = { sizeof(ec) };
	int Color = 0, isTrueColor = 0;

	int EditorId    = luaL_optinteger(L, 1, CURRENT_EDITOR);
	ec.StringNumber = luaL_optinteger(L, 2, 0) - 1;
	ec.StartPos     = luaL_checkinteger(L, 3) - 1;
	ec.EndPos       = luaL_checkinteger(L, 4) - 1;
	ec.Flags        = (unsigned int)OptFlags(L, 5, 0);

	GetFarColor(L, 6, &ec.TrueColor, &Color, &isTrueColor);
	ec.Color        = (uint32_t)Color;
	ec.Priority     = (unsigned int)luaL_optnumber(L, 7, EDITOR_COLOR_NORMAL_PRIORITY);
	ec.Owner        = (uint32_t)luaL_optnumber(L, 8, GetPluginData(L)->PluginId);

	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_ADDCOLOR_V2, &ec) != 0);
	return 1;
}

static int editor_DelColor(lua_State *L)
{
	struct EditorDeleteColor edc = { sizeof(edc) };
	int EditorId     = luaL_optinteger(L, 1, CURRENT_EDITOR);
	edc.StringNumber = luaL_optinteger(L, 2, 0) - 1;
	edc.StartPos     = luaL_optinteger(L, 3, 0) - 1;
	edc.Owner        = (uint32_t)luaL_optnumber(L, 4, GetPluginData(L)->PluginId);

	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_DELCOLOR, &edc) != 0);
	return 1;
}

static int editor_GetColor(lua_State *L)
{
	struct EditorColorV2 ec = { sizeof(ec) };
	int EditorId    = luaL_optinteger(L, 1, CURRENT_EDITOR);
	ec.StringNumber = luaL_optinteger(L, 2, 0) - 1;
	ec.ColorItem    = luaL_checkinteger(L, 3);

	if (PSInfo.EditorControlV2(EditorId, ECTL_GETCOLOR_V2, &ec))
	{
		FAR3COLORFLAGS Flags = 0;
		lua_createtable(L, 0, 6);
		PutIntToTable(L, "StartPos", ec.StartPos + 1);
		PutIntToTable(L, "EndPos",   ec.EndPos + 1);
		PutNumToTable(L, "Priority", (double)ec.Priority);
		PutNumToTable(L, "Flags",    (double)ec.Flags);
		PutNumToTable(L, "Owner",    (double)ec.Owner);

		lua_createtable(L, 0, 3); // Color

		if (ec.TrueColor.Fore.Flags & 0x1)
			PutFgToTable(L, RGBFromFarTrueColor(&ec.TrueColor.Fore));
		else {
			PutFgToTable(L, ec.Color & 0x0F);
			Flags |= FCF_FG_INDEX;
		}

		if (ec.TrueColor.Back.Flags & 0x1)
			PutBgToTable(L, RGBFromFarTrueColor(&ec.TrueColor.Back));
		else {
			PutBgToTable(L, (ec.Color & 0xF0) >> 4);
			Flags |= FCF_BG_INDEX;
		}

		if (ec.Color & COMMON_LVB_UNDERSCORE) Flags |= FCF_FG_U_DATA0;
		if (ec.Color & COMMON_LVB_STRIKEOUT)  Flags |= FCF_FG_STRIKEOUT;

		PutNumToTable(L, "Flags", Flags);
		lua_setfield(L, -2, "Color");
	}
	else
		lua_pushnil(L);

	return 1;
}

static int editor_SaveFile(lua_State *L)
{
	struct EditorSaveFile esf = {};
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	esf.FileName = opt_utf8_string(L, 2, L"");
	esf.FileEOL = opt_utf8_string(L, 3, NULL);
	esf.CodePage = luaL_optinteger(L, 4, 0);
	if (esf.CodePage == 0) {
		struct EditorInfo ei = { sizeof(ei) };
		if (PSInfo.EditorControlV2(EditorId, ECTL_GETINFO, &ei))
			esf.CodePage = ei.CodePage;
	}
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_SAVEFILE, &esf));
	return 1;
}

static int editor_ReadInput(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	INPUT_RECORD ir = {};

	if (PSInfo.EditorControlV2(EditorId, ECTL_READINPUT, &ir))
		PushInputRecord(L, &ir);
	else
		lua_pushnil(L);

	return 1;
}

static int editor_ProcessInput(lua_State *L)
{
	INPUT_RECORD ir = {};
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	luaL_checktype(L, 2, LUA_TTABLE);
	FillInputRecord(L, 2, &ir);
	lua_pushboolean(L, PSInfo.EditorControlV2(EditorId, ECTL_PROCESSINPUT, &ir) != 0);
	return 1;
}

static int editor_ProcessKey(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	INT_PTR key = luaL_checkinteger(L,2);
	PSInfo.EditorControlV2(EditorId, ECTL_PROCESSKEY, (void*)key);
	return 0;
}

static int editor_SetVirtualFileName(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	wchar_t *name = check_utf8_string(L, 2, NULL);
	int ret = PSInfo.EditorControlV2(EditorId, ECTL_SETVIRTUALFILENAME, name);
	lua_pushboolean(L, ret);
	return 1;
}

static int editor_GetVirtualFileName(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int size = PSInfo.EditorControlV2(EditorId, ECTL_GETVIRTUALFILENAME, NULL);
	if (size > 0)
	{
		wchar_t *buf = (wchar_t*) lua_newuserdata(L, size * sizeof(wchar_t));
		if (size == PSInfo.EditorControlV2(EditorId, ECTL_GETVIRTUALFILENAME, buf))
		{
			push_utf8_string(L, buf, -1);
			return 1;
		}
	}
	lua_pushnil(L);
	return 1;
}

static int editor_SetSavedState(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	luaL_checkany(L, 2);
	int value = lua_toboolean(L, 2);
	int ret = PSInfo.EditorControlV2(EditorId, ECTL_SETSAVEDSTATE, &value);
	lua_pushboolean(L, ret);
	return 1;
}

static int editor_Reparse(lua_State *L)
{
	int EditorId = luaL_optinteger(L, 1, CURRENT_EDITOR);
	int ret = PSInfo.EditorControlV2(EditorId, ECTL_REPARSE, NULL);
	lua_pushboolean(L, ret);
	return 1;
}

static int editor_Editor(lua_State *L)
{
	const wchar_t* FileName = check_utf8_string(L, 1, NULL);
	const wchar_t* Title    = opt_utf8_string(L, 2, NULL);
	int X1 = luaL_optinteger(L, 3, 0);
	int Y1 = luaL_optinteger(L, 4, 0);
	int X2 = luaL_optinteger(L, 5, -1);
	int Y2 = luaL_optinteger(L, 6, -1);
	DWORD Flags = (DWORD)OptFlags(L,7,0);
	int StartLine = luaL_optinteger(L, 8, -1);
	int StartChar = luaL_optinteger(L, 9, -1);
	int CodePage  = luaL_optinteger(L, 10, CP_AUTODETECT);
	int ret = PSInfo.Editor(FileName, Title, X1, Y1, X2, Y2, Flags, StartLine, StartChar, CodePage);
	lua_pushinteger(L, ret);
	return 1;
}

static const luaL_Reg editor_funcs[] =
{
	PAIR( editor, AddColor),
	PAIR( editor, AddSessionBookmark),
	PAIR( editor, ClearSessionBookmarks),
	PAIR( editor, DelColor),
	PAIR( editor, DeleteBlock),
	PAIR( editor, DeleteChar),
	PAIR( editor, DeleteSessionBookmark),
	PAIR( editor, DeleteString),
	PAIR( editor, Editor),
	PAIR( editor, ExpandTabs),
	PAIR( editor, GetBookmarks),
	PAIR( editor, GetColor),
	PAIR( editor, GetFileName),
	PAIR( editor, GetInfo),
	PAIR( editor, GetSelection),
	PAIR( editor, GetSessionBookmarks),
	PAIR( editor, GetString),
	PAIR( editor, GetStringW),
	PAIR( editor, GetTitle),
	PAIR( editor, GetVirtualFileName),
	PAIR( editor, InsertString),
	PAIR( editor, InsertText),
	PAIR( editor, InsertTextW),
	PAIR( editor, NextSessionBookmark),
	PAIR( editor, PrevSessionBookmark),
	PAIR( editor, ProcessInput),
	PAIR( editor, ProcessKey),
	PAIR( editor, Quit),
	PAIR( editor, ReadInput),
	PAIR( editor, RealToTab),
	PAIR( editor, Redraw),
	PAIR( editor, Reparse),
	PAIR( editor, SaveFile),
	PAIR( editor, Select),
	PAIR( editor, SetKeyBar),
	PAIR( editor, SetParam),
	PAIR( editor, SetPosition),
	PAIR( editor, SetSavedState),
	PAIR( editor, SetString),
	PAIR( editor, SetStringW),
	PAIR( editor, SetTitle),
	PAIR( editor, SetVirtualFileName),
	PAIR( editor, TabToReal),
	PAIR( editor, TurnOffMarkingBlock),
	PAIR( editor, UndoRedo),

	{NULL, NULL},
};

int luaopen_editor(lua_State *L)
{
	luaL_register(L, "editor", editor_funcs);
	return 0;
}
