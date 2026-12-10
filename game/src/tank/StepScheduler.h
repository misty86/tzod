// StepScheduler.h
//
// When the world steps. Every frame of the screen it sends the local players' input ahead (the
// input delay), takes the frames that came and steps the world by them, at sv_fps in a network
// game and by the frame time in a single player game.
//
// In a network game the server sends frames by its own clock (network/TankServer.cpp), so the
// client keeps a small playout buffer, catches up after a stall and adjusts the input delay to
// the connection. None of this is part of the world: it is not saved and it survives a snapshot.

#pragma once

#include "network/ControlPacket.h"

class Level;

class StepScheduler
{
public:
	StepScheduler();

	void Reset(); // a new game: no frames, the input delay from cl_latency

	float FilterDt(float dt); // cl_dtwindow: the average of the last frame times

	// sends input and steps the world as many times as the time and the frames allow
	void Run(Level &level, float dt);

	// the input delay, in frames (control packets kept in flight)
	int  GetNetLatency() const { return _netLatency; }
	void SetNetLatency(int latency); // tells the player
	void RaiseNetLatency(int latency, unsigned int roundTripMs); // at the start of a game, silently
	void RestoreNetLatency(int latency) { _netLatency = latency; } // after loading a snapshot

	// once a second the server reports how many of our packets were ahead of its frames
	void OnReserveReport(int reserve);

	float GetTimeBuffer() const { return _timeBuffer; }

private:
	void AutoLatency(float dt);

	std::deque<float> _dt;
	int   _steps;
	float _timeBuffer;
	int   _ctrlSentCount;
	bool  _playoutWait; // network: ran out of frames; steps again once PLAYOUT_FRAMES have come

	// automatic cl_latency, driven by the server's reserve reports (CL_POST_LEADING)
	int   _netLatency;         // control packets kept in flight; cl_latency is only the starting value
	int   _autoLatencyGood;    // reports in a row with a spare packet
	float _autoLatencyHold;    // cooldown after a change, s
	float _autoLatencyNoLower; // after a raise: the delay just left was too short, do not return to it soon
	float _autoLatencyCatchUp; // we were far behind the server recently (a stall), s

	// the local players' input goes to the server, or straight back in a single player game
	class AbstractClient
	{
		std::deque<ControlPacketVector> _cpv;
	public:
		void Reset() {_cpv.clear();}
		bool Recv(ControlPacketVector &result);
		void Send(std::vector<VehicleState> &ctrl
#ifdef NETWORK_DEBUG
		          , DWORD cs, int frame
#endif
		         );
		float GetBoost() const;
	} _abstractClient;
};

///////////////////////////////////////////////////////////////////////////////
// end of file
