// Balance.h
// Gameplay numbers that can be tuned while the game runs: the F9 window, the file balance.cfg,
// and in a network game the host's values, which every peer applies at the same frame.
// The defaults are the numbers of the original 1.51.3.

#pragma once

#define BALANCE_VARS(X)                                                              \
	/* vehicle classes (data/scripts/vehicles.lua); applied when a tank appears */   \
	X(default_health,        400)  X(heavy_health,        600)                     \
	X(default_percussion,      1)  X(heavy_percussion,    1.5f)                    \
	X(default_fragility,       1)  X(heavy_fragility,     0.8f)                    \
	X(default_mass,            1)  X(heavy_mass,             2)                    \
	X(default_inertia,       700)  X(heavy_inertia,       1000)                    \
	X(default_power,         900)  X(heavy_power,         1800)                    \
	X(default_power_rot,      40)  X(heavy_power_rot,       48)                    \
	X(default_max_speed,     200)  X(heavy_max_speed,      180)                    \
	X(default_max_speed_rot, 3.4f) X(heavy_max_speed_rot,  3.5f)                   \
	X(default_dry_fric_x,    450)  X(heavy_dry_fric_x,     450)                    \
	X(default_dry_fric_y,   5000)  X(heavy_dry_fric_y,    5000)                    \
	X(default_dry_fric_rot,   28)  X(heavy_dry_fric_rot,    27)                    \
	X(default_vis_fric_x,      2)  X(heavy_vis_fric_x,       2)                    \
	X(default_vis_fric_y,   2.5f)  X(heavy_vis_fric_y,    2.5f)                    \
	X(default_vis_fric_rot,    0)  X(heavy_vis_fric_rot,     9)                    \
	X(player_respawn,          2)                                                  \
	X(turret_speed,         5.5f)  X(turret_accel,       15.5f)                    \
	X(turret_slowdown,     30.1f)                                                  \
	/* weapons: health of a default tank with it (data/scripts/weapons.lua), */    \
	/* damage, projectile speed, reload (applied when the weapon is picked up) */  \
	X(rockets_health,         85)  X(rockets_damage,        50)                    \
	X(rockets_speed,         750)  X(rockets_reload,         2)                    \
	X(rockets_homing,        600)  X(rockets_homing_time,    4)                    \
	X(rockets_mass_factor,  1.16f) X(rockets_inertia_factor, 1.2f)                 \
	X(autocannon_health,      80)  X(autocannon_damage,     15)                    \
	X(autocannon_speed,     1800)  X(autocannon_reload,   3.7f)                    \
	X(cannon_health,         125)  X(cannon_damage,         60)                    \
	X(cannon_speed,         1400)  X(cannon_reload,       0.9f)                    \
	X(plazma_health,         100)  X(plazma_damage,         30)                    \
	X(plazma_speed,          800)  X(plazma_reload,       0.3f)                    \
	X(gauss_health,           70)  X(gauss_damage,          60)                    \
	X(gauss_damage_fade,      15)  X(gauss_speed,        10000)                    \
	X(gauss_reload,         1.3f)                                                  \
	X(ram_health,            350)  X(ram_damage,           100)                    \
	X(ram_percussion,          8)  X(ram_mass_factor,        2)                    \
	X(ram_power_factor,        2)  X(ram_percussion_factor,  5)                    \
	X(ram_fragility_factor, 0.5f)                                                  \
	X(bfg_health,            110)  X(bfg_damage,            60)                    \
	X(bfg_speed,             500)  X(bfg_reload,          1.1f)                    \
	X(bfg_radius,            200)  X(bfg_homing,           500)                    \
	X(bfg_target_speed,      500)                                                  \
	X(ripper_health,          80)  X(ripper_damage_min,     20)                    \
	X(ripper_damage_max,      28)  X(ripper_damage_fade,     3)                    \
	X(ripper_speed,         2000)  X(ripper_reload,       0.5f)                    \
	X(minigun_health,         65)  X(minigun_damage,         4)                    \
	X(minigun_speed,        4000)  X(minigun_reload,     0.03f)                    \
	X(minigun_relax,           3)  X(minigun_mass_factor,  0.7f)                   \
	X(zippo_health,          130)  X(zippo_damage,        4.2f)                    \
	X(zippo_damage_hit,     1.2f)  X(zippo_speed,          600)                    \
	X(zippo_reload,        0.02f)  X(zippo_relax,            1)                    \
	/* pickups */                                                                  \
	X(weapon_respawn,          6)  X(health_respawn,        15)                    \
	X(mine_respawn,           15)  X(shield_respawn,        30)                    \
	X(shield_time,            20)  X(shock_respawn,         15)                    \
	X(shock_time,           1.5f)  X(booster_respawn,       30)                    \
	X(booster_time,           20)

namespace bal
{
#define BALANCE_DECLARE(name, def) extern float name;
	BALANCE_VARS(BALANCE_DECLARE)
#undef BALANCE_DECLARE
}

struct BalanceVar
{
	const char *name;
	float *value;
	float def;
};

const BalanceVar* GetBalanceVars(size_t *count);
const BalanceVar* FindBalanceVar(const std::string &name);

// sets a value locally and updates the Lua table 'balance'; false if there is no such parameter
bool SetBalance(const std::string &name, float value);
void ResetBalance();
void LoadBalance(const char *fileName);  // defaults, then the values found in the file
bool SaveBalance(const char *fileName);
void UpdateLuaBalance();                 // the Lua scripts read the vehicle numbers from 'balance'

#define FILE_BALANCE "balance.cfg"

// end of file
