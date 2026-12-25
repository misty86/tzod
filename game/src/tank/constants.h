// constants.h

#pragma once

#include "Balance.h" // the gameplay numbers below can be tuned at run time

//-----------------------------------------------------------------------------
// z-уровни
enum enumZOrder
{
	Z_EDITOR,           // метки в редакторе
	Z_WATER,            // вода
	Z_GAUSS_RAY,        // луч от Гаусса (проходит под стенами и над водой)
	Z_WALLS,            // стены
	Z_FREE_ITEM,        // лежащий на земле предмет (не виден под танком)
	Z_VEHICLES,         // танки
	Z_ATTACHED_ITEM,    // предмет, установленый на танке (оружие и т.д.)
	Z_PROJECTILE,       // летящие снаряды
	Z_EXPLODE,          // взрывы
	Z_VEHICLE_LABEL,    // метки на танке (прицел, здоровье, ...)
	Z_PARTICLE,         // частицы, дым
	Z_WOOD,             // лес
	//------------------//
	Z_COUNT,            //
	//------------------//
	Z_NONE = 0x7FFFFFFF // не рисуется
};


//-----------------------------------------------------------------------------
// Параметы таблицы фрагов
#define SCORE_POS_NUMBER     16
#define SCORE_POS_NAME       48
#define SCORE_POS_SCORE      16 // от правого края таблицы
#define SCORE_LIMITS_LEFT    64
#define SCORE_TIMELIMIT_TOP  16
#define SCORE_FRAGLIMIT_TOP  36
#define SCORE_NAMES_TOP      64
#define SCORE_ROW_HEIGHT     24

//-----------------------------------------------------------------------------
// Параметры уровня
#define LEVEL_MINSIZE   16
#define LEVEL_MAXSIZE   512
#define CELL_SIZE       32             // размер клетки
#define LOCATION_SIZE   (CELL_SIZE*4)  // размер локации (должен быть как минимум
                                       // в 1 раз больша любого объекта)

#define MAX_GAMESPEED   200
#define MIN_GAMESPEED   20

#define MAX_TIMELIMIT   1000
#define MAX_FRAGLIMIT   10000
#define DEFAULT_ROUND_WINS  10
#define MAX_ROUND_WINS      10000

#define MAX_NETWORKSPEED    60
#define MIN_NETWORKSPEED    10

#define MAX_LATENCY         10
#define MIN_LATENCY         1


//-----------------------------------------------------------------------------
// Параметры оружия
#define WEAP_MG_TIME_RELAX bal::minigun_relax    // время восстановления прицела у пулемета

#define WEAP_RL_HOMMING_FACTOR bal::rockets_homing  // к-нт наводимости ракеты
#define WEAP_RL_HOMMING_TIME bal::rockets_homing_time    // время до потери цели для ракеты

#define WEAP_BFG_TARGET_SPEED bal::bfg_target_speed
#define WEAP_BFG_HOMMING_FACTOR bal::bfg_homing  // к-нт наводимости bfg
#define WEAP_BFG_RADIUS bal::bfg_radius  // радиус повреждения шарика bfg

#define WEAP_RAM_PERCUSSION bal::ram_percussion

#define WEAP_ZIPPO_TIME_RELAX bal::zippo_relax

// скорости всякие
#define SPEED_ROCKET bal::rockets_speed
#define SPEED_PLAZMA bal::plazma_speed
#define SPEED_BULLET bal::minigun_speed
#define SPEED_TANKBULLET bal::cannon_speed
#define SPEED_GAUSS bal::gauss_speed
#define SPEED_ACBULLET bal::autocannon_speed
#define SPEED_DISK bal::ripper_speed
#define SPEED_BFGCORE bal::bfg_speed
#define SPEED_FIRE bal::zippo_speed
#define SPEED_SMOKE          vec2d(0, -40.0f)

// повреждение от снарядов
#define DAMAGE_ROCKET_AK47 (bal::base_damage * bal::rockets_damage)
#define DAMAGE_BULLET (bal::base_damage * bal::minigun_damage)
#define DAMAGE_PLAZMA (bal::base_damage * bal::plazma_damage)
#define DAMAGE_TANKBULLET (bal::base_damage * bal::cannon_damage)
#define DAMAGE_BFGCORE (bal::base_damage * bal::bfg_damage)
#define DAMAGE_FIRE (bal::base_damage * bal::zippo_damage)
#define DAMAGE_FIRE_HIT (bal::base_damage * bal::zippo_damage_hit)
#define DAMAGE_ACBULLET (bal::base_damage * bal::autocannon_damage)
#define DAMAGE_GAUSS (bal::base_damage * bal::gauss_damage)
#define DAMAGE_GAUSS_FADE (bal::base_damage * bal::gauss_damage_fade)
#define DAMAGE_DISK_MIN (bal::base_damage * bal::ripper_damage_min)
#define DAMAGE_DISK_MAX (bal::base_damage * bal::ripper_damage_max)
#define DAMAGE_DISK_FADE (bal::base_damage * bal::ripper_damage_fade)
#define DAMAGE_RAM_ENGINE (bal::base_damage * bal::ram_damage)


// скорость анимации
#define ANIMATION_FPS        25.0f  // кадры в секунду


// Расстояние до прицела
#define CH_DISTANCE_NORMAL  200.0f  // обычный
#define CH_DISTANCE_THIN    150.0f  // у пулемета

// вращение башни танка
#define TOWER_ROT_SPEED bal::turret_speed   // максимальная скорость
#define TOWER_ROT_ACCEL bal::turret_accel   // ускорение
#define TOWER_ROT_SLOWDOWN bal::turret_slowdown   // замедление

// время действия
#define BOOSTER_TIME bal::booster_time
#define PROTECT_TIME bal::shield_time


//-----------------------------------------------------------------------------
// полезность предметов

// если полезность <= AIP_NOTREQUIRED то бот игнорирует предмет
#define AIP_NOTREQUIRED     0.0f

// эталоный уровень полезности
#define AIP_NORMAL          1.0f

// с расстоянием полезность уменьшается: p = (base - AIP_NORMAL * l / AI_MAX_DEPTH)
// где base - базовый уровень полезности, l - расстояние в клетках


#define AIP_WEAPON_NORMAL   (AIP_NORMAL)        // полезность оружия, когда танк безоружен
#define AIP_WEAPON_FAVORITE (AIP_NORMAL / 2)    // бонус для любимого оружия
#define AIP_WEAPON_ADVANCED (AIP_NORMAL / 2)    // полезность оружия с прицепленным бестером
#define AIP_HEALTH          (AIP_NORMAL)        // полезность аптеки, когда здоровье танка на нуле
#define AIP_BOOSTER         (AIP_NORMAL)        // бустер оружия
#define AIP_BOOSTER_HAVE    (AIP_BOOSTER / 10)  // если бустер уже есть
#define AIP_SHOCK           (AIP_NORMAL)        // электрошок
#define AIP_INVULN          (AIP_NORMAL)        // неуязвимость

#define AI_MAX_DEPTH   50.0f
#define AI_MAX_SIGHT   20.0f
#define AI_MAX_LEVEL   4U

//-----------------------------------------------------------------------------
// Параметры стационарных установок
#define TURET_ROCKET_RELOAD  0.9f
#define TURET_CANON_RELOAD   0.4f
#define TURET_SIGHT_RADIUS   500

//-----------------------------------------------------------------------------
// Параметры игрока
#define PLAYER_RESPAWNTIME bal::player_respawn  // задержка рождения игрока


//-----------------------------------------------------------------------------
// Совместимость

#ifndef TZOD_VERSION
#define TZOD_VERSION     "dev" // a release build gets its version from the tag (CMake -DTZOD_VERSION=1.52.0)
#endif
#define TZOD_REPO        "misty86/tzod" // the GitHub repository of the releases (Updater.cpp)
#define TXT_VERSION      "Tank: Zone of Death " TZOD_VERSION
#define TXT_WNDCLASS     "TankMainWindow"

// версия  файла  Save  для  первичной  проверки на корректность.
// файлы  с  отличающейся  версией не будут отображаться в списке
#define VERSION    0x1513

//-----------------------------------------------------------------------------
// Ограничения

// максимальное число игроков
#define MAX_PLAYERS     32
#define DIGGERS_PLAYERS 12
#define MAX_HUMANS       4

// максимальное число команд в командных играх (включая 0)
#define MAX_TEAMS        6

// максимальное время dt. Если при сильных тормозах dt вдруг
// окажется больше, то оно принудительно будет уменьшено до MAX_DT
#define MAX_DT           0.05f

#define MAX_DT_FIXED     0.02f

//-----------------------------------------------------------------------------
// Типы игры

// режим редактора.
// в этом режиме не активны timelimit и fraglimit,
// редактор доступен всегда
#define GT_EDITOR        0

// тип игры deathmatch. каждый сам за себя.
#define GT_DEATHMATCH    1

// main menu intro
#define GT_INTRO         2

//-----------------------------------------------------------------------------
// файлы
#define DIR_SCRIPTS      "scripts"
#define DIR_SAVE         "save"
#define DIR_MAPS         "maps"
#define DIR_SKINS        "skins"
#define DIR_THEMES       "themes"
#define DIR_MUSIC        "music"
#define DIR_SOUND        "sounds"
#define DIR_SCREENSHOTS  "screenshots"

#define FILE_CONFIG      "config.cfg"
#define FILE_LANGUAGE    "data/lang.cfg"
#define FILE_TEXTURES    DIR_SCRIPTS"/textures.lua"
#define FILE_STARTUP     DIR_SCRIPTS"/init.lua"

///////////////////////////////////////////////////////////////////////////////
// end of file
