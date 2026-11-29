// Peer.cpp

#include "stdafx.h"

#include "Peer.h"

#include "core/debug.h"
#include "core/Application.h"

///////////////////////////////////////////////////////////////////////////////

Peer::Peer(SOCKET s)
  : _in(false)
  , _out(true)
  , _socket(s)
  , _sentRecent(0)
  , _paused(false)
  , _readyToSend(true)
  , _closed(false)
  , _disconnected(false)
  , _sendError(0)
{
	if( _socket.SetEvents(FD_READ|FD_WRITE|FD_CONNECT|FD_CLOSE) )
	{
		TRACE("peer: ERROR - Unable to select event (%u)", WSAGetLastError());
		_socket.Close();
		throw std::runtime_error("peer: Unable to select event");
	}
	_socket.SetCallback(CreateDelegate(&Peer::OnSocketEvent, this));
}

Peer::~Peer()
{
	if( !_closed )
		Close();
}

void Peer::Close()
{
	// Close may be called from inside one of our own handlers; from now on nothing is dispatched
	if( !_closed )
	{
		_closed = true;
		_socket.Close();
		while( !_pendingCalls.empty() )
			_pendingCalls.pop();
	}
}

int Peer::Connect(const sockaddr_in *addr)
{
	assert(INVALID_SOCKET != _socket);
	if( !connect(_socket, (sockaddr *) addr, sizeof(sockaddr_in)) )
	{
		return 0; // connected immediately
	}
	if( WSAEWOULDBLOCK != WSAGetLastError() )
	{
		TRACE("peer: error %d; WSAEWOULDBLOCK expected!", WSAGetLastError());
		return WSAGetLastError();
	}
	return 0;
}

void Peer::Disconnect(int err)
{
	// eventDisconnect fires once; the owner usually releases the peer from it
	if( _closed || _disconnected )
		return;
	_disconnected = true;
	_pendingCalls = std::queue<PendingRemoteCall>();
	assert(eventDisconnect);
	INVOKE(eventDisconnect) (this, err);
}

void Peer::Post(int func, const Variant &arg)
{
	if( _closed || _disconnected )
		return;

	_out.EntityBegin();
	_out & func;
	_out & const_cast<Variant &>(arg);
	_out.EntityEnd();

	if( _readyToSend )
	{
		TrySend();
	}
}

void Peer::RegisterHandler(int func, Variant::TypeId argType, HandlerProc handler)
{
	assert(0 == _handlers.count(func));
	_handlers[func].argType = argType;
	_handlers[func].handler = handler;
}

void Peer::OnSocketEvent()
{
	SafePtr<Peer> holder(this); // handlers may release the last reference to this peer

	if( _closed || _disconnected )
		return;

	if( _sendError )
	{
		// a send failed inside Post; reported from here so that the owner never sees
		// a disconnect in the middle of its own loop over peers
		TRACE("peer: network error %u", _sendError);
		Disconnect(_sendError);
		return;
	}

	WSANETWORKEVENTS ne = {0};
	if( _socket.EnumNetworkEvents(&ne) )
	{
		TRACE("peer: EnumNetworkEvents error 0x%08x", WSAGetLastError());
		Disconnect(WSAGetLastError());
		return;
	}

	if( ne.lNetworkEvents & FD_CONNECT )
	{
		if( ne.iErrorCode[FD_CONNECT_BIT] )
		{
			Disconnect(ne.iErrorCode[FD_CONNECT_BIT]);
			return;
		}
	}

	// read before handling FD_CLOSE: the remote side may have sent its last messages right before closing
	if( ne.lNetworkEvents & (FD_READ | FD_CLOSE) )
	{
		if( (ne.lNetworkEvents & FD_READ) && ne.iErrorCode[FD_READ_BIT] )
		{
			TRACE("peer: read error 0x%08x", ne.iErrorCode[FD_READ_BIT]);
			Disconnect(ne.iErrorCode[FD_READ_BIT]);
			return;
		}

		int result = _in.Recv(_socket);
		if( DataStream::RECV_ERROR == result )
		{
			TRACE("peer: unexpected error 0x%08x", WSAGetLastError());
			Disconnect(WSAGetLastError() ? WSAGetLastError() : -1);
			return;
		}
		if( DataStream::RECV_CLOSED == result && !(ne.lNetworkEvents & FD_CLOSE) )
		{
			TRACE("peer: connection closed by remote side");
			Disconnect(0);
			return;
		}

		while( !_closed && !_disconnected && _in.EntityProbe() )
		{
			_in.EntityBegin();
			int func = -1;
			_in & func;
			HandlersMap::const_iterator it = _handlers.find(func);
			if( _handlers.end() == it || _in.HasError() )
			{
				TRACE("peer: invalid function code %d", func);
				Disconnect(-1);
				return;
			}
			PendingRemoteCall pc;
			pc.handler = it->second.handler;
			pc.arg.ChangeType(it->second.argType);
			_in & pc.arg;
			_in.EntityEnd();
			if( _in.HasError() )
			{
				TRACE("peer: malformed data received");
				Disconnect(-1);
				return;
			}
			_pendingCalls.push(pc);
		}
		if( _in.HasError() )
		{
			TRACE("peer: malformed data received");
			Disconnect(-1);
			return;
		}

		if( !_paused )
		{
			ProcessInput();
		}
		if( _closed || _disconnected )
			return;

		if( ne.lNetworkEvents & FD_CLOSE )
		{
			TRACE("peer: connection closed by remote side (%d)", ne.iErrorCode[FD_CLOSE_BIT]);
			Disconnect(ne.iErrorCode[FD_CLOSE_BIT]);
			return;
		}
	}

	if( ne.lNetworkEvents & FD_WRITE )
	{
		if( ne.iErrorCode[FD_WRITE_BIT] )
		{
			TRACE("peer: write error 0x%08x", ne.iErrorCode[FD_WRITE_BIT]);
			Disconnect(ne.iErrorCode[FD_WRITE_BIT]);
			return;
		}
		_readyToSend = true;
		if( !_out.IsEmpty() )
		{
			TrySend();
		}
	}
}

void Peer::ProcessInput()
{
	SafePtr<Peer> holder(this); // a handler may release the last reference to this peer
	while( !_pendingCalls.empty() && !_paused && !_closed && !_disconnected )
	{
		PendingRemoteCall pc(_pendingCalls.front());
		_pendingCalls.pop();

		INVOKE(pc.handler) (this, -1, pc.arg);
	}
}

bool Peer::TrySend()
{
	assert(_readyToSend);
	size_t sent = 0;
	int err = _out.Send(_socket, &sent);
	_sentRecent += sent;
	if( err )
	{
		if( WSAEWOULDBLOCK == err )
		{
			_readyToSend = false; // FD_WRITE will tell when the socket is writable again
		}
		else if( !_sendError )
		{
			_sendError = err;
			_socket.Signal(); // reported from OnSocketEvent
			return false;
		}
	}
	return true;
}

void Peer::Pause()
{
	assert(!_paused);
	_paused = true;
}

void Peer::Resume()
{
	if( _paused )
	{
		_paused = false;
		ProcessInput();
	}
}

// end of file
