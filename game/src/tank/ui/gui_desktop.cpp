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
#include "network/TankServer.h"

#include "gc/Camera.h"
#include "gc/Player.h"
#include "gc/Vehicle.h"
#include "gc/Weapons.h"
#include "gc/GameClasses.h"
#include "gc/crate.h"
#include "macros.h"
#include "Level.h"
#include "KeyMapper.h"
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

static void DrawBattleBeacon(const LogicalTexture &pixel, float x, float y, float side)
{
	const float u = (pixel.uvLeft + pixel.uvRight) * 0.5f;
	const float v = (pixel.uvTop + pixel.uvBottom) * 0.5f;
	const float radius = std::clamp(side * 0.011f, 6.0f, 10.0f);
	const float pulse = 3.2f + 0.55f * sinf(g_level->_time * 4.0f);
	// A dark outline keeps the white core legible over snow. Fade the
	// outer halo to transparent using premultiplied vertex colours.
	const float radii[] = {0, radius-1, radius, radius+2, radius+3, radius*pulse};
	const DWORD colors[] = {0xffffffff,0xffffffff,0xff302414,0xff302414,0xc0c0b780,0};
	constexpr int segments = 32;
	vec2d a(1,0);
	for (int i = 1; i <= segments; ++i)
	{
		const vec2d b(i * PI2 / segments);
		auto point = [&](vec2d dir, int j)
		{
			return MyVertex{x + dir.x*radii[j], y + dir.y*radii[j], 0, colors[j], u, v};
		};
		for (int j = 1; j < 6; ++j)
		{
			auto *q = g_render->DrawQuad(pixel.dev_texture);
			q[0] = point(a, j-1);
			q[1] = point(a, j);
			q[2] = point(b, j);
			q[3] = point(b, j-1);
		}
		a = b;
	}
}

void Desktop::DrawChildren(const DrawingContext *dc, float sx, float sy) const
{
	g_worldView->Render(*g_level);
	g_render->SetMode(RM_INTERFACE);

	const auto &cameras = g_level->GetList(LIST_cameras);
	float hudOffset = g_level->bridges.round ? 57.0f : 42.0f;
	if (g_level->IsBattleRoyale() && g_level->BattleFlagActive()) hudOffset = 74;
	if (g_level->IsBattleRoyale())
		for (const auto &drop : g_level->drops)
			if (drop.landing && g_level->_time < drop.landing+4) hudOffset = 96;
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
	if (g_level->IsBattleRoyale() && !g_level->GetEditorMode())
	{
		const float center = GetWidth()/2;
		const auto font = g_texman->FindSprite("font_default");
		const auto panel = g_texman->FindSprite("scoretbl");
		int seconds = std::max(0, int(ceil(Level::BattleDuration-g_level->_time)));
		int count = 0;
		unsigned checkedDrops = 0;
		GC_Player *observed = nullptr;
		GC_Player *winner = nullptr;
		FOREACH(g_level->GetList(LIST_players), GC_Player, player)
			if (player->GetVehicle())
			{
				++count;
				if (player->battleResult.place == 1) winner = player;
			}
		char clock[32];
		sprintf_s(clock, "%02d:%02d  |  %d/%d", seconds/60, seconds%60, count, g_level->MapPlayerLimit());
		FRECT box = {center-130, 4, center+130, 35};
		dc->DrawSprite(&box, panel, 0xee29231e, 0);
		dc->DrawBitmapText(center, 10, font, 0xffffffff, clock, alignTextCT);
		FOREACH(g_level->GetList(LIST_players), GC_Player, p)
		{
			auto *local = dynamic_cast<GC_PlayerLocal*>(p);
			if (!local || local->IsKilled()) continue;
			if (!local->GetVehicle() && !g_level->_limitHit)
			{
				FOREACH(cameras, GC_Camera, camera)
				{
					if (camera->IsKilled() || GetRawPtr(camera->GetPlayer()) != local) continue;
					observed = camera->GetSpectatedPlayer();
					break;
				}
			}
			auto *subject = observed ? observed : p;
			checkedDrops = subject->checkedDrops;
			const auto &result = p->battleResult;
			if (result.place)
			{
				const float x = observed ? GetWidth()-232 : 8;
				FRECT stats = {x,8,x+224,140};
				dc->DrawSprite(&stats,g_texman->FindSprite("royale_pixel"),0xe0251c15,0);
				char summary[200];
				const int survived = int(result.seconds);
				sprintf_s(summary, "%sМесто  %d / %d\nУбийства  %d\nУрон  %.0f\nВремя  %02d:%02d",
					observed ? "Ваш итог\n" : "", result.place, g_level->MapPlayerLimit(),
					result.kills, result.damage, survived/60, survived%60);
				dc->DrawBitmapText(x+12,21,font,0xffffffff,summary);
				if (!observed) break;
			}
			auto *v = subject->GetVehicle();
			if (!v) continue;
			const int nearby = observed ? -1 : GC_Vehicle::AmmoIndex(v->BattleWeaponInReach());
			if (nearby >= 0 && !g_level->_limitHit)
			{
				const string_t action = v->GetWeapon() ? "Сменить на " : "Взять ";
				const string_t hint = "[" + GetKeyName(local->GetPickupKey()) + "] " + action + GC_Vehicle::AmmoName(nearby);
				const float width = 14 * hint.size() + 32;
				FRECT prompt = {center-width/2, GetHeight()-88, center+width/2, GetHeight()-50};
				dc->DrawSprite(&prompt, panel, 0xee29231e, 0);
				dc->DrawBitmapText(center, GetHeight()-79, font, 0xffffffff, hint, alignTextCT);
			}
			int current=GC_Vehicle::AmmoIndex(v->GetWeapon());
			const float hp = std::max(0.0f, v->GetHealth());
			const float maxHp = v->GetHealthMax();
			const float fraction = maxHp > 0 ? std::min(1.0f, hp / maxHp) : 0;
			const auto pixel = g_texman->FindSprite("royale_pixel");
			FRECT health = {8,8,232,48};
			dc->DrawSprite(&health,pixel,0xe0251c15,0);
			char hpText[48];
			sprintf_s(hpText,"HP  %d / %d",int(ceilf(hp)),int(ceilf(maxHp)));
			dc->DrawBitmapText(16,12,font,0xffffffff,hpText);
			FRECT bar = {16,35,224,42};
			dc->DrawSprite(&bar,pixel,0xff443931,0);
			if (fraction > 0)
			{
				bar.right = bar.left + (bar.right - bar.left) * fraction;
				const DWORD color = fraction <= 0.25f ? 0xff5757ff : fraction <= 0.5f ? 0xff48cfff : 0xff83dd65;
				dc->DrawSprite(&bar,pixel,color,0);
			}
			FRECT inventory={8,52,232,270};
			dc->DrawSprite(&inventory,panel,0xc0252525,0);
			dc->DrawBitmapText(16,58,font,0xffffffff,current >= 0 ? "Боезапас" : "Без оружия");
			// Display order only. Keep the ammo slots used by saves, pickups and AI.
			static constexpr int order[] = {6,4,8,2,0,9,3,1,7,5};
			static_assert(std::size(order) == GC_Vehicle::AmmoTypes);
			for (int row = 0; row < GC_Vehicle::AmmoTypes; ++row)
			{
				const int slot = order[row];
				const float y = 80+row*18;
				if (slot == current)
				{
					FRECT active = {12,y-1,228,y+17};
					dc->DrawSprite(&active,pixel,0xe0443725,0);
				}
				const DWORD color = slot == current ? 0xff80e0ff : 0xffdddddd;
				dc->DrawBitmapText(16,y,font,color,GC_Vehicle::AmmoName(slot));
				dc->DrawBitmapText(224,y,font,color,std::to_string(v->battleAmmo[slot]),alignTextRT);
			}
			FRECT boosts={8,274,232,352};
			dc->DrawSprite(&boosts,panel,0xc0252525,0);
			char values[120];
			sprintf_s(values,"Урон      +%d%%\nБроня     +%d%%\nСкорость  +%d%%",
				v->battleDamage*10,v->battleArmor*10,v->battleSpeed*10);
			dc->DrawBitmapText(16,283,font,0xffffffff,values);
			if (observed)
			{
				FRECT performance={8,356,232,412};
				dc->DrawSprite(&performance,panel,0xc0252525,0);
				sprintf_s(values,"Убийства  %d\nУрон  %.0f",observed->battleResult.kills,observed->battleResult.damage);
				dc->DrawBitmapText(16,363,font,0xffffffff,values);
			}
			const int snowPenalty = int(g_level->SnowDepth(v->GetPos())*50 + 0.5f);
			if (snowPenalty)
			{
				const float y = observed ? 416 : 356;
				FRECT snow = {8,y,232,y+32};
				dc->DrawSprite(&snow,pixel,0xe0443725,0);
				sprintf_s(values,"Снег      -%d%%",snowPenalty);
				dc->DrawBitmapText(16,y+6,font,0xffffe9c2,values);
			}
			break;
		}
		if (g_level->_limitHit)
		{
			const string_t title = !winner ? "Ничья" :
				(count > 1 ? "Победа за флаг  " : "Победитель  ") + winner->GetNick();
			dc->DrawBitmapText(center, GetHeight()/2, font, 0xffffffff, title, alignTextCT);
			if (g_server)
				dc->DrawBitmapText(center, GetHeight()/2+28, font, 0xff80e0ff, "[F6]  Начать заново", alignTextCT);
		}
		else if (g_level->BattleFlagActive())
		{
			auto *owner = g_level->BattleFlagOwner();
			const string_t label = owner ? "Флаг  " + owner->GetNick() : "Захватите флаг";
			const float halfWidth = 7*label.size() + 16;
			FRECT notice = {center-halfWidth,39,center+halfWidth,69};
			dc->DrawSprite(&notice,panel,0xee29231e,0);
			dc->DrawBitmapText(center,45,font,0xffffffff,label,alignTextCT);
		}
		else for (size_t i = 0; i < std::size(g_level->drops); ++i)
		{
			const auto &drop = g_level->drops[i];
			const int left = drop.Countdown(g_level->_time);
			const bool marked = g_level->IsDropMarked(i, checkedDrops);
			if (left < 0 && (!marked || g_level->_time >= drop.landing+4)) continue;
			const string_t text = left >= 0 ? "Груз будет  " + std::to_string(left) : "Груз на земле";
			FRECT notice = {center-146,40,center+146,marked ? 92.f : 72.f};
			dc->DrawSprite(&notice,panel,0xee29231e,0);
			dc->DrawBitmapText(center,46,font,left >= 0 ? 0xff80e0ff : 0xffffffff,text,alignTextCT);
			if (marked) dc->DrawBitmapText(center,66,font,0xffffffff,"[Tab]  Найти груз",alignTextCT);
			break;
		}
		if (g_env.envInputs.IsKeyPressed(DIK_TAB))
		{
			const auto pixel = g_texman->FindSprite("royale_pixel");
			float side = std::min(GetWidth(), GetHeight())*0.75f;
			float left = center-side/2, top = (GetHeight()-side)/2;
			FRECT map = {left,top,left+side,top+side};
			dc->DrawSprite(&map,pixel,0xff252525,0);
			const float scale = side / g_level->_sx;
			auto toMap = [&](FRECT r)
			{
				return FRECT{left+r.left*scale,top+r.top*scale,left+r.right*scale,top+r.bottom*scale};
			};
			const FRECT safe = toMap(g_level->BattleArea());
			dc->DrawSprite(&safe,pixel,0xff66804a,0);
			for (const auto &region : Level::battleRegions)
			{
				const FRECT area = g_level->BattleBounds(region);
				FRECT rect = {
					std::max(safe.left, left + area.left * scale),
					std::max(safe.top, top + area.top * scale),
					std::min(safe.right, left + area.right * scale),
					std::min(safe.bottom, top + area.bottom * scale)
				};
				if (rect.left < rect.right && rect.top < rect.bottom)
					dc->DrawSprite(&rect, pixel, region.mapColor, 0);
			}
			FOREACH(g_level->GetList(LIST_objects), GC_Object, object)
			{
				if(object->IsKilled()) continue;
				DWORD tint=0;
				if(dynamic_cast<GC_Wall*>(object)) tint=0xff434039;
				else if(dynamic_cast<GC_Crate*>(object)) tint=0xff4076ab;
				else if(dynamic_cast<GC_Water*>(object)) tint=0xffb77939;
				else if(dynamic_cast<GC_Wood*>(object)) tint=0xff284f34;
				if(!tint) continue;
				const auto pos=static_cast<GC_Actor*>(object)->GetPos();
				float x=left+side*pos.x/g_level->_sx, y=top+side*pos.y/g_level->_sy;
				if(x<safe.left || y<safe.top || x>=safe.right || y>=safe.bottom) continue;
				float tile=std::max(1.0f,scale*CELL_SIZE);
				FRECT cell={x-tile/2,y-tile/2,x+tile/2,y+tile/2};
				if (auto *door = dynamic_cast<GC_SlidingDoor*>(object))
				{
					// Only mark the doorway. Its live state could reveal a hidden tank.
					const auto axis = door->GetDirection() * tile;
					cell.left -= axis.x;
					cell.right += axis.x;
					cell.top -= axis.y;
					cell.bottom += axis.y;
					tint = 0xff5cc4ff;
				}
				dc->DrawSprite(&cell,pixel,tint,0);
			}
			auto fill = [&](FRECT r, DWORD color) { dc->DrawSprite(&r, pixel, color, 0); };
			if (g_level->_time >= Level::BattleShrinkStart && !g_level->BattleFlagActive())
			{
				// Forecast 30 seconds ahead, including the shift towards the final junction.
				const FRECT f = toMap(g_level->BattleArea(g_level->BattleInsetAt(g_level->_time+30)));
				fill({f.left,f.top,f.right,f.top+1},0xff5fe6ff);
				fill({f.left,f.bottom-1,f.right,f.bottom},0xff5fe6ff);
				fill({f.left,f.top,f.left+1,f.bottom},0xff5fe6ff);
				fill({f.right-1,f.top,f.right,f.bottom},0xff5fe6ff);
			}
			const struct {const char *name, *label;} sites[] = {
				{"site_base","Военная база"}, {"site_factory","Завод"}, {"site_fort","Снежный форт"},
				{"site_village","Деревня"}, {"site_depot","Склад БК"}
			};
			const auto siteFont = g_texman->FindSprite("font_small");
			for (const auto &site : sites)
			{
				auto *actor = dynamic_cast<GC_Actor*>(g_level->FindObject(site.name));
				if (!actor) continue;
				const float x = left+actor->GetPos().x*scale, y = top+actor->GetPos().y*scale;
				if (x<safe.left || y<safe.top || x>=safe.right || y>=safe.bottom) continue;
				const float w = strlen(site.label)*3.0f+5;
				fill({x-w,y-7,x+w,y+7},0xe0211812);
				dc->DrawBitmapText(x,y-5,siteFont,0xffffffff,site.label,alignTextCT);
			}
			for (size_t i = 0; i < std::size(g_level->drops); ++i)
			{
				if (g_level->BattleFlagActive()) break;
				const auto &drop = g_level->drops[i];
				if (!g_level->IsDropMarked(i, checkedDrops)) continue;
				const float x = left + drop.pos.x*scale, y = top + drop.pos.y*scale;
				const float r = 9+2*sinf(g_level->_time*5);
				fill({x-r,y-r,x+r,y+r},0x70244870);
				fill({x-8,y-8,x+8,y+8},0xff151521);
				fill({x-6,y-6,x+6,y+6},0xff1a8bff);
				fill({x-1,y-6,x+1,y+6},0xffffffff);
				fill({x-6,y-2,x+6,y},0xffffffff);
				fill({x-16,y+11,x+16,y+24},0xee251b12);
				dc->DrawBitmapText(x,y+12,siteFont,0xffffffff,"Груз",alignTextCT);
			}
			if (g_level->BattleFlagActive())
			{
				const float x = (safe.left+safe.right)/2, y = (safe.top+safe.bottom)/2;
				fill({x-1,y-22,x+1,y},0xffffffff);
				fill({x+1,y-22,x+15,y-13},0xff35ceff);
				fill({x-18,y-38,x+18,y-24},0xee251b12);
				dc->DrawBitmapText(x,y-37,siteFont,0xffffffff,"Флаг",alignTextCT);
			}
			FOREACH(g_level->GetList(LIST_players), GC_Player, p)
			{
				if (!p->GetVehicle() || (p!=observed && !dynamic_cast<GC_PlayerLocal*>(p))) continue;
				const auto pos = p->GetVehicle()->GetPos();
				float x=left+side*pos.x/g_level->_sx, y=top+side*pos.y/g_level->_sy;
				DrawBattleBeacon(dc->Get(pixel), x, y, side);
			}
		}
	}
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

	case VK_F6:
		if( g_server && g_level->_limitHit && IsGameInFocus() )
			g_server->RestartMap();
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
