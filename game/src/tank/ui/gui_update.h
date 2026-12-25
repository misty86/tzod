// gui_update.h

#pragma once

#include "Base.h"
#include "Dialog.h"

#include "Updater.h"

namespace UI
{

// A newer release is out (Updater.h): what changed, and a button that installs it.
class UpdateDlg : public Dialog
{
	typedef ListAdapter<ListDataSourceDefault, List> DefaultListBox;
	UpdateInfo _info;

public:
	UpdateDlg(Window *parent, const UpdateInfo &info);
	virtual void OnParentSize(float width, float height);

protected:
	void OnInstall();
	void OnLater();
};

} // end of namespace UI

// end of file
