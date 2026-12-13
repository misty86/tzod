#pragma once

#include "video/TextureManager.h"

// Team zero is free-for-all. Each numbered team reserves one skin until
// its last member leaves. Rebuild from the current lobby on each edit.
class TeamSkins
{
	std::vector<string_t> _names;
	std::map<int, string_t> _teams;

public:
	TeamSkins()
	{
		g_texman->GetTextureNames(_names, "skin/", true);
	}

	std::vector<string_t> Choices(int team) const
	{
		if( !team ) return _names;
		auto current = _teams.find(team);
		if( current != _teams.end() ) return {current->second};
		auto free = _names;
		for( const auto &entry : _teams )
			free.erase(std::remove(free.begin(), free.end(), entry.second), free.end());
		return free;
	}

	string_t Reserve(int team, const string_t &requested)
	{
		if( !team ) return requested;
		auto choices = Choices(team);
		if( choices.empty() ) return {};
		const bool available = std::find(choices.begin(), choices.end(), requested) != choices.end();
		return _teams[team] = available ? requested : choices.front();
	}
};
