// Config.h
// this file is designed to be included twice
// don't use pragma once
///////////////////////////////////////////////////////////////////////////////

#ifndef CONFIG_CACHE_PASS
 #define CONFIG_CACHE_PASS 1
 #pragma once
#endif

#include "ConfigCache.h"


REFLECTION_BEGIN(ConfControllerProfile)
	VAR_STR(key_forward,      "W")
	VAR_STR(key_back,         "S")
	VAR_STR(key_left,         "A")
	VAR_STR(key_right,        "D")
	VAR_STR(key_fire,     "Space")
	VAR_STR(key_self_destruct,"Q")
	VAR_STR(key_light,        "F")
	VAR_STR(key_tower_left,   "1")
	VAR_STR(key_tower_center, "2")
	VAR_STR(key_tower_right,  "3")
	VAR_STR(key_pickup,       "E")
	VAR_BOOL(lights,         true)
	VAR_BOOL(aim_to_mouse,   true)
	VAR_BOOL(move_to_mouse, false)
	VAR_BOOL(arcade_style,  false)
REFLECTION_END()

REFLECTION_BEGIN(ConfPlayerBase)
	VAR_STR(nick, "Unnamed")
	VAR_INT(team,        0)
	VAR_STR(skin,       "")
	VAR_STR(platform_class, "default")
REFLECTION_END()

REFLECTION_BEGIN_(ConfPlayerLocal, ConfPlayerBase)
	VAR_STR(profile,   "")
REFLECTION_END()

REFLECTION_BEGIN_(ConfPlayerAI, ConfPlayerBase)
	VAR_INT(level,  2)
REFLECTION_END()


///////////////////////////////////////////////////////////////////////////////
// config map

REFLECTION_BEGIN(ConfCache) //  var_name  def_value

	// display settings
	VAR_INT(  r_render,           0 )  HELPSTRING("0 - opengl, 1 - d3d")
	VAR_INT(  r_width,         1920 )
	VAR_INT(  r_height,        1080 )
	VAR_INT(  r_freq,            60 )
	VAR_INT(  r_bpp,             32 )
	VAR_BOOL( r_fullscreen,    true )
	VAR_BOOL( r_askformode,   false )
	VAR_INT(  r_screenshot,       1 )
	VAR_BOOL( r_vsync,         true )  HELPSTRING("wait for the monitor refresh; takes effect after restart")
	VAR_INT(  r_maxfps,         240 )  HELPSTRING("frame rate limit, 0 - unlimited")

	// server settings
	VAR_STR(    sv_name,   "ZOD server" )
	VAR_INT(    sv_port,           1945 )
	VAR_FLOAT(  sv_fps,              60 )  HELPSTRING("simulation steps per second of a network game")
	VAR_INT(    cfg_version,          0 )  HELPSTRING("the config file was upgraded to this version (Main.cpp UpgradeConfig)")
	VAR_FLOAT(  sv_latency,           0 )
	VAR_FLOAT(  sv_sensitivity,       1 )
	VAR_FLOAT(  sv_speed,           100 )  HELPSTRING("percent")
	VAR_FLOAT(  sv_timelimit,         7 )  HELPSTRING("minutes")
	VAR_INT(    sv_fraglimit,        21 )
	VAR_INT(    sv_timeout,          10 )  HELPSTRING("seconds without input before a network player is disconnected")
	VAR_BOOL(   sv_nightmode,     false )
	VAR_STR(    sv_lobby,            "" )
	VAR_BOOL(   sv_use_lobby,     false )

	// client settings
	VAR_STR(    cl_map,           "dm1" )
	VAR_FLOAT(  cl_speed,           100 ) // percent
	VAR_FLOAT(  cl_timelimit,         7 ) // minutes
	VAR_INT(    cl_fraglimit,        21 )
	VAR_INT(    cl_round_wins, DEFAULT_ROUND_WINS )
	VAR_BOOL(   cl_nightmode,     false )
	VAR_STR(    cl_server,  "localhost" )
	VAR_FLOAT(  cl_latency,           0 )
	VAR_BOOL(   cl_autolatency,    true )  HELPSTRING("adjust cl_latency to the connection automatically")
	VAR_BOOL(   cl_check_updates,  true )  HELPSTRING("look for a newer release on GitHub at start and offer to install it")
	VAR_FLOAT(  cl_boost,             1 )
	VAR_FLOAT(  cl_dtwindow,          2 )
	VAR_REFLECTION( cl_playerinfo, ConfPlayerLocal )

	// sound
	// 15% on the volume sliders: int(2171 * log(0.01 + 0.15)).
	VAR_INT( s_volume,              -3978 )
	VAR_INT( s_musicvolume,         -3978 )  HELPSTRING("hundredths of dB: 0 - full, -10000 - silent")
	VAR_INT( s_maxchanels,             16 )
	VAR_INT( s_buffer,               1000 )

	// game
	VAR_BOOL(  g_shownames,         true )
	VAR_BOOL(  g_tank_heading,      true )
	VAR_BOOL(  g_showdamage,       false )
	VAR_BOOL(  g_particles,         true )
	VAR_BOOL(  g_allow_self_destruct, true )
	VAR_BOOL(  g_lightshadows,      true )  HELPSTRING("night mode: walls cast shadows")
	VAR_FLOAT( g_lightblur,            4 )  HELPSTRING("night mode: softness of the shadow edges in pixels, 0 - sharp")
	VAR_BOOL(  g_rotcamera,        false )
	VAR_FLOAT( g_rotcamera_a,      10.0f )
	VAR_FLOAT( g_rotcamera_s,      10.0f )
	VAR_FLOAT( g_rotcamera_m,       5.0f )

	// editor
	VAR_BOOL(  ed_drawgrid,         true )
	VAR_BOOL(  ed_uselayers,       false )
	VAR_INT(   ed_width,              32 )
	VAR_INT(   ed_height,             24 )
	VAR_INT(   ed_object,              0 )
	VAR_BOOL(  ed_showproperties,   true )
	VAR_BOOL(  ed_showservices,    false )
	VAR_TABLE( ed_objproperties,    NULL )

	// console
	VAR_INT(   con_maxhistory,        30 )
	VAR_ARRAY( con_history,         NULL )

	// user interface
	VAR_BOOL(  ui_showfps,         false )
	VAR_BOOL(  ui_showtime,         true )
	VAR_BOOL(  ui_showmsg,          true )
	VAR_REFLECTION( ui_netbotinfo,  ConfPlayerAI )

	// debug
	VAR_BOOL(  dbg_graph,          false )
	VAR_INT(   dbg_sleep,              0 )
	VAR_INT(   dbg_sleep_rand,         0 )

	// other
	VAR_TABLE( dm_profiles,       InitProfiles ) // ConfControllerProfile
	VAR_ARRAY( dm_players,                NULL )
	VAR_ARRAY( dm_bots,                   NULL )
	VAR_ARRAY( lobby_servers,    InitLobbyList )

REFLECTION_END()

extern ConfCache g_conf;

///////////////////////////////////////////////////////////////////////////////
// end of file
