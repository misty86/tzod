// ClientFunctions.h

#pragma once

enum ClientFunction
{
	CL_POST_TEXTMESSAGE,   // std::string
	CL_POST_ERRORMESSAGE,  // std::string
	CL_POST_GAMEINFO,      // GameInfo
	CL_POST_SETID,         // unsigned short
	CL_POST_PLAYERQUIT,    // unsigned short
	CL_POST_CONTROL,       // FrameBundle -- reliable: one frame; unreliable: the last few again
	CL_POST_PLAYER_READY,  // PlayerReady
	CL_POST_STARTGAME,     // bool -- dummy
	CL_POST_ADDBOT,        // BotDesc
	CL_POST_PLAYERINFO,    // PlayerDescEx
	CL_POST_LEADING,       // float -- once a second: the fewest of your packets ahead of the frames sent (-1 - some came too late)
	CL_POST_YOUARELAST,    // not used any more
	CL_POST_PLAYERLEFT,    // unsigned short -- a player left the running game; his slot stays
	CL_POST_PLAYERBACK,    // unsigned short -- the player has returned
	CL_POST_SNAPSHOT_REQUEST, // int -- to the host's own client: save the level for a resync
	CL_POST_SNAPSHOT_CHUNK,   // SnapshotChunk
	CL_POST_RESYNC,        // int -- the snapshot is complete: load it and continue from there
	CL_POST_BALANCE,       // BalanceList -- the host's gameplay balance; applied between frames
	CL_POST_EVENT,         // EventStamp -- the next message changes the game: apply it before that frame
	CL_POST_RESTART,       // MapRestart -- reload the original map without leaving the server
};


// end of file
