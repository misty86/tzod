// CommonTypes.cpp

#include "stdafx.h"
#include "CommonTypes.h"

VARIANT_IMPLEMENT_TYPE(PlayerReady) RAW;

VARIANT_IMPLEMENT_TYPE(GameInfo) RAW;

VARIANT_IMPLEMENT_TYPE(PlayerDesc)
{
	return s
		& value.nick
		& value.skin
		& value.cls
		& value.team;
}

VARIANT_IMPLEMENT_TYPE(PlayerDescEx)
{
	return s & value.pd & value.id;
}

VARIANT_IMPLEMENT_TYPE(BotDesc)
{
	return s & value.pd & value.level;
}

VARIANT_IMPLEMENT_TYPE(BalanceEntry)
{
	return s & value.name & value.value;
}

VARIANT_IMPLEMENT_TYPE(BalanceList) STD_VECTOR;

VARIANT_IMPLEMENT_TYPE(MapRestart)
{
	unsigned short count = (unsigned short)value.slots.size();
	s & value.epoch & value.seed & value.balance & count;
	value.slots.resize(count);
	for( auto &slot : value.slots )
		s & slot.player & slot.botLevel & slot.absent;
	return s;
}

VARIANT_IMPLEMENT_TYPE(SnapshotChunk)
{
	unsigned short size = (unsigned short) value.data.size();
	s & size;
	value.data.resize(size);
	if( size )
		s.Serialize(&value.data[0], size);
	return s;
}

// end of file
