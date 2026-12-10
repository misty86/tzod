// Application.h

#pragma once

#include "core/SafePtr.h"

class NetworkInitHelper;

class AppBase : public RefCounted
{
public:
	AppBase();
	virtual ~AppBase();

	int Run();

	// one pass of the main loop without the window messages: network events, then a frame if it
	// is due. Moving or resizing the window and the system menu run their own message loop in
	// Windows; the window procedure calls this from a timer meanwhile, so the game and the network
	// game go on (ui/Interface.cpp, WndProc)
	void ModalTick();

	void RegisterHandle(HANDLE h, Delegate<void()> callback);
	void UnregisterHandle(HANDLE h);

	void InitNetwork();


	virtual bool Pre()  = 0;
	virtual void Idle() = 0;
	virtual void Post() = 0;

	// milliseconds to wait before the next Idle() call; 0 runs it right away
	virtual DWORD GetIdleTimeout() { return 0; }

private:
	void ProcessHandles();
	bool _inModalTick;

	std::vector<HANDLE> _handles;
	std::vector<Delegate<void()> > _callbacks;
	SafePtr<NetworkInitHelper> _netHelper;
};

// end of file
