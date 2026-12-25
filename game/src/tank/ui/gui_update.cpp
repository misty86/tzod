// gui_update.cpp

#include "stdafx.h"
#include "gui_update.h"

#include "GuiManager.h"
#include "Text.h"
#include "List.h"
#include "Button.h"
#include "DataSourceAdapters.h"

#include "config/Language.h"

namespace UI
{

UpdateDlg::UpdateDlg(Window *parent, const UpdateInfo &info)
  : Dialog(parent, 512, 400)
  , _info(info)
{
	OnParentSize(parent->GetWidth(), parent->GetHeight());
	Text *title = Text::Create(this, GetWidth() / 2, 16, g_lang.update_title.Get() + " " + info.version, alignTextCT);
	title->SetFont("font_default");
	Text::Create(this, GetWidth() / 2, 44, g_lang.update_installed.Get() + " " TZOD_VERSION, alignTextCT);

	DefaultListBox *notes = DefaultListBox::Create(this);
	notes->Move(20, 68);
	notes->Resize(472, 280);

	// the list does not wrap lines: 6 pixels per character of font_small, minus the scroll bar
	const size_t width = 72;
	std::istringstream in(info.notes);
	std::string line;
	while( std::getline(in, line) )
	{
		const size_t indent = line.compare(0, 2, "- ") ? 0 : 2; // a wrapped list item keeps its indent
		do
		{
			size_t n = line.size();
			if( n > width )
			{
				n = line.rfind(' ', width);
				if( std::string::npos == n || n <= indent )
					n = width;
			}
			notes->GetData()->AddItem(line.substr(0, n));
			line.erase(0, n);
			line.erase(0, line.find_first_not_of(' '));
			if( !line.empty() )
				line.insert(0, indent, ' ');
		} while( !line.empty() );
	}

	Button::Create(this, g_lang.update_install.Get(), 296, 364)->eventClick.bind(&UpdateDlg::OnInstall, this);
	Button::Create(this, g_lang.update_later.Get(), 400, 364)->eventClick.bind(&UpdateDlg::OnLater, this);
}

void UpdateDlg::OnParentSize(float width, float height)
{
	Move((width - GetWidth()) * 0.5f, (height - GetHeight()) * 0.5f);
}

void UpdateDlg::OnInstall()
{
	if( Updater::Install(_info) )
	{
		DestroyWindow(g_env.hMainWnd); // update.ps1 waits for the game to quit
	}
	else
	{
		Updater::OpenPage(_info);
		MessageBox(g_env.hMainWnd, g_lang.update_failed.Get().c_str(), TXT_VERSION, MB_OK | MB_ICONWARNING);
		Close(_resultCancel);
	}
}

void UpdateDlg::OnLater()
{
	Close(_resultCancel);
}

} // end of namespace UI

// end of file
