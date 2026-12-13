// WorldView.h
//
// Draws the world as the cameras of the local players see it: the light map of the night mode,
// the background and the sprites of every layer. Only reads the world.

#pragma once

class Level;
class GC_Player;

class WorldView
{
public:
	WorldView();
	void Render(const Level &level) const;

private:
	// viewers: positions of the players looking at the picture (night mode line of sight), or NULL
	void RenderInternal(const Level &level, const FRECT &world, const std::vector<vec2d> *viewers,
		const GC_Player *cameraPlayer = nullptr) const;
	bool IsVisibleFrom(const Level &level, const std::vector<vec2d> &viewers, const vec2d &target) const;
	void DrawBackground(const Level &level, size_t tex) const;

	size_t _texBack;
	size_t _texGrid;
};

extern WorldView *g_worldView; // made after the textures are loaded (Main.cpp)

///////////////////////////////////////////////////////////////////////////////
// end of file
