// Application.cpp

#include "stdafx.h"
#include "Application.h"
#include "debug.h"

#include "network/init.h"


AppBase::AppBase()
  : _inModalTick(false)
{
}

AppBase::~AppBase()
{
}

void AppBase::InitNetwork()
{
	if( !_netHelper )
	{
		_netHelper = WrapRawPtr(new NetworkInitHelper());
	}
}

int AppBase::Run()
{
	timeBeginPeriod(1); // precise Sleep/timeouts for the frame limiter
	if( Pre() )
	{
		for(;;)
		{
			MSG msg;
			while( PeekMessage(&msg, NULL, 0, 0, PM_REMOVE) )
			{
				if( WM_QUIT == msg.message )
				{
					Post();
					timeEndPeriod(1);
					return msg.wParam;
				}
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}

			ProcessHandles();
			if( DWORD timeout = GetIdleTimeout() )
			{
				// sleep until the next frame is due, waking up for window messages and network events
				MsgWaitForMultipleObjects(_handles.size(), _handles.empty() ? NULL : &_handles[0],
					FALSE, timeout, QS_ALLINPUT);
			}
			else
			{
				Idle();
			}
		}
	}
	Post();
	timeEndPeriod(1);
	return -1;
}

void AppBase::ProcessHandles()
{
	// a bounded number of rounds so that a flood of network events cannot starve the frame
	for( int round = 0; round < 64 && !_handles.empty(); ++round )
	{
		DWORD result = WaitForMultipleObjects(_handles.size(), &_handles[0], FALSE, 0);
		if( result >= WAIT_OBJECT_0 + _handles.size() )
		{
			if( WAIT_FAILED == result )
				TRACE("WaitForMultipleObjects failed: %u", GetLastError());
			break; // timeout, failure or abandoned mutex
		}
		// process signaled object
		INVOKE(_callbacks[result - WAIT_OBJECT_0]) ();
	}
}

void AppBase::ModalTick()
{
	if( _inModalTick )
		return; // something inside the frame ran a message loop of its own
	_inModalTick = true;
	ProcessHandles();
	if( 0 == GetIdleTimeout() )
		Idle();
	_inModalTick = false;
}

void AppBase::RegisterHandle(HANDLE h, Delegate<void()> callback)
{
	assert(_handles.size() < MAXIMUM_WAIT_OBJECTS);
	_handles.push_back(h);
	_callbacks.push_back(callback);
	assert(_handles.size() == _callbacks.size());
}

void AppBase::UnregisterHandle(HANDLE h)
{
	std::vector<HANDLE>::iterator it = std::find(_handles.begin(), _handles.end(), h);
	assert(_handles.end() != it);
	_callbacks.erase(_callbacks.begin() + (it - _handles.begin()));
	_handles.erase(it);
}

// end of file
