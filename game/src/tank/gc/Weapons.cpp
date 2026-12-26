// Weapons.cpp

#include "stdafx.h"

#include "Weapons.h"

#include "Vehicle.h"
#include "RigidBodyDinamic.h"
#include "Sound.h"
#include "Light.h"
#include "Player.h"
#include "Indicators.h"
#include "Projectiles.h"
#include "Particles.h"
#include "Effects.h"

#include "Macros.h"
#include "Level.h"
#include "functions.h"
#include "config/Config.h"

#include "fs/SaveFile.h"

///////////////////////////////////////////////////////////////////////////////


// The requested gap runs from the last projectile to the next one. Charge
// and first-shot timers run separately, each consuming whole simulation ticks.
static float RoyaleReload(float interval, float windup = 0)
{
	const float fps = std::max(1.f, g_conf.sv_fps.GetFloat());
	const float ticks = roundf(interval * fps) - ceilf(windup * fps);
	// Avoid an extra tick when accumulating dt falls just short of the boundary.
	return std::max(0.f, ticks / fps - 0.00001f);
}

static constexpr float BfgChargeTime = 0.7f;

PropertySet* GC_Weapon::NewPropertySet()
{
	return new MyPropertySet(this);
}

GC_Weapon::MyPropertySet::MyPropertySet(GC_Object *object)
  : BASE(object)
  , _propTimeStay(ObjectProperty::TYPE_INTEGER, "stay_time")
{
	_propTimeStay.SetIntRange(0, 1000000);
}

int GC_Weapon::MyPropertySet::GetCount() const
{
	return BASE::GetCount() + 1;
}

ObjectProperty* GC_Weapon::MyPropertySet::GetProperty(int index)
{
	if( index < BASE::GetCount() )
		return BASE::GetProperty(index);

	switch( index - BASE::GetCount() )
	{
	case 0: return &_propTimeStay; break;
	}

	assert(false);
	return NULL;
}

void GC_Weapon::MyPropertySet::MyExchange(bool applyToObject)
{
	BASE::MyExchange(applyToObject);

	GC_Weapon *obj = static_cast<GC_Weapon*>(GetObject());
	if( applyToObject )
	{
		int ms = _propTimeStay.GetIntValue();
		obj->_timeStay = (ms == int(bal::weapon_stay * 1000.0f + 0.5f)) ? -1 : (float) ms / 1000.0f;
	}
	else
	{
		_propTimeStay.SetIntValue(int(obj->GetStayTime() * 1000.0f + 0.5f));
	}
}


GC_Weapon::GC_Weapon(float x, float y)
  : GC_Pickup(x, y)
  , _rotatorWeap(_angleReal)
  , _advanced(false)
  , _feTime(1.0f)
  , _feOrient(1,0)
  , _fePos(0,0)
  , _time(0)
  , _timeStay(-1)
  , _timeReload(0)
  , _fixmeChAnimate(true)
{
	SetAutoSwitch(false);
}

AIPRIORITY GC_Weapon::GetPriority(GC_Vehicle *veh)
{
	if (g_level->IsBattleRoyale())
	{
		int current=GC_Vehicle::AmmoIndex(veh->GetWeapon());
		if(current<0 || veh->battleAmmo[current]==0) return AIP_WEAPON_NORMAL;
	}
	if( veh->GetWeapon() )
	{
		if( veh->GetWeapon()->_advanced )
			return AIP_NOTREQUIRED;

		if( _advanced )
			return AIP_WEAPON_ADVANCED;
		else
			return AIP_NOTREQUIRED;
	}

	return AIP_WEAPON_NORMAL + (_advanced ? AIP_WEAPON_ADVANCED : AIP_NOTREQUIRED);
}

// the crosshair on the map is shown to the local player who aims with the keyboard; with the
// mouse the crosshair is drawn at the mouse pointer instead (Main.cpp, DrawAimCursor)
static bool ShowsMapCrosshair(GC_Vehicle *veh)
{
	GC_PlayerLocal *local = dynamic_cast<GC_PlayerLocal*>(veh->GetOwner());
	return local && !local->IsAimToMouse();
}

void GC_Weapon::Attach(GC_Actor *actor)
{
	assert(dynamic_cast<GC_Vehicle*>(actor));
	GC_Vehicle *veh = static_cast<GC_Vehicle*>(actor);

	GC_Pickup::Attach(actor);


	SetZ(Z_ATTACHED_ITEM);

	_rotatorWeap.reset(0, 0, TOWER_ROT_SPEED, TOWER_ROT_ACCEL, TOWER_ROT_SLOWDOWN);

	SetVisible(true);
	SetBlinking(false);

	fx::Sound(SND_w_Pickup, GetPos());

	MakeWeaponEffects();
}

bool GC_Weapon::ShowsCrosshair() const
{
	GC_Vehicle *veh = dynamic_cast<GC_Vehicle*>(GetCarrier());
	return veh && ShowsMapCrosshair(veh);
}

// everything a carried weapon shows: the crosshair, the muzzle flash and its light, the turn sound
void GC_Weapon::MakeWeaponEffects()
{
	_rotateSound = WrapRawPtr(new GC_Sound(SND_TowerRotate, SMODE_STOP, GetPos()));

	SetCrosshair();
	if( _crosshair )
		_crosshair->SetVisible(ShowsCrosshair());

	_fireEffect = WrapRawPtr(new GC_EffectSprite());
	_fireEffect->SetZ(Z_EXPLODE);
	_fireEffect->SetVisible(false);
	SetupFireEffect();

	_fireLight = WrapRawPtr(new GC_Light(GC_Light::LIGHT_POINT));
	_fireLight->SetActive(false);
}

void GC_Weapon::RestoreEffects()
{
	if( GetCarrier() )
		MakeWeaponEffects();
}

void GC_Weapon::Detach()
{
	SAFE_KILL(_rotateSound);
	SAFE_KILL(_crosshair);
	SAFE_KILL(_fireEffect);
	SAFE_KILL(_fireLight);

	_time = 0;

	GC_Pickup::Detach();
}

void GC_Weapon::ProcessRotate(float dt)
{
	assert(GetCarrier());
	_rotatorWeap.process_dt(dt);
	const VehicleState &vs = static_cast<GC_Vehicle*>(GetCarrier())->_stateReal;
	if( vs._bExplicitTower )
	{
		_rotatorWeap.rotate_to( vs._fTowerAngle );
	}
	else
	{
		if( vs._bState_TowerCenter )
			_rotatorWeap.rotate_to( 0.0f );
		else if( vs._bState_TowerLeft )
			_rotatorWeap.rotate_left();
		else if( vs._bState_TowerRight )
			_rotatorWeap.rotate_right();
		else if( RS_GETTING_ANGLE != _rotatorWeap.GetState() )
			_rotatorWeap.stop();
	}
	_rotatorWeap.setup_sound(GetRawPtr(_rotateSound));

	vec2d a(_angleReal);
	_directionReal = Vec2dAddDirection(static_cast<GC_Vehicle*>(GetCarrier())->GetDirection(), a);
	vec2d directionVisual = Vec2dAddDirection(static_cast<GC_Vehicle*>(GetCarrier())->GetVisual()->GetDirection(), a);
	SetDirection(directionVisual);
	if( _fireEffect->GetVisible() )
	{
		int frame = int( _time / _feTime * (float) _fireEffect->GetFrameCount() );
		if( frame < _fireEffect->GetFrameCount() )
		{
			float op = 1.0f - pow(_time / _feTime, 2);

			_fireEffect->SetFrame(frame);
			_fireEffect->SetDirection(Vec2dAddDirection(directionVisual, _feOrient));
			_fireEffect->SetOpacity(op);

			_fireEffect->MoveTo(GetPosPredicted() + vec2d(_fePos * directionVisual, _fePos.x*directionVisual.y - _fePos.y*directionVisual.x));
			_fireLight->MoveTo(_fireEffect->GetPos());
			_fireLight->SetIntensity(op);
			_fireLight->SetActive(true);
		}
		else
		{
			_fireEffect->SetFrame(0);
			_fireEffect->SetVisible(false);
			_fireLight->SetActive(false);
		}
	}

	OnUpdateView();
}

class AimMarkerSprite final : public GC_EffectSprite
{
public:
	void Draw() const override
	{
		static const TextureCache thin("indicator_crosshair2");
		g_render->SetMode(RM_MEMORY);
		fx::AimMarker(GetPosPredicted(), GetDirection(), GetTexture()==thin.GetTexture());
		g_render->SetMode(RM_WORLD);
	}
};

void GC_Weapon::SetCrosshair()
{
	_crosshair = WrapRawPtr(new AimMarkerSprite());
	_crosshair->SetTexture("indicator_crosshair1");
	_crosshair->SetZ(Z_VEHICLE_LABEL);
}

GC_Weapon::GC_Weapon(FromFile)
  : GC_Pickup(FromFile())
  , _rotatorWeap(_angleReal)
{
}

GC_Weapon::~GC_Weapon()
{
}

void GC_Weapon::Serialize(SaveFile &f)
{
	GC_Pickup::Serialize(f);

	_rotatorWeap.Serialize(f);

	f.Serialize(_directionReal);
	f.Serialize(_angleReal);
	f.Serialize(_advanced);
	f.Serialize(_feOrient);
	f.Serialize(_fePos);
	f.Serialize(_feTime);
	f.Serialize(_time);
	f.Serialize(_timeStay);
	f.Serialize(_timeReload);
	f.Serialize(_fixmeChAnimate);
}

void GC_Weapon::Kill()
{
	if( GetCarrier() )
	{
		Detach();
	}
	assert(!_crosshair);
	assert(!_rotateSound);
	assert(!_fireEffect);

	GC_Pickup::Kill();
}

bool GC_Weapon::SpendBattleAmmo(int amount)
{
	return !g_level->IsBattleRoyale() || (GetCarrier() && static_cast<GC_Vehicle*>(GetCarrier())->SpendAmmo(this,amount));
}
void GC_Weapon::TimeStepFixed(float dt)
{
	GC_Pickup::TimeStepFixed(dt);

	_time += dt;

	if( GetCarrier() )
	{
		ProcessRotate(dt);
		if( _crosshair && _fixmeChAnimate )
		{
			_crosshair->MoveTo(GetPosPredicted() + GetDirection() * CH_DISTANCE_NORMAL);
			_crosshair->SetDirection(vec2d(_time * 5));
		}
	}
	else
	{
		if( GetRespawn() && GetVisible() )
		{
			SetBlinking(_time > GetStayTime() - 3.0f);
			if( _time > GetStayTime() )
			{
				SetBlinking(false);
				Disappear();
			}
		}
	}
}

void GC_Weapon::TimeStepFloat(float dt)
{
	GC_Pickup::TimeStepFloat(dt);
	if( !GetCarrier() && !GetRespawn() )
	{
		SetDirection(vec2d(GetTimeAnimation()));
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_RocketLauncher)
{
	ED_ITEM("weap_rockets", "obj_weap_rockets", 4 );
	return true;
}

void GC_Weap_RocketLauncher::SetupFireEffect()
{
	_fireEffect->SetTexture("particle_fire3");
}

void GC_Weap_RocketLauncher::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_time_shot  = 0.13f;
	_timeReload = g_level->IsBattleRoyale() ? RoyaleReload(bal::royale_rockets_interval, _time_shot) : bal::rockets_reload;
	_time       = _timeReload;

	_reloaded         = true;
	_firing           = false;
	_nshots           = 0;
	_nshots_total     = 6;

//return;
//	veh->SetMaxHP(85);

//	veh->_ForvAccel = 300;
//	veh->_BackAccel = 200;
//	veh->_StopAccel = 500;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxBackSpeed = 150;
//	veh->_MaxForvSpeed = 150;
}

void GC_Weap_RocketLauncher::Detach()
{
	_firing = false;
	GC_Weapon::Detach();
}

GC_Weap_RocketLauncher::GC_Weap_RocketLauncher(float x, float y)
  : GC_Weapon(x, y)
  , _firing(false)
{
	_feTime = 0.1f;
	SetTexture("weap_ak47");
}

GC_Weap_RocketLauncher::GC_Weap_RocketLauncher(FromFile)
  : GC_Weapon(FromFile())
{
}

void GC_Weap_RocketLauncher::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
	f.Serialize(_firing);
	f.Serialize(_reloaded);
	f.Serialize(_nshots);
	f.Serialize(_nshots_total);
	f.Serialize(_time_shot);
}

void GC_Weap_RocketLauncher::Fire()
{
	assert(GetCarrier());
	const vec2d &dir = GetDirectionReal();
	if( _advanced )
	{
		if( _time >= _time_shot )
		{
			float dy = (((float)(g_level->net_rand()%(_nshots_total+1)) - 0.5f) / (float)_nshots_total - 0.5f) * 18.0f;
			_fePos.Set(13, dy);

			float ax = dir.x * 15.0f + dy * dir.y;
			float ay = dir.y * 15.0f - dy * dir.x;

			if (!SpendBattleAmmo()) return;

			new GC_Rocket(GetCarrier()->GetPos() + vec2d(ax, ay),
			              Vec2dAddDirection(dir, vec2d(g_level->net_frand(0.1f) - 0.05f)) * SPEED_ROCKET,
			              GetCarrier(), GetCarrier()->GetOwner(), _advanced);

			_time   = 0;
			_nshots = 0;
			_firing = false;

			_fireEffect->SetVisible(true);
		}
	}
	else
	{
		if( _firing )
		{
			if( _time >= _time_shot )
			{
				_nshots++;

				float dy = (((float)_nshots - 0.5f) / (float)_nshots_total - 0.5f) * 18.0f;
				_fePos.Set(13, dy);

				if( _nshots == _nshots_total )
				{
					_firing = false;
					_nshots = 0;
				}

				float ax = dir.x * 15.0f + dy * dir.y;
				float ay = dir.y * 15.0f - dy * dir.x;

				if (!SpendBattleAmmo()) return;

				new GC_Rocket( GetCarrier()->GetPos() + vec2d(ax, ay),
				               Vec2dAddDirection(dir, vec2d(g_level->net_frand(0.1f) - 0.05f)) * SPEED_ROCKET,
				               GetCarrier(), GetCarrier()->GetOwner(), _advanced );

				_time = 0;
				_fireEffect->SetVisible(true);
			}
		}

		if( _time >= _timeReload )
		{
			_firing = true;
			_time   = 0;
		}
	}

	_reloaded = false;
}

void GC_Weap_RocketLauncher::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.2f);
	pSettings->fProjectileSpeed   = SPEED_ROCKET;
	pSettings->fAttackRadius_max  = g_level->WeaponRange(bal::rockets_range);
	pSettings->fAttackRadius_min  = 100.0f;
	pSettings->fAttackRadius_crit =  40.0f;
	pSettings->fDistanceMultipler = _advanced ? 1.2f : 3.5f;
}

void GC_Weap_RocketLauncher::TimeStepFixed(float dt)
{
	if( GetCarrier() )
	{
		if( _firing )
			Fire();
		else if( _time >= _timeReload && !_reloaded )
		{
			_reloaded = true;
			if( !_advanced) fx::Sound(SND_WeapReload, GetPos());
		}
	}

	GC_Weapon::TimeStepFixed(dt);
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_AutoCannon)
{
	ED_ITEM( "weap_autocannon", "obj_weap_autocannon", 4 );
	return true;
}

GC_Weap_AutoCannon::GC_Weap_AutoCannon(float x, float y)
  : GC_Weapon(x, y)
{
	_feTime = 0.2f;
	SetTexture("weap_ac");
}

void GC_Weap_AutoCannon::SetAdvanced(bool advanced)
{
	GC_IndicatorBar *pIndicator = GC_IndicatorBar::FindIndicator(this, LOCATION_BOTTOM);
	if( pIndicator ) pIndicator->SetVisible(!advanced);
	if( _fireEffect ) _fireEffect->SetTexture(advanced ? "particle_fire4" : "particle_fire3");
	GC_Weapon::SetAdvanced(advanced);
}

void GC_Weap_AutoCannon::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_time_shot  = 0.135f;
	_timeReload = g_level->IsBattleRoyale() ? RoyaleReload(bal::royale_autocannon_interval, _time_shot) : bal::autocannon_reload;
	_time       = _timeReload;

	_firing = false;
	_nshots = 0;
	_nshots_total = 30;

	MakeAmmoIndicator();

//return;
//	veh->SetMaxHP(80);

//	veh->_ForvAccel = 300;
//	veh->_BackAccel = 200;
//	veh->_StopAccel = 500;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxForvSpeed = 240;
//	veh->_MaxBackSpeed = 160;
}

void GC_Weap_AutoCannon::MakeAmmoIndicator()
{
	GC_IndicatorBar *pIndicator = new GC_IndicatorBar("indicator_ammo", this,
		(float *) &_nshots, (float *) &_nshots_total, LOCATION_BOTTOM);
	pIndicator->SetInverse(true);
}

void GC_Weap_AutoCannon::RestoreEffects()
{
	GC_Weapon::RestoreEffects();
	if( GetCarrier() )
		MakeAmmoIndicator();
}

void GC_Weap_AutoCannon::SetupFireEffect()
{
	_fireEffect->SetTexture(_advanced ? "particle_fire4" : "particle_fire3");
}

void GC_Weap_AutoCannon::Detach()
{
	GC_IndicatorBar *indicator = GC_IndicatorBar::FindIndicator(this, LOCATION_BOTTOM);
	if( indicator ) indicator->Kill();

	// убиваем звук перезарядки
	FOREACH( g_level->GetList(LIST_sounds), GC_Sound, object )
	{
		if( GC_Sound_link::GetTypeStatic() == object->GetType() )
		{
			if( ((GC_Sound_link *) object)->CheckObject(this) )
			{
				object->Kill();
				break;
			}
		}
	}

	GC_Weapon::Detach();
}

GC_Weap_AutoCannon::GC_Weap_AutoCannon(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_AutoCannon::~GC_Weap_AutoCannon()
{
}

void GC_Weap_AutoCannon::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
	f.Serialize(_firing);
	f.Serialize(_nshots);
	f.Serialize(_nshots_total);
	f.Serialize(_time_shot);
}

void GC_Weap_AutoCannon::Fire()
{
	if( _firing && GetCarrier() )
	{
		const vec2d &dir = GetDirectionReal();
		if( _advanced )
		{
			if( _time >= _time_shot )
			{
				for( int t = 0; t < 2; ++t )
				{
					float dy = t == 0 ? -9.0f : 9.0f;

					float ax = dir.x * 17.0f - dy * dir.y;
					float ay = dir.y * 17.0f + dy * dir.x;

					if (!SpendBattleAmmo()) return;

					new GC_ACBullet(GetCarrier()->GetPos() + vec2d(ax, ay),
									dir * SPEED_ACBULLET,
									GetCarrier(), GetCarrier()->GetOwner(), _advanced);
				}

				_time = 0;
				_fePos.Set(17.0f, 0);
				_fireEffect->SetVisible(true);

				fx::Sound(SND_ACShoot, GetPos());
			}
		}
		else
		{
			if( _time >= _time_shot )
			{
				_nshots++;

				float dy = (_nshots & 1) == 0 ? -9.0f : 9.0f;

				if( _nshots == _nshots_total )
				{
					_firing = false;
					fx::SoundAttached(SND_AC_Reload, this);
				}

				float ax = dir.x * 17.0f - dy * dir.y;
				float ay = dir.y * 17.0f + dy * dir.x;

				if (!SpendBattleAmmo()) return;

				new GC_ACBullet(GetCarrier()->GetPos() + vec2d(ax, ay),
								Vec2dAddDirection(dir, vec2d(g_level->net_frand(0.02f) - 0.01f)) * SPEED_ACBULLET,
								GetCarrier(), GetCarrier()->GetOwner(), _advanced );

				_time = 0;
				_fePos.Set(17.0f, -dy);
				_fireEffect->SetVisible(true);

				fx::Sound(SND_ACShoot, GetPos());
			}
		}
	}
}

void GC_Weap_AutoCannon::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.1f);
	pSettings->fProjectileSpeed   = SPEED_ACBULLET;
	pSettings->fAttackRadius_max  = weapon_range::Autocannon();
	pSettings->fAttackRadius_min  = 100;
	pSettings->fAttackRadius_crit =   0;
	pSettings->fDistanceMultipler = _advanced ? 3.3f : 13.0f;
}

void GC_Weap_AutoCannon::TimeStepFixed(float dt)
{
	if( GetCarrier() )
	{
		if( _advanced )
			_nshots  = 0;

		// Read the switch during reload so F9 also works with a carried weapon.
		if( !_firing && _time >= (g_level->DiggingBoostEnabled() ? std::min(2.0f, _timeReload) : _timeReload) )
		{
			_firing = true;
			_nshots  = 0;
			_time    = 0;
		}

		_firing |= _advanced;
	}

	GC_Weapon::TimeStepFixed(dt);
}

void GC_Weap_AutoCannon::Kill()
{
	GC_Weapon::Kill();
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Cannon)
{
	ED_ITEM( "weap_cannon", "obj_weap_cannon", 4 );
	return true;
}

GC_Weap_Cannon::GC_Weap_Cannon(float x, float y)
  : GC_Weapon(x, y)
{
	_fePos.Set(21, 0);
	_feTime = 0.2f;
	SetTexture("weap_cannon");
}

void GC_Weap_Cannon::SetupFireEffect()
{
	_fireEffect->SetTexture("particle_fire3");
}

void GC_Weap_Cannon::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload    = bal::cannon_reload * (g_level->IsBattleRoyale() ? 1.05f : 1.0f);
	_time_smoke_dt = 0;
	_time_smoke    = 0;

//return;
//	veh->SetMaxHP(125);

//	veh->_ForvAccel = 250;
//	veh->_BackAccel = 150;
//	veh->_StopAccel = 500;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxForvSpeed = 160;
//	veh->_MaxBackSpeed = 120;
}

GC_Weap_Cannon::GC_Weap_Cannon(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Cannon::~GC_Weap_Cannon()
{
}

void GC_Weap_Cannon::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
	f.Serialize(_time_smoke);
	f.Serialize(_time_smoke_dt);
}

void GC_Weap_Cannon::Fire()
{
	if( GetCarrier() && _time >= _timeReload )
	{
		GC_Vehicle * const veh = static_cast<GC_Vehicle*>(GetCarrier());
		const vec2d &dir = GetDirectionReal();

		if (!SpendBattleAmmo()) return;

		new GC_TankBullet(GetPos() + dir * 17.0f, 
			dir * SPEED_TANKBULLET + g_level->net_vrand(50), veh, veh->GetOwner(), _advanced);

		if( !_advanced )
		{
			veh->ApplyImpulse( dir * (-bal::cannon_recoil) );
		}

		_time       = 0;
		_time_smoke = 0.3f;

		_fireEffect->SetVisible(true);
	}
}

void GC_Weap_Cannon::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.1f);
	pSettings->fProjectileSpeed   = SPEED_TANKBULLET;
	pSettings->fAttackRadius_max  = g_level->WeaponRange(bal::cannon_range);
	pSettings->fAttackRadius_min  = 100;
	pSettings->fAttackRadius_crit = _advanced ? 64.0f : 0;
	pSettings->fDistanceMultipler = _advanced ? 2.0f : 8.0f;
}

void GC_Weap_Cannon::TimeStepFixed(float dt)
{
	GC_Weapon::TimeStepFixed( dt );

	if( GetCarrier() && _time_smoke > 0 )
	{
		_time_smoke -= dt;
		_time_smoke_dt += dt;

		for( ;_time_smoke_dt > 0; _time_smoke_dt -= 0.025f )
		{
			vec2d a = Vec2dAddDirection(static_cast<GC_Vehicle*>(GetCarrier())->GetVisual()->GetDirection(), vec2d(_angleReal));
			fx::CannonSmoke(GetPosPredicted(), a);
		}
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Plazma)
{
	ED_ITEM( "weap_plazma", "obj_weap_plazma", 4 );
	return true;
}

GC_Weap_Plazma::GC_Weap_Plazma(float x, float y)
  : GC_Weapon(x, y)
{
	SetTexture("weap_plazma");
	_fePos.Set(0, 0);
	_feTime = 0.2f;
}

GC_Weap_Plazma::GC_Weap_Plazma(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Plazma::~GC_Weap_Plazma()
{
}

void GC_Weap_Plazma::SetupFireEffect()
{
	_fireEffect->SetTexture("particle_plazma_fire");
}

void GC_Weap_Plazma::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload = bal::plazma_reload;

//return;
//	veh->SetMaxHP(100);

//	veh->_ForvAccel = 300;
//	veh->_BackAccel = 200;
//	veh->_StopAccel = 500;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxForvSpeed = 200;
//	veh->_MaxBackSpeed = 160;
}

void GC_Weap_Plazma::Fire()
{
	if( GetCarrier() && _time >= _timeReload )
	{
		const vec2d &a = GetDirectionReal();
		if (!SpendBattleAmmo()) return;
		new GC_PlazmaClod(GetPos() + a * 15.0f,
			a * SPEED_PLAZMA + g_level->net_vrand(20),
			GetCarrier(), GetCarrier()->GetOwner(), _advanced);
		_time = 0;
		_fireEffect->SetVisible(true);
	}
}

void GC_Weap_Plazma::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.2f);
	pSettings->fProjectileSpeed   = SPEED_PLAZMA;
	pSettings->fAttackRadius_max  = weapon_range::Plasma();
	pSettings->fAttackRadius_min  = 100;
	pSettings->fAttackRadius_crit = 0;
	pSettings->fDistanceMultipler = _advanced ? 2.0f : 8.0f;  // fixme
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Gauss)
{
	ED_ITEM( "weap_gauss", "obj_weap_gauss", 4 );
	return true;
}

GC_Weap_Gauss::GC_Weap_Gauss(float x, float y)
  : GC_Weapon(x, y)
{
	SetTexture("weap_gauss");
	_feTime = 0.15f;
}

void GC_Weap_Gauss::SetupFireEffect()
{
	_fireEffect->SetTexture("particle_gaussfire");
}

void GC_Weap_Gauss::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload = g_level->IsBattleRoyale() ? RoyaleReload(bal::royale_gauss_interval) : bal::gauss_reload;

//return;
//	veh->SetMaxHP(70);

//	veh->_ForvAccel = 350;
//	veh->_BackAccel = 250;
//	veh->_StopAccel = 700;

//	veh->_rotator.setl(3.5f, 15.0f, 30.0f);

//	veh->_MaxBackSpeed = 220;
//	veh->_MaxForvSpeed = 260;
}

GC_Weap_Gauss::GC_Weap_Gauss(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Gauss::~GC_Weap_Gauss()
{
}

void GC_Weap_Gauss::Fire()
{
	if( GetCarrier() && _time >= _timeReload )
	{
		const vec2d &dir = GetDirectionReal();
		if (!SpendBattleAmmo()) return;
		new GC_GaussRay(vec2d(GetPos().x + dir.x + 5 * dir.y, GetPos().y + dir.y - 5 * dir.x),
			dir * SPEED_GAUSS, GetCarrier(), GetCarrier()->GetOwner(), _advanced );

		_time = 0;
		_fireEffect->SetVisible(true);
	}
}

void GC_Weap_Gauss::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = FALSE;
	pSettings->fMaxAttackAngleCos = cos(0.01f);
	pSettings->fProjectileSpeed   = 0;
	pSettings->fAttackRadius_max  = FLT_MAX;
	pSettings->fAttackRadius_min  = 400;
	pSettings->fAttackRadius_crit = 0;
	pSettings->fDistanceMultipler = _advanced ? 4.5f : 9.0f;
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Ram)
{
	ED_ITEM( "weap_ram", "obj_weap_ram", 4 );
	return true;
}

GC_Weap_Ram::GC_Weap_Ram(float x, float y)
  : GC_Weapon(x, y)
  , _firingCounter(0)
{
	SetTexture("weap_ram");
}

void GC_Weap_Ram::SetAdvanced(bool advanced)
{
	GC_IndicatorBar *pIndicator = GC_IndicatorBar::FindIndicator(this, LOCATION_BOTTOM);
	if( pIndicator ) pIndicator->SetVisible(!advanced);

	if( GetCarrier() )
	{
		static_cast<GC_Vehicle*>(GetCarrier())->_percussion =
			advanced ? WEAP_RAM_PERCUSSION * 2 : WEAP_RAM_PERCUSSION;
	}

	GC_Weapon::SetAdvanced(advanced);
}

void GC_Weap_Ram::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	MakeEngineEffects();

	_fuel_max  = _fuel = 1.0f;
	_fuel_rate = bal::ram_fuel_use;
	_fuel_rep  = bal::ram_fuel_regen;

	_firingCounter = 0;
	_bReady = true;


//return;
//	veh->SetMaxHP(350);

//	veh->_ForvAccel = 250;
//	veh->_BackAccel = 250;
//	veh->_StopAccel = 500;

//	veh->_percussion = _advanced ? WEAP_RAM_PERCUSSION * 2 : WEAP_RAM_PERCUSSION;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxBackSpeed = 160;
//	veh->_MaxForvSpeed = 160;
}

void GC_Weap_Ram::MakeEngineEffects()
{
	_engineSound = WrapRawPtr(new GC_Sound(SND_RamEngine, SMODE_STOP, GetPos()));

	_engineLight = WrapRawPtr(new GC_Light(GC_Light::LIGHT_POINT));
	_engineLight->SetIntensity(1.0f);
	_engineLight->SetRadius(120);
	_engineLight->SetActive(false);

	new GC_IndicatorBar("indicator_fuel", this, &_fuel, &_fuel_max, LOCATION_BOTTOM);
}

void GC_Weap_Ram::RestoreEffects()
{
	GC_Weapon::RestoreEffects();
	if( GetCarrier() )
		MakeEngineEffects();
}

void GC_Weap_Ram::Detach()
{
	GC_IndicatorBar *pIndicator = GC_IndicatorBar::FindIndicator(this, LOCATION_BOTTOM);
	if( pIndicator ) pIndicator->Kill();

	SAFE_KILL(_engineSound);
	SAFE_KILL(_engineLight);

	GC_Weapon::Detach();
}

GC_Weap_Ram::GC_Weap_Ram(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Ram::~GC_Weap_Ram()
{
}

void GC_Weap_Ram::OnUpdateView()
{
	_engineLight->MoveTo(GetPosPredicted() - GetDirection() * 20);
}

void GC_Weap_Ram::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
	/////////////////////////////////////
	f.Serialize(_firingCounter);
	f.Serialize(_bReady);
	f.Serialize(_fuel);
	f.Serialize(_fuel_max);
	f.Serialize(_fuel_rate);
	f.Serialize(_fuel_rep);
}

void GC_Weap_Ram::Kill()
{
	SAFE_KILL(_engineSound);
	GC_Weapon::Kill();
}

void GC_Weap_Ram::Fire()
{
	assert(GetCarrier());
	if( _bReady && SpendBattleAmmo() )
	{
		_firingCounter = 2;
		if( GC_RigidBodyDynamic *owner = dynamic_cast<GC_RigidBodyDynamic *>(GetCarrier()) )
		{
			const auto *tank = dynamic_cast<GC_Vehicle *>(owner);
			owner->ApplyForce(GetDirectionReal() * (tank ? tank->GetRamThrust() : 2000.0f));
		}
	}
}

void GC_Weap_Ram::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = FALSE;
	pSettings->fMaxAttackAngleCos = cos(0.3f);
	pSettings->fProjectileSpeed   = 0;
	pSettings->fAttackRadius_max  = FLT_MAX;
	pSettings->fAttackRadius_min  = 0;
	pSettings->fAttackRadius_crit = 0;
	pSettings->fDistanceMultipler = _advanced ? 2.5f : 6.0f;
}

void GC_Weap_Ram::TimeStepFloat(float dt)
{
	if( GetCarrier() && _firingCounter )
	{
		GC_Vehicle *veh = static_cast<GC_Vehicle *>(GetCarrier());
		fx::RamJet(GetPosPredicted(), GetDirection(), veh->GetVisual()->_lv);
	}

	GC_Weapon::TimeStepFloat(dt);
}

void GC_Weap_Ram::TimeStepFixed(float dt)
{
	GC_Weapon::TimeStepFixed( dt );

	if( GetCarrier() )
	{
		assert(_engineSound);

		if( _advanced )
			_fuel = _fuel_max;

		if( _firingCounter )
		{
			_engineSound->Pause(false);
			_engineSound->MoveTo(GetPos());

			_fuel = __max(0, _fuel - _fuel_rate * dt);
			if( 0 == _fuel ) _bReady = false;

			GC_RigidBodyDynamic *veh = static_cast<GC_RigidBodyDynamic *>(GetCarrier());

			vec2d v = veh->_lv;
			const float length = std::max(0.01f, g_level->WeaponRange(bal::ram_range));

			// основная струя
			{
				const vec2d &a = GetDirectionReal();
				vec2d emitter = GetPos() - a * 20.0f;
				vec2d hit;
				if( GC_RigidBodyStatic *object = g_level->TraceNearest(g_level->grid_rigid_s, GetCarrier(), emitter, -a * length, &hit) )
				{
					object->TakeDamage(dt * DAMAGE_RAM_ENGINE * (1.0f - (hit - emitter).len() / length), hit, GetCarrier()->GetOwner());
				}
			}

			// боковые струи
			for( float l = -1; l < 2; l += 2 )
			{
				vec2d a = Vec2dAddDirection(GetDirectionReal(), vec2d(l * 0.15f));
				vec2d emitter = GetPos() - a * 15.0f + vec2d( -a.y, a.x) * l * 17.0f;
				vec2d hit;
				GC_RigidBodyStatic *object = g_level->TraceNearest(g_level->grid_rigid_s,
					GetCarrier(), emitter + a * 2.0f, -a * length, &hit);
				if( object )
				{
					object->TakeDamage(
						dt * DAMAGE_RAM_ENGINE * (1.0f - (hit - emitter).len() / length), hit, GetCarrier()->GetOwner());
				}
			}
		}
		else
		{
			_engineSound->Pause(true);
			_fuel   = __min(_fuel_max, _fuel + _fuel_rep * dt);
			_bReady = (_fuel_max < _fuel * 4.0f);
		}

		_engineLight->SetActive(_firingCounter > 0);
		if( _firingCounter ) --_firingCounter;
	}
	else
	{
		assert(!_engineSound);
	}

	return;
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_BFG)
{
	ED_ITEM( "weap_bfg", "obj_weap_bfg", 4 );
	return true;
}

GC_Weap_BFG::GC_Weap_BFG(float x, float y)
  : GC_Weapon(x, y)
{
	SetTexture("weap_bfg");
}

void GC_Weap_BFG::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_time_ready  = 0;
	_timeReload = g_level->IsBattleRoyale() ? RoyaleReload(bal::royale_bfg_interval, BfgChargeTime) : bal::bfg_reload;

//return;
//	veh->SetMaxHP(110);

//	veh->_ForvAccel = 250;
//	veh->_BackAccel = 200;
//	veh->_StopAccel = 1000;

//	veh->_rotator.setl(3.5f, 15.0f, 30.0f);

//	veh->_MaxForvSpeed = 200;
//	veh->_MaxBackSpeed = 180;
}

GC_Weap_BFG::GC_Weap_BFG(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_BFG::~GC_Weap_BFG()
{
}

void GC_Weap_BFG::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
	f.Serialize(_time_ready);
}

void GC_Weap_BFG::Fire()
{
	assert(GetCarrier());

	if( _time >= _timeReload )
	{
		if( !_advanced && 0 == _time_ready )
		{
			fx::Sound(SND_BfgInit, GetPos());
			_time_ready = FLT_EPSILON;
		}

		if( _time_ready >= BfgChargeTime || _advanced )
		{
			const vec2d &a = GetDirectionReal();
			if (!SpendBattleAmmo()) return;
			new GC_BfgCore(GetPos() + a * 16.0f, a * SPEED_BFGCORE,
				GetCarrier(), GetCarrier()->GetOwner(), _advanced );
			_time_ready = 0;
			_time = 0;
		}
	}
}

void GC_Weap_BFG::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.01f);
	pSettings->fProjectileSpeed   = SPEED_BFGCORE;
	pSettings->fAttackRadius_max  = weapon_range::Bfg();
	pSettings->fAttackRadius_min  = 200;
	pSettings->fAttackRadius_crit =   0;
	pSettings->fDistanceMultipler = _advanced ? 13.0f : 20.0f;
}

void GC_Weap_BFG::TimeStepFixed(float dt)
{
	GC_Weapon::TimeStepFixed(dt);
	if( GetCarrier() && _time_ready != 0 )
	{
		_time_ready += dt;
		Fire();
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Ripper)
{
	ED_ITEM( "weap_ripper", "obj_weap_ripper", 4 );
	return true;
}

void GC_Weap_Ripper::UpdateDisk()
{
	_diskSprite->SetVisible(_time > _timeReload);
	_diskSprite->MoveTo(GetPosPredicted() - GetDirection() * 8);
	_diskSprite->SetDirection(vec2d(GetTimeAnimation() * 10));
}

// the disk ready to fly, shown on the gun
void GC_Weap_Ripper::MakeDisk()
{
	_diskSprite = WrapRawPtr(new GC_EffectSprite());
	_diskSprite->SetTexture("projectile_disk");
	_diskSprite->SetZ(Z_PROJECTILE);
	UpdateDisk();
}

void GC_Weap_Ripper::RestoreEffects()
{
	GC_Weapon::RestoreEffects();
	if( GetCarrier() )
		MakeDisk();
}

void GC_Weap_Ripper::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload = bal::ripper_reload;
	MakeDisk();

//return;
//	veh->SetMaxHP(80);

//	veh->_ForvAccel = 300;
//	veh->_BackAccel = 200;
//	veh->_StopAccel = 500;

//	veh->_rotator.setl(3.5f, 10.0f, 30.0f);

//	veh->_MaxBackSpeed = 260;
//	veh->_MaxForvSpeed = 240;
}

void GC_Weap_Ripper::Detach()
{
	SAFE_KILL(_diskSprite);
	GC_Weapon::Detach();
}

GC_Weap_Ripper::GC_Weap_Ripper(float x, float y)
  : GC_Weapon(x, y)
{
	SetTexture("weap_ripper");
}

GC_Weap_Ripper::GC_Weap_Ripper(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Ripper::~GC_Weap_Ripper()
{
}

void GC_Weap_Ripper::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);
}

void GC_Weap_Ripper::Fire()
{
	if( GetCarrier() && _time >= _timeReload )
	{
		const vec2d &a = GetDirectionReal();
		if (!SpendBattleAmmo()) return;
		new GC_Disk(GetPos() - a * 9.0f, a * SPEED_DISK + g_level->net_vrand(10),
			GetCarrier(), GetCarrier()->GetOwner(), _advanced);
		fx::Sound(SND_DiskFire, GetPos());
		_time = 0;
	}
}

void GC_Weap_Ripper::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.2f);
	pSettings->fProjectileSpeed   = SPEED_DISK;
	pSettings->fAttackRadius_max  = weapon_range::Ripper();
	pSettings->fAttackRadius_min  = 500;
	pSettings->fAttackRadius_crit =  60;
	pSettings->fDistanceMultipler = _advanced ? 2.2f : 40.0f;
}

void GC_Weap_Ripper::TimeStepFloat(float dt)
{
	GC_Weapon::TimeStepFloat(dt);
	if( _diskSprite )
	{
		UpdateDisk();
	}
}

//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Minigun)
{
	ED_ITEM( "weap_minigun", "obj_weap_minigun", 4 );
	return true;
}

GC_Weap_Minigun::GC_Weap_Minigun(float x, float y)
  : GC_Weapon(x, y)
  , _bFire(false)
{
	SetTexture("weap_mg1");

	_fePos.Set(20, 0);
	_feTime   = 0.1f;
	_feOrient = vrand(1);
}

GC_Weap_Minigun::GC_Weap_Minigun(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Minigun::~GC_Weap_Minigun()
{
}

void GC_Weap_Minigun::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload = bal::minigun_reload;
	_timeRotate = 0;
	_timeFire   = 0;
	_timeShot   = 0;

	_sound = WrapRawPtr(new GC_Sound(SND_MinigunFire, SMODE_STOP, GetPos()));
	_bFire = false;



//return;
//	veh->SetMaxHP(65);

//	veh->_ForvAccel = 700;
//	veh->_BackAccel = 600;
//	veh->_StopAccel = 2000;

//	veh->_rotator.setl(3.5f, 15.0f, 30.0f);

//	veh->_MaxBackSpeed = 300;
//	veh->_MaxForvSpeed = 350;

}

void GC_Weap_Minigun::Detach()
{
	SAFE_KILL(_crosshairLeft);
	SAFE_KILL(_sound);

	GC_Weapon::Detach();
}

void GC_Weap_Minigun::SetCrosshair()
{
	_crosshair = WrapRawPtr(new AimMarkerSprite());
	_crosshair->SetTexture("indicator_crosshair2");
	_crosshair->SetZ(Z_VEHICLE_LABEL);

	_crosshairLeft = WrapRawPtr(new AimMarkerSprite());
	_crosshairLeft->SetTexture("indicator_crosshair2");
	_crosshairLeft->SetZ(Z_VEHICLE_LABEL);
	_crosshairLeft->SetVisible(ShowsCrosshair());

	_fixmeChAnimate = false;
}

void GC_Weap_Minigun::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);

	f.Serialize(_bFire);
	f.Serialize(_timeFire);
	f.Serialize(_timeRotate);
	f.Serialize(_timeShot);
}

void GC_Weap_Minigun::SetupFireEffect()
{
	_fireEffect->SetTexture("minigun_fire");
}

void GC_Weap_Minigun::RestoreEffects()
{
	GC_Weapon::RestoreEffects();
	if( GetCarrier() )
		_sound = WrapRawPtr(new GC_Sound(SND_MinigunFire, SMODE_STOP, GetPos()));
}

void GC_Weap_Minigun::Kill()
{
	SAFE_KILL(_crosshairLeft);
	SAFE_KILL(_sound);

	GC_Weapon::Kill();
}

void GC_Weap_Minigun::Fire()
{
	assert(GetCarrier());
	if( GetCarrier() )
		_bFire = true;
}

void GC_Weap_Minigun::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.3f);
	pSettings->fProjectileSpeed   = SPEED_BULLET;
	pSettings->fAttackRadius_max  = weapon_range::Minigun();
	pSettings->fAttackRadius_min  = 100;
	pSettings->fAttackRadius_crit =   0;
	pSettings->fDistanceMultipler = _advanced ? 5.0f : 10.0f;
}

void GC_Weap_Minigun::TimeStepFixed(float dt)
{
	static const TextureCache tex("particle_1");

	if( GetCarrier() )
	{
		GC_RigidBodyDynamic *veh = dynamic_cast<GC_RigidBodyDynamic *>(GetCarrier());
		if( _bFire )
		{
			_timeRotate += dt;
			_timeShot   += dt;

			SetTexture((fmod(_timeRotate, 0.08f) < 0.04f) ? "weap_mg1":"weap_mg2");

			_sound->MoveTo(GetPos());
			_sound->Pause(false);
			_bFire = false;

			for(; _timeShot > 0; _timeShot -= _advanced ? 0.02f : 0.04f)
			{
				_time = frand(_feTime);
				_feOrient = vrand(1);
				_fireEffect->SetVisible(true);

				float da = _timeFire * 0.07f / WEAP_MG_TIME_RELAX;

				vec2d a = Vec2dAddDirection(GetDirectionReal(), vec2d(g_level->net_frand(da * 2.0f) - da));
				a *= (1 - g_level->net_frand(0.2f));

				if( veh && !_advanced )
				{
					if( g_level->net_frand(WEAP_MG_TIME_RELAX * 5.0f) < _timeFire - WEAP_MG_TIME_RELAX * 0.2f )
					{
						float m = 3000;//veh->_inv_i; // FIXME
						veh->ApplyTorque(m * (g_level->net_frand(1.0f) - 0.5f));
					}
				}

				if (!SpendBattleAmmo()) break;
				GC_Bullet *tmp = new GC_Bullet(GetPos() + a * 18.0f, a * SPEED_BULLET, GetCarrier(), GetCarrier()->GetOwner(), _advanced );
				tmp->SetFlags(GC_FLAG_BULLET_MINIGUN, true);
				// GC_Bullet is also used by turrets and Ripper fragments.
				if (g_level->IsBattleRoyale())
					tmp->SetHitDamage(tmp->GetHitDamage() * 1.15f);
				tmp->TimeStepFixed(_timeShot);
			}

			_timeFire = __min(_timeFire + dt * 2, WEAP_MG_TIME_RELAX);
		}
		else
		{
			_sound->Pause(true);
			_timeFire = __max(_timeFire - dt, 0);
		}

		vec2d delta(_timeFire * 0.1f / WEAP_MG_TIME_RELAX);
		if( _crosshair )
		{
			_crosshair->SetDirection(Vec2dAddDirection(GetDirection(), delta));
			_crosshair->MoveTo(GetPosPredicted() + _crosshair->GetDirection() * CH_DISTANCE_THIN);
		}
		if( _crosshairLeft )
		{
			_crosshairLeft->SetDirection(Vec2dSubDirection(GetDirection(), delta));
			_crosshairLeft->MoveTo(GetPosPredicted() + _crosshairLeft->GetDirection() * CH_DISTANCE_THIN);
		}
	}

	GC_Weapon::TimeStepFixed(dt);
}


//////////////////////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Weap_Zippo)
{
	ED_ITEM( "weap_zippo", "obj_weap_zippo", 4 );
	return true;
}

GC_Weap_Zippo::GC_Weap_Zippo(float x, float y)
  : GC_Weapon(x, y)
  , _bFire(false)
  , _timeBurn(0)
{
	SetTexture("weap_zippo");
}

GC_Weap_Zippo::GC_Weap_Zippo(FromFile)
  : GC_Weapon(FromFile())
{
}

GC_Weap_Zippo::~GC_Weap_Zippo()
{
}

void GC_Weap_Zippo::Attach(GC_Actor *actor)
{
	GC_Weapon::Attach(actor);

	_timeReload = bal::zippo_reload;
	_timeFire   = 0;
	_timeShot   = 0;

	_sound = WrapRawPtr(new GC_Sound(SND_RamEngine, SMODE_STOP, GetPos()));
	_bFire = false;
}

void GC_Weap_Zippo::Detach()
{
	SAFE_KILL(_sound);
	GC_Weapon::Detach();
}

void GC_Weap_Zippo::Serialize(SaveFile &f)
{
	GC_Weapon::Serialize(f);

	f.Serialize(_bFire);
	f.Serialize(_timeFire);
	f.Serialize(_timeShot);
	f.Serialize(_timeBurn);
}

void GC_Weap_Zippo::RestoreEffects()
{
	GC_Weapon::RestoreEffects();
	if( GetCarrier() )
		_sound = WrapRawPtr(new GC_Sound(SND_RamEngine, SMODE_STOP, GetPos()));
}

void GC_Weap_Zippo::Kill()
{
	SAFE_KILL(_sound);
	GC_Weapon::Kill();
}

void GC_Weap_Zippo::Fire()
{
	assert(GetCarrier());
	_bFire = true;
}

void GC_Weap_Zippo::SetupAI(AIWEAPSETTINGS *pSettings)
{
	pSettings->bNeedOutstrip      = TRUE;
	pSettings->fMaxAttackAngleCos = cos(0.5f);
	pSettings->fProjectileSpeed   = SPEED_FIRE * g_level->WeaponRangeScale();
	pSettings->fAttackRadius_max  = weapon_range::Flamer();
	pSettings->fAttackRadius_min  = 100;
	pSettings->fAttackRadius_crit =  10;
	pSettings->fDistanceMultipler = _advanced ? 5.0f : 10.0f;
}

void GC_Weap_Zippo::TimeStepFixed(float dt)
{
	GC_RigidBodyDynamic *veh = dynamic_cast<GC_RigidBodyDynamic *>(GetCarrier());

	if( GetCarrier() )
	{
		if( _bFire )
		{
			_timeShot += dt;
			_timeFire = __min(_timeFire + dt, WEAP_ZIPPO_TIME_RELAX);

			_sound->MoveTo(GetPos());
			_sound->Pause(false);
			_bFire = false;


			vec2d vvel = veh ? veh->_lv : vec2d(0,0);

			for(; _timeShot > 0; _timeShot -= _timeReload )
			{
				vec2d a(GetDirectionReal()); // GetDirection() is the visual one, predicted differently on each peer
				a *= (1 - g_level->net_frand(0.2f));

				if (!SpendBattleAmmo()) break;
				// Drag and lifetime also limit reach. Scale the jet, not the carrier's velocity.
				GC_FireSpark *tmp = new GC_FireSpark(GetPos() + a * 18.0f,
					vvel + a * (SPEED_FIRE * g_level->WeaponRangeScale()), GetCarrier(), GetCarrier()->GetOwner(), _advanced);
				// configure the spark before its first step: the step may hit something,
				// kill the spark and free it
				tmp->SetLifeTime(_timeFire * bal::zippo_length);
				tmp->SetHealOwner(_advanced);
				tmp->SetSetFire(true);
				tmp->TimeStepFixed(_timeShot);
			}
		}
		else
		{
			_sound->Pause(true);
			_timeFire = __max(_timeFire - dt, 0);
		}
	}

	if( _advanced )
	{
		_timeBurn += dt;
		while( _timeBurn > 0 )
		{
			GC_FireSpark *tmp = new GC_FireSpark(GetPos() + g_level->net_vrand(33), 
				SPEED_SMOKE/2, GetCarrier(), GetCarrier() ? GetCarrier()->GetOwner() : NULL, true);
			tmp->SetLifeTime(0.3f);
			tmp->TimeStepFixed(_timeBurn);
			_timeBurn -= 0.01f;
		}
	}

	GC_Weapon::TimeStepFixed(dt);
}

///////////////////////////////////////////////////////////////////////////////
// end of file
