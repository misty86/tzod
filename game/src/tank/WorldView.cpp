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
#include "gc/Effects.h"
#include "gc/GameClasses.h"
#include "gc/Light.h"
#include "gc/Player.h"
#include "gc/UserObjects.h"
#include "gc/Vehicle.h"
#include "gc/Turrets.h"
#include "gc/crate.h"
#include "gc/indicators.h"
#include "gc/particles.h"
#include "gc/pickup.h"
#include "gc/ai.h"

///////////////////////////////////////////////////////////////////////////////

WorldView *g_worldView;

WorldView::WorldView()
  : _texBack(g_texman->FindSprite("background"))
  , _texGrid(g_texman->FindSprite("grid"))
{
}

WorldView::~WorldView() = default;

namespace
{
	constexpr unsigned int AllMemoryParts = 0xf;
}

vec2d WorldView::RememberedObject::Point(float x, float y) const
{
	const auto &image = g_texman->Get(texture);
	const float across = (x - image.uvPivot.x) * image.pxFrameWidth;
	const float down = (y - image.uvPivot.y) * image.pxFrameHeight;
	return position + direction * across + vec2d(-direction.y, direction.x) * down;
}

void WorldView::RememberedObject::Draw(SpriteColor tint) const
{
	for( int channel = 0; channel < 4; ++channel )
		tint.rgba[channel] = tint.rgba[channel] * color.rgba[channel] / 255;
	if( parts == AllMemoryParts )
	{
		g_texman->DrawSprite(texture, frame, tint, position.x, position.y, direction);
		return;
	}

	const auto &image = g_texman->Get(texture);
	const auto &uv = image.uvFrames[frame];
	for( unsigned int part = 0; part < 4; ++part )
	{
		if( !(parts & (1u << part)) ) continue;
		const float x = 0.5f * (part % 2);
		const float y = 0.5f * (part / 2);
		const float xs[] = {x, x + 0.5f, x + 0.5f, x};
		const float ys[] = {y, y, y + 0.5f, y + 0.5f};
		MyVertex *vertices = g_render->DrawQuad(image.dev_texture);
		for( int corner = 0; corner < 4; ++corner )
		{
			const vec2d p = Point(xs[corner], ys[corner]);
			vertices[corner] = {p.x, p.y, 0, tint,
				uv.left + (uv.right - uv.left) * xs[corner],
				uv.top + (uv.bottom - uv.top) * ys[corner]};
		}
	}
}

static void DrawGroundRect(size_t texture, const FRECT &area)
{
	const auto &image = g_texman->Get(texture);
	const float u = (area.right - area.left) / image.pxFrameWidth;
	const float v = (area.bottom - area.top) / image.pxFrameHeight;
	MyVertex *quad = g_render->DrawQuad(image.dev_texture);
	quad[0] = {area.left,  area.top,	0, 0xffffffff, 0, 0};
	quad[1] = {area.right, area.top,	0, 0xffffffff, u, 0};
	quad[2] = {area.right, area.bottom, 0, 0xffffffff, u, v};
	quad[3] = {area.left,  area.bottom, 0, 0xffffffff, 0, v};
}

// A continuous strip of soil covers both banks and the meeting of all four
// regions. The mask is sampled in world space so it stays still as cameras move.
static void DrawBattleBanks(const Level &level, const FRECT &bounds)
{
	const auto &soil = g_texman->Get(g_texman->FindSprite("royale_soil"));
	const int mid = int(level._sx / (2 * CELL_SIZE));
	const int x0 = std::max(0, int(bounds.left / CELL_SIZE));
	const int y0 = std::max(0, int(bounds.top / CELL_SIZE));
	const int x1 = std::min(mid * 2, int(bounds.right / CELL_SIZE) + 1);
	const int y1 = std::min(mid * 2, int(bounds.bottom / CELL_SIZE) + 1);
	auto vertex = [&](int x, int y)
	{
		const float dx = float(abs(x - mid)), dy = float(abs(y - mid));
		const float noise = sinf(x*0.49f + y*0.31f) + 0.55f*sinf(y*1.72f - x*1.13f);
		const float width = 8.5f + noise;
		const float distance = std::min(dx, dy);
		const float t = std::clamp((width - distance) / (width - 1), 0.0f, 1.0f);
		const DWORD alpha = DWORD(255 * t*t*(3 - 2*t) + 0.5f);
		const float px = float(x * CELL_SIZE), py = float(y * CELL_SIZE);
		return MyVertex{px, py, 0, alpha * 0x01010101u, px/soil.pxFrameWidth, py/soil.pxFrameHeight};
	};
	for (int y = y0; y < y1; ++y)
	{
		const bool horizontal = y >= mid-11 && y < mid+11;
		const int start = horizontal ? x0 : std::max(x0, mid-11);
		const int end = horizontal ? x1 : std::min(x1, mid+11);
		if (start >= end) continue;
		auto top = vertex(start, y);
		auto bottom = vertex(start, y+1);
		for (int x = start; x < end; ++x)
		{
			auto *quad = g_render->DrawQuad(soil.dev_texture);
			quad[0] = top;
			quad[3] = bottom;
			top = vertex(x+1, y);
			bottom = vertex(x+1, y+1);
			quad[1] = top;
			quad[2] = bottom;
		}
	}
}

static void DrawSnowDrifts(const Level &level, const FRECT &bounds)
{
	const auto area = level.BattleBounds(Level::battleRegions[2]);
	const int x0 = std::max(int(area.left/CELL_SIZE), int(bounds.left/CELL_SIZE));
	const int y0 = std::max(int(area.top/CELL_SIZE), int(bounds.top/CELL_SIZE));
	const int x1 = std::min(int(area.right/CELL_SIZE), int(bounds.right/CELL_SIZE)+1);
	const int y1 = std::min(int(area.bottom/CELL_SIZE), int(bounds.bottom/CELL_SIZE)+1);
	if (x0 >= x1 || y0 >= y1) return;
	const auto &snow = g_texman->Get(g_texman->FindSprite("winter_drifts"));
	auto vertex = [&](int x, int y)
	{
		const vec2d p(float(x*CELL_SIZE), float(y*CELL_SIZE));
		const DWORD a = DWORD(255 * level.SnowDepth(p) + 0.5f);
		// Cooler shadows distinguish deep patches even where the texture is white.
		const DWORD color = (a<<24) | ((a*246/255)<<16) | ((a*226/255)<<8) | (a*207/255);
		return MyVertex{p.x, p.y, 0, color, p.x/snow.pxFrameWidth, p.y/snow.pxFrameHeight};
	};
	for (int y=y0; y<y1; ++y)
	{
		auto top = vertex(x0,y), bottom = vertex(x0,y+1);
		for (int x=x0; x<x1; ++x)
		{
			auto *q = g_render->DrawQuad(snow.dev_texture);
			q[0] = top;
			q[3] = bottom;
			q[1] = top = vertex(x+1,y);
			q[2] = bottom = vertex(x+1,y+1);
		}
	}
}

void WorldView::DrawBackground(const Level &level, size_t tex, const FRECT &bounds, bool unlit) const
{
	if (tex == _texBack && level.IsBattleRoyale() && level._infoTheme == "royale")
	{
		// The unlit terrain pass composites front to back.
		if (unlit)
		{
			DrawBattleBanks(level, bounds);
			DrawSnowDrifts(level, bounds);
		}
		for (const auto &region : Level::battleRegions)
			DrawGroundRect(g_texman->FindSprite(region.ground), level.BattleBounds(region));
		if (!unlit)
		{
			DrawSnowDrifts(level, bounds);
			DrawBattleBanks(level, bounds);
		}
		return;
	}
	DrawGroundRect(tex, {0, 0, level._sx, level._sy});
}

void WorldView::Render(const Level &level) const
{
	if( _explorationRevision != level.GetExplorationRevision() )
	{
		_memory.clear();
		_explorationRevision = level.GetExplorationRevision();
	}
	_memory.erase(std::remove_if(_memory.begin(), _memory.end(), [](const PlayerMemory &entry)
	{
		return entry.player->IsKilled();
	}), _memory.end());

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

		RenderInternal(level, world, 0, nullptr); // editor and intro: everything is visible
	}
	else
	{
		// Even when the whole map fits, local players have independent sight lines.
		FOREACH( level.GetList(LIST_cameras), GC_Camera, camera )
		{
			if( camera->IsKilled() ) continue;
			FRECT world;
			camera->GetWorld(world);
			RECT screen;
			camera->GetScreen(screen);
			const float angle = g_conf.g_rotcamera.Get() ? camera->GetAngle() : 0;
			g_render->Camera(&screen, world.left, world.top, camera->GetZoom(), angle);
			auto *spectated = camera->GetSpectatedPlayer();
			RenderInternal(level, world, angle, spectated ? spectated : GetRawPtr(camera->GetPlayer()));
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

// Effects and moving objects can share the same drawing layers as terrain.
static bool IsTerrain(ObjectType type)
{
	return type == GC_Water::GetTypeStatic() || type == GC_Wall::GetTypeStatic() ||
		type == GC_SlidingDoor::GetTypeStatic() || type == GC_SlidingDoorVertical::GetTypeStatic() ||
		type == GC_Wall_Concrete::GetTypeStatic() || type == GC_Wood::GetTypeStatic() ||
		type == GC_Decoration::GetTypeStatic();
}

static bool HasRememberedObjects(int layer)
{
	return layer == Z_WATER || layer == Z_WALLS || layer == Z_FREE_ITEM || layer == Z_EXPLODE;
}

static bool CanRemember(const GC_2dSprite *object, int layer)
{
	// Tread marks and blast decals are stationary particles on the ground layer.
	if( layer == Z_WATER ) return dynamic_cast<const GC_Particle*>(object) != nullptr;
	if( layer == Z_EXPLODE ) return dynamic_cast<const GC_Explosion*>(object) != nullptr;
	if( layer == Z_FREE_ITEM )
	{
		const auto *pickup = dynamic_cast<const GC_Pickup*>(object);
		return pickup && !pickup->GetCarrier();
	}
	if( layer == Z_WALLS )
	{
		if( const auto *crate = dynamic_cast<const GC_Crate*>(object) )
			return crate->_lv.sqr() < 1;
		return dynamic_cast<const GC_UserObject*>(object) ||
			dynamic_cast<const GC_Turret*>(object);
	}
	return false;
}

static bool IsSharedWallEdge(const Level &level, const vec2d &a, const vec2d &b)
{
	// A neighbouring tile traverses the same edge in reverse. Check the
	// actual endpoints because a triangular corner may leave this edge open.
	const vec2d edge = b - a;
	const vec2d neighbor = (a + b + vec2d(edge.y, -edge.x)) * 0.5f;
	const int x = int(neighbor.x / LOCATION_SIZE);
	const int y = int(neighbor.y / LOCATION_SIZE);
	if( x < 0 || y < 0 || x >= level._locationsX || y >= level._locationsY ) return false;

	FOREACH(level.grid_walls.element(x,y), GC_Wall, wall)
	{
		if( wall->CheckFlags(GC_FLAG_OBJECT_KILLED | GC_FLAG_RBSTATIC_PHANTOM | GC_FLAG_RBSTATIC_TRACE0) ||
			(wall->GetPos() - neighbor).sqr() > 0.01f ) continue;
		vec2d vertices[4];
		const int count = wall->GetOutline(vertices);
		for( int i = 0; i < count; ++i )
		{
			if( (vertices[i] - b).sqr() < 0.01f && (vertices[(i+1) % count] - a).sqr() < 0.01f )
				return true;
		}
	}
	return false;
}

static bool MarkOccludedArea(const Level &level, const FRECT &bounds, const vec2d &eye)
{
	const vec2d center((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
	const float radius = (center - vec2d(bounds.left, bounds.top)).len();
	const float length = radius + (center - eye).len() + CELL_SIZE;
	// The viewport can rotate around its centre. Include walls between the eye
	// and every point that viewport could show.
	const float left = std::min(eye.x, bounds.left) - 2*CELL_SIZE;
	const float right = std::max(eye.x, bounds.right) + 2*CELL_SIZE;
	const float top = std::min(eye.y, bounds.top) - 2*CELL_SIZE;
	const float bottom = std::max(eye.y, bounds.bottom) + 2*CELL_SIZE;
	const int xmin = __max(0, int(left / LOCATION_SIZE));
	const int ymin = __max(0, int(top / LOCATION_SIZE));
	const int xmax = __min(level._locationsX - 1, int(right / LOCATION_SIZE));
	const int ymax = __min(level._locationsY - 1, int(bottom / LOCATION_SIZE));

	// Only dynamic sprites read this mask. Terrain and the light map are
	// drawn with the stencil test disabled.
	bool marked = false;
	for( int x = xmin; x <= xmax; ++x )
	for( int y = ymin; y <= ymax; ++y )
	{
		FOREACH(level.grid_walls.element(x,y), GC_Wall, wall)
		{
			const vec2d pos = wall->GetPos();
			if( wall->CheckFlags(GC_FLAG_OBJECT_KILLED | GC_FLAG_RBSTATIC_PHANTOM | GC_FLAG_RBSTATIC_TRACE0) ||
				pos.x < left || pos.x > right || pos.y < top || pos.y > bottom ) continue;

			vec2d vertices[4];
			const int count = wall->GetOutline(vertices);
			for( int i = 0; i < count; ++i )
			{
				const vec2d a = vertices[i];
				const vec2d b = vertices[(i + 1) % count];
				if( Vec2dCross(b - a, eye - a) >= 0 || IsSharedWallEdge(level, a, b) ) continue;

				if( !marked )
				{
					g_render->ShadowsBegin();
					marked = true;
				}

				vec2d da = a - eye, db = b - eye;
				da.Normalize();
				db.Normalize();
				MyVertex *q = g_render->DrawFan(3);
				q[0] = {a.x, a.y, 0, 0, 0, 0};
				q[1] = {b.x, b.y, 0, 0, 0, 0};
				q[2] = {b.x + db.x * length, b.y + db.y * length, 0, 0, 0, 0};
				q[3] = {a.x + da.x * length, a.y + da.y * length, 0, 0, 0, 0};
			}
		}
	}
	if( marked ) g_render->ShadowsEnd();
	return marked;
}

template<class Visible>
static void DrawBattleTreads(const Level &level, const FRECT &bounds, Visible visible)
{
	const auto pixel = g_texman->FindSprite("royale_pixel");
	for (const auto &mark : level.treads)
	{
		const auto &p = mark.pos;
		if (p.x < bounds.left-24 || p.x > bounds.right+24 || p.y < bounds.top-24 || p.y > bounds.bottom+24) continue;
		const float fade = 1 - (level._time-mark.time)/mark.lifetime;
		if (fade <= 0) continue;
		const vec2d side(-mark.dir.y, mark.dir.x);
		const DWORD alpha = DWORD((mark.lifetime > 12 ? 130 : 86) * fade);
		for (float offset : {-14.0f, 14.0f})
		{
			const vec2d tread = p + side*offset;
			if (!visible(tread)) continue;
			const vec2d start = tread - side*4 - mark.dir*3;
			g_texman->DrawSprite(pixel, 0, (alpha<<24), start.x, start.y, 6, 8, mark.dir);
			const vec2d rim = start + mark.dir*6;
			g_texman->DrawSprite(pixel, 0, (alpha/4)*0x01010101u, rim.x, rim.y, 1, 8, mark.dir);
		}
	}
}

static void DrawAirDrop(const Level::AirDrop &drop, float now, size_t pixel)
{
	const float left = std::max(0.0f, drop.landing-now);
	const vec2d pos = drop.pos + vec2d(sinf(left*2)*left*2, -left*18);
	auto rect = [&](float x, float y, float w, float h, DWORD color)
	{
		FRECT r = {pos.x+x, pos.y+y, pos.x+x+w, pos.y+y+h};
		g_texman->DrawSprite(&r, pixel, color, 0);
	};
	if (left > 0)
	{
		g_texman->DrawSprite(g_texman->FindSprite("indicator_crosshair1"), 0, 0xff38bfff,
			drop.pos.x, drop.pos.y, 48, 48, vec2d(now));
		for (int i=-1; i<=1; ++i)
		{
			const vec2d cord(i*21.0f,-34);
			g_texman->DrawSprite(pixel,0,0xffeeeae3,pos.x+i*12,pos.y-13,cord.len(),2,cord/cord.len());
		}
		for (int i=-8; i<=8; ++i)
		{
			float h = 6+roundf(17*sqrtf(1-i*i/72.0f));
			rect(i*4.0f-2,-47-h,4,h, ((i+8)/3)%2 ? 0xffefece5 : 0xff2342ee);
		}
	}
	rect(-21,-21,42,42,0xff151521);
	g_texman->DrawSprite(g_texman->FindSprite("crate01"),0,0xffffffff,pos.x,pos.y,38,38,vec2d(1,0));
	for (float x : {-13.f,9.f}) rect(x,-19,4,38,0xff28acff);
	rect(-8,-8,16,16,0xff1839c7);
	rect(-6,-2,12,4,0xffffffff);
	rect(-2,-6,4,12,0xffffffff);
}

static void DrawBattleFlag(const Level &level, size_t pixel)
{
	const vec2d p = level.BattleFlagCenter();
	const auto *owner = level.BattleFlagOwner();
	const DWORD accent = owner ? 0xff35ceff : 0xfff5f5f5;
	const float radius = Level::BattleFlagRadius;
	auto rect = [&](float x, float y, float w, float h, DWORD color)
	{
		FRECT r = {p.x+x,p.y+y,p.x+x+w,p.y+y+h};
		g_texman->DrawSprite(&r,pixel,color,0);
	};
	// A segmented ring leaves tanks, tracks and loot visible on the point.
	for (int i=0; i<32; ++i)
	{
		const vec2d dir(PI2*i/32);
		const vec2d at = p + dir*radius;
		const vec2d tangent(-dir.y,dir.x);
		g_texman->DrawSprite(pixel,0,0xcc171412,at.x,at.y,9,5,tangent);
		g_texman->DrawSprite(pixel,0,accent,at.x,at.y,7,3,tangent);
	}
	rect(-9,-3,18,6,0xff191512);
	rect(-6,-2,12,3,accent);
	rect(-2,-79,5,77,0xc0191512);
	rect(-1,-78,2,75,0xffeeeae3);
	rect(-3,-82,6,6,0xff35ceff);
	for (int i=0; i<18; ++i)
	{
		const float wave = roundf(2*sinf(i*0.42f-level._time*5));
		const float notch = std::max(0,i-11);
		const float y = -75+wave+notch;
		rect(1+i*2,y-2,3,25-2*notch,0xff211914);
		rect(1+i*2,y,2,21-2*notch,accent);
		rect(1+i*2,y+17-2*notch,2,4,0x50000000);
	}
	const string_t label = owner ? owner->GetNick() : "Флаг";
	const auto font = g_texman->FindSprite("font_default");
	const float w = 7*label.size()+10;
	rect(-w,-111,2*w,25,0xf0211914);
	rect(-w,-88,2*w,2,accent);
	g_texman->DrawBitmapText(p.x,p.y-108,font,0xffffffff,label,alignTextCT);
}

// This is the last world pass. Use the unlit alpha blend without resetting
// the camera. Neither the shadow stencil nor headlights can cut into the void.
static void DrawBattleOverlay(const Level &level, const FRECT &bounds, const GC_Player *viewer)
{
	g_render->SetMode(RM_MEMORY);
	const auto pixel = g_texman->FindSprite("royale_pixel");
	// Only the shooter's own path bypasses occlusion. Other beams, impact
	// effects and tanks stay in the normal visibility pass. The zone clips last.
	if (viewer)
	{
		for (const auto &s : viewer->gaussTrace)
		{
			const float age = (level._time - s.time) / GC_Player::GaussTraceLifetime;
			if (age < 0 || age >= 1) continue;
			const vec2d delta = s.end - s.start;
			const float len = delta.len();
			const vec2d dir = delta / len, side(-dir.y,dir.x);
			const float fade = std::min(1.f, (1-age)*1.6f);
			auto stroke = [&](float width, SpriteColor color)
			{
				for (auto &channel : color.rgba) channel = BYTE(channel*fade);
				const vec2d origin = s.start - side*(width/2);
				g_texman->DrawSprite(pixel,0,color,origin.x,origin.y,len,width,dir);
			};
			stroke(4,0x990e0904);
			stroke(2,s.advanced ? 0xfffcabff : 0xfffff881);
		}
	}
	for (const auto &drop : level.drops)
		if (drop.Active()) DrawAirDrop(drop, level._time, pixel);
	auto fill = [&](FRECT r, DWORD color)
	{
		if (r.left < r.right && r.top < r.bottom)
			g_texman->DrawSprite(&r, pixel, color, 0);
	};
	auto border = [&](FRECT outer, FRECT inner, DWORD color)
	{
		fill({outer.left,outer.top,outer.right,inner.top},color);
		fill({outer.left,inner.bottom,outer.right,outer.bottom},color);
		fill({outer.left,inner.top,inner.left,inner.bottom},color);
		fill({inner.right,inner.top,outer.right,inner.bottom},color);
	};
	const int inset = level.BattleInset();
	const FRECT safe = level.BattleArea(inset);
	if (level.BattleFlagActive()) DrawBattleFlag(level,pixel);
	if (level._time >= Level::BattleShrinkStart && inset < level.BattleLastRing())
	{
		const float duration = level.BattleRingSeconds();
		// Several rings can now be in the one-second warning phase at once.
		const int last = level.BattleLastRing();
		for (int ring=inset+1; ring<=last; ++ring)
		{
			const float left = Level::BattleShrinkStart + ring*duration - level._time;
			if (left > 1+duration) break;
			const float fade = std::clamp((1+duration-left)/duration, 0.f, 1.f);
			const DWORD pulse = DWORD(150 + 55*sinf(left*18));
			const DWORD warning = left <= 1 ? (pulse<<24) | ((pulse/2)<<8) | pulse : DWORD(180*fade)<<24;
			border(level.BattleArea(ring-1), level.BattleArea(ring), warning);
		}
	}
	if (inset > 0)
	{
		border({std::min(0.f,bounds.left),std::min(0.f,bounds.top),
			std::max(level._sx,bounds.right),std::max(level._sy,bounds.bottom)},safe,0xff100c0b);
		border({safe.left-3,safe.top-3,safe.right+3,safe.bottom+3},safe,0xff2453ef);
	}
	g_render->SetMode(RM_WORLD);
}

void WorldView::RenderInternal(const Level &level, const FRECT &world, float angle, GC_Player *cameraPlayer) const
{
	const vec2d center((world.left + world.right) / 2, (world.top + world.bottom) / 2);
	const vec2d rotation(-angle);
	const float halfWidth = (world.right - world.left) / 2;
	const float halfHeight = (world.bottom - world.top) / 2;
	const float spanX = fabsf(rotation.x) * halfWidth + fabsf(rotation.y) * halfHeight;
	const float spanY = fabsf(rotation.y) * halfWidth + fabsf(rotation.x) * halfHeight;
	const FRECT bounds = {center.x - spanX, center.y - spanY, center.x + spanX, center.y + spanY};

	// Trace from the displayed hull, not the camera which looks ahead of the tank.
	const vec2d eye = cameraPlayer && cameraPlayer->GetVehicle()
		? cameraPlayer->GetVehicle()->GetPosPredicted()
		: center;

	const bool night = g_conf.sv_nightmode.Get();
	std::vector<const GC_Light*> lights;
	g_render->SetMode(RM_LIGHT);
	if( night )
	{
		bool lit = false;
		float xmin = std::max(0.0f, bounds.left);
		float ymin = std::max(0.0f, bounds.top);
		float xmax = std::min(level._sx, bounds.right);
		float ymax = std::min(level._sy, bounds.bottom);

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
				if( cameraPlayer && pLight->NeedsLineOfSight() && !level.HasLineOfSight(eye, pLight->GetTraceOrigin()) )
					continue;
				pLight->Shine();
				lit = true;
				if( cameraPlayer && cameraPlayer->GetVehicle() ) lights.push_back(pLight);
			}
		}

		// stencil shadows have hard edges; blurring the light map makes them gradual
		if( lit && g_conf.g_lightshadows.Get() && g_conf.g_lightblur.GetFloat() > 0 )
			g_render->BlurLight(g_conf.g_lightblur.GetFloat());
	}


	const bool stencil = cameraPlayer && g_render->HasStencil();
	const bool masked = stencil && MarkOccludedArea(level, bounds, eye);
	ShadowTest shadowTest = masked ? ShadowTest::Visible : ShadowTest::Disabled;
	auto setShadowTest = [&](ShadowTest test)
	{
		if( masked && shadowTest != test )
		{
			g_render->SetShadowTest(test);
			shadowTest = test;
		}
	};
	auto clipObjects = [&](bool enabled)
	{
		setShadowTest(enabled ? ShadowTest::Visible : ShadowTest::Disabled);
	};
	clipObjects(false);
	g_render->SetMode(RM_WORLD);

	std::vector<RememberedObject> *remembered = nullptr;
	if( cameraPlayer && cameraPlayer->GetVehicle() )
	{
		auto entry = std::find_if(_memory.begin(), _memory.end(), [cameraPlayer](const PlayerMemory &memory)
		{
			return GetRawPtr(memory.player) == cameraPlayer;
		});
		if( entry == _memory.end() )
		{
			_memory.push_back({WrapRawPtr(cameraPlayer), {}});
			entry = std::prev(_memory.end());
		}
		remembered = &entry->objects;
	}
	auto inView = [&](const vec2d &pos)
	{
		const vec2d offset = pos - center;
		return fabsf(Vec2dDot(offset, rotation)) <= halfWidth &&
			fabsf(Vec2dCross(rotation, offset)) <= halfHeight;
	};
	auto canObserve = [&](const vec2d &pos)
	{
		if( !inView(pos) || ((!stencil || masked) && !level.HasLineOfSight(eye, pos)) ) return false;
		if( !night ) return true;
		return std::any_of(lights.begin(), lights.end(), [&](const GC_Light *light)
		{
			return light->Illuminates(pos) &&
				(!g_conf.g_lightshadows.Get() || level.HasLineOfSight(light->GetTraceOrigin(), pos));
		});
	};
	auto intersectsView = [&](const RememberedObject &object)
	{
		const auto &image = g_texman->Get(object.texture);
		const float span = image.pxFrameWidth + image.pxFrameHeight;
		return object.position.x + span >= bounds.left && object.position.x - span <= bounds.right &&
			object.position.y + span >= bounds.top && object.position.y - span <= bounds.bottom;
	};
	auto visibleParts = [&](const RememberedObject &object)
	{
		if( !intersectsView(object) ) return 0u;
		if( stencil && !masked && !night &&
			inView(object.Point(0, 0)) && inView(object.Point(1, 0)) &&
			inView(object.Point(0, 1)) && inView(object.Point(1, 1)) )
			return AllMemoryParts;

		// Track which quarters were inspected. The stencil renders the actual
		// wall boundary, including through the middle of any remembered quarter.
		bool view[3][3];
		for( int y = 0; y < 3; ++y )
		for( int x = 0; x < 3; ++x )
			view[y][x] = canObserve(object.Point(x * 0.5f, y * 0.5f));

		unsigned int parts = 0;
		for( int y = 0; y < 2; ++y )
		for( int x = 0; x < 2; ++x )
			if( view[y][x] && view[y][x+1] && view[y+1][x] && view[y+1][x+1] )
				parts |= 1u << (y * 2 + x);
		return parts;
	};
	if( remembered )
	{
		// In view, recreate the memory from live objects, including an empty spot.
		// An occluded object's destruction or pickup never touches its snapshot.
		remembered->erase(std::remove_if(remembered->begin(), remembered->end(), [&](RememberedObject &object)
		{
			object.parts &= ~visibleParts(object);
			return !object.parts;
		}), remembered->end());
	}

	std::vector<GC_2dSprite*> nightTerrain;
	auto draw = [&](GC_2dSprite *object, int layer)
	{
		assert(!object->IsKilled());
		if( remembered && CanRemember(object, layer) )
		{
			RememberedObject snapshot{object->GetPosPredicted(), object->GetDirection(), object->GetTexture(),
				static_cast<unsigned int>(object->GetCurrentFrame()), layer, object->GetColor(), 0};
			snapshot.parts = visibleParts(snapshot);
			if( snapshot.parts ) remembered->push_back(snapshot);
		}
		const bool terrain = cameraPlayer && IsTerrain(object->GetType());
		if( night && terrain ) nightTerrain.push_back(object);
		if( cameraPlayer && !terrain && (!stencil || layer == Z_VEHICLE_LABEL) )
		{
			const auto *bar = dynamic_cast<GC_IndicatorBar*>(object);
			const vec2d &pos = bar ? bar->GetOwnerPosition() : object->GetPosPredicted();
			if( !level.HasLineOfSight(eye, pos) ) return;
		}
		clipObjects(!terrain);
		if( masked && layer == Z_VEHICLES )
		{
			if( const auto *hull = dynamic_cast<const GC_VehicleVisualDummy*>(object) )
			{
				hull->GC_VehicleBase::Draw();
				if( level.HasLineOfSight(eye, hull->GetPosPredicted()) ) hull->DrawName();
				return;
			}
		}
		object->Draw();
		assert(!object->IsKilled());
	};

	// background texture
	DrawBackground(level, _texBack, bounds);
	if (level.IsBattleRoyale())
	{
		// Never reveal live trails through walls or on unlit terrain. The stencil
		// clips partial marks. Without it, test each tread against the sight ray.
		clipObjects(true);
		DrawBattleTreads(level, bounds, [&](const vec2d &pos)
		{
			return !cameraPlayer || (stencil && !night) || canObserve(pos);
		});
		clipObjects(false);
	}
	if( level.GetEditorMode() && g_conf.ed_drawgrid.Get() )
		DrawBackground(level, _texGrid, bounds);


	int xmin = __max(0, int((bounds.left - CELL_SIZE) / LOCATION_SIZE));
	int ymin = __max(0, int((bounds.top - CELL_SIZE) / LOCATION_SIZE));
	int xmax = __min(level._locationsX - 1, int((bounds.right + CELL_SIZE) / LOCATION_SIZE));
	int ymax = __min(level._locationsY - 1, int((bounds.bottom + CELL_SIZE) / LOCATION_SIZE));

	for( int z = 0; z < Z_COUNT; ++z )
	{
		if( remembered && HasRememberedObjects(z) )
		{
			const SpriteColor tint = night ? 0x80505050 : 0xb0a0a0a0;
			auto drawMemory = [&](ShadowTest test, RenderMode mode)
			{
				bool drawingMemory = false;
				for( const auto &object : *remembered )
				{
					if( object.layer != z || !intersectsView(object) ) continue;
					if( !drawingMemory )
					{
						setShadowTest(test);
						g_render->SetMode(mode);
						drawingMemory = true;
					}
					object.Draw(tint);
				}
				if( drawingMemory ) g_render->SetMode(RM_WORLD);
			};
			if( masked )
				drawMemory(ShadowTest::Occluded, RM_MEMORY);
			else if( !stencil )
				drawMemory(ShadowTest::Disabled, RM_MEMORY);
			if( night && stencil )
				drawMemory(ShadowTest::Visible, RM_MEMORY_UNLIT);
		}
		for( int x = xmin; x <= xmax; ++x )
		for( int y = ymin; y <= ymax; ++y )
		{
			FOREACH(level.z_grids[z].element(x,y), GC_2dSprite, object)
				draw(object, z);
		}
		FOREACH( level.z_globals[z], GC_2dSprite, object )
			draw(object, z);
	}

	if (!cameraPlayer)
	{
		if (level.IsBattleRoyale()) DrawBattleOverlay(level, bounds, nullptr);
		return;
	}
	std::vector<MyLine> markers;
	FOREACH(level.GetList(LIST_vehicles), GC_Vehicle, vehicle)
	{
		if( vehicle->IsKilled() || !vehicle->GetVisual() || !vehicle->GetVisual()->GetVisible() ) continue;
		const auto &hull = *vehicle->GetVisual();
		const vec2d pos = hull.GetPosPredicted();
		if( pos.x < bounds.left - CELL_SIZE || pos.x > bounds.right + CELL_SIZE ||
			pos.y < bounds.top - CELL_SIZE || pos.y > bounds.bottom + CELL_SIZE ) continue;
		if( !stencil && !level.HasLineOfSight(eye, pos) ) continue;

		const vec2d forward = hull.GetDirection();
		const vec2d side(-forward.y, forward.x);
		const float nose = hull.GetHalfLength();
		const float lampOffset = hull.GetHalfWidth() * 0.66f;
		const SpriteColor stop = hull._lv * forward < -5.0f ? 0xffff5252 : 0xffc23930;
		const bool arrow = g_conf.g_tank_heading.Get() &&
			dynamic_cast<GC_PlayerLocal*>(vehicle->GetOwner()) &&
			cameraPlayer == vehicle->GetOwner();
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
			clipObjects(true);
			g_render->SetMode(RM_MEMORY);
			fx::HeadingGlow(tip, forward);
			g_render->SetMode(RM_WORLD);
		}
	}
	clipObjects(true);
	if( !markers.empty() ) g_render->DrawLines(markers.data(), markers.size());
	clipObjects(false);
	if( night )
	{
		// Fill unlit pixels front to back with terrain alone. This keeps the
		// map readable without revealing a tank or its silhouette in the dark.
		g_render->SetMode(RM_NIGHT_TERRAIN);
		for( auto it = nightTerrain.rbegin(); it != nightTerrain.rend(); ++it )
			(*it)->Draw();
		DrawBackground(level, _texBack, bounds, true);
		g_render->SetMode(RM_WORLD);
	}
	if (level.IsBattleRoyale()) DrawBattleOverlay(level, bounds, cameraPlayer);
}


///////////////////////////////////////////////////////////////////////////////
// end of file
