// Level.cpp
////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "pluto.h"


#include "Level.h"
#include "macros.h"
#include "functions.h"
#include "script.h"
#include "DefaultCamera.h"

#include "core/debug.h"
#include "core/Profiler.h"

#include "config/Config.h"
#include "config/Language.h"

#include "network/TankClient.h"
#include "network/TankServer.h"

#include "video/RenderBase.h"
#include "video/TextureManager.h" // for ThemeManager

#include "fs/FileSystem.h"
#include "fs/SaveFile.h"
#include "fs/MapFile.h"

#include "ui/GuiManager.h"
#include "ui/gui_desktop.h"
#include "ui/gui.h"
#include "ui/gui_widgets.h"

#include "gc/GameClasses.h"
#include "gc/crate.h"
#include "gc/projectiles.h"
#include "gc/pickup.h"
#include "gc/RigidBodyDinamic.h"
#include "gc/Player.h"
#include "gc/Vehicle.h"
#include "gc/Weapons.h"
#include "gc/UserObjects.h"
#include "gc/Sound.h"
#include "gc/Camera.h"

//#ifdef _DEBUG
#include "gc/ai.h"
//#endif


////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////

EditorModeListenerHelper::EditorModeListenerHelper()
{
	g_level->AddEditorModeListener(this);
}

EditorModeListenerHelper::~EditorModeListenerHelper()
{
	g_level->RemoveEditorModeListener(this);
}

////////////////////////////////////////////////////////////

// в конструкторе нельзя создавать игровые объекты
Level::Level()
  : _modeEditor(false)
  , _time(0)
  , _limitHit(false)
  , _frozen(false)
  , _safeMode(true)
  , _locationsX(0)
  , _locationsY(0)
  , _sx(0)
  , _sy(0)
  , _seed(1)
  , _gameType(-1)
  , _serviceListener(NULL)
#ifdef NETWORK_DEBUG
  , _checksum(0)
  , _frame(0)
  , _dump(NULL)
#endif
{
	TRACE("Constructing the level");

	// register config handlers
	g_conf.s_volume.eventChange = std::bind(&Level::OnChangeSoundVolume, this);
	g_conf.sv_nightmode.eventChange = std::bind(&Level::OnChangeNightMode, this);
}

void Level::AddEditorModeListener(IEditorModeListener *ls)
{
	assert(!_editorModeListeners.count(ls));
	_editorModeListeners.insert(ls);
}

void Level::RemoveEditorModeListener(IEditorModeListener *ls)
{
	assert(_editorModeListeners.count(ls));
	_editorModeListeners.erase(ls);
}

bool Level::IsEmpty() const
{
	return GetList(LIST_objects).empty();
}

void Level::Resize(int X, int Y)
{
	assert(IsEmpty());


	//
	// Resize
	//

	_locationsX  = (X * CELL_SIZE / LOCATION_SIZE + ((X * CELL_SIZE) % LOCATION_SIZE != 0 ? 1 : 0));
	_locationsY  = (Y * CELL_SIZE / LOCATION_SIZE + ((Y * CELL_SIZE) % LOCATION_SIZE != 0 ? 1 : 0));
	_sx          = (float) X * CELL_SIZE;
	_sy          = (float) Y * CELL_SIZE;

	for( int i = 0; i < Z_COUNT; i++ )
		z_grids[i].resize(_locationsX, _locationsY);

	grid_rigid_s.resize(_locationsX, _locationsY);
	grid_walls.resize(_locationsX, _locationsY);
	grid_wood.resize(_locationsX, _locationsY);
	grid_water.resize(_locationsX, _locationsY);
	grid_pickup.resize(_locationsX, _locationsY);

	_field.Resize(X + 1, Y + 1);
}

void Level::Clear()
{
	assert(IsSafeMode());
	++_explorationRevision;
	_gameType = -1;
	SetEditorMode(false);

	FOREACH_SAFE(GetList(LIST_objects), GC_Object, obj)
	{
		if( !obj->IsKilled() )
			obj->Kill();
	}

	// reset info
	_infoAuthor.clear();
	_infoEmail.clear();
	_infoUrl.clear();
	_infoDesc.clear();
	_infoTheme.clear();
	_snow.clear();
	_infoOnInit.clear();

	// reset variables
	_scheduler.Reset();
	_time = 0;
	bridges = {};
	for (auto &drop : drops) drop = {};
	treads.clear();
	_limitHit = false;
	_frozen = false;
	_gameType = -1;
#ifdef NETWORK_DEBUG
	_checksum = 0;
	_frame = 0;
	if( _dump )
	{
		fclose(_dump);
		_dump = NULL;
	}
#endif

	// Lua userdata holds references to game objects until it is collected (see luaT_pushobject);
	// the demo bots created by init.lua stayed alive as dead entries of LIST_players otherwise
	if( g_env.L )
		lua_gc(g_env.L, LUA_GCCOLLECT, 0);
}

void Level::HitLimit()
{
	if( _limitHit )
		return; // the frag limit and the time limit can be reached in the same frame
//	PauseLocal(true);
	_limitHit = true;
	PLAY(SND_Limit, vec2d(0,0));
}

bool Level::init_intro()
{
	TRACE("Running startup script '%s'", FILE_STARTUP);
	const bool ok = script_exec_file(g_env.L, FILE_STARTUP);
	_gameType = GT_INTRO;
	return ok;
}

bool Level::init_emptymap(int X, int Y)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	Resize(X, Y);

	_gameType   = GT_EDITOR;

	_ThemeManager::Inst().ApplyTheme(0);

	SetEditorMode(true);

	g_conf.sv_nightmode.Set(false);

	return true;
}

bool Level::init_import_and_edit(const char *mapName)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	_gameType = GT_EDITOR;
	g_conf.sv_nightmode.Set(false);

	try
	{
		Import(g_fs->Open(mapName)->QueryStream(), nullptr);
	}
	catch( const std::exception &e )
	{
		GetConsole().WriteLine(1, e.what());
		return false;
	}

	SetEditorMode(true);

	return true;
}

void Level::init_newdm(const SafePtr<FS::Stream> &s, unsigned long seed)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	_gameType   = GT_DEATHMATCH;
	_seed       = seed;

	SetEditorMode(false);
	Import(s, &seed);
	if (!IsBattleRoyale() || _infoTheme != "royale") return;
	BuildSnowMap();

	// Apply the same atlas to live sprites and to terrain remembered in fog.
	for (const auto &region : battleRegions)
	{
		const FRECT bounds = BattleBounds(region);
		FOREACH(GetList(LIST_objects), GC_Object, object)
		{
			auto *sprite = dynamic_cast<GC_2dSprite*>(object);
			if (!sprite || sprite->IsKilled()) continue;
			const auto &p = sprite->GetPos();
			if (p.x < bounds.left || p.x >= bounds.right ||
				p.y < bounds.top || p.y >= bounds.bottom) continue;
			if (dynamic_cast<GC_SlidingDoor*>(sprite)) continue;
			if (dynamic_cast<GC_Wall_Concrete*>(sprite))
			{
				sprite->SetTexture(region.concrete);
				sprite->SetFrame((int(p.x / CELL_SIZE) + 3 * int(p.y / CELL_SIZE)) % sprite->GetFrameCount());
			}
			else if (dynamic_cast<GC_Wall*>(sprite))
				sprite->SetTexture(region.brick);
			else if (dynamic_cast<GC_Wood*>(sprite))
			{
				sprite->SetTexture(region.wood);
				sprite->SetFrame(4);
			}
		}
	}
}

bool Level::DiggingBoostEnabled() const
{
	return bal::diggers_boost >= 0.5f && FindObject("diggers_spawn");
}

bool Level::IsFortressMap() const
{
	return FindObject("fortress_spawn") != nullptr;
}

GC_RigidBodyStatic *Level::GetFortressObjective() const
{
	auto *objective = dynamic_cast<GC_UserObject*>(FindObject("fortress_core"));
	return objective && !objective->IsKilled() ? objective : nullptr;
}

bool Level::HasTeamRounds() const
{
	return FindObject("four_bridges") || IsFortressMap();
}

int Level::GetRoundWinLimit() const
{
	// Team rounds store the win limit as a negative frag limit in the existing
	// game info and save fields. Older files use a nonnegative frag limit.
	const int limit = g_conf.sv_fraglimit.GetInt();
	return limit < 0 ? -std::max(limit, -MAX_ROUND_WINS) : DEFAULT_ROUND_WINS;
}

bool Level::IsBattleRoyale() const
{
	return _gameType == GT_DEATHMATCH && FindObject("battle_royale") != nullptr;
}

const Level::BattleRegion Level::battleRegions[4] = {
	{"battle_royale", "background",	"brick_wall",   "concrete_wall",   "wood",		0xff567584},
	{"battle_grass",  "grass_ground",  "grass_brick",  "grass_concrete",  "wood",		0xff477641},
	{"battle_winter", "winter_ground", "winter_brick", "winter_concrete", "winter_wood", 0xffdfd5c6},
	{"battle_metal",  "metal_ground",  "metal_brick",  "metal_concrete",  "metal_wood",  0xff746d68}
};

FRECT Level::BattleBounds(const BattleRegion &region) const
{
	const auto *start = dynamic_cast<GC_Actor*>(FindObject(region.marker));
	if (!start) return {};
	const float left = start->GetPos().x < _sx/2 ? 0 : _sx/2;
	const float top = start->GetPos().y < _sy/2 ? 0 : _sy/2;
	return {left, top, left + _sx/2, top + _sy/2};
}

void Level::BuildSnowMap()
{
	_snow.clear();
	if (!IsBattleRoyale() || _infoTheme != "royale") return;
	_snowBounds = BattleBounds(battleRegions[2]);
	const int w = int((_snowBounds.right - _snowBounds.left) / CELL_SIZE);
	const int h = int((_snowBounds.bottom - _snowBounds.top) / CELL_SIZE);
	if (!w || !h) return;
	_snowStride = w+1;
	_snow.resize((w+1)*(h+1));

	// Named starts survive both saves and network snapshots. Use their fixed
	// order to reproduce the terrain without advancing the simulation RNG.
	unsigned long seed = 2166136261u;
	for (const auto &region : battleRegions)
		if (auto *start = dynamic_cast<const GC_Actor*>(FindObject(region.marker)))
		{
			seed = (seed ^ unsigned(start->GetPos().x)) * 16777619u;
			seed = (seed ^ unsigned(start->GetPos().y)) * 16777619u;
		}
	std::vector<float> noise((w/4+2)*(h/4+2));
	const auto saved = _seed;
	_seed = seed;
	auto smooth = [](float t) { return t*t*(3-2*t); };
	auto layer = [&](int scale, float weight)
	{
		const int stride = w/scale+2;
		for (int i=0; i<stride*(h/scale+2); ++i) noise[i] = net_frand(1);
		for (int y=0; y<=h; ++y)
			for (int x=0; x<=w; ++x)
			{
				const int i = y/scale*stride+x/scale;
				const float u = smooth(float(x%scale)/scale), v = smooth(float(y%scale)/scale);
				const float a = noise[i]*(1-u) + noise[i+1]*u;
				const float b = noise[i+stride]*(1-u) + noise[i+stride+1]*u;
				_snow[y*_snowStride+x] += weight*(a*(1-v)+b*v);
			}
	};
	layer(11, 0.73f);
	layer(4, 0.27f);
	_seed = saved;

	for (int y=0; y<=h; ++y)
		for (int x=0; x<=w; ++x)
		{
			float &depth = _snow[y*_snowStride+x];
			const int bank = std::min(_snowBounds.left ? x : w-x, _snowBounds.top ? y : h-y);
			depth = smooth(std::clamp((depth-0.39f)/0.31f, 0.f, 1.f)) *
				smooth(std::clamp((bank-7)/5.f, 0.f, 1.f));
		}
}

float Level::SnowDepth(const vec2d &pos) const
{
	if (_snow.empty() || pos.x < _snowBounds.left || pos.x > _snowBounds.right ||
		pos.y < _snowBounds.top || pos.y > _snowBounds.bottom) return 0;
	const float x = (pos.x-_snowBounds.left)/CELL_SIZE, y = (pos.y-_snowBounds.top)/CELL_SIZE;
	const int ix = std::min(int(x), _snowStride-2);
	const int iy = std::min(int(y), int(_snow.size())/_snowStride-2);
	const float u = x-ix, v = y-iy;
	const float *row = &_snow[iy*_snowStride+ix];
	const float a = row[0]*(1-u)+row[1]*u;
	const float b = row[_snowStride]*(1-u)+row[_snowStride+1]*u;
	return a*(1-v)+b*v;
}

float Level::BattleRingSeconds() const
{
	return (BattleFinalMinute - BattleShrinkStart) / BattleLastRing();
}

int Level::BattleInsetAt(float seconds) const
{
	if (seconds >= BattleFinalMinute) return BattleLastRing();
	if (seconds <= BattleShrinkStart) return 0;
	return std::min(int((seconds - BattleShrinkStart) / BattleRingSeconds()), BattleLastRing()-1);
}

vec2d Level::BattleFlagCenter() const
{
	const auto *finish = dynamic_cast<GC_Actor*>(FindObject("battle_final"));
	return finish ? finish->GetPos() : vec2d(_sx/2, _sy/2);
}

GC_Player *Level::BattleFlagOwner() const
{
	FOREACH(GetList(LIST_players), GC_Player, p)
		if (!p->IsKilled() && p->GetVehicle() && p->controlsBattleFlag) return p;
	return nullptr;
}

FRECT Level::BattleArea(int inset) const
{
	// On the last step trim half a tile on each side of the 16x16 square.
	// Finish the centre shift first so no eliminated ground can reopen.
	const vec2d half(_sx/2, _sy/2);
	const vec2d delta = BattleFlagCenter() - half;
	const float progress = std::min(1.0f, float(inset) / (BattleLastRing()-1));
	const float dx = roundf(delta.x * progress / CELL_SIZE) * CELL_SIZE;
	const float dy = roundf(delta.y * progress / CELL_SIZE) * CELL_SIZE;
	const float edge = std::min(float(inset * CELL_SIZE), half.x - BattleFinalSide * CELL_SIZE / 2.0f);
	return {edge + dx, edge + dy, _sx - edge + dx, _sy - edge + dy};
}

static bool InsideBattleArea(const FRECT &area, const vec2d &pos)
{
	return pos.x >= area.left && pos.y >= area.top && pos.x < area.right && pos.y < area.bottom;
}

void Level::UpdateAirDrops(const FRECT &area)
{
	static_assert(std::size(DropTimes) <= std::extent_v<decltype(drops)>);
	for (size_t index = 0; index < std::size(DropTimes); ++index)
	{
		auto &drop = drops[index];
		const float landing = DropTimes[index];
		if (landing >= BattleDuration) break;
		if (_time < landing - AirDrop::WarningSeconds) continue;
		if (!drop.landing)
		{
			// Reserve a clear landing patch still inside the zone after touchdown.
			// Keep the last crate at the final open junction even though it arrives earlier.
			const bool last = index + 1 == std::size(DropTimes);
			const float checkAt = std::min(landing + 25, BattleFinalMinute);
			const auto future = BattleArea(last ? BattleLastRing() : BattleInsetAt(checkAt));
			const int span = int((future.right - future.left) / CELL_SIZE) - 6;
			if (span <= 0) continue;
			if (last)
			{
				drop.pos = vec2d((future.left+future.right)/2, (future.top+future.bottom)/2);
				drop.landing = landing;
			}
			for (int attempt = 0; !drop.Active() && attempt < 96; ++attempt)
			{
				// Land on a street, never inside a sealed vault.
				const int block = int(_sx/CELL_SIZE)/10;
				int x = int(future.left/CELL_SIZE) + 3 + net_rand()%span;
				int y = int(future.top/CELL_SIZE) + 3 + net_rand()%span;
				int &axis = (attempt % 2) ? x : y;
				axis = ((axis + block/2)/block)*block;
				if (x*CELL_SIZE < future.left + 3*CELL_SIZE || x*CELL_SIZE >= future.right - 3*CELL_SIZE ||
					y*CELL_SIZE < future.top + 3*CELL_SIZE || y*CELL_SIZE >= future.bottom - 3*CELL_SIZE) continue;
				bool clear = true;
				for (int a=-1; a<=1; ++a)
					for (int b=-1; b<=1; ++b)
						if (_field(x+a,y+b).Properties()) clear = false;
				if (!clear) continue;
				drop.pos = vec2d(float(x*CELL_SIZE),float(y*CELL_SIZE));
				drop.landing = landing;
				break;
			}
			if (!drop.Active()) continue;
		}
		if (!InsideBattleArea(area, drop.pos)) drop.open = true;
		if (_time < drop.landing) continue;
		const unsigned bit = 1u << index;
		if (!drop.open)
		{
			FOREACH(GetList(LIST_vehicles), GC_Vehicle, v)
			{
				if (v->IsKilled() || !v->GetOwner() || (v->GetPos()-drop.pos).sqr() > CELL_SIZE*CELL_SIZE) continue;
				drop.open = true;
				v->GetOwner()->checkedDrops |= bit;
				const ObjectType rare[] = {GC_Weap_BFG::GetTypeStatic(), GC_Weap_Gauss::GetTypeStatic(),
					GC_Weap_Ripper::GetTypeStatic()};
				const auto type = rare[net_rand()%3];
				auto *gun = static_cast<GC_Weapon*>(CreateObject(type, drop.pos.x, drop.pos.y));
				gun->DisableRespawn();
				// Opening the crate never forces a weapon change. E still picks up the gun.
				auto *ammo = new GC_pu_Ammo(drop.pos.x, drop.pos.y);
				ammo->DisableRespawn();
				const ObjectType boosts[] = {GC_pu_Booster::GetTypeStatic(), GC_pu_Shield::GetTypeStatic(),
					GC_pu_Shock::GetTypeStatic()};
				const int first = net_rand()%3;
				for (int i=0; i<2; ++i)
				{
					auto *bonus = static_cast<GC_Pickup*>(CreateObject(boosts[(first+i)%3],
						drop.pos.x + (i ? 12 : -12), drop.pos.y));
					bonus->DisableRespawn();
				}
				break;
			}
		}

		// Do not broadcast a looting event. A nearby player can confirm an
		// empty site independently, even without holding Tab at the time.
		if (!drop.open) continue;
		FOREACH(GetList(LIST_vehicles), GC_Vehicle, observer)
		{
			auto *owner = observer->GetOwner();
			if (!owner || observer->IsKilled() || (owner->checkedDrops & bit)) continue;
			const vec2d eye = observer->GetPos();
			const float distance = (eye-drop.pos).sqr();
			if (distance > 16*CELL_SIZE*CELL_SIZE) continue;
			if (g_conf.sv_nightmode.Get() && !observer->_stateReal._bLight && distance > CELL_SIZE*CELL_SIZE) continue;
			if (HasLineOfSight(eye, drop.pos)) owner->checkedDrops |= bit;
		}
	}
}

void Level::AdvanceBattleRoyale()
{
	const FRECT area = BattleArea();
	while (!treads.empty() && _time - treads.front().time >= 25) treads.pop_front();
	UpdateAirDrops(area);
	std::vector<GC_Player*> alive;
	FOREACH(GetList(LIST_players), GC_Player, player)
	{
		if (player->IsKilled() || !player->GetVehicle()) continue;
		auto v = player->GetVehicle();
		const auto pos = v->GetPos();
		if (_time >= BattleShrinkStart && !InsideBattleArea(area, pos))
		{
			v->TakeDamage(1000000, pos, nullptr);
			continue;
		}
		alive.push_back(player);
		if (v->lastTread.x < 0) v->lastTread = pos;
		if ((pos - v->lastTread).sqr() >= 10*10)
		{
			v->lastTread = pos;
			const auto softGround = [&](int i) { return InsideBattleArea(BattleBounds(battleRegions[i]), pos); };
			treads.push_back({pos, v->GetDirection(), _time, softGround(1) || softGround(2) ? 25.0f : 12.0f});
		}
	}
	if (_time < 3) return;
	if (BattleFlagActive())
	{
		const vec2d center = BattleFlagCenter();
		GC_Player *occupant = nullptr;
		for (auto *p : alive)
		{
			if ((p->GetVehicle()->GetPos() - center).sqr() > BattleFlagRadius*BattleFlagRadius) continue;
			if (occupant) { occupant = nullptr; break; } // Contested. Keep the current owner.
			occupant = p;
		}
		if (occupant)
			for (auto *p : alive) p->controlsBattleFlag = p == occupant;
	}
	if (alive.size() <= 1 || _time >= BattleDuration)
	{
		// Freeze survivors in place. A neutral flag at timeout is a draw.
		auto *winner = alive.size() == 1 ? alive.front() : BattleFlagOwner();
		for (auto *p : alive)
		{
			p->battleResult.place = !winner ? 0 : p == winner ? 1 : 2;
			p->battleResult.seconds = std::min(_time, BattleDuration);
		}
		HitLimit();
	}
}

int Level::MapPlayerLimit() const
{
	if( IsBattleRoyale() ) return 25;
	if( HasTeamRounds() ) return BridgeMatch::PlayerCount;
	if( FindObject("diggers_spawn") ) return DIGGERS_PLAYERS;
	return INT_MAX;
}

// Called after the lobby has finished creating players, before the
// first simulation frame. Peers use the same order, independent of local RNG.
void Level::PrepareMapRoster()
{
	if (IsBattleRoyale())
	{
		// A human may have joined after the host filled the lobby with bots.
		const int limit = MapPlayerLimit();
		int count = 0;
		std::vector<GC_PlayerAI*> bots;
		FOREACH(GetList(LIST_players), GC_Player, p)
		{
			if (p->IsKilled()) continue;
			p->SetTeam(0);
			++count;
			if (auto *bot = dynamic_cast<GC_PlayerAI*>(p)) bots.push_back(bot);
		}
		while (count > limit && !bots.empty())
		{
			bots.back()->Kill();
			bots.pop_back();
			--count;
		}
		while (count < limit)
		{
			auto bot = new GC_PlayerAI();
			bot->SetTeam(0);
			bot->SetClass("default");
			bot->SetNick("Bot " + std::to_string(++count));
		}
		// Start all tanks on the same clock, independently of deathmatch respawn delays.
		FOREACH(GetList(LIST_players), GC_Player, player)
			if (!player->IsKilled() && !player->IsAbsent() && !player->GetVehicle())
				player->SpawnVehicle();
		TRACE("Battle Royale: %d players", count);
		return;
	}
	if( HasTeamRounds() )
	{
		if( !bridges.round ) PrepareBridgeRoster();
		return;
	}
	if( !FindObject("diggers_spawn") ) return;

	struct Team
	{
		string_t skin;
		int size = 0;
	};
	std::map<int, Team> teams;
	std::vector<GC_PlayerAI*> bots;
	int humans = 0;
	FOREACH(GetList(LIST_players), GC_Player, player)
	{
		if( player->IsKilled() ) continue;
		if( auto *bot = dynamic_cast<GC_PlayerAI*>(player) )
			bots.push_back(bot);
		else
		{
			++humans;
			if( int team = player->GetTeam() )
			{
				teams[team].skin = player->GetSkin();
				++teams[team].size;
			}
		}
	}

	// A human joining late takes precedence over a manually added bot.
	while( !bots.empty() && humans + bots.size() > DIGGERS_PLAYERS )
	{
		bots.back()->Kill();
		bots.pop_back();
	}
	for( auto *bot : bots )
		if( int team = bot->GetTeam() )
			teams[team].skin = bot->GetSkin();

	// With only one team, automatic opponents play solo. Keep its skin
	// off those opponents and use the same stock palette on every peer.
	std::vector<string_t> skins = {"red", "blue", "yellow", "neutral", "FBI Tank"};
	if( teams.size() == 1 )
	{
		auto &team = teams.begin()->second;
		skins.erase(std::remove(skins.begin(), skins.end(), team.skin), skins.end());
		for( auto *bot : bots )
			if( bot->GetTeam() ) ++team.size;
	}
	while( humans + bots.size() < DIGGERS_PLAYERS )
	{
		auto *bot = new GC_PlayerAI();
		bot->SetClass("default");
		bot->SetNick("Bot " + std::to_string(bots.size() + 1));
		if( teams.size() < 2 )
			bot->SetSkin(skins[bots.size() % skins.size()]);
		bots.push_back(bot);
	}

	if( teams.size() >= 2 )
	{
		for( auto *bot : bots )
		{
			auto smallest = teams.begin();
			for( auto it = teams.begin(); it != teams.end(); ++it )
				if( it->second.size < smallest->second.size ||
					(it->second.size == smallest->second.size && it->first == bot->GetTeam()) )
					smallest = it;
			bot->SetTeam(smallest->first);
			bot->SetSkin(smallest->second.skin);
			++smallest->second.size;
		}
	}
	TRACE("Kopateli: %d humans, %u bots", humans, (unsigned) bots.size());
	for( const auto &team : teams )
		TRACE("Kopateli: team %d, %d players, skin '%s'", team.first, team.second.size, team.second.skin.c_str());
}

void Level::PrepareBridgeRoster()
{
	std::vector<GC_Player*> people, bots;
	FOREACH(GetList(LIST_players), GC_Player, player)
	{
		if( player->IsKilled() ) continue;
		if( dynamic_cast<GC_PlayerAI*>(player) ) bots.push_back(player);
		else people.push_back(player);
	}
	while( !bots.empty() && people.size() + bots.size() > BridgeMatch::PlayerCount )
	{
		bots.back()->Kill();
		bots.pop_back();
	}
	while( people.size() + bots.size() < BridgeMatch::PlayerCount )
	{
		auto bot = new GC_PlayerAI();
		bot->SetClass("default");
		bot->SetNick("Bot " + std::to_string(bots.size()+1));
		bots.push_back(bot);
	}
	int count[3] = {};
	auto assign = [&](GC_Player *player, int team)
	{
		if( team < 1 || team > 2 || count[team] >= BridgeMatch::TeamSize )
			team = count[1] <= count[2] ? 1 : 2;
		++count[team];
		player->SetTeam(team);
		player->SetSkin(team == 1 ? "blue" : "red");
	};
	// Reserve explicit choices first, in lobby order on every client.
	std::vector<GC_Player*> unassigned;
	for( auto player : people )
	{
		if( player->GetTeam() == 1 || player->GetTeam() == 2 ) assign(player, player->GetTeam());
		else unassigned.push_back(player);
	}
	for( auto player : unassigned ) assign(player, 0);
	for( auto bot : bots ) assign(bot, bot->GetTeam());
	ResetBridgeRound();
	TRACE("%s: %u humans, %u bots, blue %d red %d", IsFortressMap() ? "Fortress" : "Bridges",
		(unsigned)people.size(), (unsigned)bots.size(), count[1], count[2]);
}

void Level::ResetBridgeRound()
{
	const bool fortress = IsFortressMap();
	// Only the equipped type survives. Boosters and active effects expire
	// with the old vehicle. Keep lobby order identical on every peer.
	std::map<GC_Player*, ObjectType> carried;
	if( bridges.round )
	{
		FOREACH(GetList(LIST_players), GC_Player, player)
		{
			if( player->IsKilled() || player->IsAbsent() ) continue;
			auto *tank = player->GetVehicle();
			if( tank && !tank->IsKilled() && tank->GetWeapon() )
				carried.emplace(player, tank->GetWeapon()->GetType());
		}
		if( fortress )
			if( auto *objective = GetFortressObjective() ) objective->Kill();
		FOREACH_SAFE(GetList(LIST_vehicles), GC_Vehicle, vehicle)
			if( !vehicle->IsKilled() ) vehicle->Kill();
		FOREACH_SAFE(GetList(LIST_objects), GC_Object, obj)
		{
			if( obj->IsKilled() ) continue;
			if( dynamic_cast<GC_Projectile*>(obj) || dynamic_cast<GC_Pickup*>(obj) ||
				dynamic_cast<GC_Explosion*>(obj) || dynamic_cast<GC_HealthDaemon*>(obj) ||
				dynamic_cast<GC_Crate*>(obj) || obj->GetType() == GC_Wall::GetTypeStatic() )
				obj->Kill();
		}
		if( !script_exec(g_env.L, fortress ? "user.fortress.reset()" : "user.bridges.reset()") )
		{
			HitLimit();
			return;
		}
	}
	++bridges.round;
	++_explorationRevision;
	bridges.intermission = 0;
	bridges.remaining = BridgeMatch::RoundSeconds;
	bridges.winner = 0;
	// The initial spawn happens on the first simulation frame. During a
	// round change spawn and equip together, before input or AI can run.
	bridges.spawning = bridges.round == 1;
	FOREACH(GetList(LIST_players), GC_Player, player)
	{
		if( player->IsKilled() || player->IsAbsent() ) continue;
		if( bridges.spawning ) player->SetAbsent(false);
		else
		{
			const auto weapon = carried.find(player);
			player->SpawnVehicle(weapon == carried.end() ? INVALID_OBJECT_TYPE : weapon->second);
		}
	}
	TRACE("%s: round %d started, wins to finish %d", fortress ? "Fortress" : "Bridges",
		bridges.round, GetRoundWinLimit());
}

void Level::AdvanceBridgeRound(float dt)
{
	bridges.spawning = false;
	bridges.remaining = std::max(0.0, bridges.remaining - dt);
	int alive[3] = {};
	double health[3] = {};
	FOREACH(GetList(LIST_players), GC_Player, player)
	{
		if( player->IsKilled() || !player->GetVehicle() ) continue;
		const int team = player->GetTeam();
		if( team != 1 && team != 2 ) continue;
		++alive[team];
		health[team] += player->GetVehicle()->GetHealth();
	}
	const bool fortress = IsFortressMap();
	if( fortress )
	{
		if( !GetFortressObjective() )
			bridges.winner = FortressAttackers;
		else if( !alive[FortressAttackers] || bridges.remaining <= 0 )
			bridges.winner = FortressDefenders;
		else if( !alive[FortressDefenders] )
			bridges.winner = FortressAttackers;
		else return;
	}
	else
	{
		if( alive[1] && alive[2] && bridges.remaining > 0 ) return;
		if( alive[1] != alive[2] ) bridges.winner = alive[1] > alive[2] ? 1 : 2;
		else if( health[1] != health[2] ) bridges.winner = health[1] > health[2] ? 1 : 2;
	}
	if( bridges.winner == 1 ) ++bridges.blue;
	if( bridges.winner == 2 ) ++bridges.red;
	bridges.intermission = 4;
	TRACE("%s: winner %d, alive %d/%d, hp %.2f/%.2f, score %d/%d",
		fortress ? "Fortress" : "Bridges", bridges.winner, alive[1], alive[2], health[1], health[2], bridges.blue, bridges.red);
	if( bridges.Finished(GetRoundWinLimit()) ) HitLimit();
}

Level::~Level()
{
	assert(IsSafeMode());
	TRACE("Destroying the level");

	Clear();

	// unregister config handlers
	g_conf.s_volume.eventChange = NULL;
	g_conf.sv_nightmode.eventChange = NULL;

	assert(IsEmpty() && _garbage.empty());
	assert(!g_env.nNeedCursor);
	assert(_editorModeListeners.empty());
}

void Level::PauseSound(bool pause)
{
	FOREACH( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->Freeze(pause);
	}
}

void Level::SetEditorMode(bool editorModeEnable)
{
	if( GT_INTRO == _gameType )
	{
		return;
	}

	if( !_modeEditor ^ !editorModeEnable )
	{
		bool paused = IsGamePaused();
		_modeEditor = editorModeEnable;
		std::for_each(_editorModeListeners.begin(), _editorModeListeners.end(),
			[this](IEditorModeListener *l) { l->OnEditorModeChanged(_modeEditor); });
		if( !paused ^ !IsGamePaused() )
		{
			PauseSound(IsGamePaused());
		}
	}
}

GC_Object* Level::CreateObject(ObjectType type, float x, float y)
{
	assert(ObjectTypes::IsRegistered(type));
	return ObjectTypes::GetTypeInfo(type).Create(x, y);
}

GC_2dSprite* Level::PickEdObject(const vec2d &pt, int layer)
{
	for( int i = Z_COUNT; i--; )
	{
		PtrList<ObjectList> receive;
		z_grids[i].OverlapPoint(receive, pt / LOCATION_SIZE);

		PtrList<ObjectList>::iterator rit = receive.begin();
		for( ; rit != receive.end(); rit++ )
		{
			ObjectList::iterator it = (*rit)->begin();
			for( ; it != (*rit)->end(); ++it )
			{
				GC_2dSprite *object = static_cast<GC_2dSprite*>(*it);

				FRECT frect;
				object->GetGlobalRect(frect);

				if( PtInFRect(frect, pt) )
				{
					for( int i = 0; i < ObjectTypes::GetTypeCount(); ++i )
					{
						if( object->GetType() == ObjectTypes::GetTypeByIndex(i)
						    && (-1 == layer || ObjectTypes::GetTypeInfoByIndex(i).layer == layer) )
						{
							return object;
						}
					}
				}
			}
		}
	}

	return NULL;
}

int Level::net_rand()
{
	return ((_seed = _seed * 214013L + 2531011L) >> 16) & RAND_MAX;
}

float Level::net_frand(float max)
{
	return (float) net_rand() / (float) RAND_MAX * max;
}

vec2d Level::net_vrand(float len)
{
	return vec2d(net_frand(PI2)) * len;
}

bool Level::CalcOutstrip( const vec2d &fp, // fire point
                          float vp,        // speed of the projectile
                          const vec2d &tx, // target position
                          const vec2d &tv, // target velocity
                          vec2d &out_fake) // out: fake target position
{
	float vt = tv.len();

	if( vt >= vp || vt < 1e-7 )
	{
		out_fake = tx;
		return false;
	}

	float cg = tv.x / vt;
	float sg = tv.y / vt;

	float x   = (tx.x - fp.x) * cg + (tx.y - fp.y) * sg;
	float y   = (tx.y - fp.y) * cg - (tx.x - fp.x) * sg;
	float tmp = vp*vp - vt*vt;

	float fx = x + vt * (x*vt + sqrt(x*x * vp*vp + y*y * tmp)) / tmp;

	out_fake.x = std::max(0.0f, std::min(_sx, fp.x + fx*cg - y*sg));
	out_fake.y = std::max(0.0f, std::min(_sy, fp.y + fx*sg + y*cg));
	return true;
}

bool Level::HasLineOfSight(const vec2d &eye, const vec2d &target, const GC_RigidBodyStatic *ignore) const
{
	const vec2d ray = target - eye;
	if( ray.sqr() < 1 ) return true;

	// Any intervening wall ends the visibility test, regardless of hit order.
	struct SightRay
	{
		vec2d center, direction;
		const GC_RigidBodyStatic *ignore;
		bool blocked = false;

		const vec2d& GetCenter() const { return center; }
		const vec2d& GetDirection() const { return direction; }
		bool Select(GC_RigidBodyStatic *object, const vec2d &, float, float)
		{
			blocked = object != ignore;
			return blocked;
		}
	};
	SightRay sight{eye + ray / 2, ray, ignore};
	RayTrace(grid_walls, sight);
	return !sight.blocked;
}

GC_RigidBodyStatic* Level::TraceNearest( const Grid<ObjectList> &list,
                                         const GC_RigidBodyStatic* ignore,
                                         const vec2d &x0,      // координаты начала
                                         const vec2d &a,       // направление
                                         vec2d *ht,
                                         vec2d *norm) const
{
	DbgLine(x0, x0 + a);

	struct SelectNearest
	{
		const GC_RigidBodyStatic *ignore;
		vec2d x0;
		vec2d lineCenter;
		vec2d lineDirection;

		GC_RigidBodyStatic *result;
		vec2d resultPos;
		vec2d resultNorm;

		SelectNearest()
			: result(NULL)
		{
		}

		bool Select(GC_RigidBodyStatic *obj, vec2d norm, float enter, float exit)
		{
			if( ignore != obj )
			{
				result = obj;
				resultPos = lineCenter + lineDirection * enter;
				resultNorm = norm;

				lineDirection *= enter + 0.5f;
				lineCenter = x0 + lineDirection / 2;
			}
			return false;
		}
		inline const vec2d& GetCenter() const { return lineCenter; }
		inline const vec2d& GetDirection() const { return lineDirection; }
	};
	SelectNearest selector;
	selector.ignore = ignore;
	selector.x0 = x0;
	selector.lineCenter = x0 + a/2;
	selector.lineDirection = a;
	RayTrace(list, selector);
	if( selector.result )
	{
		if( ht ) *ht = selector.resultPos;
		if( norm ) *norm = selector.resultNorm;
	}
	return selector.result;
}

void Level::TraceAll( Grid<ObjectList> &list,
                      const vec2d &x0,      // координаты начала
                      const vec2d &a,       // направление
                      std::vector<CollisionPoint> &result) const
{
	struct SelectAll
	{
		vec2d lineCenter;
		vec2d lineDirection;

		std::vector<CollisionPoint> &result;

		explicit SelectAll(std::vector<CollisionPoint> &r)
			: result(r)
		{
		}

		bool Select(GC_RigidBodyStatic *obj, vec2d norm, float enter, float exit)
		{
			CollisionPoint cp;
			cp.obj = obj;
			cp.normal = norm;
			cp.enter = enter;
			cp.exit = exit;
			result.push_back(cp);
			return false;
		}
		inline const vec2d& GetCenter() const { return lineCenter; }
		inline const vec2d& GetDirection() const { return lineDirection; }
	};
	SelectAll selector(result);
	selector.lineCenter = x0 + a/2;
	selector.lineDirection = a;
	RayTrace(list, selector);
}

void Level::Step(const ControlPacketVector &ctrl, float dt)
{
	if( _limitHit && (bridges.round || IsBattleRoyale()) ) return;

	if( bridges.intermission > 0 )
	{
		// Consume one predicted frame per local player while the world is still.
		FOREACH(GetList(LIST_players), GC_Player, player)
			if( !player->IsKilled() )
				if( auto local = dynamic_cast<GC_PlayerLocal*>(player) ) local->DiscardBridgeInput();
		bridges.intermission -= dt;
		if( bridges.intermission <= 0 ) ResetBridgeRound();
		return;
	}
	_time += dt;

	// checked once per frame: all peers must stop at the same frame
	if( !IsBattleRoyale() && !bridges.round && g_conf.sv_timelimit.GetInt() && g_conf.sv_timelimit.GetInt() * 60 <= _time )
	{
		HitLimit();
	}

	if( !_frozen )
	{
		ControlPacketVector::const_iterator ctrlIt = ctrl.begin();
		FOREACH( GetList(LIST_players), GC_Player, p )
		{
			if( p->IsKilled() ) continue; // dead objects can linger in the list until they are freed
			if( GC_PlayerHuman *ph = dynamic_cast<GC_PlayerHuman *>(p) )
			{
				VehicleState vs;
				ctrlIt->tovs(vs);
				ph->SetControllerState(vs);

				++ctrlIt;
			}
		}
		assert(ctrlIt == ctrl.end());


		_safeMode = false;
		for( ObjectList::safe_iterator it = ts_fixed.safe_begin(); it != ts_fixed.end(); ++it )
		{
			assert(!(*it)->IsKilled());
			(*it)->TimeStepFixed(dt);
		}
		GC_RigidBodyDynamic::ProcessResponse(dt);
		_safeMode = true;
	}

	RunCmdQueue(dt);
	if( bridges.round ) AdvanceBridgeRound(dt);
	if( IsBattleRoyale() ) AdvanceBattleRoyale();


	//
	// detect sync lost error
	//

#ifdef NETWORK_DEBUG
	if( g_client )
	{
		if( !_dump )
		{
			char fn[MAX_PATH];
			sprintf_s(fn, "network_dump_%u_%u.txt", GetTickCount(), GetCurrentProcessId());
			_dump = fopen(fn, "w");
			assert(_dump);
		}
		++_frame;
		fprintf(_dump, "\n### frame %04d ###\n", _frame);

		DWORD dwCheckSum = 0;
		for( ObjectList::safe_iterator it = ts_fixed.safe_begin(); it != ts_fixed.end(); ++it )
		{
			if( DWORD cs = (*it)->checksum() )
			{
				dwCheckSum = dwCheckSum ^ cs ^ 0xD202EF8D;
				dwCheckSum = (dwCheckSum >> 1) | ((dwCheckSum & 0x00000001) << 31);
				fprintf(_dump, "0x%08x -> local 0x%08x, global 0x%08x  (%s)\n", (*it), cs, dwCheckSum, typeid(**it).name());
			}
		}
		_checksum = dwCheckSum;
		fflush(_dump);
		if( 0 == _frame % 900 )
		{
			// leak check: these numbers must not grow over a long game
			TRACE("frame %d objects: %u total, %u sounds, %u fixed, %u floating", _frame,
				(unsigned) GetList(LIST_objects).size(), (unsigned) GetList(LIST_sounds).size(),
				(unsigned) ts_fixed.size(), (unsigned) ts_floating.size());
		}
		if( 0 == _frame % 30 )
		{
			FOREACH( GetList(LIST_players), GC_Player, p )
			{
				if( p->GetVehicle() )
					TRACE("frame %d (t=%u ms): %s at (%.0f, %.0f)", _frame, GetTickCount(), p->GetNick().c_str(), p->GetVehicle()->GetPos().x, p->GetVehicle()->GetPos().y);
			}
		}
	}
#endif
}

void Level::ReadLocalControls(std::vector<VehicleState> &ctrl, float dt)
{
	FOREACH( GetList(LIST_players), GC_Player, p )
	{
		if( p->IsKilled() ) continue; // Step skips dead players too
		if( GC_PlayerLocal *pl = dynamic_cast<GC_PlayerLocal *>(p) )
		{
			VehicleState vs;
			pl->ReadControllerStateAndStepPredicted(vs, dt);
			ctrl.push_back(vs);
		}
	}
}

void Level::TimeStep(float dt)
{
	FOREACH_SAFE( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->KillWhenFinished();
	}

	_defaultCamera.HandleMovement(_sx, _sy, (float) g_render->GetWidth(), (float) g_render->GetHeight());

	if( IsGamePaused() )
	{
		return;
	}


	dt *= g_conf.sv_speed.GetFloat() / 100.0f;
	assert(dt >= 0);
	assert(!GetEditorMode());


	dt = _scheduler.FilterDt(dt);
	_scheduler.Run(*this, dt);

	if( !_frozen )
	{
		_safeMode = false;
		ObjectList::safe_iterator it = ts_floating.safe_begin();
		while( it != ts_floating.end() )
		{
			assert(!(*it)->IsKilled());
			(*it)->TimeStepFloat(dt);
			++it;
		}
		_safeMode = true;
	}
}

void Level::RunCmdQueue(float dt)
{
	assert(_safeMode);

	lua_State * const L = g_env.L;

	lua_getglobal(L, "pushcmd");
	assert(LUA_TFUNCTION == lua_type(L, -1));
	lua_getupvalue(L, -1, 1);
	int queueidx = lua_gettop(L);

	for( lua_pushnil(L); lua_next(L, queueidx); lua_pop(L, 1) )
	{
		// -2 -> key; -1 -> value(table)

		lua_rawgeti(L, -1, 2);
		lua_Number time = lua_tonumber(L, -1) - dt;
		lua_pop(L, 1);

		if( time <= 0 )
		{
			// call function and remove it from queue
			lua_rawgeti(L, -1, 1);
			if( lua_pcall(L, 0, 0, 0) )
			{
				GetConsole().WriteLine(1, lua_tostring(g_env.L, -1));
				lua_pop(g_env.L, 1); // pop the error message
			}
			lua_pushvalue(L, -2); // push copy of the key
			lua_pushnil(L);
			lua_settable(L, queueidx);
		}
		else
		{
			// update time value
			lua_pushnumber(L, time);
			lua_rawseti(L, -2, 2);
		}
	}

	assert(lua_gettop(L) == queueidx);
	lua_pop(L, 2); // pop results of lua_getglobal and lua_getupvalue
}

#ifdef _DEBUG
void Level::DbgLine(const vec2d &v1, const vec2d &v2, SpriteColor color) const
{
	_dbgLineBuffer.push_back(MyLine());
	MyLine &line = _dbgLineBuffer.back();
	line.begin = v1;
	line.end = v2;
	line.color = color;
}
#endif

bool Level::IsGamePaused() const
{ 
	// a local pause (menu, lost focus) must not stop a network game: every peer runs the same lockstep world
	return g_env.pause > 0 && !g_client && _gameType != GT_INTRO
		|| _limitHit 
		|| _modeEditor
		|| g_client && !g_client->_gameStarted;
}

GC_Object* Level::FindObject(const string_t &name) const
{
	std::map<string_t, const GC_Object*>::const_iterator it = _nameToObjectMap.find(name);
	return _nameToObjectMap.end() != it ? const_cast<GC_Object*>(it->second) : NULL;
}

void Level::OnChangeSoundVolume()
{
	FOREACH( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->UpdateVolume();
	}
}

void Level::OnChangeNightMode()
{
	FOREACH( GetList(LIST_lights), GC_Light, pLight )
	{
		assert(!pLight->IsKilled());
		pLight->Update();
	}
}

///////////////////////////////////////////////////////////////////////////////
// end of file
