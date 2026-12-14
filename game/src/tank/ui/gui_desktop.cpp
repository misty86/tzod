// gui_desktop.cpp

#include "stdafx.h"

#include "gui_widgets.h"
#include "gui_desktop.h"
#include "gui_editor.h"
#include "gui_settings.h"
#include "gui_mainmenu.h"
#include "gui_scoretable.h"
#include "gui_balance.h"
#include "gui.h"
#include "Console.h"
#include "ConsoleBuffer.h"

#include "GuiManager.h"
#include "video/TextureManager.h"

#include "config/Config.h"
#include "core/Profiler.h"

#include "network/TankClient.h"

#include "gc/Camera.h"
#include "gc/Player.h"
#include "gc/Vehicle.h"
#include "macros.h"
#include "Level.h"
#include "WorldView.h"
#include "script.h"

namespace UI
{
///////////////////////////////////////////////////////////////////////////////

MessageArea::MessageArea(Window *parent, float x, float y)
  : Window(parent)
  , _fontTexture(g_texman->FindSprite("font_small"))
{
	Move(x, y);
}

MessageArea::~MessageArea()
{
}

void MessageArea::OnTimeStep(float dt)
{
	for( size_t i = 0; i < _lines.size(); ++i )
		_lines[i].time -= dt;
	while( !_lines.empty() && _lines.back().time <= 0 )
		_lines.pop_back();

	if( _lines.empty() )
	{
		SetTimeStep(false);
		return;
	}
}

void MessageArea::DrawChildren(const DrawingContext *dc, float sx, float sy) const
{
	if( _lines.empty() || !g_conf.ui_showmsg.Get() )
	{
		return;
	}

	float h = g_texman->GetCharHeight(_fontTexture);
	float y = std::max(_lines.front().time - 4.5f, 0.0f) * h * 2;
	for( LineList::const_iterator it = _lines.begin(); it != _lines.end(); ++it )
	{
		unsigned char cc = std::min(int(it->time * 255 * 2), 255);
		SpriteColor c;
		c.r = cc;
		c.g = cc;
		c.b = cc;
		c.a = cc;

		dc->DrawBitmapText(sx, sy + y, _fontTexture, c, it->str);
		y -= h;
	}
}

void MessageArea::WriteLine(const string_t &text)
{
	GetConsole().WriteLine(0, text);

	Line line;
	line.time = 5;  // timeout
	line.str = text;
	_lines.push_front(line);

	SetTimeStep(true);
}

void MessageArea::Clear()
{
	_lines.clear();
	SetTimeStep(false);
}

///////////////////////////////////////////////////////////////////////////////


void Desktop::MyConsoleHistory::Enter(const UI::string_t &str)
{
	g_conf.con_history.PushBack(ConfVar::typeString)->AsStr()->Set(str);
	while( (signed) g_conf.con_history.GetSize() > g_conf.con_maxhistory.GetInt() )
	{
		g_conf.con_history.PopFront();
	}
}

size_t Desktop::MyConsoleHistory::GetItemCount() const
{
	return g_conf.con_history.GetSize();
}

const UI::string_t& Desktop::MyConsoleHistory::GetItem(size_t index) const
{
	return g_conf.con_history.GetStr(index, "")->Get();
}

Desktop::Desktop(LayoutManager* manager)
  : Window(NULL, manager)
  , _mainMenu(NULL)
{
	SetTexture("ui/window", false);
	_msg = new MessageArea(this, 100, 100);

	_editor = new EditorLayout(this);
	_editor->SetVisible(false);

	_con = Console::Create(this, 10, 0, 100, 100, &GetConsole());
	_con->eventOnSendCommand = std::bind( &Desktop::OnCommand, this, _1 );
	_con->eventOnRequestCompleteCommand = std::bind( &Desktop::OnCompleteCommand, this, _1, _2, _3 );
	_con->SetVisible(false);
	_con->SetTopMost(true);
	SpriteColor colors[] = {0xffffffff, 0xffff7fff};
	_con->SetColors(colors, sizeof(colors) / sizeof(colors[0]));
	_con->SetHistory(&_history);

	_score = new ScoreTable(this);
	_score->SetVisible(false);


	_fps = new FpsCounter(this, 0, 0, alignTextLB);
	g_conf.ui_showfps.eventChange = std::bind(&Desktop::OnChangeShowFps, this);
	OnChangeShowFps();

	_time = new TimeElapsed(this, 0, 0, alignTextRB);
	g_conf.ui_showtime.eventChange = std::bind(&Desktop::OnChangeShowTime, this);
	OnChangeShowTime();

	if( g_conf.dbg_graph.Get() )
	{
		float xx = 200;
		float yy = 3;
		float hh = 50;
		for( size_t i = 0; i < CounterBase::GetMarkerCountStatic(); ++i )
		{
			Oscilloscope *os = new Oscilloscope(this, xx, yy);
			os->Resize(400, hh);
			os->SetRange(-1/15.0f, 1/15.0f);
			os->SetTitle(CounterBase::GetMarkerInfoStatic(i).title);
			CounterBase::SetMarkerCallbackStatic(i, CreateDelegate(&Oscilloscope::Push, os));
			yy += hh+5;
		}
	}

	OnRawChar(VK_ESCAPE); // to invoke main menu dialog
}

void Desktop::ApplyCmdLine()
{
	if( _mainMenu )
	{
		_mainMenu->ApplyCmdLine();
	}
}

Desktop::~Desktop()
{
	g_conf.ui_showfps.eventChange = NULL;
	g_conf.ui_showtime.eventChange = NULL;
}

static void DrawBridgeMatch(const DrawingContext *dc, float width, float height)
{
	const auto &match = g_level->bridges;
	const bool fortress = g_level->IsFortressMap();
	const float center = floorf(width / 2);
	const auto font = g_texman->FindSprite("font_default");
	const auto panel = g_texman->FindSprite("scoretbl");
	const DWORD blue = 0xffffbb72, red = 0xff807bff;
	auto backdrop = [&](float y, float w, float h)
	{
		FRECT rect = {center - w/2, y, center + w/2, y+h};
		dc->DrawSprite(&rect, panel, 0xee29231e, 0);
	};
	auto text = [&](float x, float y, DWORD color, const string_t &label)
	{
		dc->DrawBitmapText(x+1, y+1, font, 0xff000000, label, alignTextCT);
		dc->DrawBitmapText(x, y, font, color, label, alignTextCT);
	};
	const int seconds = (int)ceil(match.remaining);
	char clock[16];
	sprintf_s(clock, "%02d:%02d", seconds/60, seconds%60);
	backdrop(4, 366, 48);
	text(center, 11, seconds <= 30 ? red : 0xffffffff, clock);
	string_t status = "До " + std::to_string(g_level->GetRoundWinLimit()) + " побед";
	if( fortress )
	{
		const auto *objective = g_level->GetFortressObjective();
		const int hp = objective ? (int)ceilf(objective->GetHealth()) : 0;
		text(center-113, 11, blue, "Защита " + std::to_string(match.blue));
		text(center+113, 11, red, std::to_string(match.red) + " Атака");
		status += "   Объект " + std::to_string(hp);
	}
	else
	{
		text(center-113, 11, blue, "Синие " + std::to_string(match.blue));
		text(center+113, 11, red, std::to_string(match.red) + " Красные");
	}
	text(center, 30, 0xffffffff, status);
	if( match.intermission <= 0 ) return;

	const string_t title = fortress ? (match.winner == Level::FortressDefenders ?
		"Защитники победили!" : "Захватчики победили!") :
		match.winner == 1 ? "Команда синих победила!" :
		match.winner == 2 ? "Команда красных победила!" : "Ничья!";
	const DWORD tint = match.winner == 1 ? blue : match.winner == 2 ? red : 0xffffffff;
	const float scale = std::min(2.0f, (width - 40) / (14.0f * title.size()));
	const float top = floorf(height / 2) - 48;
	backdrop(top, std::min(width, 760.0f), 96);
	float x = center - 7 * scale * title.size();
	for( unsigned char c : title )
	{
		FRECT glyph = {x, top+12, x+15*scale, top+12+20*scale};
		dc->DrawSprite(&glyph, font, tint, c-32);
		x += 14*scale;
	}
	string_t caption = g_level->_limitHit ? "Матч завершён" : "Раунд " + std::to_string(match.round);
	caption += "   " + std::to_string(match.blue) + " : " + std::to_string(match.red);
	text(center, top+62, 0xffffffff, caption);
}

void Desktop::DrawChildren(const DrawingContext *dc, float sx, float sy) const
{
	g_worldView->Render(*g_level);
	g_render->SetMode(RM_INTERFACE);

	const auto &cameras = g_level->GetList(LIST_cameras);
	const float hudOffset = g_level->bridges.round ? 57.0f : 42.0f;
	FOREACH( cameras, GC_Camera, camera )
	{
		if( camera->IsKilled() ) continue;
		RECT screen;
		camera->GetScreen(screen);
		const float center = (screen.left + screen.right) * 0.5f;
		if( const auto *spectated = camera->GetSpectatedPlayer() )
		{
			const auto font = g_texman->FindSprite("font_small");
			const string_t name = spectated->GetNick();
			dc->DrawBitmapText(center + 1, screen.top + hudOffset + 1, font, 0xff000000, name, alignTextCT);
			dc->DrawBitmapText(center, screen.top + hudOffset, font, 0xffffffff, name, alignTextCT);
			continue;
		}
		GC_Player *player = GetRawPtr(camera->GetPlayer());
		if( !player || !player->GetVehicle() ) continue;
		const int seconds = player->GetVehicle()->GetSelfDestructSecondsLeft();
		if( seconds <= 0 ) continue;

		dc->DrawBitmapText(center, screen.top + hudOffset,
			g_texman->FindSprite("font_digits_red"), 0xffffffff, std::to_string(seconds), alignTextCT);
	}

	if( g_level->bridges.round ) DrawBridgeMatch(dc, GetWidth(), GetHeight());
	Window::DrawChildren(dc, sx, sy);
}

bool Desktop::OnMouseDown(float x, float y, int button)
{
	if( button != 1 || g_level->GetEditorMode() || !IsGameInFocus() ) return false;

	const POINT cursor = {static_cast<LONG>(x), static_cast<LONG>(y)};
	FOREACH(g_level->GetList(LIST_cameras), GC_Camera, camera)
	{
		if( camera->IsKilled() ) continue;
		RECT screen;
		camera->GetScreen(screen);
		if( PtInRect(&screen, cursor) && camera->CycleSpectatedPlayer() ) return true;
	}
	return false;
}

void Desktop::OnEditorModeChanged(bool editorMode)
{
	assert(!editorMode || g_level);
	_editor->SetVisible(editorMode);
	if( editorMode && !_con->GetVisible() )
	{
		GetManager()->SetFocusWnd(_editor);
	}
}

bool Desktop::OnMouseWheel(float x, float y, float steps)
{
	if( g_level->GetEditorMode() || !IsGameInFocus() ) return false;

	const POINT cursor = {static_cast<LONG>(x), static_cast<LONG>(y)};
	FOREACH(g_level->GetList(LIST_cameras), GC_Camera, camera)
	{
		if( camera->IsKilled() ) continue;
		RECT screen;
		camera->GetScreen(screen);
		if( !PtInRect(&screen, cursor) ) continue;
		camera->ZoomByWheel(steps);
		return true;
	}
	return false;
}

void Desktop::ShowConsole(bool show)
{
	_con->SetVisible(show);
}

void Desktop::OnCloseChild(int result)
{
	_mainMenu = NULL; // the dialog destroys itself after this call
	SetDrawBackground(false);
}

MessageArea* Desktop::GetMsgArea() const
{
	return _msg;
}

bool Desktop::OnRawChar(int c)
{
	Dialog *dlg = NULL;

	switch( c )
	{
//	case VK_TAB:
//		_score->SetVisible(!_score->GetVisible());
//		break;

	case VK_OEM_3: // '~'
		if( _con->GetVisible() )
		{
			_con->SetVisible(false);
		}
		else
		{
			_con->SetVisible(true);
			GetManager()->SetFocusWnd(_con);
		}
		break;

	case VK_ESCAPE:
		if( _con->Contains(GetManager()->GetFocusWnd()) )
		{
			_con->SetVisible(false);
		}
		else
		{
			dlg = _mainMenu = new MainMenuDlg(this);
			SetDrawBackground(true);
			dlg->eventClose = std::bind(&Desktop::OnCloseChild, this, _1);
		}
		break;

	case VK_F2:
		dlg = new NewGameDlg(this);
		SetDrawBackground(true);
		dlg->eventClose = bind(&Desktop::OnCloseChild, this, _1);
		break;

	case VK_F12:
		dlg = new SettingsDlg(this);
		SetDrawBackground(true);
		dlg->eventClose = bind(&Desktop::OnCloseChild, this, _1);
		break;

	case VK_F9:
		dlg = new BalanceDlg(this);
		dlg->eventClose = bind(&Desktop::OnCloseChild, this, _1);
		break;

	case VK_F5:
		if( !g_client ) // editing the map in a network game would stop and desynchronize every peer
			g_level->SetEditorMode(!g_level->GetEditorMode());
		break;

	case VK_F8:
		if( g_level->GetEditorMode() )
		{
			dlg = new MapSettingsDlg(this);
			SetDrawBackground(true);
			dlg->eventClose = std::bind(&Desktop::OnCloseChild, this, _1);
		}
		break;

	default:
		return false;
	}

	return true;
}

bool Desktop::OnFocus(bool focus)
{
	return true;
}

void Desktop::OnSize(float width, float height)
{
	if( g_level && g_render ) GC_Camera::UpdateLayout();
	_editor->Resize(GetWidth(), GetHeight());
	_con->Resize(GetWidth() - 20, floorf(GetHeight() * 0.5f + 0.5f));
	_fps->Move(1, GetHeight() - 1);
	_time->Move( GetWidth() - 1, GetHeight() - 1 );
	_msg->Move(_msg->GetX(), GetHeight() - 50);
}

void Desktop::OnChangeShowFps()
{
	_fps->SetVisible(g_conf.ui_showfps.Get());
}

bool Desktop::IsGameInFocus() const
{
	if( _con && _con->GetVisible() )
		return false;
	for( Window *w = GetFirstChild(); w; w = w->GetNextSibling() )
	{
		if( w->GetVisible() && dynamic_cast<Dialog *>(w) )
			return false;
	}
	return true;
}

void Desktop::OnChangeShowTime()
{
	_time->SetVisible(g_conf.ui_showtime.Get());
}

void Desktop::OnCommand(const string_t &cmd)
{
	if( cmd.empty() )
	{
		return;
	}

	string_t exec;

	if( g_client )
	{
		if( cmd[0] == '/' )
		{
			exec = cmd.substr(1); // cut off the first symbol and execute cmd
		}
		else
		{
			g_client->SendTextMessage(cmd);
			return;
		}
	}
	else
	{
		exec = cmd;
	}


	if( luaL_loadstring(g_env.L, exec.c_str()) )
	{
		lua_pop(g_env.L, 1);

		string_t tmp = "print(";
		tmp += exec;
		tmp += ")";

		if( luaL_loadstring(g_env.L, tmp.c_str()) )
		{
			lua_pop(g_env.L, 1);
		}
		else
		{
			script_exec(g_env.L, tmp.c_str());
			return;
		}
	}

	script_exec(g_env.L, exec.c_str());
}

bool Desktop::OnCompleteCommand(const string_t &cmd, int &pos, string_t &result)
{
	assert(pos >= 0);
	lua_getglobal(g_env.L, "autocomplete");
	if( lua_isnil(g_env.L, -1) )
	{
		lua_pop(g_env.L, 1);
		GetConsole().WriteLine(1, "There was no autocomplete module loaded");
		return false;
	}
	lua_pushlstring(g_env.L, cmd.substr(0, pos).c_str(), pos);
	HRESULT hr = S_OK;
	if( lua_pcall(g_env.L, 1, 1, 0) )
	{
		GetConsole().WriteLine(1, lua_tostring(g_env.L, -1));
	}
	else
	{
		const char *str = lua_tostring(g_env.L, -1);
		string_t insert = str ? str : "";

		result = cmd.substr(0, pos) + insert + cmd.substr(pos);
		pos += insert.length();

		if( g_client && !result.empty() && result[0] != '/' )
		{
			result = string_t("/") + result;
			++pos;
		}
	}
	lua_pop(g_env.L, 1); // pop result or error message
	return true;
}

///////////////////////////////////////////////////////////////////////////////
} // end of namespace UI

// end of file
