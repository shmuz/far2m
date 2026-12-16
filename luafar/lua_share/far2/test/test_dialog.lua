local asrt = require "far2.assert"

local F = far.Flags

--[[------------------------------------------------------------------------------------------------
0001722: DN_EDITCHANGE is sent an extra time with incorrect information

Description:
  [Far 2.0.1807, Far 3.0.1897]
  Suppose a dialog contains a single DI_EDIT item and no other items.

  As soon as the dialog appears, press a key—for example, W.
  Two DN_EDITCHANGE events are sent instead of one, and in the first event,
  PtrData points to an empty string.

  Subsequent keypresses that change the text are handled correctly;
  no extra spurious events are sent.
--]]------------------------------------------------------------------------------------------------
local function test_mantis_1722()
  local check = 0
  local function DlgProc (hDlg, msg, p1, p2)
    if msg == F.DN_EDITCHANGE then
      check = check + 1
      asrt.eq(p1, 1)
    end
  end
  local Dlg = { {"DI_EDIT", 3,1,56,10, 0,0,0,0, "a"}, }
  mf.acall(far.Dialog, nil,-1,-1,60,3,"Contents",Dlg, 0, DlgProc)
  asrt.istrue(Area.Dialog)
  Keys("W 1 2 3 4 BS Esc")
  asrt.eq(check, 6)
  asrt.eq(Dlg[1][10], "W123")
end

-- 0003070: DI_EDIT + DIF_EDITEXPAND: Environment variables are expanded prematurely
-- * It says: "The DIF_EDITEXPAND flag expands environment variables after the dialog has finished."
--   In fact, the variables are expanded while the dialog is still open,
--   and by the time DN_CLOSE is sent, the handler receives the already-expanded strings.
local function test_mantis_3070()
  local count = 0
  local var = "$HOME"
  local items = {
    { F.DI_EDIT,1,1,18,1,0,"test",nil,F.DIF_EDITEXPAND,var }
  }

  local function proc(hDlg,Msg,Param1,Param2)
    if Msg == F.DN_CLOSE then
      count = count + 1
      local txt = asrt.str(hDlg:GetText(1))
      asrt.eq(txt, var)
    end
  end

  asrt.istrue(Area.Shell)
  mf.acall(far.Dialog,"",-1,-1,20,3,nil,items,nil,proc)
  asrt.istrue(Area.Dialog)
  Keys("Enter")
  asrt.istrue(Area.Shell)

  asrt.eq(count, 1)
  local home = asrt.str(win.GetEnv("HOME"))
  asrt.neq(home, var)
  asrt.eq(home, items[1][10])
end

local function test_all()
  test_mantis_1722()
  test_mantis_3070()
end

return {
  test_all = test_all;
}
