// Socket.h

#pragma once


class Socket
{
public:
	explicit Socket(SOCKET s = INVALID_SOCKET);
	~Socket();

	enum { OK, Error, Aborted };

	int EnumNetworkEvents(LPWSANETWORKEVENTS lpNetworkEvents);

	int SetEvents(long lNetworkEvents);  // return zero if the operation was successful
	int Close();

	void SetCallback(Delegate<void()> callback);
	void Signal(); // makes the callback run on the next main loop iteration

	operator SOCKET () const { return _socket; }
	void Attach(SOCKET s);

private:
	SOCKET   _socket;
	WSAEVENT _event;
	bool     _hasCallback;
};

///////////////////////////////////////////////////////////////////////////////
// end of file
