// gui_network.h

#pragma once

#include "Base.h"
#include "Dialog.h"

// forward declarations
class LobbyClient;

namespace UI
{
///////////////////////////////////////////////////////////////////////////////

// creates g_server for the map (file name without extension); shows a message box and returns false on error
bool StartHostedGame(const string_t &mapName, int fragLimit, int timeLimit, int roundWins,
	int svFps, bool nightMode, const SafePtr<LobbyClient> &announcer);

// forward declarations
class ListDataSourceMaps;

class CreateServerDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceMaps, List> MapListBox;
	typedef ListAdapter<ListDataSourceDefault, ComboBox> DefaultComboBox;

	MapListBox *_maps;
	CheckBox  *_nightMode;
	Edit      *_gameSpeed;
	Edit      *_fragLimit;
	Edit      *_timeLimit;
	Text      *_fragLimitLabel;
	Text      *_timeLimitLabel;
	Text      *_noLimitsLabel;
	Text      *_roundWinsLabel;
	Edit      *_roundWins;
	Edit      *_svFps;
//	Edit      *_svLatency;

	DefaultComboBox *_lobbyList;
	CheckBox  *_lobbyEnable;
	Button    *_lobbyAdd;

public:
	CreateServerDlg(Window *parent);
	virtual ~CreateServerDlg();

protected:
	void OnOK();
	void OnCancel();
	void OnLobbyEnable();
	void OnSelectMap(int index);
	virtual void OnCloseChild(int result);
};

///////////////////////////////////////////////////////////////////////////////

class ConnectDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceDefault, List> DefaultListBox;
	DefaultListBox *_status;
	Button *_btnOK;
	Edit   *_name;
	bool    _auto;
	bool    _bound; // g_client events point to this dialog

public:
	ConnectDlg(Window *parent, const char *autoConnect);
	virtual ~ConnectDlg();

protected:
	void OnOK();
	void OnCancel();
	void Unbind();
	virtual bool OnRawChar(int c);

	void OnConnected();
	void OnError(const std::string &msg);
	void OnMessage(const std::string &msg);
};

///////////////////////////////////////////////////////////////////////////////

class InternetDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceDefault, List> DefaultListBox;
	DefaultListBox *_servers;
	Button *_btnRefresh;
	Button *_btnConnect;
	Edit   *_name;
	Text   *_status;

public:
	InternetDlg(Window *parent);
	virtual ~InternetDlg();

protected:
	void OnRefresh();
	void OnConnect();
	void OnCancel();
	void OnSelectServer(int idx);

	void OnCloseChild(int result);

	void OnLobbyError(const std::string &msg);
	void OnLobbyList(const std::vector<std::string> &result);

	void Error(const char *msg);

	SafePtr<LobbyClient> _client;
};

///////////////////////////////////////////////////////////////////////////////

class WaitingForPlayersDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceDefault, List> DefaultListBox;
	DefaultListBox *_players;
	DefaultListBox *_bots;
	Console        *_chat;
	Button         *_btnOK;
	Button         *_btnProfile;
	std::unique_ptr<UI::ConsoleBuffer>  _buf;

	static const size_t _maxPings = 5;
	std::vector<DWORD> _pings;
	bool _autoReadySent;
	std::set<unsigned short> _readyIds; // survives the list rebuilds in OnPlayersUpdate

public:
	WaitingForPlayersDlg(Window *parent);
	virtual ~WaitingForPlayersDlg();

protected:
	// GUI event handlers
	void OnCloseProfileDlg(int result);
	void OnChangeProfileClick();
	void OnAddBotClick();
	void AddCmdLineBots();
	void OnAddBotClose(int result);
	void OnOK();
	void OnCancel();
	virtual bool OnRawChar(int c);
	void OnSendMessage(const string_t &msg);

	// client event handlers
	void OnError(const std::string &msg);
	void OnMessage(const std::string &msg);
	void OnPlayerReady(unsigned short id, bool ready);
	void OnPlayersUpdate();
	void OnStartGame();
};

///////////////////////////////////////////////////////////////////////////////
} // end of namespace UI

// end of file
