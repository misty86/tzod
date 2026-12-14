// Camera.cpp

#include "stdafx.h"

#include "Camera.h"
#include "Level.h"
#include "Player.h"
#include "Vehicle.h"
#include "Weapons.h"

#include "functions.h"
#include "macros.h"

#include "video/RenderBase.h" // FIXME

#include "fs/SaveFile.h"

#include "config/Config.h"

///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Camera)
{
	return true;
}

static constexpr float NearViewRadius = 10 * 37.5f;
static constexpr float FarViewRadius = 60 * 37.5f;

GC_Camera::GC_Camera(const SafePtr<GC_Player> &player)
  : GC_Actor()
  , _memberOf(this)
  , _rotator(_rotatorAngle)
  , _player(player)
{
	assert(_player);

	_rotator.reset(0.0f, 0.0f,
		g_conf.g_rotcamera_m.GetFloat(),
		g_conf.g_rotcamera_a.GetFloat(),
		__max(0.001f, g_conf.g_rotcamera_s.GetFloat()));

	MoveTo( vec2d(g_level->_sx / 2, g_level->_sy / 2) );
	if( _player->GetVehicle() )
	{
		_rotatorAngle =  -_player->GetVehicle()->GetVisual()->GetDirection().Angle() + PI/2;
		MoveTo( _player->GetVehicle()->GetPosPredicted() );
	}
	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FLOATING);
	_player->Subscribe(NOTIFY_OBJECT_KILL, this, (NOTIFYPROC) &GC_Camera::OnDetach);
	_player->Subscribe(NOTIFY_PLAYER_SETCONTROLLER, this, (NOTIFYPROC) &GC_Camera::OnDetach);

	_target     = GetPos();
	_time_shake = 0;
	_time_seed  = frand(1000);
	UpdateLayout();
}

GC_Camera::GC_Camera(FromFile)
  : GC_Actor(FromFile())
  , _memberOf(this)
  , _rotator(_rotatorAngle)
{
}

static bool HasLiveTank(const GC_Player *player)
{
	return player && !player->IsKilled() && !player->IsAbsent() &&
		player->GetVehicle() && !player->GetVehicle()->IsKilled() && player->GetVehicle()->GetVisual();
}

GC_Player* GC_Camera::GetSpectatedPlayer() const
{
	auto *player = GetRawPtr(_spectatedPlayer);
	return _player && !_player->GetVehicle() && HasLiveTank(player) ? player : nullptr;
}

bool GC_Camera::CycleSpectatedPlayer()
{
	if( !_player || _player->GetVehicle() ) return false;

	auto *previous = GetRawPtr(_spectatedPlayer);
	GC_Player *first = nullptr;
	GC_Player *next = nullptr;
	bool afterPrevious = !previous;
	FOREACH(g_level->GetList(LIST_players), GC_Player, candidate)
	{
		if( candidate == previous )
		{
			afterPrevious = true;
			continue;
		}
		if( candidate == GetRawPtr(_player) || !HasLiveTank(candidate) ) continue;
		if( !first ) first = candidate;
		if( afterPrevious )
		{
			next = candidate;
			break;
		}
	}
	if( !next ) next = first;
	if( !next && HasLiveTank(previous) ) return true;

	_spectatedPlayer = next;
	_snapToSpectator = next != nullptr;
	return _snapToSpectator;
}

void GC_Camera::TimeStepFloat(float dt)
{
	const bool zooming = _zoom != _zoomTarget;
	if( zooming )
	{
		const float remaining = logf(_zoomTarget / _zoom);
		const float response = expf(-12.0f * dt);
		_zoom = fabsf(remaining * response) < 0.0002f ? _zoomTarget :
			_zoom * expf(remaining * (1.0f - response));
	}

	float mu = 3;

	_rotator.process_dt(dt);
	auto *vehicle = _player->GetVehicle();
	if( vehicle )
	{
		_snapToSpectator = !!_spectatedPlayer;
		_spectatedPlayer = nullptr;
	}
	else
	{
		if( !GetSpectatedPlayer() ) CycleSpectatedPlayer();
		if( auto *spectated = GetSpectatedPlayer() ) vehicle = spectated->GetVehicle();
	}

	if( vehicle )
	{
		auto *visual = vehicle->GetVisual();
		_rotator.rotate_to(-visual->GetDirection().Angle() - PI/2);

		mu += visual->_lv.len() / 100;

		auto *weapon = vehicle->GetWeapon();
		vec2d lead = visual->_lv / mu +
			(weapon ? weapon->GetDirection() : visual->GetDirection()) * 130.0f;
		const float extraView = std::max(0.0f, std::min(WIDTH(_viewport), HEIGHT(_viewport)) / (2 * _zoom) - NearViewRadius);
		const float distance = lead.len();
		if( distance > extraView ) lead *= extraView / distance;
		_target = ClampToMap(vehicle->GetPosPredicted() + lead);
	}
	else if( zooming )
	{
		_target = ClampToMap(_target);
	}

	if( _time_shake > 0 )
	{
		_time_shake -= dt;
		if( _time_shake < 0 ) _time_shake = 0;
	}

	const vec2d next = _snapToSpectator ? _target : _target + (GetPos() - _target) * expf(-dt * mu);
	MoveTo(zooming ? ClampToMap(next) : next);
	_snapToSpectator = false;
}

vec2d GC_Camera::ClampToMap(const vec2d &position) const
{
	const float halfWidth = std::min(WIDTH(_viewport) / (2 * _zoom), g_level->_sx / 2);
	const float halfHeight = std::min(HEIGHT(_viewport) / (2 * _zoom), g_level->_sy / 2);
	return vec2d(std::clamp(position.x, halfWidth, g_level->_sx - halfWidth),
		std::clamp(position.y, halfHeight, g_level->_sy - halfHeight));
}

float GC_Camera::ClampZoom(float zoom) const
{
	const int viewportSpan = std::min(WIDTH(_viewport), HEIGHT(_viewport));
	if( viewportSpan <= 0 ) return zoom;

	// Fit roughly 10 to 60 standard hull lengths from centre to the nearer edge.
	const float halfSpan = viewportSpan / 2.0f;
	return std::clamp(zoom, halfSpan / FarViewRadius, halfSpan / NearViewRadius);
}

void GC_Camera::ZoomByWheel(float steps)
{
	_zoomTarget = ClampZoom(_zoomTarget * powf(1.12f, steps));
}

void GC_Camera::GetWorld(FRECT &outWorld) const
{
	vec2d shake(0, 0);
	if( _time_shake > 0 )
	{
		shake.Set(cos((_time_shake + _time_seed)*70.71068f), sin((_time_shake + _time_seed)*86.60254f));
		shake *= _time_shake * CELL_SIZE * 0.1f;
	}

	outWorld.left   = GetPos().x + shake.x - WIDTH(_viewport) / (2 * _zoom);
	outWorld.top    = GetPos().y + shake.y - HEIGHT(_viewport) / (2 * _zoom);
	if( _zoom == _zoomTarget )
	{
		outWorld.left = floorf(outWorld.left * _zoom) / _zoom;
		outWorld.top = floorf(outWorld.top * _zoom) / _zoom;
	}
	outWorld.right  = outWorld.left + (float)  WIDTH(_viewport) / _zoom;
	outWorld.bottom = outWorld.top + (float) HEIGHT(_viewport) / _zoom;
}

void GC_Camera::GetScreen(RECT &vp) const
{
	vp = _viewport;
}

void GC_Camera::UpdateLayout()
{
	size_t camCount = 0;

	FOREACH( g_level->GetList(LIST_cameras), GC_Camera, pCamera )
	{
		if( !pCamera->IsKilled() )
			++camCount;
	}

	RECT viewports[MAX_HUMANS];

	if( camCount )
	{
		int w = g_render->GetWidth();
		int h = g_render->GetHeight();

		// more cameras than MAX_HUMANS (possible from scripts) share the last layout
		size_t layoutCount = __min(camCount, (size_t) MAX_HUMANS);
		switch( layoutCount )
		{
		case 1:
			SetRect(&viewports[0], 0, 0, w, h );
			break;
		case 2:
			SetRect(&viewports[0], 0, 0, w/2 - 1, h );
			SetRect(&viewports[1], w/2 + 1, 0, w, h );
			break;
		case 3:
			SetRect(&viewports[0], 0, 0, w/2 - 1, h/2 - 1 );
			SetRect(&viewports[1], w/2 + 1, 0, w, h/2 - 1 );
			SetRect(&viewports[2], w/4, h/2 + 1, w*3/4, h );
			break;
		case 4:
			SetRect(&viewports[0], 0, 0, w/2 - 1, h/2 - 1 );
			SetRect(&viewports[1], w/2 + 1, 0, w, h/2 - 1 );
			SetRect(&viewports[2], 0, h/2 + 1, w/2 - 1, h );
			SetRect(&viewports[3], w/2 + 1, h/2 + 1, w, h );
			break;
		default:
			assert(false);
		}

		size_t count = 0;
		float  zoom  = camCount > 2 ? 0.5f : 1.0f;
		FOREACH( g_level->GetList(LIST_cameras), GC_Camera, pCamera )
		{
			if( !pCamera->IsKilled() )
			{
				pCamera->_viewport = viewports[count < layoutCount ? count : layoutCount - 1];
				++count;
				pCamera->_zoom = pCamera->ClampZoom(pCamera->_zoom);
				pCamera->_zoomTarget = pCamera->ClampZoom(pCamera->_zoomTarget);
				pCamera->_layoutZoom = zoom;
			}
		}
	}
}

bool GC_Camera::GetWorldMousePos(vec2d &pos)
{
	POINT ptinscr = { g_env.envInputs.mouse_x, g_env.envInputs.mouse_y };

	if( g_level->GetEditorMode() || g_level->GetList(LIST_cameras).empty() )
	{
		// use default camera
		pos.x = float(ptinscr.x) / g_level->_defaultCamera.GetZoom() + g_level->_defaultCamera.GetPosX();
		pos.y = float(ptinscr.y) / g_level->_defaultCamera.GetZoom() + g_level->_defaultCamera.GetPosY();
		return true;
	}
	else
	{
		FOREACH( g_level->GetList(LIST_cameras), GC_Camera, pCamera )
		{
			if( !pCamera->IsKilled() && PtInRect(&pCamera->_viewport, ptinscr) )
			{
				FRECT w;
				pCamera->GetWorld(w);
				const vec2d offset((ptinscr.x - pCamera->_viewport.left) / pCamera->_zoom - (w.right - w.left) / 2,
					(ptinscr.y - pCamera->_viewport.top) / pCamera->_zoom - (w.bottom - w.top) / 2);
				const vec2d rotation(g_conf.g_rotcamera.Get() ? pCamera->GetAngle() : 0);
				pos = vec2d((w.left + w.right) / 2, (w.top + w.bottom) / 2) +
					vec2d(Vec2dDot(offset, rotation), Vec2dCross(rotation, offset));
				return true;
			}
		}
	}
	return false;
}

void GC_Camera::Shake(float level)
{
	assert(_player);
	if( 0 == _time_shake )
		_time_seed = frand(1000.0f);
	_time_shake = __min(_time_shake + 0.5f * level, PLAYER_RESPAWNTIME / 2);
}

void GC_Camera::Serialize(SaveFile &f)
{
	GC_Actor::Serialize(f);

	f.Serialize(_rotatorAngle);
	f.Serialize(_target);
	f.Serialize(_time_seed);
	f.Serialize(_time_shake);
	f.Serialize(_zoom);
	f.Serialize(_player);

	_rotator.Serialize(f);
	if( f.loading() )
	{
		_zoomTarget = _zoom;
		UpdateLayout();
	}
}

void GC_Camera::Kill()
{
	_spectatedPlayer = nullptr;
	_player = NULL;
	GC_Actor::Kill();
	UpdateLayout();
}

void GC_Camera::OnDetach(GC_Object *sender, void *param)
{
	Kill();
}

// end of file
