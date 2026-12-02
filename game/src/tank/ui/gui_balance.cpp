// gui_balance.cpp

#include "stdafx.h"
#include "gui_balance.h"
#include "GuiManager.h"

#include "Text.h"
#include "List.h"
#include "Button.h"
#include "Edit.h"
#include "DataSourceAdapters.h"

#include "config/Language.h"
#include "network/TankClient.h"
#include "network/TankServer.h"

#include "functions.h"

namespace UI
{

// A change goes where the game takes its balance from: the network host decides for everybody
// (the change comes back to this machine between frames, see TankServer::ChangeBalance),
// a client cannot change it, a local game applies it at once.
static bool ChangeBalance(const std::string &name, float value)
{
	if( g_server )
	{
		g_server->ChangeBalance(name, value);
		return true;
	}
	if( g_client )
		return false;
	SetBalance(name, value);
	SaveBalance(FILE_BALANCE);
	return true;
}

BalanceDlg::BalanceDlg(Window *parent)
  : Dialog(parent, 480, 512)
  , _timeRefresh(0)
{
	PauseGame(true); // the keys typed here would also drive the tank
	SetEasyMove(true);

	Text *title = Text::Create(this, GetWidth() / 2, 16, g_lang.balance_title.Get(), alignTextCT);
	title->SetFont("font_default");

	_list = DefaultListBox::Create(this);
	_list->Move(20, 56);
	_list->Resize(440, 330);
	_list->SetTabPos(1, 300);
	_list->eventChangeCurSel.bind(&BalanceDlg::OnSelect, this);

	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	for( size_t i = 0; i < count; ++i )
		_list->GetData()->AddItem(vars[i].name, i);

	_desc = Text::Create(this, 20, 395, "", alignTextLT);

	Text::Create(this, 20, 425, g_lang.balance_value.Get(), alignTextLT);
	_value = Edit::Create(this, 120, 422, 120);

	Button *apply = Button::Create(this, g_lang.balance_apply.Get(), 260, 418);
	apply->eventClick.bind(&BalanceDlg::OnApply, this);
	Button *defaults = Button::Create(this, g_lang.balance_defaults.Get(), 260, 452);
	defaults->eventClick.bind(&BalanceDlg::OnDefaults, this);
	Button::Create(this, g_lang.balance_close.Get(), 370, 452)->eventClick.bind(&BalanceDlg::OnClose, this);

	_status = Text::Create(this, GetWidth() / 2, 38, "", alignTextCT);
	if( g_client && !g_server )
	{
		// the host's values are shown, but they are not ours to change
		_status->SetText(g_lang.balance_host_only.Get());
		_value->SetEnabled(false);
		apply->SetEnabled(false);
		defaults->SetEnabled(false);
	}

	Refresh();
	_list->SetCurSel(0, true);
	GetManager()->SetFocusWnd(_value);
	SetTimeStep(true);
}

BalanceDlg::~BalanceDlg()
{
	PauseGame(false);
}

void BalanceDlg::Refresh()
{
	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	for( size_t i = 0; i < count; ++i )
	{
		char buf[32];
		_snprintf_s(buf, _TRUNCATE, *vars[i].value == vars[i].def ? "%g" : "%g  *", *vars[i].value); // * marks a changed value
		_list->GetData()->SetItemText((int) i, 1, buf);
	}
}

void BalanceDlg::OnTimeStep(float dt)
{
	// in a network game the values change when the host's message is applied, a few frames later
	_timeRefresh += dt;
	if( _timeRefresh > 0.25f )
	{
		_timeRefresh = 0;
		Refresh();
	}
}

void BalanceDlg::OnSelect(int index)
{
	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	if( index >= 0 && (size_t) index < count )
	{
		char buf[32];
		_snprintf_s(buf, _TRUNCATE, "%g", *vars[index].value);
		_value->SetText(buf);
		_desc->SetText(vars[index].desc);
	}
}

void BalanceDlg::OnApply()
{
	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	int index = _list->GetCurSel();
	if( index < 0 || (size_t) index >= count )
		return;

	float value = _value->GetFloat();
	if( !_finite(value) )
		return;
	if( ChangeBalance(vars[index].name, value) )
		Refresh();
}

void BalanceDlg::OnDefaults()
{
	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	for( size_t i = 0; i < count; ++i )
	{
		if( *vars[i].value != vars[i].def )
			ChangeBalance(vars[i].name, vars[i].def);
	}
	Refresh();
	OnSelect(_list->GetCurSel());
}

void BalanceDlg::OnClose()
{
	Close(_resultCancel);
}

bool BalanceDlg::OnRawChar(int c)
{
	if( VK_RETURN == c )
	{
		OnApply();
		return true;
	}
	return Dialog::OnRawChar(c);
}

} // end of namespace UI

// end of file
