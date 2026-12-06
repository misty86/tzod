// Balance.h
// Gameplay numbers that can be tuned while the game runs: the F9 window, the file balance.cfg,
// and in a network game the host's values, which every peer applies at the same frame.
// The defaults are the numbers of the original 1.51.3. The descriptions are shown in the window.
// This file is cp1251 like the rest of the game's texts.

#pragma once

#define BALANCE_VARS(X) \
	/* common multipliers for quick tuning */ \
	X(damage_factor,            1,   "Множитель всего урона по танкам (2 - вдвое больнее)") \
	X(health_factor,            1,   "Множитель HP всех танков (с оружием тоже), с появления танка") \
	/* vehicle classes (data/scripts/vehicles.lua); applied when a tank appears */ \
	X(default_health,         400,   "Стандартный танк: HP без оружия") \
	X(heavy_health,           600,   "Тяжёлый танк: HP без оружия") \
	X(default_percussion,       1,   "Стандартный: сила удара при столкновении") \
	X(heavy_percussion,      1.5f,   "Тяжёлый: сила удара при столкновении") \
	X(default_fragility,        1,   "Стандартный: урон себе от столкновений") \
	X(heavy_fragility,       0.8f,   "Тяжёлый: урон себе от столкновений") \
	X(default_mass,             1,   "Стандартный: масса") \
	X(heavy_mass,               2,   "Тяжёлый: масса") \
	X(default_inertia,        700,   "Стандартный: инерция поворота корпуса") \
	X(heavy_inertia,         1000,   "Тяжёлый: инерция поворота корпуса") \
	X(default_power,          900,   "Стандартный: тяга двигателя (разгон)") \
	X(heavy_power,           1800,   "Тяжёлый: тяга двигателя (разгон)") \
	X(default_power_rot,       40,   "Стандартный: сила поворота корпуса") \
	X(heavy_power_rot,         48,   "Тяжёлый: сила поворота корпуса") \
	X(default_max_speed,      200,   "Стандартный: скорость, на которую рассчитывают боты") \
	X(heavy_max_speed,        180,   "Тяжёлый: скорость, на которую рассчитывают боты") \
	X(default_max_speed_rot, 3.4f,   "Стандартный: предел скорости поворота корпуса") \
	X(heavy_max_speed_rot,   3.5f,   "Тяжёлый: предел скорости поворота корпуса") \
	X(default_dry_fric_x,     450,   "Стандартный: торможение вперёд-назад") \
	X(heavy_dry_fric_x,       450,   "Тяжёлый: торможение вперёд-назад") \
	X(default_dry_fric_y,    5000,   "Стандартный: боковое сцепление (меньше - занос)") \
	X(heavy_dry_fric_y,      5000,   "Тяжёлый: боковое сцепление (меньше - занос)") \
	X(default_dry_fric_rot,    28,   "Стандартный: торможение поворота корпуса") \
	X(heavy_dry_fric_rot,      27,   "Тяжёлый: торможение поворота корпуса") \
	X(default_vis_fric_x,       2,   "Стандартный: сопротивление на скорости вперёд") \
	X(heavy_vis_fric_x,         2,   "Тяжёлый: сопротивление на скорости вперёд") \
	X(default_vis_fric_y,    2.5f,   "Стандартный: сопротивление боковому скольжению") \
	X(heavy_vis_fric_y,      2.5f,   "Тяжёлый: сопротивление боковому скольжению") \
	X(default_vis_fric_rot,     0,   "Стандартный: сопротивление быстрому повороту") \
	X(heavy_vis_fric_rot,       9,   "Тяжёлый: сопротивление быстрому повороту") \
	X(player_respawn,           2,   "Задержка появления после смерти, с") \
	X(collision_bounce,     0.65f,   "Упругость столкновений: 0.5 - без отскока, больше - сильнее отскок") \
	X(turret_speed,          5.5f,   "Башня: скорость поворота") \
	X(turret_accel,         15.5f,   "Башня: разгон поворота") \
	X(turret_slowdown,      30.1f,   "Башня: торможение поворота") \
	/* weapons: health of a default tank with it (data/scripts/weapons.lua), */ \
	/* damage, projectile speed, reload (applied when the weapon is picked up) */ \
	X(rockets_health,          85,   "Ракеты: HP стандартного танка с ними") \
	X(rockets_damage,          50,   "Ракеты: урон взрыва") \
	X(rockets_speed,          750,   "Ракеты: скорость полёта (и у турелей)") \
	X(rockets_reload,           2,   "Ракеты: перезарядка, с") \
	X(rockets_homing,         600,   "Ракеты: сила самонаведения") \
	X(rockets_homing_time,      4,   "Ракеты: сколько секунд наводятся на цель") \
	X(rockets_mass_factor,  1.16f,   "Ракеты: множитель массы танка") \
	X(rockets_inertia_factor, 1.2f,  "Ракеты: множитель инерции поворота танка") \
	X(autocannon_health,       80,   "Автопушка: HP стандартного танка с ней") \
	X(autocannon_damage,       15,   "Автопушка: урон снаряда") \
	X(autocannon_speed,      1800,   "Автопушка: скорость снаряда") \
	X(autocannon_reload,     3.7f,   "Автопушка: перезарядка обоймы, с") \
	X(cannon_health,          125,   "Тяжёлая пушка: HP стандартного танка с ней") \
	X(cannon_damage,           60,   "Тяжёлая пушка: урон снаряда") \
	X(cannon_speed,          1400,   "Тяжёлая пушка: скорость снаряда (и у турелей)") \
	X(cannon_reload,         0.9f,   "Тяжёлая пушка: перезарядка, с") \
	X(plazma_health,          100,   "Плазма: HP стандартного танка с ней") \
	X(plazma_damage,           30,   "Плазма: урон заряда") \
	X(plazma_speed,           800,   "Плазма: скорость заряда") \
	X(plazma_reload,         0.3f,   "Плазма: перезарядка, с") \
	X(gauss_health,            70,   "Гаусс: HP стандартного танка с ним") \
	X(gauss_damage,            60,   "Гаусс: урон луча") \
	X(gauss_damage_fade,       15,   "Гаусс: потеря урона при пробитии насквозь") \
	X(gauss_speed,          10000,   "Гаусс: скорость луча (и у турелей)") \
	X(gauss_reload,          1.3f,   "Гаусс: перезарядка, с") \
	X(ram_health,             350,   "Таран: HP стандартного танка с ним") \
	X(ram_damage,             100,   "Таран: урон пламени двигателя в секунду") \
	X(ram_percussion,           8,   "Таран: сила удара (с усилителем вдвое)") \
	X(ram_mass_factor,          2,   "Таран: множитель массы танка") \
	X(ram_power_factor,         2,   "Таран: множитель тяги танка") \
	X(ram_percussion_factor,    5,   "Таран: множитель силы удара класса") \
	X(ram_fragility_factor,  0.5f,   "Таран: множитель урона себе от столкновений") \
	X(bfg_health,             110,   "BFG: HP стандартного танка с ним") \
	X(bfg_damage,              60,   "BFG: урон шара в секунду (по радиусу)") \
	X(bfg_speed,              500,   "BFG: скорость шара") \
	X(bfg_reload,            1.1f,   "BFG: перезарядка, с") \
	X(bfg_radius,             200,   "BFG: радиус поражения шара") \
	X(bfg_homing,             500,   "BFG: сила наведения шара") \
	X(bfg_target_speed,       500,   "BFG: чем быстрее цель этой скорости, тем сильнее наведение") \
	X(ripper_health,           80,   "Рипер (диски): HP стандартного танка с ним") \
	X(ripper_damage_min,       20,   "Рипер: урон диска, минимум") \
	X(ripper_damage_max,       28,   "Рипер: урон диска, максимум") \
	X(ripper_damage_fade,       3,   "Рипер: потеря урона за каждый отскок") \
	X(ripper_speed,          2000,   "Рипер: скорость диска") \
	X(ripper_reload,         0.5f,   "Рипер: перезарядка, с") \
	X(minigun_health,          65,   "Пулемёт: HP стандартного танка с ним") \
	X(minigun_damage,           4,   "Пулемёт: урон пули (и у турелей)") \
	X(minigun_speed,         4000,   "Пулемёт: скорость пули (и у турелей)") \
	X(minigun_reload,       0.03f,   "Пулемёт: интервал между пулями, с") \
	X(minigun_relax,            3,   "Пулемёт: за сколько секунд стрельбы разброс максимален") \
	X(minigun_mass_factor,   0.7f,   "Пулемёт: множитель массы танка") \
	X(zippo_health,           130,   "Огнемёт: HP стандартного танка с ним") \
	X(zippo_damage,          4.2f,   "Огнемёт: урон горения в секунду (по радиусу)") \
	X(zippo_damage_hit,      1.2f,   "Огнемёт: урон прямого попадания искры") \
	X(zippo_speed,            600,   "Огнемёт: скорость пламени") \
	X(zippo_reload,         0.02f,   "Огнемёт: интервал выпуска пламени, с") \
	X(zippo_relax,              1,   "Огнемёт: за сколько секунд разгорается в полную силу") \
	/* pickups */ \
	X(weapon_respawn,           6,   "Оружие на карте: появление после подбора, с") \
	X(health_respawn,          15,   "Аптечка: появление, с") \
	X(mine_respawn,            15,   "Мина: появление, с") \
	X(shield_respawn,          30,   "Щит: появление, с") \
	X(shield_time,             20,   "Щит: длительность, с") \
	X(shock_respawn,           15,   "Шок: появление, с") \
	X(shock_time,            1.5f,   "Шок: задержка до разряда, с") \
	X(booster_respawn,         30,   "Усилитель: появление, с") \
	X(booster_time,            20,   "Усилитель: длительность, с")

namespace bal
{
#define BALANCE_DECLARE(name, def, desc) extern float name;
	BALANCE_VARS(BALANCE_DECLARE)
#undef BALANCE_DECLARE
}

struct BalanceVar
{
	const char *name;
	float *value;
	float def;
	const char *desc;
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
