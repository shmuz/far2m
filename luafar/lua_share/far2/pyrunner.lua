-- Shared out-of-process Python 3 runner & Far 3 / far2m helper library
-- Place in:
--   Far 3: %FARPROFILE%\Macros\modules\pyrunner.lua
--   far2m: ~/.config/far2m/Macros/modules/pyrunner.lua

local F = far.Flags
local M = {}

M.IS_WIN = package.config:sub(1, 1) == "\\"
M.SEP    = M.IS_WIN and "\\" or "/"
M.HAS_TASKBAR_PROGRESS = M.IS_WIN

local uchar = ("").char
local B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"

-- Byte-oriented Base64 encoder (uses string.byte/sub explicitly because
-- LuaFAR replaces the string metatable with unicode.utf8).
function M.base64_encode(data)
  local out = {}
  local n = #data
  local byte, sub = string.byte, string.sub
  local floor = math.floor
  for i = 1, n, 3 do
    local a = byte(data, i)
    local b = byte(data, i + 1)
    local c = byte(data, i + 2)
    local v = a * 0x10000 + (b or 0) * 0x100 + (c or 0)
    local i1 = floor(v / 0x40000) % 64 + 1
    local i2 = floor(v / 0x1000) % 64 + 1
    local i3 = floor(v / 0x40) % 64 + 1
    local i4 = v % 64 + 1
    out[#out + 1] = sub(B64, i1, i1)
                 .. sub(B64, i2, i2)
                 .. (b and sub(B64, i3, i3) or "=")
                 .. (c and sub(B64, i4, i4) or "=")
  end
  return table.concat(out)
end

-- Uses only single quotes and no backslashes or cmd.exe metacharacters.
local PY_LOADER = table.concat({
  "import base64,os,signal,sys",
  "hasattr(signal,'SIGPIPE') and signal.signal(signal.SIGPIPE,signal.SIG_DFL)",
  "hasattr(sys.stdout,'reconfigure') and sys.stdout.reconfigure(encoding='utf-8',errors='replace')",
  "sys.argv[1]=='1' and print(chr(1)+'PID'+chr(9)+str(os.getpid()),flush=True)",
  "c=base64.b64decode(sys.argv[2]).decode('utf-8')",
  "sys.argv=['']+[os.fsdecode(base64.b64decode(a)) for a in sys.argv[3:]]",
  "exec(compile(c,'pyrunner','exec'),{'__name__':'__main__'})",
}, ";")

local PY_PROBE = "import sys; assert sys.version_info >= (3, 7); print('PY3OK\\t' + sys.executable)"

local script_cache = setmetatable({}, { __mode = "k" })
local verified_cache = {}
local default_python
local resolved_default

local function encode_script(script)
  local b64 = script_cache[script]
  if not b64 then
    b64 = M.base64_encode(script)
    script_cache[script] = b64
  end
  return b64
end

local function sh_quote(s)
  return "'" .. tostring(s):gsub("'", "'\\''") .. "'"
end

local function win_quote(s)
  s = tostring(s)
  s = s:gsub('(\\*)"', '%1%1\\"')
  s = s:gsub('(\\+)$', '%1%1')
  return '"' .. s .. '"'
end

local function normalize_cmd(py)
  if type(py) == "table" then
    return py
  elseif type(py) == "string" and py ~= "" then
    return { py }
  end
  return nil
end

local function build_cmd(py_cmd, script, args, emit_pid)
  local quote = M.IS_WIN and win_quote or sh_quote
  local parts = {}

  if not M.IS_WIN then
    parts[#parts + 1] = "exec 2>&1; exec"
  end
  for _, tok in ipairs(py_cmd) do
    parts[#parts + 1] = quote(tok)
  end

  parts[#parts + 1] = "-I -X utf8 -u -c"
  parts[#parts + 1] = quote(PY_LOADER)
  parts[#parts + 1] = quote(emit_pid and "1" or "0")
  parts[#parts + 1] = quote(encode_script(script))

  if args then
    for _, a in ipairs(args) do
      parts[#parts + 1] = quote(M.base64_encode(tostring(a)))
    end
  end

  if M.IS_WIN then
    parts[#parts + 1] = "2>&1"
    return '"' .. table.concat(parts, " ") .. '"'
  end
  return table.concat(parts, " ")
end

function M.kill_process(pid)
  if not pid then return end
  local cmd = M.IS_WIN
    and ('"taskkill /F /T /PID ' .. pid .. ' 2>&1"')
    or  ("kill -TERM " .. pid .. " 2>/dev/null")
  local p = io.popen(cmd, "r")
  if p then
    p:read("*a")
    p:close()
  end
end

-- Set a global default Python command (string or argv table, e.g. {"py", "-3.12"}).
function M.configure(opts)
  if opts and opts.python ~= nil then
    default_python = normalize_cmd(opts.python)
    resolved_default = nil
  end
end

local function is_py_launcher(cand)
  local first = cand[1] and cand[1]:lower()
  return M.IS_WIN and (first == "py" or first == "py.exe")
end

local function probe_candidate(cand)
  local key = table.concat(cand, "\0")
  if verified_cache[key] then
    return verified_cache[key]
  end

  local pipe, err = io.popen(build_cmd(cand, PY_PROBE, nil, false), "r")
  if not pipe then
    return nil, tostring(err)
  end

  local resolved_exe
  local raw = {}
  for line in pipe:lines() do
    line = line:gsub("\r$", "")
    raw[#raw + 1] = line
    local exe = line:match("^PY3OK\t(.*)$")
    if exe then
      resolved_exe = exe
    end
  end
  local ok = pipe:close()

  if ok and resolved_exe then
    local target = (resolved_exe ~= "" and (#cand == 1 or is_py_launcher(cand)))
      and { resolved_exe } or cand
    verified_cache[key] = target
    return target
  end
  return nil, #raw > 0 and table.concat(raw, "\n") or nil
end

function M.find_python(opts)
  local custom = opts and normalize_cmd(opts.python)
  if custom then
    local py, err = probe_candidate(custom)
    if py then return py end
    return nil, err or ("Could not run Python 3.7+ via: " .. table.concat(custom, " "))
  end

  if resolved_default then
    return resolved_default
  end

  local candidates
  if default_python then
    candidates = { default_python }
  elseif M.IS_WIN then
    candidates = { { "py", "-3" }, { "python" }, { "python3" } }
  else
    candidates = { { "python3" }, { "python" } }
  end

  local last_err
  for _, cand in ipairs(candidates) do
    local py, err = probe_candidate(cand)
    if py then
      resolved_default = py
      return py
    end
    if err then last_err = err end
  end

  return nil, last_err or "Could not find Python 3.7+ in PATH."
end

-- One-shot execution.
-- Returns: lines_table (on exit 0) OR nil, error_message.
function M.run(script, args, opts)
  local py_cmd, err = M.find_python(opts)
  if not py_cmd then
    return nil, err
  end

  local pipe, perr = io.popen(build_cmd(py_cmd, script, args, false), "r")
  if not pipe then
    return nil, "Failed to run Python: " .. tostring(perr)
  end

  local lines = {}
  for line in pipe:lines() do
    lines[#lines + 1] = line:gsub("\r$", "")
  end
  local ok = pipe:close()
  if not ok then
    local msg = #lines > 0 and table.concat(lines, "\n") or "Python process exited with an error."
    return nil, msg
  end
  return lines
end

-- Streaming execution with automatic PID capture and cancellation.
-- handler(line) is called for each output line; return false to cancel & terminate Python.
-- Returns:
--   true                  on normal exit 0
--   false, "cancelled"    if handler returned false
--   false, "exit"         on non-zero exit
--   nil, error_message    if Python could not be launched
function M.stream(script, args, handler, opts)
  local py_cmd, err = M.find_python(opts)
  if not py_cmd then
    return nil, err
  end

  local pipe, perr = io.popen(build_cmd(py_cmd, script, args, true), "r")
  if not pipe then
    return nil, "Failed to run Python: " .. tostring(perr)
  end

  local pid
  local cancelled = false
  for line in pipe:lines() do
    line = line:gsub("\r$", "")
    if not pid then
      local p = line:match("^\001PID\t(%d+)$")
      if p then
        pid = p
        line = nil
      end
    end
    if line ~= nil and handler(line) == false then
      cancelled = true
      break
    end
  end

  if cancelled then
    M.kill_process(pid)
  end
  local ok = pipe:close()

  if cancelled then
    return false, "cancelled"
  end
  if not ok then
    return false, "exit"
  end
  return true
end

--------------------------------------------------------------------------------
-- Shared Far 3 / far2m path & UI helpers
--------------------------------------------------------------------------------

function M.is_abs_path(p)
  if M.IS_WIN then
    return p:match("^%a:[/\\]") ~= nil or p:sub(1, 2) == "\\\\" or p:sub(1, 1) == "\\"
  end
  return p:sub(1, 1) == "/"
end

function M.join_path(dir, name)
  if win.JoinPath then
    return win.JoinPath(dir, name)
  end
  if dir == "" then return name end
  local last = dir:sub(-1)
  if last == "\\" or last == "/" then
    return dir .. name
  end
  return dir .. M.SEP .. name
end

function M.get_current_file(allow_dirs)
  local item = panel.GetCurrentPanelItem(nil, 1)
  if not item or not item.FileName then return nil end

  local fname = item.FileName
  local fullname = M.is_abs_path(fname) and fname
                    or M.join_path(panel.GetPanelDirectory(nil, 1).Name, fname)
  local attr = win.GetFileAttr(fullname)
  if not attr or (not allow_dirs and attr:find("d")) then
    return nil
  end
  return fullname, fname
end

function M.format_num(num)
  local s = tostring(num)
  local len = #s
  s = s:gsub("()", function(pos)
    return pos > 1 and pos < len and (len - pos) % 3 == 2 and ","
  end)
  return s
end

function M.truncate_path(path, width)
  local prefix = M.IS_WIN and 3 or 12
  local suffix = width - prefix - 3
  local len = path:len()
  if len <= width then
    return path .. (" "):rep(width - len)
  end
  return path:sub(1, prefix) .. "..." .. path:sub(-suffix)
end

function M.progress_bar(bar_len, ratio)
  local uchar1, uchar2 = uchar(9608), uchar(9617)
  local clamped = math.max(0, math.min(1, ratio))
  local filled = math.floor(clamped * bar_len + 0.5)
  return uchar1:rep(filled) .. uchar2:rep(bar_len - filled) .. (" %3d%%"):format(clamped * 100)
end

function M.check_escape(prompt, title)
  if win.ExtractKey() == "ESCAPE" then
    return 1 == far.Message(prompt or "Break the operation?", title or "Confirm", "Yes;No", "w")
  end
  return false
end

function M.set_taskbar_progress(done, total)
  if M.HAS_TASKBAR_PROGRESS then
    far.AdvControl(F.ACTL_SETPROGRESSVALUE, nil, { Completed = done, Total = total })
  end
end

function M.clear_taskbar_progress()
  if M.HAS_TASKBAR_PROGRESS then
    far.AdvControl(F.ACTL_SETPROGRESSSTATE, F.TBPS_NOPROGRESS)
  end
end

return M
