// gui_maplist.h

#pragma once

#include "List.h"

namespace UI
{
///////////////////////////////////////////////////////////////////////////////

class ListDataSourceMaps : public ListDataSourceDefault
{
	std::set<string_t> _roundMaps;

public:
	ListDataSourceMaps();
	bool HasRoundSettings(int index) const;
};


///////////////////////////////////////////////////////////////////////////////
} // end of namespace UI

// end of file
