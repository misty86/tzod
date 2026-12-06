-- func.lua
-- defines some usefull functions

local upval_dofile = dofile
function dofile(filename)
	upval_dofile("data/" .. filename)
end

local upval_loadfile = loadfile
function loadfile(filename)
	upval_loadfile("data/" .. filename)
end


function msgbox(handler_func, text, option1, option2, option3)
 print "msgbox function is deprecated; use service \"msgbox\" instead"
 if exists "__msgbox_deprecated_workaround_service" then 
  kill "__msgbox_deprecated_workaround_service"
 end
 user.__msgbox_deprecated_workaround_handler = handler_func
 service("msgbox", {
  name="__msgbox_deprecated_workaround_service",
  text=text,
  on_select=[[
    user.__msgbox_deprecated_workaround_handler(n)
    user.__msgbox_deprecated_workaround_handler = nil
  ]],
  option1=option1 or "OK",
  option2=option2,
  option3=option3,
 })
end


-- makes a deep copy of a given table (the 2nd param is optional and for internal use)
-- circular dependencies are correctly copied.
function tcopy(t, lookup_table)
 local copy = {}
 for i,v in pairs(t) do
  if type(v) ~= "table" then
   copy[i] = v
  else
   lookup_table = lookup_table or {}
   lookup_table[t] = copy
   if lookup_table[v] then
    copy[i] = lookup_table[v] -- we already copied this table. reuse the copy.
   else
    copy[i] = tcopy(v,lookup_table) -- not yet copied. copy it.
   end
  end
 end
 return copy
end


-- the numbers of a class come from the balance settings (balance.cfg, the F9 window, the host)
local function apply_balance(cls, v)
 local b, p = balance, cls .. "_"
 if not b or not b[p.."health"] then return end -- a class without balance entries keeps its own numbers
 v.health     = b[p.."health"] * b.base_health -- a share of the base HP
 v.percussion = b[p.."percussion"]
 v.fragility  = b[p.."fragility"]
 v.mass       = b[p.."mass"]
 v.inertia    = b[p.."inertia"]
 v.dry_fric   = {b[p.."dry_fric_x"], b[p.."dry_fric_y"], b[p.."dry_fric_rot"]}
 v.vis_fric   = {b[p.."vis_fric_x"], b[p.."vis_fric_y"], b[p.."vis_fric_rot"]}
 v.power      = {b[p.."power"], b[p.."power_rot"]}
 v.max_speed  = {b[p.."max_speed"], b[p.."max_speed_rot"]}
end

-- gets original class and modify it by weapon
function getvclass(cls, weap)
 local tmp = tcopy(classes[cls])
 apply_balance(cls, tmp)
 if weap then
  gc[weap].attach(tmp) -- pass copy of vehicle class desc to the weapon
 end
 return tmp            -- and return modified class desc
end


-- end of file
