// WorldView.h
//
// Draws the world as the cameras of the local players see it: the light map of the night mode,
// the background and the sprites of every layer. Only reads the world.

#pragma once

#include "core/SafePtr.h"

class Level;
class GC_Player;

class WorldView
{
public:
	WorldView();
	~WorldView();
	void Render(const Level &level) const;

private:
	struct RememberedObject
	{
		vec2d position;
		vec2d direction;
		size_t texture;
		unsigned int frame;
		int layer;
		SpriteColor color;
		unsigned int parts;

		vec2d Point(float x, float y) const;
		void Draw(SpriteColor tint) const;
	};
	struct PlayerMemory
	{
		SafePtr<GC_Player> player;
		std::vector<RememberedObject> objects;
	};

	void RenderInternal(const Level &level, const FRECT &world, float angle, GC_Player *cameraPlayer) const;
	void DrawBackground(const Level &level, size_t tex, const FRECT &bounds, bool unlit = false) const;

	size_t _texBack;
	size_t _texGrid;
	mutable std::vector<PlayerMemory> _memory;
	mutable unsigned int _explorationRevision = 0;
};

extern WorldView *g_worldView; // made after the textures are loaded (Main.cpp)

///////////////////////////////////////////////////////////////////////////////
// end of file
