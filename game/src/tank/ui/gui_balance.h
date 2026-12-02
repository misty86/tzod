// gui_balance.h

#pragma once

#include "Base.h"
#include "Dialog.h"

namespace UI
{

// F9: the gameplay balance (Balance.h). In a network game only the host can change it.
class BalanceDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceDefault, List> DefaultListBox;
	DefaultListBox *_list;
	Edit           *_value;
	Text           *_status;
	Text           *_desc;   // what the selected parameter does
	float           _timeRefresh;

public:
	BalanceDlg(Window *parent);
	virtual ~BalanceDlg();

protected:
	void OnSelect(int index);
	void OnApply();
	void OnDefaults();
	void OnClose();
	void Refresh();
	virtual bool OnRawChar(int c);
	virtual void OnTimeStep(float dt);
};

} // end of namespace UI

// end of file
