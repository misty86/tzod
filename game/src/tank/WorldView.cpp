// WorldView.cpp

#include "stdafx.h"
#include "WorldView.h"

#include "Level.h"
#include "macros.h"

#include "config/Config.h"

#include "video/RenderBase.h"
#include "video/TextureManager.h"

#include "gc/2dSprite.h"
#include "gc/Camera.h"
#include "gc/Light.h"
#include "gc/Player.h"
#include "gc/Vehicle.h"
#include "gc/ai.h"

///////////////////////////////////////////////////////////////////////////////

WorldView *g_worldView;

WorldView::WorldView()
  : _texBack(g_texman->FindSprite("background"))
  , _texGrid(g_texman->FindSprite("grid"))
{
}

void WorldView::DrawBackground(const Level &level, size_t tex) const
{
	const LogicalTexture &lt = g_texman->Get(tex);
	MyVertex *v = g_render->DrawQuad(lt.dev_texture);
	v[0].color = 0xffffffff;
	v[0].u = 0;
	v[0].v = 0;
	v[0].x = 0;
	v[0].y = 0;
	v[1].color = 0xffffffff;
	v[1].u = level._sx / lt.pxFrameWidth;
	v[1].v = 0;
	v[1].x = level._sx;
	v[1].y = 0;
	v[2].color = 0xffffffff;
	v[2].u = level._sx / lt.pxFrameWidth;
	v[2].v = level._sy / lt.pxFrameHeight;
	v[2].x = level._sx;
	v[2].y = level._sy;
	v[3].color = 0xffffffff;
	v[3].u = 0;
	v[3].v = level._sy / lt.pxFrameHeight;
	v[3].x = 0;
	v[3].y = level._sy;
}

// where the player of this camera looks from: his vehicle, or the camera centre while he is dead
static vec2d GetViewerPos(const GC_Camera *camera, const FRECT &world)
{
	GC_Player *player = GetRawPtr(camera->GetPlayer());
	if( player && !player->IsKilled() && player->GetVehicle() )
		return player->GetVehicle()->GetVisual()->GetPos();
	return vec2d((world.left + world.right) / 2, (world.top + world.bottom) / 2);
}

bool WorldView::IsVisibleFrom(const Level &level, const std::vector<vec2d> &viewers, const vec2d &target) const
{
	for( size_t i = 0; i < viewers.size(); ++i )
	{
		vec2d d = target - viewers[i];
		if( d.sqr() < 1 )
			return true; // his own vehicle
		if( !level.TraceNearest(const_cast<Grid<ObjectList>&>(level.grid_walls), NULL, viewers[i], d, NULL, NULL) )
			return true;
	}
	return false;
}

void WorldView::Render(const Level &level) const
{
	g_render->SetAmbient(g_conf.sv_nightmode.Get() ? (level.GetEditorMode() ? 0.5f : 0) : 1);

	if( level.GetEditorMode() || level.GetList(LIST_cameras).empty() )
	{
		// render from default camera
		g_render->Camera(NULL, level._defaultCamera.GetPosX(), level._defaultCamera.GetPosY(), level._defaultCamera.GetZoom(), 0);

		FRECT world;
		world.left = level._defaultCamera.GetPosX();
		world.top = level._defaultCamera.GetPosY();
		world.right = world.left + (float) g_render->GetWidth() / level._defaultCamera.GetZoom();
		world.bottom = world.top + (float) g_render->GetHeight() / level._defaultCamera.GetZoom();

		RenderInternal(level, world, NULL); // editor and intro: everything is visible
	}
	else
	{
		if( g_render->GetWidth() >= int(level._sx) && g_render->GetHeight() >= int(level._sy) )
		{
			// render from single camera with maximum shake
			float max_shake = -1;
			GC_Camera *singleCamera = NULL;
			FOREACH( level.GetList(LIST_cameras), GC_Camera, pCamera )
			{
				if( pCamera->GetShake() > max_shake )
				{
					singleCamera = pCamera;
					max_shake = pCamera->GetShake();
				}
			}
			assert(singleCamera);

			FRECT world;
			singleCamera->GetWorld(world);

			RECT screen;
			singleCamera->GetScreen(screen);

			g_render->Camera(&screen,
				world.left,
				world.top,
				singleCamera->GetZoom(),
				g_conf.g_rotcamera.Get() ? singleCamera->GetAngle() : 0);

			// one picture for all local players: a light is shown if any of them can see it
			std::vector<vec2d> viewers;
			FOREACH( level.GetList(LIST_cameras), GC_Camera, pCamera )
			{
				if( !pCamera->IsKilled() )
				{
					FRECT cameraWorld;
					pCamera->GetWorld(cameraWorld);
					viewers.push_back(GetViewerPos(pCamera, cameraWorld));
				}
			}
			RenderInternal(level, world, &viewers);
		}
		else
		{
			// render from each camera
			FOREACH( level.GetList(LIST_cameras), GC_Camera, pCamera )
			{
				FRECT world;
				pCamera->GetWorld(world);

				RECT screen;
				pCamera->GetScreen(screen);

				g_render->Camera(&screen,
					world.left,
					world.top,
					pCamera->GetZoom(),
					g_conf.g_rotcamera.Get() ? pCamera->GetAngle() : 0);

				std::vector<vec2d> viewers(1, GetViewerPos(pCamera, world));
				RenderInternal(level, world, &viewers, GetRawPtr(pCamera->GetPlayer()));
			}
		}
	}


#ifdef _DEBUG
	FOREACH( level.GetList(LIST_players), GC_Player, p )
	{
		if( GC_PlayerAI *pp = dynamic_cast<GC_PlayerAI *>(p) )
		{
			pp->debug_draw();
		}
	}
#endif

	if( !level._dbgLineBuffer.empty() )
	{
		g_render->DrawLines(&*level._dbgLineBuffer.begin(), level._dbgLineBuffer.size());
#ifdef _DEBUG
		if( !GetAsyncKeyState(VK_BACK) )
#endif
		{
			level._dbgLineBuffer.clear();
		}
	}
}

void WorldView::RenderInternal(const Level &level, const FRECT &world, const std::vector<vec2d> *viewers,
	const GC_Player *cameraPlayer) const
{
	//
	// draw lights to alpha channel
	//

	g_render->SetMode(RM_LIGHT);
	if( g_conf.sv_nightmode.Get() )
	{
		float xmin = std::max(0.0f, world.left);
		float ymin = std::max(0.0f, world.top);
		float xmax = std::min(level._sx, world.right);
		float ymax = std::min(level._sy, world.bottom);

		// With one viewer, what he cannot see (behind walls) is taken out of the light map after all
		// lights are drawn: a tank around the corner stays dark while the beam of its headlights is
		// seen where it reaches the open space. Otherwise lights of tanks out of sight are skipped.
		bool viewMask = viewers && 1 == viewers->size() && g_conf.g_lightshadows.Get();

		FOREACH( level.GetList(LIST_lights), GC_Light, pLight )
		{
			assert(!pLight->IsKilled());
			if( pLight->IsActive() &&
				pLight->GetPos().x + pLight->GetRenderRadius() > xmin &&
				pLight->GetPos().x - pLight->GetRenderRadius() < xmax &&
				pLight->GetPos().y + pLight->GetRenderRadius() > ymin &&
				pLight->GetPos().y - pLight->GetRenderRadius() < ymax )
			{
				// another tank behind a wall stays dark: its headlights would give it away
				if( viewers && !viewMask && pLight->NeedsLineOfSight() && !IsVisibleFrom(level, *viewers, pLight->GetTraceOrigin()) )
					continue;
				pLight->Shine();
			}
		}

		if( viewMask )
		{
			const vec2d &eye = viewers->front();
			float reach = 0;
			reach = std::max(reach, (vec2d(world.left, world.top) - eye).len());
			reach = std::max(reach, (vec2d(world.right, world.top) - eye).len());
			reach = std::max(reach, (vec2d(world.left, world.bottom) - eye).len());
			reach = std::max(reach, (vec2d(world.right, world.bottom) - eye).len());
			if( GC_Light::DrawWallShadows(eye, reach) )
				g_render->ShadowsDarken();
		}

		// stencil shadows have hard edges; blurring the light map makes them gradual
		if( g_conf.g_lightshadows.Get() && g_conf.g_lightblur.GetFloat() > 0 )
			g_render->BlurLight(g_conf.g_lightblur.GetFloat());
	}


	//
	// draw world to rgb
	//

	g_render->SetMode(RM_WORLD);

	// background texture
	DrawBackground(level, _texBack);
	if( level.GetEditorMode() && g_conf.ed_drawgrid.Get() )
		DrawBackground(level, _texGrid);


	int xmin = __max(0, int(world.left / LOCATION_SIZE));
	int ymin = __max(0, int(world.top / LOCATION_SIZE));
	int xmax = __min(level._locationsX - 1, int(world.right / LOCATION_SIZE));
	int ymax = __min(level._locationsY - 1, int(world.bottom / LOCATION_SIZE) + 1);

	for( int z = 0; z < Z_COUNT; ++z )
	{
		for( int x = xmin; x <= xmax; ++x )
		for( int y = ymin; y <= ymax; ++y )
		{
			FOREACH(level.z_grids[z].element(x,y), GC_2dSprite, object)
			{
				assert(!object->IsKilled());
				object->Draw();
				assert(!object->IsKilled());
			}
		}

		// loop over globals
		FOREACH( level.z_globals[z], GC_2dSprite, object )
		{
			assert(!object->IsKilled());
			object->Draw();
			assert(!object->IsKilled());
		}
	}

	if( !viewers ) return;
	std::vector<MyLine> markers;
	FOREACH(level.GetList(LIST_vehicles), GC_Vehicle, vehicle)
	{
		if( vehicle->IsKilled() || !vehicle->GetVisual() || !vehicle->GetVisual()->GetVisible() ) continue;
		const auto &hull = *vehicle->GetVisual();
		const vec2d pos = hull.GetPosPredicted();
		if( pos.x < world.left - 32 || pos.x > world.right + 32 ||
			pos.y < world.top - 32 || pos.y > world.bottom + 32 ) continue;
		if( g_conf.sv_nightmode.Get() && g_conf.g_lightshadows.Get() && !IsVisibleFrom(level, *viewers, pos) ) continue;

		const vec2d forward = hull.GetDirection();
		const vec2d side(-forward.y, forward.x);
		const float nose = hull.GetHalfLength();
		const float lampOffset = hull.GetHalfWidth() * 0.66f;
		const SpriteColor stop = hull._lv * forward < -5.0f ? 0xffff5252 : 0xffc23930;
		const bool arrow = g_conf.g_tank_heading.Get() &&
			dynamic_cast<GC_PlayerLocal*>(vehicle->GetOwner()) &&
			(!cameraPlayer || cameraPlayer == vehicle->GetOwner());
		for( float s : {-lampOffset, lampOffset} )
		{
			vec2d front = pos + forward * (nose - 2) + side * s;
			vec2d back = pos - forward * (nose - 2) + side * s;
			markers.push_back({front - side * 2, front + side * 2, 0xfffff5cd});
			markers.push_back({front - side * 2 - forward, front + side * 2 - forward, 0xfffff5cd});
			markers.push_back({back - side * 2, back + side * 2, stop});
		}
		if( arrow )
		{
			vec2d tip = pos + forward * (nose + 10);
			vec2d base = tip - forward * 6;
			for( float offset : {-1.0f, 1.0f} )
			{
				const vec2d shadow = forward * offset;
				markers.push_back({base - side * 5 + shadow, tip + shadow, 0xff191919});
				markers.push_back({base + side * 5 + shadow, tip + shadow, 0xff191919});
			}
			markers.push_back({base - side * 5, tip, 0xffffffff});
			markers.push_back({base + side * 5, tip, 0xffffffff});
		}
	}
	if( !markers.empty() ) g_render->DrawLines(markers.data(), markers.size());
}


///////////////////////////////////////////////////////////////////////////////
// end of file
