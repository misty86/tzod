// Balance.h
// Gameplay numbers that can be tuned while the game runs: the F9 window, the file balance.cfg,
// and in a network game the host's values, which every peer applies at the same frame.
// The defaults are based on 1.51.3. The descriptions are shown in the window.
// The source is UTF-8; the compiler stores the texts in cp1251, as the game's font needs.

#pragma once

#define BALANCE_VARS(X) \
	/* common multipliers for quick tuning */ \
	X(base_damage,             50,   "Базовый урон: урон оружия ниже задан долями от него (ракета 1 = 50)") \
	X(base_health,            100,   "Базовое HP: HP танков ниже задано долями от него (ракеты 0.85 = 85 HP)") \
	X(diggers_boost,            1,   "Копатели: особое разрушение кирпичей (1 вкл., 0 прежний баланс)") \
	X(tank_wall_assist,         1,   "Танки: помощь у стен и быстрый поворот (1 вкл., 0 прежнее управление)") \
	/* vehicle classes (data/scripts/vehicles.lua); applied when a tank appears */ \
	X(default_health,           4,   "Стандартный танк: HP без оружия, x base_health") \
	X(heavy_health,             6,   "Тяжёлый танк: HP без оружия, x base_health") \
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
	X(hit_impulse,              1,   "Отбрасывание от попадания снаряда, множитель (все снаряды)") \
	X(explosion_impulse,        1,   "Отбрасывание взрывом, множитель") \
	X(turret_speed,          5.5f,   "Башня: скорость поворота") \
	X(turret_accel,         15.5f,   "Башня: разгон поворота") \
	X(turret_slowdown,      30.1f,   "Башня: торможение поворота") \
	/* weapons: health of a default tank with it (data/scripts/weapons.lua), */ \
	/* damage, projectile speed, reload (applied when the weapon is picked up) */ \
	X(rockets_health,       0.85f,   "Ракеты: HP стандартного танка с ними, x base_health") \
	X(rockets_damage,           1,   "Ракеты: урон взрыва, x base_damage") \
	X(rockets_speed,          750,   "Ракеты: скорость полёта (и у турелей)") \
	X(rockets_range,          24,   "Ракеты: дальность полёта (в клетках)") \
	X(rockets_reload,           2,   "Ракеты: перезарядка, с") \
	X(rockets_homing,         600,   "Ракеты: сила самонаведения") \
	X(rockets_homing_time,      4,   "Ракеты: сколько секунд наводятся на цель") \
	X(rockets_mass_factor,  1.16f,   "Ракеты: множитель массы танка") \
	X(rockets_inertia_factor, 1.2f,  "Ракеты: множитель инерции поворота танка") \
	X(autocannon_health,     0.8f,   "Автопушка: HP стандартного танка с ней, x base_health") \
	X(autocannon_damage,     0.3f,   "Автопушка: урон снаряда, x base_damage") \
	X(autocannon_speed,      1800,   "Автопушка: скорость снаряда") \
	X(autocannon_range,       18,   "Автопушка: дальность полёта (в клетках)") \
	X(autocannon_reload,     3.7f,   "Автопушка: перезарядка обоймы, с") \
	X(cannon_health,        1.25f,   "Тяжёлая пушка: HP стандартного танка с ней, x base_health") \
	X(cannon_damage,         1.2f,   "Тяжёлая пушка: урон снаряда, x base_damage") \
	X(cannon_speed,          1400,   "Тяжёлая пушка: скорость снаряда (и у турелей)") \
	X(cannon_range,           30,   "Тяжёлая пушка: дальность полёта (в клетках)") \
	X(cannon_reload,         0.9f,   "Тяжёлая пушка: перезарядка, с") \
	X(cannon_recoil,           80,   "Тяжёлая пушка: отдача при выстреле (с усилителем её нет)") \
	X(plazma_health,            1,   "Плазма: HP стандартного танка с ней, x base_health") \
	X(plazma_damage,         0.6f,   "Плазма: урон заряда, x base_damage") \
	X(plazma_speed,           800,   "Плазма: скорость заряда") \
	X(plazma_range,           14,   "Плазма: дальность полёта (в клетках)") \
	X(plazma_reload,         0.3f,   "Плазма: перезарядка, с") \
	X(gauss_health,          0.7f,   "Гаусс: HP стандартного танка с ним, x base_health") \
	X(gauss_damage,          1.2f,   "Гаусс: урон луча, x base_damage") \
	X(gauss_damage_fade,     0.3f,   "Гаусс: потеря урона при пробитии насквозь, x base_damage") \
	X(gauss_speed,          10000,   "Гаусс: скорость луча (и у турелей)") \
	X(gauss_reload,          1.3f,   "Гаусс: перезарядка, с") \
	X(ram_health,            3.5f,   "Таран: HP стандартного танка с ним, x base_health") \
	X(ram_damage,               2,   "Таран: урон пламени двигателя в секунду, x base_damage") \
	X(ram_range,          1.5625f,   "Таран: длина струи двигателя (в клетках)") \
	X(ram_percussion,          30,   "Таран: сила удара (с усилителем вдвое)") \
	X(ram_mass_factor,          2,   "Таран: множитель массы танка") \
	X(ram_power_factor,         2,   "Таран: множитель тяги танка") \
	X(ram_percussion_factor,   30,   "Таран: множитель силы удара класса") \
	X(ram_fragility_factor,  0.5f,   "Таран: множитель урона себе от столкновений") \
	X(ram_fuel_use,          0.2f,   "Таран: расход топлива за секунду работы (полный бак = 1)") \
	X(ram_fuel_regen,        0.1f,   "Таран: восстановление топлива за секунду") \
	X(bfg_health,            1.1f,   "BFG: HP стандартного танка с ним, x base_health") \
	X(bfg_damage,            1.2f,   "BFG: урон шара в секунду (по радиусу), x base_damage") \
	X(bfg_speed,              500,   "BFG: скорость шара") \
	X(bfg_range,              16,   "BFG: дальность полёта (в клетках)") \
	X(bfg_reload,            1.1f,   "BFG: перезарядка, с") \
	X(bfg_radius,             200,   "BFG: радиус поражения шара") \
	X(bfg_homing,             500,   "BFG: сила наведения шара") \
	X(bfg_target_speed,       500,   "BFG: чем быстрее цель этой скорости, тем сильнее наведение") \
	X(ripper_health,         0.8f,   "Рипер (диски): HP стандартного танка с ним, x base_health") \
	X(ripper_damage_min,     0.4f,   "Рипер: урон диска, минимум, x base_damage") \
	X(ripper_damage_max,    0.56f,   "Рипер: урон диска, максимум, x base_damage") \
	X(ripper_damage_fade,   0.06f,   "Рипер: потеря урона за каждый отскок, x base_damage") \
	X(ripper_speed,          2000,   "Рипер: скорость диска") \
	X(ripper_range,           22,   "Рипер: дальность полёта (в клетках)") \
	X(ripper_reload,         0.5f,   "Рипер: перезарядка, с") \
	X(minigun_health,       0.65f,   "Пулемёт: HP стандартного танка с ним, x base_health") \
	X(minigun_damage,       0.08f,   "Пулемёт: урон пули (и у турелей), x base_damage") \
	X(minigun_speed,         4000,   "Пулемёт: скорость пули (и у турелей)") \
	X(minigun_range,           8,   "Пулемёт: дальность полёта (в клетках)") \
	X(minigun_reload,       0.03f,   "Пулемёт: интервал между пулями, с") \
	X(minigun_relax,            3,   "Пулемёт: за сколько секунд стрельбы разброс максимален") \
	X(minigun_mass_factor,   0.7f,   "Пулемёт: множитель массы танка") \
	X(zippo_health,          1.3f,   "Огнемёт: HP стандартного танка с ним, x base_health") \
	X(zippo_damage,       0.084f,   "Огнемёт: урон горения в секунду (по радиусу), x base_damage") \
	X(zippo_damage_hit,   0.024f,   "Огнемёт: урон прямого попадания искры, x base_damage") \
	X(zippo_speed,            600,   "Огнемёт: скорость пламени") \
	X(zippo_range,             10,   "Огнемёт: дальность полёта (в клетках)") \
	X(zippo_reload,         0.02f,   "Огнемёт: интервал выпуска пламени, с") \
	X(zippo_relax,              1,   "Огнемёт: за сколько секунд разгорается в полную силу") \
	X(zippo_length,             1,   "Огнемёт: длина струи (время жизни пламени), множитель") \
	/* Battle Royale: full intervals, including spin-up */ \
	X(royale_bfg_interval,       7.5f, "Королевская битва: BFG, интервал с зарядкой, с") \
	X(royale_gauss_interval,     3.0f,  "Королевская битва: Гаусс, интервал выстрелов, с") \
	X(royale_rockets_interval,   1.43f, "Королевская битва: ракеты, пауза между залпами, с") \
	X(royale_autocannon_interval,2.15f, "Королевская битва: автопушка, пауза между обоймами, с") \
	/* pickups */ \
	X(weapon_respawn,           6,   "Оружие: появление на своём месте после того, как пропало, с") \
	X(weapon_stay,             15,   "Выпавшее оружие: сколько лежит на земле, прежде чем пропасть, с") \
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
float GetBalanceDefault(const float *var); // the default of a bal:: variable

// sets a value locally and updates the Lua table 'balance'; false if there is no such parameter
bool SetBalance(const std::string &name, float value);
void ResetBalance();
void LoadBalance(const char *fileName);  // defaults, then the values found in the file
bool SaveBalance(const char *fileName);
void UpdateLuaBalance();                 // the Lua scripts read the vehicle numbers from 'balance'

#define FILE_BALANCE "balance.cfg"

// end of file
