// ServerFunctions.h

#pragma once

enum ServerFunction
{
	SV_POST_TEXTMESSAGE,  // std::string
	SV_POST_CONTROL,      // ControlBundle -- reliable: one packet; unreliable: the last few again
	SV_POST_PLAYERREADY,  // bool
	SV_POST_ADDBOT,       // BotDesc
	SV_POST_PLAYERINFO,   // PlayerDesc
	SV_POST_RESYNC_DONE,  // int -- the snapshot is loaded; the control packets that follow are fresh
	SV_POST_CHECKSUM,     // WorldChecksum -- compared between peers; a mismatch starts a resync
};



// end of file
