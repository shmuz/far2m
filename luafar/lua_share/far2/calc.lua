-- coding: utf-8
-- Minimal Far3 version:     3.0.3300
-- Minimal far2m version:    2.5.0

-- http://forum.farmanager.com/viewtopic.php?p=141965#p141965
-- Исходный скрипт был написан для плагина LuaFAR for Editor.
-- Первоначальный автор: Максим Гончар ("maxdrfl" в форуме Far Manager).
-- Адаптация к Far3 и far2m API, плагину LuaMacro и изменения в коде: Shmuel Zeigerman.

--[[
        ОРИГИНАЛЬНАЯ СПРАВКА (адаптировано):
        ------------------------------------
Небольшой калькулятор. Написан в первую очередь для проверки работы диалогов и скорости сборки скриптов lua.
Свойства:
    - синтаксис lua
    - функции из math и константы из far.Flags находятся в _G
    - сборка на лету. Указание этапа работы на котором произошла ошибки
    - 4 строки вывода с настраиваемым форматом (см. lua:string.format)
    - если в строке есть команда return, результатом вычисления считается возвращаемое значение
    - поддерживаются пользовательские функции.

Пользовательские функции хранятся в модуле fl_calc.lua. Наличие модуля не обязательно для работы калькулятора.
Краткая справка пишется в том же файле в таблицу help. Вызывается из калькулятора по F1.
Для справки см. уже определённые функции fib, fact, mean, sum.
--]]

local FAR3 = package.config:sub(1,1)=="\\"
local ok_py, py = pcall(require, "far2.pyrunner")

----------------------------------------------------------------------------
-->> SETTINGS START
----------------------------------------------------------------------------
local Enable_Python = true -- set to false to disable Python syntax
local Python_Cmd    = nil  -- nil = auto-detect; or "python3", "C:\\Python312\\python.exe", {"py", "-3.12"}
local Py_Debounce   = 150  -- ms delay before evaluating on keystroke in Python mode (0 = immediate)
--<< SETTINGS END
----------------------------------------------------------------------------

local Lang = {
  English = {
    mMainDlgTitle = "Lua Calculator";
    mLabelStatus  = "Status:";
    mButtonCalc   = "Calculate";
    mButtonInsert = "Insert (Ins)";
    mButtonCopy   = "Copy (F5)";
    mHelpDlgTitle = "Functions:";
    mNoFuncAvail  = "<No user functions available>";
    mError        = "Error";
    mErrorCall    = "Error: call";
    mErrorCompile = "Error: compile";
    mErrorSubcall = "Error: subcall";
    mErrorFormat  = "Error: format";
    mSyntax       = "Syntax:";
  };
  Russian = {
    mMainDlgTitle = "Lua-калькулятор";
    mLabelStatus  = "Статус:";
    mButtonCalc   = "Вычислить";
    mButtonInsert = "Вставить (Ins)";
    mButtonCopy   = "Скопировать (F5)";
    mHelpDlgTitle = "Функции:";
    mNoFuncAvail  = "<Нет пользовательских функций>";
    mError        = "Ошибка";
    mErrorCall    = "Ошибка: вызов";
    mErrorCompile = "Ошибка: компиляция";
    mErrorSubcall = "Ошибка: подвызов";
    mErrorFormat  = "Ошибка: формат";
    mSyntax       = "Синтаксис:";
  };
}

local M  -- message localization table
local F = far.Flags
local KEEP_DIALOG_OPEN = 0
local DISABLE_CHANGE = 0
local HOTKEY_IS_DONE = 0
local Send = far.SendDlgMessage

local enable_custom_hotkeys = true
if FAR3 then
  local farbuild = select(4, far.AdvControl("ACTL_GETFARMANAGERVERSION", true))
  enable_custom_hotkeys = (farbuild >= 4269)  -- DN_HOTKEY was fixed in LuaFAR build 483
end

local PY_GET_HELP = [=[
import inspect, math

names = [name for name, _ in inspect.getmembers(math) if not name.startswith("_")]
print("math (Python):")
for i in range(0, len(names), 8):
    chunk = ", ".join(names[i:i + 8])
    if i + 8 < len(names):
        chunk += ","
    print("  " + chunk)
print("\x01")
print("Format hint:")
print("  #n (where n=2...36) gives radix n result representation")
]=]

local PY_EVAL = [=[
import math, sys

def tobase(num, base):
    n = int(num)
    if n == 0:
        return "0"
    neg = n < 0
    if neg:
        n = -n
    digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    out = []
    while n:
        n, r = divmod(n, base)
        out.append(digits[r])
    if neg:
        out.append("-")
    return "".join(reversed(out))

def one_line(s):
    return str(s).replace("\r", " ").replace("\n", " ")

def fmt_val(fmt, val):
    if fmt.startswith("#"):
        i = 1
        while i < len(fmt) and fmt[i].isdigit():
            i += 1
        if i > 1:
            base = int(fmt[1:i])
            if 2 <= base <= 36:
                try:
                    return tobase(val, base)
                except Exception:
                    return "<error>"
    try:
        return one_line(fmt % val)
    except TypeError:
        if isinstance(val, tuple):
            try:
                return one_line(fmt % (val,))
            except Exception:
                pass
        return "<error>"
    except Exception:
        return "<error>"

expr = sys.argv[1]
fmts = sys.argv[2:]
ns = {k: getattr(math, k) for k in dir(math) if not k.startswith("_")}
ns["math"] = math

try:
    val = eval(expr, ns)
except Exception as exc:
    msg = str(exc)
    idx = msg.find(" (<string")
    if idx != -1:
        msg = msg[:idx]
    print("ERR\t" + one_line(msg))
else:
    print("OK\t" + one_line(val))
    for fmt in fmts:
        print(fmt_val(fmt, val))
]=]

local py_opts = { python = Python_Cmd }
local py_ready = false
local py_help

local function init_python()
  local lines, err = py.run(PY_GET_HELP, nil, py_opts)
  if not lines then
    return false, err
  end
  py_help = table.concat(lines, "\n")
  py_ready = true
  return true
end

local function py_eval(expr, fmts)
  local args = { expr }
  for i = 1, #fmts do
    args[i + 1] = fmts[i]
  end
  local lines, err = py.run(PY_EVAL, args, py_opts)
  if not lines then
    return nil, err:match("[^\n]+") or err
  end
  local first = lines[1] or ""
  local ok_val = first:match("^OK\t(.*)$")
  if ok_val ~= nil then
    local formatted = {}
    for i = 1, #fmts do
      formatted[i] = lines[i + 1] or "<error>"
    end
    return ok_val, formatted
  end
  local err_msg = first:match("^ERR\t(.*)$")
  return nil, err_msg or first
end

-- tobase(10,2)    --> "1010"
-- tobase(200,16)  --> "C8"
-- tobase(-200,16) --> "-C8"
local function tobase(num, base)
  local floor, fmod = math.floor, math.fmod
  base = assert(base >=2 and base <= 36) and floor(base)
  local offset = string.byte("A") - 10
  local t = {""}
  if num < 0 then t[1],num = "-",-num end
  num = floor(num)
  repeat
    local r = fmod(num, base) -- don't use % operation (it may be Lua implementation dependent)
    num = (num - r) / base
    table.insert(t, 2, r<10 and tostring(r):sub(1,1) or string.char(r+offset)) -- sub() needed for Lua 5.3
  until num == 0
  return table.concat(t)
end

local function loadhelp()
  -- load user functions and help message
  local userlib, strhelp
  local ok,lib = pcall(require, "far2.fl_calc")
  if ok then
    userlib, strhelp = lib, lib.help
    if strhelp then
      local message={}
      for i=1,#strhelp,2 do
        table.insert(message, ('%-20.20s - %s'):format(strhelp[i], strhelp[i+1]))
      end
      table.sort(message)
      strhelp = table.concat(message,'\n')
    end
  end
  strhelp = strhelp or M.mNoFuncAvail

  -- also list functions available in math
  local tb = {}
  for k in pairs(math) do table.insert(tb,k) end
  table.sort(tb)
  for i=1,#tb-1 do
    local suffix = i%8==0 and ",\n  " or ", "
    tb[i] = tb[i]..suffix
  end
  strhelp = strhelp.."\n\1\nmath (Lua):\n  "..table.concat(tb)

  -- add help for special formatting feature
  strhelp = strhelp.."\n\1\n"..
    "Format hint:\n  #n (where n=2...36) gives radix n result representation"
  return userlib, strhelp
end

local function getdata(item) return item.text; end
local function setdata(item,data) item.text=data; end

local function calculator()
  local sDialog = require "far2.simpledialog"
  M = Lang[win.GetEnv("FARLANG")] or Lang.English
  local xx = M.mSyntax:len()+8
  local items = {
    guid="E7588240-0523-4AA5-8A31-EE829E20CD26";
    { tp="dbox";                  text=M.mMainDlgTitle;                                             },

    { tp="text";                  text=M.mSyntax; x1=7;                                             },
    { tp="rbutt"; name="lng_lua"; text="&Lua";    x1=xx;    y1=""; group=1; val=1;                  },
    { tp="rbutt"; name="lng_c";   text="&C";      x1=xx+9;  y1="";                                  },
    { tp="rbutt"; name="lng_py";  text="&Python"; x1=xx+16; y1=""; disable=not (Enable_Python and ok_py); },

    { tp="edit";  name="calc";    x1=7; hist='LuaCalc'; focus=1;                                    },

    { tp="text";                  x1=5;  x2=5;  text="&0";                    ystep=0;              },
    { tp="text";                  x1=""; x2=""; text="&1";                                          },
    { tp="text";                  x1=""; x2=""; text="&2";                                          },
    { tp="text";                  x1=""; x2=""; text="&3";                                          },
    { tp="text";                  x1=""; x2=""; text="&4";                                          },

    { tp="rbutt"; name="decrad";  x1=7;  group=1; val=1;        Item="dec";   ystep=-3;             },
    { tp="rbutt"; name="octrad";  x1="";                        Item="oct";                         },
    { tp="rbutt"; name="hexrad";  x1="";                        Item="hex";                         },
    { tp="rbutt"; name="rawrad";  x1="";                        Item="raw";                         },

    { tp="edit",  name="decfmt";  x1=11; x2=16; text='%g' ;     Fmt="dec";    ystep=-3;             },
    { tp="edit",  name="octfmt";  x1=""; x2=""; text='%o' ;     Fmt="oct";                          },
    { tp="edit",  name="hexfmt";  x1=""; x2=""; text='%#x';     Fmt="hex";                          },
    { tp="edit",  name="rawfmt";  x1=""; x2=""; text="%s" ;     Fmt="raw";                          },

    { tp="text";                  x1=18; x2=18; text=":";                     ystep=-3;             },
    { tp="text";                  x1=""; x2=""; text=":";                                           },
    { tp="text";                  x1=""; x2=""; text=":";                                           },
    { tp="text";                  x1=""; x2=""; text=":";                                           },

    { tp="text";  name="dec";     x1=20;             Update=1;  Fmt="decfmt"; ystep=-3;             },
    { tp="text";  name="oct";     x1="";             Update=1;  Fmt="octfmt";                       },
    { tp="text";  name="hex";     x1="";             Update=1;  Fmt="hexfmt";                       },
    { tp="text";  name="raw";     x1="";             Update=1;  Fmt="rawfmt";                       },

    { tp="text";                  x1=5;  text=M.mLabelStatus;                                       },
    { tp="text";  name="status";  x1=13; text='ok';  Update=1;                ystep=0;              },

    { tp="butt";  name="btnCalc"; centergroup=1; text=M.mButtonCalc; default=1;                     },
    { tp="butt";  name="btnIns";  centergroup=1; text=M.mButtonInsert;                              },
    { tp="butt";  name="btnCopy"; centergroup=1; text=M.mButtonCopy;                                },
  }

  local dlg = sDialog.New(items)
  local dPos, dItems = dlg:Indexes()
  local curlang = nil
  local compiled = nil
  local result = 0
  local py_expr = "0"
  local py_formatted = nil
  local active_item = dItems.dec
  local userlib, strhelp = loadhelp()
  local environ = setmetatable({},
    {
      __index = function(t,k)
          return userlib and userlib[k] or math[k] or _G[k] or far.Flags[k]
      end
    })
  local cfunction = function(c) return environ[c] end
  local keys = { Ins="btnIns"; F5 = "btnCopy"; }

  -- Debounce state for out-of-process Python mode
  local dlg_closed = false
  local pending_timer = nil
  local pending_mode = nil -- "chain" | "fmt"
  local pending_fmt = nil  -- field name ("dec"/"oct"/"hex"/"raw") or true (all)

  local function cancel_pending()
    if pending_timer then
      pending_timer:Close()
      pending_timer = nil
    end
    pending_mode = nil
    pending_fmt = nil
  end

  local function format(item, res)
    if type(res) == 'number' then
      local fmt = getdata(dItems[item.Fmt])
      local base = tonumber(fmt:match("^#(%d+)"))
      if base and base>=2 and base <=36 then
        setdata(item, tobase(res, base))
      else
        local ok,str = pcall(string.format, fmt, res)
        setdata(item, ok and str or M.mErrorFormat)
      end
    elseif curlang == "Python" then
      if not py_formatted then
        setdata(item, "")
        return
      end
      local fmt = getdata(dItems[item.Fmt])
      local val, formatted = py_eval(py_expr, { fmt })
      setdata(item, val ~= nil and formatted[1] or "<error>")
    end
  end

  local function reset()
    setdata(dItems.dec, '')
    setdata(dItems.oct, '')
    setdata(dItems.hex, '')
    setdata(dItems.raw, '')
    setdata(dItems.status, nil)
    compiled = nil
    py_formatted = nil
    result = 0
  end

  local function compile(hDlg)
    local str = Send(hDlg, F.DM_GETTEXT, dPos.calc)
    if not str:find("%S") then str = "0" end

    if curlang == "Lua" then
       -- add parentheses to avoid tail call (that gives better error messages)
      compiled = loadstring('return ('..str..')') or loadstring(str)
    elseif curlang == "C" then
      local lib = FAR3 and "shmuz.c_calc" or "c_calc"
      compiled = loadstring(( [[
        local getvar = ...
        local calc = require(%q)
        return calc.expr("%s", getvar)]] ):format(lib, str))
    elseif curlang == "Python" then
      py_expr = str
      local fmts = {
        getdata(dItems.rawfmt),
        getdata(dItems.decfmt),
        getdata(dItems.octfmt),
        getdata(dItems.hexfmt),
      }
      local val, formatted_or_err = py_eval(str, fmts)
      if val ~= nil then
        compiled = val
        py_formatted = {
          raw = formatted_or_err[1],
          dec = formatted_or_err[2],
          oct = formatted_or_err[3],
          hex = formatted_or_err[4],
        }
      else
        setdata(dItems.status, formatted_or_err)
      end
    end

    if curlang ~= "Python" then
      if compiled then setfenv(compiled, environ)
      else setdata(dItems.status, M.mErrorCompile)
      end
    end
  end

  local function call()
    if curlang=="Python" then
      result = compiled
    else
      if curlang=="Lua"   then result = compiled()
      elseif curlang=="C" then result = compiled(cfunction)
      end
      if type(result)=='function' then
        setdata(dItems.status, M.mErrorSubcall)
      elseif not tonumber(result) then
        setdata(dItems.status, M.mErrorCall)
      end
    end
  end

  local function form()
    if curlang == "Python" then
      setdata(dItems.raw, py_formatted.raw)
      setdata(dItems.dec, py_formatted.dec)
      setdata(dItems.oct, py_formatted.oct)
      setdata(dItems.hex, py_formatted.hex)
    else
      result = tonumber(result) or ''
      format(dItems.raw, result)
      format(dItems.dec, result)
      format(dItems.oct, result)
      format(dItems.hex, result)
    end
    setdata(dItems.status, 'ok')
  end

  local chain={reset, compile, call, form}
  local function do_chain(hDlg)
    local ok, msg
    for _,f in ipairs(chain) do
      ok, msg = pcall(f, hDlg)
      if not ok or getdata(dItems.status) then break end
    end
    if not ok then
      reset()
      msg = type(msg)=="string" and msg or "error message is not a string"
      msg = string.match(msg, ".*:%d+: (.*)") or msg
      setdata(dItems.status, msg)
    end
    for i,v in ipairs(items) do
      if v.Update then Send(hDlg, F.DM_SETTEXT, i, getdata(items[i])) end
    end
  end

  local function run_pending(hDlg)
    local mode, fmt = pending_mode, pending_fmt
    pending_mode, pending_fmt = nil, nil
    if mode == "chain" then
      do_chain(hDlg)
    elseif mode == "fmt" then
      if fmt == true then
        do_chain(hDlg)
      elseif fmt then
        format(dItems[fmt], result)
        Send(hDlg, F.DM_SETTEXT, dPos[fmt], getdata(dItems[fmt]))
      end
    end
  end

  local function flush_pending(hDlg)
    if pending_timer then
      pending_timer:Close()
      pending_timer = nil
    end
    if pending_mode then
      run_pending(hDlg)
    end
  end

  local function schedule_pending(hDlg, mode, fmt)
    if mode == "chain" then
      pending_mode = "chain"
      pending_fmt = nil
    elseif pending_mode ~= "chain" then
      pending_mode = "fmt"
      pending_fmt = (pending_fmt == nil or pending_fmt == fmt) and fmt or true
    end
    if pending_timer then
      pending_timer:Close()
    end
    pending_timer = far.Timer(Py_Debounce, function(h)
      h:Close()
      pending_timer = nil
      if not dlg_closed then
        run_pending(hDlg)
      end
    end)
  end

  local function btnCalc_Action(hDlg)
    flush_pending(hDlg)
    if tonumber(result) then
      local txt = Send(hDlg, F.DM_GETTEXT, dPos.calc)
      Send(hDlg, F.DM_ADDHISTORY, dPos.calc, txt)
      Send(hDlg, F.DM_SETTEXT, dPos.calc, result)
    end
    return KEEP_DIALOG_OPEN
  end

  local function btnCopy_Action(hDlg)
    flush_pending(hDlg)
    far.CopyToClipboard(getdata(active_item))
    return KEEP_DIALOG_OPEN
  end

  local function btnIns_Action(hDlg)
    flush_pending(hDlg)
    local txt = getdata(active_item)
    if txt ~= "" then
      far.MacroPost(("print(%q)"):format(txt))
    else
      return KEEP_DIALOG_OPEN
    end
  end

  local function get_language(hDlg)
    return Send(hDlg,F.DM_GETCHECK,dPos.lng_lua)==1 and "Lua" or
           Send(hDlg,F.DM_GETCHECK,dPos.lng_c)==1 and "C" or "Python"
  end

  local function SetFocusOnInput(hDlg)
    if FAR3 then
      Send(hDlg, F.DM_SETFOCUS, dPos.calc)
    else
      far.Timer(10, function(h) -- timer is used due to FAR2 bug
          h:Close()
          Send(hDlg, F.DM_SETFOCUS, dPos.calc)
        end)
    end
  end

  local keyaction = function(hDlg,p1,key)
    if key == "F1" then
      local txt = Send(hDlg, F.DM_GETCHECK, dPos.lng_py)==1 and py_help or strhelp
      far.Message(txt, M.mHelpDlgTitle, nil, 'l')
    else
      local name = keys[key]
      if name then Send(hDlg, F.DM_CLOSE, dPos[name]) end
    end
  end

  items.proc = function(hDlg,msg,p1,p2)
    if msg==F.DN_INITDIALOG then
      curlang = get_language(hDlg)
      do_chain(hDlg)
    ----------------------------------------------------------------------------
    elseif msg==F.DN_EDITCHANGE then
      setdata(items[p1], p2[10])
      if p1==dPos.calc then
        if curlang == "Python" and Py_Debounce > 0 then
          schedule_pending(hDlg, "chain")
        else
          do_chain(hDlg)
        end
      else
        local fmt=items[p1].Fmt
        if fmt then
          if curlang == "Python" and Py_Debounce > 0 then
            schedule_pending(hDlg, "fmt", fmt)
          else
            format(dItems[fmt], result)
            Send(hDlg, F.DM_SETTEXT, dPos[fmt], getdata(dItems[fmt]))
          end
        end
      end
    ----------------------------------------------------------------------------
    elseif msg==F.DN_BTNCLICK then
      if p2 ~= 0 then
        local btn = items[p1]
        if btn.Item then
          active_item = dItems[btn.Item]
        elseif btn.name:find("^lng") then
          if btn.name == "lng_py" and not py_ready then
            local ok, err = init_python()
            if not ok then
              far.Message(err:match("[^\n]+") or err, M.mError, nil, "w")
              SetFocusOnInput(hDlg)
              return DISABLE_CHANGE
            end
          end
          cancel_pending()
          curlang = get_language(hDlg)
          SetFocusOnInput(hDlg)
          do_chain(hDlg)
        end
      end
    ----------------------------------------------------------------------------
    elseif msg==F.DN_HOTKEY then
      if enable_custom_hotkeys then
        local n
        if FAR3 then
          n = tonumber(p2.UnicodeChar)
        else
          n = p2 - F.KEY_ALT0
        end
        if n and n>=0 and n<=4 then
          if n==0 then
            Send(hDlg, F.DM_SETFOCUS, dPos.calc)
          else
            Send(hDlg, F.DM_SETCHECK, dPos.decrad+n-1, 1)
            Send(hDlg, F.DM_SETFOCUS, dPos.decfmt+n-1)
          end
          return HOTKEY_IS_DONE
        end
      end
    ----------------------------------------------------------------------------
    elseif msg=="EVENT_KEY" then
      return keyaction(hDlg, p1, p2)
    ----------------------------------------------------------------------------
    elseif msg==F.DN_CLOSE then
      local ret
      if     p1 == dPos.btnCalc then ret = btnCalc_Action(hDlg)
      elseif p1 == dPos.btnCopy then ret = btnCopy_Action(hDlg)
      elseif p1 == dPos.btnIns  then ret = btnIns_Action(hDlg)
      end
      if ret ~= KEEP_DIALOG_OPEN then
        cancel_pending()
      end
      return ret
    end
  end

  if not enable_custom_hotkeys then
    for _,v in ipairs(items) do
      if v.text and v.text:match("^&[0-4]$") then v.text=v.text:sub(2) end
    end
  end
  dlg:Run()
  dlg_closed = true
  cancel_pending()

end -- local function calculator()

return calculator

