-- weapons description
-- written by Insert
-------------------------------------------------------------------------------

-- helper functions
-- h is the health of a default tank with this weapon as a share of balance.base_health
-- (balance.<weapon>_health); veh.health is already default_health * base_health
local function adjust_health(veh, h)
  veh.health = veh.health * (h / balance.default_health)
end

-------------------------------------------------------------------------------

function gc.weap_rockets.attach(veh)
  adjust_health(veh, balance.rockets_health)
  veh.mass = veh.mass * balance.rockets_mass_factor
  veh.inertia = veh.inertia * balance.rockets_inertia_factor
end

-------------------------------------------------------------------------------

function gc.weap_autocannon.attach(veh)
--  message("Установлено орудие: автоматическая пушка")
  adjust_health(veh, balance.autocannon_health)
end

-------------------------------------------------------------------------------

function gc.weap_cannon.attach(veh)
--  message("Установлено орудие: тяжелая пушка")
  adjust_health(veh, balance.cannon_health)
end

-------------------------------------------------------------------------------

function gc.weap_plazma.attach(veh)
--  message("Установлено орудие: плазменная пушка")
  adjust_health(veh, balance.plazma_health)
end

-------------------------------------------------------------------------------

function gc.weap_gauss.attach(veh)
  adjust_health(veh, balance.gauss_health)
end

-------------------------------------------------------------------------------

function gc.weap_ram.attach(veh)
  adjust_health(veh, balance.ram_health)
  veh.mass = veh.mass * balance.ram_mass_factor
  veh.power[1] = veh.power[1] * balance.ram_power_factor
  veh.percussion  = veh.percussion * balance.ram_percussion_factor
  veh.fragility   = veh.fragility * balance.ram_fragility_factor
end

-------------------------------------------------------------------------------

function gc.weap_bfg.attach(veh)
  adjust_health(veh, balance.bfg_health)
end

-------------------------------------------------------------------------------

function gc.weap_ripper.attach(veh)
  adjust_health(veh, balance.ripper_health)
end

-------------------------------------------------------------------------------

function gc.weap_minigun.attach(veh)
  veh.mass = veh.mass * balance.minigun_mass_factor
  adjust_health(veh, balance.minigun_health)
end

function gc.weap_zippo.attach(veh)
  adjust_health(veh, balance.zippo_health)
end

-------------------------------------------------------------------------------
-- end of file
