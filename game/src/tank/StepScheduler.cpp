// StepScheduler.cpp

#include "stdafx.h"
#include "StepScheduler.h"

#include "Level.h"

#include "core/debug.h"
#include "core/Profiler.h"

#include "config/Config.h"
#include "config/Language.h"

#include "network/TankClient.h"
#include "network/Peer.h"

#include "ui/GuiManager.h"
#include "ui/gui_desktop.h"
#include "ui/gui.h"

///////////////////////////////////////////////////////////////////////////////

static CounterBase counterSteps("Steps", "Steps");
static CounterBase counterDrops("Drops", "Frame drops");
static CounterBase counterTimeBuffer("TimeBuf", "Time buffer");
static CounterBase counterDt("dt", "dt, ms");
static CounterBase counterBytesPending("BytesPending", "bytes pending");
static CounterBase counterCtrlSent("CtrlSent", "Ctrl packets sent");
static CounterBase counterBytesSent("BytesSent", "Bytes sent");

///////////////////////////////////////////////////////////////////////////////

StepScheduler::StepScheduler()
  : _steps(0)
  , _timeBuffer(0)
  , _ctrlSentCount(0)
  , _playoutWait(true)
  , _netLatency(0)
  , _autoLatencyGood(0)
  , _autoLatencyHold(0)
  , _autoLatencyNoLower(0)
  , _autoLatencyCatchUp(0)
{
}

void StepScheduler::Reset()
{
	_ctrlSentCount = 0;
	_playoutWait = true;
	_timeBuffer = 0;
	_netLatency = __max(0, g_conf.cl_latency.GetInt());
	_autoLatencyGood = 0;
	_autoLatencyHold = 0;
	_autoLatencyNoLower = 0;
	_autoLatencyCatchUp = 0;
	_abstractClient.Reset();
}

float StepScheduler::FilterDt(float dt)
{
	if( g_conf.cl_dtwindow.GetInt() > 1 )
	{
		_dt.push_back(dt);
		while( (signed) _dt.size() > g_conf.cl_dtwindow.GetInt() )
		{
			_dt.pop_front();
		}

		dt = 0;
		for( std::deque<float>::const_iterator it = _dt.begin(); it != _dt.end(); ++it )
		{
			dt += (*it);
		}
		dt /= (float) _dt.size();
	}
	return dt;
}

void StepScheduler::Run(Level &level, float dt)
{
	float dt_fixed = g_client ? 1.0f / g_conf.sv_fps.GetFloat() : dt;

	int ctrlSent = 0;
	// a delay is only needed to hide the network round trip; a replay steps many frames per call
	static const int REPLAY_STEPS = 100;
	bool replay = g_client && g_client->IsReplay();
	int latency = g_client ? (replay ? REPLAY_STEPS : _netLatency) : 0;
	while( !level._frozen && _ctrlSentCount <= latency )
	{
		std::vector<VehicleState> ctrl;
		level.ReadLocalControls(ctrl, dt_fixed);

		_abstractClient.Send(ctrl
#ifdef NETWORK_DEBUG
			, level._checksum, level._frame
#endif
		);
		++_ctrlSentCount;
		++ctrlSent;
	}


	_timeBuffer += dt * _abstractClient.GetBoost();
	float bufmax = (g_conf.cl_latency.GetFloat()*0+1 + 1) / g_conf.sv_fps.GetFloat();
	counterDrops.Push(_timeBuffer - bufmax);

	if( _timeBuffer > bufmax )
	{
		_timeBuffer = bufmax;
	}

	if( replay )
	{
		_timeBuffer = dt_fixed * REPLAY_STEPS;
		_playoutWait = false;
	}

	counterTimeBuffer.Push(_timeBuffer);
	counterDt.Push(dt);

	NetworkStats stats = {0};
	if( g_client ) g_client->GetStatistics(&stats);
	counterBytesPending.Push((float) stats.bytesPending);

	assert(_ctrlSentCount > 0);

	// The server sends frames by its own clock. Stepping each one the moment it comes would
	// follow every wobble of the network and of the host's main loop, so a client that ran out
	// of frames waits until a couple are queued and then steps by its own clock again.
	static const size_t PLAYOUT_FRAMES = 2;
	if( g_client && _playoutWait )
	{
		if( g_client->GetFramesQueued() >= PLAYOUT_FRAMES )
			_playoutWait = false;
		else
			_timeBuffer = __min(_timeBuffer, 0.0f); // no burst of steps afterwards
	}

	if( !(g_client && _playoutWait) && _timeBuffer + dt_fixed / 2 > 0 )
	{
		do
		{
			ControlPacketVector cpv;
			if( _abstractClient.Recv(cpv) )
			{
				++_steps;
				_ctrlSentCount -= 1;
				_timeBuffer    -= dt_fixed;
				level.Step(cpv, dt_fixed);
			}
			else
			{
				if( g_client )
				{
					_playoutWait = true;
					_timeBuffer = __min(_timeBuffer, 0.0f);
				}
				break;
			}
		} while( _timeBuffer > 0 && _ctrlSentCount > 0 && !level._limitHit );
	}

	if( g_client )
	{
		g_client->GetStatistics(&stats);
		AutoLatency(dt);
	}

	counterSteps.Push((float) _steps);
	counterCtrlSent.Push((float) ctrlSent);
	_steps = 0;

	if( g_client )
	{
		counterBytesSent.Push((float) g_client->_peer->GetSentRecent());
	}
}

// Adjusts the input delay (the number of control packets kept in flight) to the connection.
// The server sends frames by its clock and repeats the previous packet of a player whose packet
// is late, so a short delay costs only corrections of our own tank. Once a second the server
// reports how many of our packets were ahead of its frames at the worst moment.
void StepScheduler::AutoLatency(float dt)
{
	_autoLatencyHold -= dt;
	_autoLatencyNoLower -= dt;
	_autoLatencyCatchUp -= dt;
	// after a stall of our own (a hang, a dragged window) we are far behind the server and our
	// packets come late until we catch up; a longer delay would not have helped
	if( g_client->GetFramesQueued() > (size_t) __max(6, g_conf.sv_fps.GetInt() / 5) ) // 200 ms behind
		_autoLatencyCatchUp = 2.0f;
}

void StepScheduler::OnReserveReport(int reserve)
{
	if( !g_conf.cl_autolatency.Get() || !g_client || !g_client->_gameStarted || g_client->IsReplay() )
		return;

	int latency = _netLatency;
	int maxLatency = __max(1, g_conf.sv_fps.GetInt()); // one second of input delay at most

	if( g_client->GetFramesQueued() > (size_t) __max(6, g_conf.sv_fps.GetInt() / 5) ) // 200 ms behind
		_autoLatencyCatchUp = 2.0f; // the report may come right after our own stall, before Run sees it

	if( reserve < 0 )
	{
		_autoLatencyGood = 0;
		if( _autoLatencyHold <= 0 && _autoLatencyCatchUp <= 0 && latency < maxLatency )
		{
			TRACE("cl: some of our packets came too late");
			SetNetLatency(latency + 1);
			_autoLatencyHold = 1.0f;     // the next report must already see the new delay
			// lowering every few seconds and raising again made a late packet every 10-15 s;
			// the shorter delay has just proved too short, keep the spare frame for a while
			_autoLatencyNoLower = 30.0f;
		}
	}
	else if( reserve >= 2 )
	{
		// two spare packets all the time: one of them is enough
		if( ++_autoLatencyGood >= 5 && _autoLatencyHold <= 0 && _autoLatencyNoLower <= 0 && latency > 0 )
		{
			SetNetLatency(latency - 1);
			_autoLatencyHold = 5.0f;
			_autoLatencyGood = 0;
		}
	}
	else
	{
		_autoLatencyGood = 0;
	}
}

void StepScheduler::SetNetLatency(int latency)
{
	TRACE("cl: input delay %d -> %d frames", _netLatency, latency);
	_netLatency = latency; // not saved: the next game and the single player game start from cl_latency
	if( g_gui )
	{
		char buf[128];
		sprintf_s(buf, g_lang.net_msg_auto_latency.Get().c_str(), latency);
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(buf);
	}
}

void StepScheduler::RaiseNetLatency(int latency, unsigned int roundTripMs)
{
	if( latency > _netLatency )
	{
		TRACE("cl: input delay %d -> %d frames (round trip %u ms)", _netLatency, latency, roundTripMs);
		_netLatency = latency;
	}
}

///////////////////////////////////////////////////////////////////////////////

void StepScheduler::AbstractClient::Send(std::vector<VehicleState> &ctrl
#ifdef NETWORK_DEBUG
		  , DWORD cs, int frame
#endif
		  )
{
	if( g_client )
	{
		assert(1 == ctrl.size());
		ControlPacket cp;
		cp.fromvs(ctrl[0]);
#ifdef NETWORK_DEBUG
		cp.checksum = cs;
		cp.frame = frame;
#endif
		g_client->SendControl(cp);
	}
	else
	{
		_cpv.push_back(ControlPacketVector());
		_cpv.back().resize(ctrl.size());
		for( size_t i = 0; i < ctrl.size(); ++i )
		{
			_cpv.back()[i].fromvs(ctrl[i]);
		}
	}
}

bool StepScheduler::AbstractClient::Recv(ControlPacketVector &result)
{
	if( g_client )
	{
		return g_client->RecvControl(result);
	}
	if( !_cpv.empty() )
	{
		result.swap(_cpv.front());
		_cpv.pop_front();
		return true;
	}
	return false;
}

float StepScheduler::AbstractClient::GetBoost() const
{
	// The server does not wait for anybody, so a client that fell behind (a stall, a slower
	// clock) catches up by stepping faster until about three frames are left in the queue.
	if( g_client )
	{
		size_t queued = g_client->GetFramesQueued();
		if( queued > 3 )
			return __min(4.0f, 1.0f + (float) (queued - 3) * 0.1f);
	}
	return g_conf.cl_boost.GetFloat();
}

///////////////////////////////////////////////////////////////////////////////
// end of file
