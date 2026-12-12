// ControlPacket.h

#pragma once

#include "Variant.h"

// forward declarations
struct VehicleState
{
	union
	{
		struct
		{
			bool _bState_RotateLeft;
			bool _bState_RotateRight;
		};
		float _fBodyAngle;
	};
	union
	{
		struct
		{
			bool _bState_TowerLeft;
			bool _bState_TowerRight;
			bool _bState_TowerCenter;
		};
		float _fTowerAngle;
	};
	union
	{
		struct
		{
			bool _bState_MoveForward : 1;
			bool _bState_MoveBack    : 1;
			bool _bExplicitBody      : 1;
			bool _bState_Fire        : 1;
			bool _bState_AllowDrop   : 1;
			bool _bLight             : 1;
			bool _bExplicitTower     : 1;
			bool _bState_SelfDestruct : 1;
		};
		BYTE flags;
	};
};

///////////////////////////////////////////////////////////////////////////////

const unsigned int STATE_MOVEFORWARD   = 0x0001;
const unsigned int STATE_MOVEBACK      = 0x0002;
const unsigned int STATE_ROTATELEFT    = 0x0004;
const unsigned int STATE_ROTATERIGHT   = 0x0008;
const unsigned int STATE_FIRE          = 0x0010;
const unsigned int STATE_ALLOWDROP     = 0x0020;
const unsigned int STATE_TOWERLEFT     = 0x0040;
const unsigned int STATE_TOWERRIGHT    = 0x0080;
const unsigned int STATE_TOWERCENTER   = 0x0100;
const unsigned int STATE_ENABLELIGHT   = 0x0200;
const unsigned int STATE_SELFDESTRUCT  = 0x0400;

const unsigned int MODE_EXPLICITTOWER  = 0x1000;
const unsigned int MODE_EXPLICITBODY   = 0x2000;
const unsigned int MODE_BODY_HINT_CW   = 0x4000;
const unsigned int MODE_BODY_HINT_CCW  = 0x8000;


#pragma pack(push)
#pragma pack(2)
struct ControlPacket
{
	WORD  wControlState;
	unsigned short weap;  // angle, if explicit
	unsigned short body;  // angle, if explicit
#ifdef NETWORK_DEBUG
	DWORD checksum;
	unsigned int frame;
#endif
	//--------------------------
	ControlPacket();
	//--------------------------
	void fromvs(const VehicleState &vs);
	void tovs(VehicleState &vs) const;
};
#pragma pack(pop)

typedef std::vector<ControlPacket> ControlPacketVector;

VARIANT_DECLARE_TYPE(ControlPacket);
VARIANT_DECLARE_TYPE(ControlPacketVector);

///////////////////////////////////////////////////////////////////////////////
// UDP lockstep. Every control packet and every frame goes twice: reliably (as in the TCP version)
// and in the unreliable bundles that repeat the last few, so one lost datagram costs nothing.
// Sequence numbers start from 0 at the start of the game and after every resync (the epoch).

// client -> server: the control packets seq..seq+n-1 (the n-th packet is for frame n)
struct ControlBundle
{
	int epoch;
	unsigned int seq;
	ControlPacketVector packets;
};

// server -> client: one frame
struct FrameMsg
{
	int epoch;
	unsigned int index;
	unsigned int eventsBefore; // how many stamped events were sent before this frame (see EventStamp)
	ControlPacketVector ctrl;
};
typedef std::vector<FrameMsg> FrameBundle;

// precedes a message that changes the game: it is applied right before frame 'frame'
struct EventStamp
{
	unsigned int frame;
	bool counted;              // counted in FrameMsg::eventsBefore (sent to every player)
};

// client -> server: the world before frame 'frame' (Level::GetChecksum)
struct WorldChecksum
{
	int epoch;
	unsigned int frame;
	DWORD value;
};

VARIANT_DECLARE_TYPE(WorldChecksum);
VARIANT_DECLARE_TYPE(ControlBundle);
VARIANT_DECLARE_TYPE(FrameMsg);
VARIANT_DECLARE_TYPE(FrameBundle);
VARIANT_DECLARE_TYPE(EventStamp);

// end of file
