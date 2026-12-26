// Vehicle.cpp

#include "stdafx.h"
#include "Vehicle.h"

#include "level.h"
#include "macros.h"
#include "functions.h"
#include "script.h"

#include "fs/SaveFile.h"

#include "GameClasses.h"
#include "Camera.h"
#include "particles.h"
#include "Effects.h"
#include "pickup.h"
#include "indicators.h"
#include "sound.h"
#include "player.h"
#include "turrets.h"
#include "Weapons.h"

#include "config/Config.h"
#include "config/Language.h"

#include "ui/GuiManager.h"
#include "ui/gui_desktop.h"
#include "ui/gui.h"

///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_VehicleVisualDummy)
{
	return true;
}

GC_VehicleVisualDummy::GC_VehicleVisualDummy(GC_Vehicle *parent)
  : GC_VehicleBase()
  , _time_smoke(0)
  , _trackDensity(8)
  , _trackPathL(0)
  , _trackPathR(0)
  , _parent(parent)
  , _moveSoundTemplate(-1)
{
	SetFlags(GC_FLAG_RBSTATIC_PHANTOM|GC_FLAG_VEHICLEDUMMY_TRACKS, true);
	SetZ(Z_VEHICLES);

	_parent->Subscribe(NOTIFY_DAMAGE_FILTER, this, (NOTIFYPROC) &GC_VehicleVisualDummy::OnDamageParent);

	MakeLights();

	// time step fixed is called by player
	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FLOATING /*| GC_FLAG_OBJECT_EVENTS_TS_FIXED*/);

	MoveTo(_parent->GetPos());
	UpdateLight();
}

void GC_VehicleVisualDummy::MakeLights()
{
	_light_ambient = WrapRawPtr(new GC_Light(GC_Light::LIGHT_POINT));
	_light_ambient->SetIntensity(0.8f);
	_light_ambient->SetRadius(150);

	_light1 = WrapRawPtr(new GC_Light(GC_Light::LIGHT_SPOT));
	_light2 = WrapRawPtr(new GC_Light(GC_Light::LIGHT_SPOT));

	_light1->SetRadius(300);
	_light2->SetRadius(300);

	_light1->SetIntensity(0.9f);
	_light2->SetIntensity(0.9f);

	_light1->SetOffset(290);
	_light2->SetOffset(290);

	_light1->SetAspect(0.4f);
	_light2->SetAspect(0.4f);

	// night mode: other players see these lights only with a line of sight to the vehicle
	_light_ambient->SetLineOfSight(true);
	_light1->SetLineOfSight(true);
	_light2->SetLineOfSight(true);
}

void GC_VehicleVisualDummy::RestoreEffects()
{
	MakeLights();
	if( _parent )
		UpdateLight();
	if( _moveSoundTemplate >= 0 )
		_moveSound = WrapRawPtr(new GC_Sound((enumSoundTemplate) _moveSoundTemplate, SMODE_LOOP, GetPos()));
}

GC_VehicleVisualDummy::GC_VehicleVisualDummy(FromFile)
  : GC_VehicleBase(FromFile())
{
}

GC_VehicleVisualDummy::~GC_VehicleVisualDummy()
{
}

bool GC_VehicleVisualDummy::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	assert(false);
	return false;
}

void GC_VehicleVisualDummy::Kill()
{
	SAFE_KILL(_damLabel);
	SAFE_KILL(_moveSound);
	SAFE_KILL(_light_ambient);
	SAFE_KILL(_light1);
	SAFE_KILL(_light2);
	_parent = NULL;
	GC_VehicleBase::Kill();
}

void GC_VehicleVisualDummy::Serialize(SaveFile &f)
{
	GC_VehicleBase::Serialize(f);

	f.Serialize(_time_smoke);
	f.Serialize(_trackDensity);
	f.Serialize(_trackPathL);
	f.Serialize(_trackPathR);
	f.Serialize(_moveSoundTemplate);
	f.Serialize(_parent);
	if( f.loading() ) SetShadow(false);
}

void GC_VehicleVisualDummy::Draw() const
{
	GC_VehicleBase::Draw();
	DrawName();
}

void GC_VehicleVisualDummy::DrawName() const
{
	if( g_conf.g_shownames.Get() && _parent->GetOwner() )
	{
		const vec2d &pos = GetPosPredicted();
		static TextureCache f("font_small");
		g_texman->DrawBitmapText(floorf(pos.x), floorf(pos.y + GetSpriteHeight()/2),
			f.GetTexture(), 0x7f7f7f7f, _parent->GetOwner()->GetNick(), alignTextCT);
	}
}

void GC_VehicleVisualDummy::TimeStepFixed(float dt)
{
	if( _moveSound && !(g_level->GetEditorMode() || g_level->_limitHit) )
	{
		_moveSound->MoveTo(GetPos());
		float v = _lv.len() / _parent->GetMaxSpeed();
		_moveSound->SetSpeed (__min(1, 0.5f + 0.5f * v));
		_moveSound->SetVolume(__min(1, 0.9f + 0.1f * v));
	}


	//
	// remember position
	//

	vec2d trackTmp(GetDirection().y, -GetDirection().x);
	vec2d trackL = GetPos() + trackTmp*15;
	vec2d trackR = GetPos() - trackTmp*15;


	// move
	GC_VehicleBase::TimeStepFixed( dt );
	assert(!IsKilled());

	ApplyState(_parent->GetPredictedState(), dt);


	//
	// caterpillar tracks
	//

	if( g_conf.g_particles.Get() && CheckFlags(GC_FLAG_VEHICLEDUMMY_TRACKS) && !g_level->IsBattleRoyale() )
	{
		vec2d tmp(GetDirection().y, -GetDirection().x);
		fx::TrackMarks(trackL, GetPos() + tmp*15, _trackDensity, _trackPathL);
		fx::TrackMarks(trackR, GetPos() - tmp*15, _trackDensity, _trackPathR);
	}

	UpdateLight();
}

void GC_VehicleVisualDummy::TimeStepFloat(float dt)
{
	//
	// spawn damage smoke
	//
	if( _parent->GetHealth() < (_parent->GetHealthMax() * 0.4f) )
	{
		assert(!_parent->IsKilled());
		assert(_parent->GetHealth() > 0);
		                    //    +-{ максимальное число частичек дыма в секунду }
		_time_smoke += dt;  //    |
		float smoke_dt = 1.0f / (60.0f * (1.0f - _parent->GetHealth() / (_parent->GetHealthMax() * 0.5f)));
		for(; _time_smoke > 0; _time_smoke -= smoke_dt)
		{
			fx::DamageSmoke(GetPos());
		}
	}


	GC_VehicleBase::TimeStepFloat(dt);
}

void GC_VehicleVisualDummy::SetMoveSound(enumSoundTemplate s)
{
	_moveSoundTemplate = s;
	_moveSound = WrapRawPtr(new GC_Sound(s, SMODE_LOOP, GetPos()));
}

void GC_VehicleVisualDummy::UpdateLight()
{
	static const vec2d delta1(0.6f);
	static const vec2d delta2(-0.6f);
	_light1->MoveTo(GetPos() + Vec2dAddDirection(GetDirection(), delta1) * 20 );
	_light1->SetLightDirection(GetDirection());
	_light1->SetActive(_parent->GetPredictedState()._bLight);
	_light2->MoveTo(GetPos() + Vec2dAddDirection(GetDirection(), delta2) * 20 );
	_light2->SetLightDirection(GetDirection());
	_light2->SetActive(_parent->GetPredictedState()._bLight);
	_light_ambient->MoveTo(GetPos());
	_light_ambient->SetActive(_parent->GetPredictedState()._bLight);

	// the headlights are in front of the bumper; shadows and visibility are checked from the centre
	_light1->SetTraceOrigin(GetPos());
	_light2->SetTraceOrigin(GetPos());
	_light_ambient->SetTraceOrigin(GetPos());
}

void GC_VehicleVisualDummy::SyncWithParent()
{
	// Only the local player's vehicle is predicted (its dummy steps by itself and moves its lights).
	// For bots and remote players the dummy was just synced, so their lights stayed where the
	// vehicle had been created, shining in empty places of the map ("phantom headlights").
	Sync(GetRawPtr(_parent));
	_parent->SetPredictedState(_parent->_stateReal);
	UpdateLight();
}

void GC_VehicleVisualDummy::OnDamageParent(GC_Object *sender, void *param)
{
	if( g_conf.g_showdamage.Get() )
	{
		if( _damLabel )
		{
			_damLabel->Reset();
		}
		else
		{
			_damLabel = WrapRawPtr(new GC_DamLabel(this));
			_damLabel->Subscribe(NOTIFY_OBJECT_KILL, this, 
				(NOTIFYPROC) &GC_VehicleVisualDummy::OnDamLabelDisappear);
		}
	}
}

void GC_VehicleVisualDummy::OnDamLabelDisappear(GC_Object *sender, void *param)
{
	assert(_damLabel);
	_damLabel = NULL;
}

///////////////////////////////////////////////////////////////////////////////

GC_VehicleBase::GC_VehicleBase()
  : GC_RigidBodyDynamic()
  , _enginePower(0)
  , _rotatePower(0)
  , _maxRotSpeed(0)
  , _maxLinSpeed(0)
{
}

GC_VehicleBase::GC_VehicleBase(FromFile)
  : GC_RigidBodyDynamic(FromFile())
{
}

GC_VehicleBase::~GC_VehicleBase()
{
}

void GC_VehicleBase::SetClass(const VehicleClass &vc)
{
	for( int i = 0; i < 4; i++ )
	{
		SetSize(vc.width, vc.length);
	}

	_inv_m  = 1.0f / vc.m;
	_inv_i  = 1.0f / vc.i;

	_Nx     = vc._Nx;
	_Ny     = vc._Ny;
	_Nw     = vc._Nw;

	_Mx     = vc._Mx;
	_My     = vc._My;
	_Mw     = vc._Mw;

	_percussion = vc.percussion;
	_fragility  = vc.fragility;

	_enginePower = vc.enginePower;
	_rotatePower = vc.rotatePower;

	_maxLinSpeed = vc.maxLinSpeed;
	_maxRotSpeed = vc.maxRotSpeed;

	SetMaxHP(vc.health);
}

void GC_VehicleBase::SetMaxHP(float hp)
{
	SetHealth(hp * GetHealth() / GetHealthMax(), hp);
}

void GC_VehicleBase::Serialize(SaveFile &f)
{
	GC_RigidBodyDynamic::Serialize(f);

	f.Serialize(_enginePower);
	f.Serialize(_rotatePower);
	f.Serialize(_maxRotSpeed);
	f.Serialize(_maxLinSpeed);
}

void GC_VehicleBase::ApplyState(const VehicleState &vs, float dt)
{
	const bool responsiveTurn = bal::tank_wall_assist >= 0.5f;
	const float turnPower = (responsiveTurn ? 1.25f : 1.0f) * _rotatePower / _inv_i;
	//
	// adjust speed
	//

	if( vs._bState_MoveForward )
	{
		ApplyForce(GetDirection() * _enginePower);
	}
	else
	if( vs._bState_MoveBack )
	{
		ApplyForce(-GetDirection() * _enginePower);
	}


	if( vs._bExplicitBody )
	{
		if( Vec2dCross(GetDirection(), vec2d(vs._fBodyAngle - GetSpinup())) < 0 && -_av < _maxRotSpeed )
			ApplyMomentum(-turnPower);
		else if( _av < _maxRotSpeed )
			ApplyMomentum(turnPower);
	}
	else
	{
		if( vs._bState_RotateLeft && -_av < _maxRotSpeed )
			ApplyMomentum(-turnPower);
		else if( vs._bState_RotateRight && _av < _maxRotSpeed )
			ApplyMomentum(turnPower);
		else if( responsiveTurn && !vs._bState_RotateLeft && !vs._bState_RotateRight )
			_av *= expf(-12.0f * dt);
	}
}

///////////////////////////////////////////////////////////////////////////////

GC_Vehicle::GC_Vehicle(float x, float y)
  : GC_VehicleBase()
  , _memberOf(this)
{
	ZeroMemory(&_stateReal, sizeof(VehicleState));
	ZeroMemory(&_statePredicted, sizeof(VehicleState)); // used to switch the lights before the first prediction

	MoveTo(vec2d(x, y));

	_visual = WrapRawPtr(new GC_VehicleVisualDummy(this));

	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FIXED);
#ifdef _DEBUG
	SetZ(Z_VEHICLES);
#endif
}

GC_Vehicle::GC_Vehicle(FromFile)
  : GC_VehicleBase(FromFile())
  , _memberOf(this)
{
}

GC_Vehicle::~GC_Vehicle()
{
}

static bool UsesRoyaleSpeeds(const GC_Vehicle &tank)
{
	return g_level->IsBattleRoyale() && (!tank.GetOwner() || tank.GetOwner()->GetClass() == "default");
}

// Invert the longitudinal friction step: v' = (v + (force/mass - Nx)*dt)*exp(-Mx*dt).
static float RoyaleDrag(float mx)
{
	const float fps = std::max(1.0f, g_conf.sv_fps.GetFloat());
	return fps * expm1f(mx / fps);
}

static constexpr float ramCruise = 9.5f;
static constexpr float ramBoost = 18.78f;

float GC_Vehicle::GetRamThrust() const
{
	if (!UsesRoyaleSpeeds(*this)) return 2000.0f;
	return (ramBoost - ramCruise) * CELL_SIZE * RoyaleDrag(_Mx) / _inv_m;
}

static void ApplyRoyaleClass(const GC_Vehicle &tank, VehicleClass &vc)
{
	if (!g_level->IsBattleRoyale()) return;
	// Scale the complete angular response: a higher cap alone has no effect
	// when drag limits rotation (especially on the heavy chassis).
	constexpr float turn = 1.15f;
	vc.maxRotSpeed *= turn;
	vc.rotatePower *= turn;
	vc._Nw *= turn;
	if (UsesRoyaleSpeeds(tank))
	{
		// Cells per second, in AmmoIndex order. Preserve weapon mass and collision response.
		static constexpr float speeds[] = {
			6.2f, 9.0f, 6.1f, 8.0f, 7.0f, ramCruise, 5.5f, 8.5f, 12.88f, 10.2f
		};
		static_assert(sizeof(speeds)/sizeof(speeds[0]) == GC_Vehicle::AmmoTypes);
		const int index = GC_Vehicle::AmmoIndex(tank.GetWeapon());
		vc.maxLinSpeed = (index < 0 ? 9.0f : speeds[index]) * CELL_SIZE;
		vc.enginePower = vc.m * (vc._Nx + vc.maxLinSpeed * RoyaleDrag(vc._Mx));
	}
	const float bonus = 1.0f + 0.1f * tank.battleSpeed;
	vc.enginePower *= bonus;
	vc.maxLinSpeed *= bonus;
	vc.health = tank.GetHealthMax();
}

float GC_Vehicle::GetMaxSpeed() const
{
	if (UsesRoyaleSpeeds(*this)) return _maxLinSpeed;
	return __min((_enginePower - _Nx) / _Mx, _maxLinSpeed);
}

float GC_Vehicle::GetMaxBrakingLength() const
{
	float result;
	
	float vx = GetMaxSpeed();
	assert(vx > 0);

	if( _Mx > 0 )
	{
		if( _Nx > 0 )
		{
			result = vx/_Mx - _Nx/(_Mx*_Mx)*(log(_Nx + _Mx*vx)-log(_Nx));
		}
		else
		{
			result = vx/_Mx;
		}
	}
	else
	{
		result = vx*vx/_Nx*0.5f;
	}

	return result;
}

void GC_Vehicle::RestoreEffects()
{
	if( _player )
		new GC_IndicatorBar("indicator_health", this, &_health, &_health_max, LOCATION_TOP);
}

void GC_Vehicle::SetPlayer(const SafePtr<GC_Player> &player)
{
	new GC_IndicatorBar("indicator_health", this, &_health, &_health_max, LOCATION_TOP);
	_player = player;

	// time step fixed will be called by player
	SetEvents(0);
}

static constexpr DWORD GC_FLAG_VEHICLE_SELF_DESTRUCT = GC_FLAG_VEHICLEBASE_;

void GC_Vehicle::Serialize(SaveFile &f)
{
	GC_VehicleBase::Serialize(f);
	f.Serialize(_stateReal);
	f.Serialize(_statePredicted);
	f.Serialize(_player);
	f.Serialize(_weapon);
	f.Serialize(_visual);
	if( CheckFlags(GC_FLAG_VEHICLE_SELF_DESTRUCT) )
		f.Serialize(_selfDestructTime);
}

void GC_Vehicle::Kill()
{
	SAFE_KILL(_visual);
	if (g_level->IsBattleRoyale())
	{
		for(int i=0;i<battleDamage;++i) { auto item=new GC_pu_Booster(GetPos().x+12,GetPos().y); item->DisableRespawn(); }
		for(int i=0;i<battleArmor;++i) { auto item=new GC_pu_Shield(GetPos().x-12,GetPos().y); item->DisableRespawn(); }
		for(int i=0;i<battleSpeed;++i) { auto item=new GC_pu_Shock(GetPos().x,GetPos().y+12); item->DisableRespawn(); }
		bool any=false;
		for(int n:battleAmmo) if(n) any=true;
		if(any) {
			auto crate=new GC_pu_Ammo(GetPos().x,GetPos().y);
			crate->DisableRespawn();
			// The wreck also returns any stock beyond a standard refill.
			for (int i=0; i<AmmoTypes; ++i) crate->contents[i] = std::max(crate->contents[i], battleAmmo[i]);
		}
	}

	if( _weapon )
	{
		if( g_level->IsBattleRoyale() )
		{
			_weapon->SetRespawn(false);
			_weapon->Detach();
		}
		else if( _weapon->HasRespawnPoint() )
		{
			_weapon->SetRespawn(true);
			_weapon->Detach();
		}
		else
			_weapon->Disappear();
	}

	_player = NULL;

	GC_VehicleBase::Kill();
}

const vec2d& GC_Vehicle::GetPosPredicted() const
{
	return _visual->GetPos();
}

int GC_Vehicle::AmmoIndex(GC_Weapon *weapon)
{
	if (!weapon) return -1;
	const char *names[] = {"weap_rockets","weap_autocannon","weap_cannon","weap_plazma","weap_gauss","weap_ram","weap_bfg","weap_ripper","weap_minigun","weap_zippo"};
	for (int i=0;i<AmmoTypes;++i) if (!strcmp(ObjectTypes::GetTypeName(weapon->GetType()),names[i])) return i;
	return -1;
}
const char *GC_Vehicle::AmmoName(int index)
{
	static constexpr const char *names[AmmoTypes] = {"Ракеты","Автопушка","Пушка","Плазма","Гаусс","Таран","BFG","Риппер","Пулемёт","Огнемёт"};
	return names[index];
}
int GC_Vehicle::AmmoPack(int index)
{
	// Rockets, autocannon, cannon, plasma, Gauss, ram, BFG, discs, minigun, flamer.
	static constexpr int packs[AmmoTypes] = {32,54,14,42,12,900,14,40,210,400};
	return packs[index];
}
GC_Weapon *GC_Vehicle::BattleWeaponInReach() const
{
	GC_Weapon *nearest = nullptr;
	float best = FLT_MAX;
	FOREACH(g_level->GetList(LIST_pickups), GC_Pickup, pickup)
	{
		if (pickup->IsKilled() || pickup->GetCarrier() || !pickup->GetVisible()) continue;
		const float distance = (pickup->GetPos() - GetPos()).sqr();
		if (distance >= best || distance >= pickup->GetRadius() * pickup->GetRadius()) continue;
		if (auto *gun = dynamic_cast<GC_Weapon*>(pickup))
		{
			nearest = gun;
			best = distance;
		}
	}
	return nearest;
}

bool GC_Vehicle::HasBattleAmmo() const
{
	const int index = AmmoIndex(GetWeapon());
	return index >= 0 && battleAmmo[index] > 0;
}

bool GC_Vehicle::SpendAmmo(GC_Weapon *weapon, int amount)
{
	if (!g_level->IsBattleRoyale()) return true;
	int index = AmmoIndex(weapon);
	if (index < 0 || battleAmmo[index] < amount) return false;
	battleAmmo[index] -= amount;
	return true;
}
void GC_Vehicle::OnPickup(GC_Pickup *pickup, bool attached)
{
	GC_VehicleBase::OnPickup(pickup, attached);
	if( GC_Weapon *w = dynamic_cast<GC_Weapon *>(pickup) )
	{
		if( attached )
		{
			if (g_level->IsBattleRoyale())
			{
				_stateReal._bState_AllowDrop = false; // one weapon per press, even in a pile
				const int index = AmmoIndex(w);
				if (index >= 0 && w->battlePack)
				{
					battleAmmo[index] += AmmoPack(index);
					w->battlePack = false;
				}
			}
			if( _weapon )
			{
				_weapon->Disappear(); // this will detach weapon and call OnPickup(attached=false)
			}

			assert(!_weapon);
			_weapon = WrapRawPtr(w);

			//
			// update class
			//

			VehicleClass vc;

			lua_State *L = g_env.L;
			lua_pushcfunction(L, luaT_ConvertVehicleClass); // function to call
			lua_getglobal(L, "getvclass");
			lua_pushstring(L, GetOwner() ? GetOwner()->GetClass().c_str() : "default");  // cls arg
			lua_pushstring(L, ObjectTypes::GetTypeName(_weapon->GetType()));  // weap arg
			if( lua_pcall(L, 2, 1, 0) )
			{
				// print error message
				GetConsole().WriteLine(1, lua_tostring(L, -1));
				lua_pop(L, 2); // the message and luaT_ConvertVehicleClass
				return;
			}

			lua_pushlightuserdata(L, &vc);
			if( lua_pcall(L, 2, 0, 0) )
			{
				// print error message
				GetConsole().WriteLine(1, lua_tostring(L, -1));
				lua_pop(L, 1);
				return;
			}

			ApplyRoyaleClass(*this, vc);
			SetClass(vc);
			_visual->SetClass(vc);
		}
		else
		{
			assert(_weapon);
//			Unsubscribe( GetRawPtr(_weapon) );
			_weapon = NULL;
			ResetClass();
		}
	}
}

void GC_Vehicle::SetState(const VehicleState &vs)
{
	_stateReal = vs;
}

void GC_Vehicle::SetPredictedState(const VehicleState &vs)
{
	_statePredicted = vs;
}

void GC_Vehicle::SetSkin(const string_t &skin)
{
	string_t tmp = "skin/";
	tmp += skin;
	_visual->SetTexture(tmp.c_str());
}

void GC_Vehicle::ResetClass()
{
	lua_State *L = g_env.L;
	lua_pushcfunction(L, luaT_ConvertVehicleClass); // function to call

	lua_getglobal(L, "getvclass");
	lua_pushstring(L, GetOwner() ? GetOwner()->GetClass().c_str() : "default"); // cls arg
	if( lua_pcall(L, 1, 1, 0) )  // call getvclass(clsname)
	{
		// print error message
		GetConsole().WriteLine(1, lua_tostring(L, -1));
		lua_pop(L, 2); // the message and luaT_ConvertVehicleClass
		return;
	}

	VehicleClass vc;
	lua_pushlightuserdata(L, &vc);
	if( lua_pcall(L, 2, 0, 0) )
	{
		// print error message
		GetConsole().WriteLine(1, lua_tostring(L, -1));
		lua_pop(L, 1);
		return;
	}

	ApplyRoyaleClass(*this, vc);
	SetClass(vc);
	if( _visual )
		_visual->SetClass(vc);
}

bool GC_Vehicle::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	return TakeDamage(damage, hit, from, nullptr);
}

bool GC_Vehicle::TakeDamage(float damage, const vec2d &hit, GC_Player *from, GC_Vehicle *ramAttacker)
{
	assert(!IsKilled());

	const auto *owner = GetOwner();
	if( damage > 0 && owner && from && from != owner &&
		owner->GetTeam() != 0 && from->GetTeam() == owner->GetTeam() )
		return false;

	DamageDesc dd;
	dd.damage = damage;
	if (damage > 0 && g_level->IsBattleRoyale())
	{
		if (ramAttacker) dd.damage *= RoyaleRamMultiplier;
		if (from && from->GetVehicle()) dd.damage *= from->GetVehicle()->RoyaleDamageMultiplier();
		dd.damage /= 1 + 0.1f * battleArmor;
	}
	dd.hit    = hit;
	dd.from   = from;

	PulseNotify(NOTIFY_DAMAGE_FILTER, &dd);
	if( 0 == dd.damage )
	{
		return false;
	}

	return ApplyDamage(dd.damage, from, ramAttacker);
}

bool GC_Vehicle::ApplyDamage(float damage, GC_Player *from, GC_Vehicle *ramAttacker)
{
	if (damage > 0 && from && from != GetOwner() && GetOwner() && g_level->IsBattleRoyale())
	{
		// Record health actually taken after armour, excluding overkill.
		from->battleResult.damage += std::min(damage, std::max(0.0f, GetHealth()));
		if (GetHealth() > 0 && damage >= GetHealth()) ++from->battleResult.kills;
	}
	SetHealthCur(GetHealth() - damage);

	fx::DamageShake(this, GetHealth() <= 0 ? 2.0f : damage / GetHealthMax());

	if( GetHealth() <= 0 )
	{
		char msg[256] = {0};
		char score[8];
		char *font = NULL;

		if( from )
		{
			if( from == GetOwner() )
			{
				// убил себя апстену =)
				GetOwner()->SetScore(GetOwner()->GetScore() - 1);
				font = "font_digits_red";
				_snprintf_s(msg, _TRUNCATE, g_lang.msg_player_x_killed_him_self.Get().c_str(), GetOwner()->GetNick().c_str());
			}
			else if( GetOwner() )
			{
				if( 0 != GetOwner()->GetTeam() &&
					from->GetTeam() == GetOwner()->GetTeam() )
				{
					// from убил товарища
					from->SetScore(from->GetScore() - 1);
					font = "font_digits_red";
					_snprintf_s(msg, _TRUNCATE, g_lang.msg_player_x_killed_his_friend_x.Get().c_str(),
						from->GetNick().c_str(),
						GetOwner()->GetNick().c_str());
				}
				else
				{
					// from убил врага - молодец!
					from->SetScore(from->GetScore() + 1);
					font = "font_digits_green";
					_snprintf_s(msg, _TRUNCATE, g_lang.msg_player_x_killed_his_enemy_x.Get().c_str(),
						from->GetNick().c_str(), GetOwner()->GetNick().c_str());
				}
			}
			else
			{
				// this tank does not have player service. score up the killer
				from->SetScore(from->GetScore() + 1);
				font = "font_digits_green";
			}

			if( from->GetVehicle() )
			{
				_snprintf_s(score, _TRUNCATE, "%d", from->GetScore());
				fx::FloatingText(from->GetVehicle()->GetPos(), score, font);
			}
		}
		else if( GetOwner() )
		{
			_snprintf_s(msg, _TRUNCATE, g_lang.msg_player_x_died.Get().c_str(), GetOwner()->GetNick().c_str());
			GetOwner()->SetScore(GetOwner()->GetScore() - 1);
			_snprintf_s(score, _TRUNCATE, "%d", GetOwner()->GetScore());
			fx::FloatingText(GetPos(), score, "font_digits_red");
		}

		{
			SafePtr<GC_Object> refHolder(this);
			OnKilledByDamage(ramAttacker);
			Kill();
		}

		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(msg);
		return true;
	}
	return false;
}

#ifndef NDEBUG
void GC_Vehicle::Draw() const
{
//	GC_VehicleBase::Draw();
	for( int i = 0; i < 4; ++i )
	{
		g_level->DbgLine(GetVertex(i), GetVertex((i+1)&3));
	}
}
#endif // NDEBUG

void GC_Vehicle::TimeStepFixed(float dt)
{
	// move...
	GC_VehicleBase::TimeStepFixed( dt );
	if( IsKilled() ) return;

	if( _selfDestructTime > 0 )
	{
		_selfDestructTime -= dt;
		if( _selfDestructTime <= 0.00001f )
		{
			// Self-destruction bypasses the shield but uses normal death and scoring.
			ApplyDamage(GetHealth(), GetOwner(), nullptr);
			return;
		}
	}
	else if( _stateReal._bState_SelfDestruct )
	{
		_selfDestructTime = 5.0f;
		SetFlags(GC_FLAG_VEHICLE_SELF_DESTRUCT, true);
	}

	// fire...
	if( _weapon && _stateReal._bState_Fire )
	{
		_weapon->Fire();
		if( IsKilled() ) return;
	}


	ApplyState(_stateReal, dt);


	// Battle Royale handles elimination against the current safe area in Level.
	if( (GetPos().x < 0 || GetPos().x > g_level->_sx ||
		GetPos().y < 0 || GetPos().y > g_level->_sy) && !g_level->IsBattleRoyale() )
	{
		if( !TakeDamage(GetHealth(), GetPos(), GetOwner()) ) Kill();
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Tank_Light)
{
	ED_ACTOR("tank", "obj_tank", 1, CELL_SIZE, CELL_SIZE, CELL_SIZE/2, 0);
	return true;
}

GC_Tank_Light::GC_Tank_Light(float x, float y)
  : GC_Vehicle(x, y)
{
//	_MaxBackSpeed = 150;
//	_MaxForvSpeed = 200;

	_visual->SetMoveSound(SND_TankMove);
	SetSkin("red");
	SetSize(37, 37.5f);

	_inv_m  = 1 /   1.0f;
	_inv_i  = 1 / 700.0f;

	_Nx = 450;
	_Ny = 5000;
	_Nw = 28;

	_Mx = 2.0f;
	_My = 2.5f;
	_Mw = 0;

	SetMaxHP(400);

}

GC_Tank_Light::GC_Tank_Light(FromFile)
  : GC_Vehicle(FromFile())
{
}

/*
void GC_Tank_Light::SetDefaults()
{
	SetClass(_player->_class);

	_MaxBackSpeed = 150;
	_MaxForvSpeed = 200;


	return;

	_hsize.Set(25, 25);

	_vertices[0].Set( 18.5f,  18.5f);
	_vertices[1].Set(-18.5f,  18.5f);
	_vertices[2].Set(-18.5f, -18.5f);
	_vertices[3].Set( 18.5f, -18.5f);

	_inv_m  = 1;

	_Nx     = 100;
	_Ny     = 1000;
	_Nw     = 50;

	_Mx     = 0.5f;
	_My     = 2.5f;
	_Mw     = 1;

	_percussion = 1;

	_enginePower = 100000;
	_rotatePower = 50000;

	_ForvAccel = 500;
	_BackAccel = 200;
	_StopAccel = 500;

//	_rotator.reset(_angle0, _rotator.getv(), 3.5f, 10.0f, 30.0f);

	SetMaxHP(GetDefaultHealth());
}
*/

void GC_Tank_Light::OnKilledByDamage(GC_Vehicle *ramAttacker)
{
	new GC_Boom_Big(GetPos(), nullptr, ramAttacker);
	if (g_level->IsBattleRoyale())
	{
		// Leave space for the ammo at the centre and the other three bonuses.
		auto *health = new GC_pu_Health(GetPos().x, GetPos().y - 12);
		health->DisableRespawn();
	}
	GC_Vehicle::OnKilledByDamage(ramAttacker);
}

// end of file
