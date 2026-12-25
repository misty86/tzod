// crate.cpp

#include "stdafx.h"
#include "crate.h"
#include "Level.h"
#include "fs/SaveFile.h"
#include "Sound.h"

#include "particles.h"
#include "Effects.h"
#include "config/Config.h"
#include "functions.h"


IMPLEMENT_SELF_REGISTRATION(GC_Crate)
{
	ED_ACTOR("crate", "obj_crate", 0, CELL_SIZE, CELL_SIZE, CELL_SIZE/2, 0);
	return true;
}

GC_Crate::GC_Crate(float x, float y)
{
	GC_RigidBodyDynamic::MoveTo(vec2d(x, y));
	SetZ(Z_WALLS);
	SetTexture("crate01");
	AlignToTexture();
	MarkDrivingNodes(1);

	_Mx = _My = _Mw = 0;
	_Nx = _Ny = 400;
	_Nw = 40;

	_inv_m = 5.0f;
	_inv_i = _inv_m*12.0f / (GetSpriteWidth()*GetSpriteWidth()+GetSpriteHeight()*GetSpriteHeight());

	SetHealth(30, 30);
}

GC_Crate::GC_Crate(FromFile)
  : GC_RigidBodyDynamic(FromFile())
{
}

GC_Crate::~GC_Crate()
{
}

void GC_Crate::MarkDrivingNodes(int delta)
{
	// Leave room for the tracks beside the crate, even when it rotates.
	auto &field = g_level->_field;
	const float clearance = GetRadius() + CELL_SIZE * 0.5f;
	const vec2d p = GetPos();
	const int left = std::max(0, int(ceilf((p.x-clearance)/CELL_SIZE)));
	const int top = std::max(0, int(ceilf((p.y-clearance)/CELL_SIZE)));
	const int right = std::min(field.GetX()-1, int(floorf((p.x+clearance)/CELL_SIZE)));
	const int bottom = std::min(field.GetY()-1, int(floorf((p.y+clearance)/CELL_SIZE)));
	for (int y = top; y <= bottom; ++y)
	for (int x = left; x <= right; ++x)
	{
		auto &count = field(x,y)._crateCount;
		assert(delta > 0 || count > 0);
		count += delta;
	}
}

void GC_Crate::MoveTo(const vec2d &pos)
{
	const bool moved = !IsKilled() && (pos.x != GetPos().x || pos.y != GetPos().y);
	if (moved) MarkDrivingNodes(-1);
	GC_RigidBodyDynamic::MoveTo(pos);
	if (moved) MarkDrivingNodes(1);
}

void GC_Crate::Kill()
{
	MarkDrivingNodes(-1);
	GC_RigidBodyDynamic::Kill();
}

void GC_Crate::Serialize(SaveFile &f)
{
	GC_RigidBodyDynamic::Serialize(f);
	if (f.loading() && !IsKilled()) MarkDrivingNodes(1);
}

void GC_Crate::OnDestroy()
{
	fx::WallDestroy(GetPos(), GetRadius(), false);
	GC_RigidBodyDynamic::OnDestroy();
}


// end of file
