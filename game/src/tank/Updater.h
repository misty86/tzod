// Updater.h
// Updates from the GitHub releases of TZOD_REPO: at start the game asks for the releases newer
// than its own TZOD_VERSION (a dev build does not ask) and offers to install them; installing
// runs update.ps1 from the game folder, which waits for the game to quit, replaces the files
// with the release package and starts the game again.

#pragma once

#include <string>

struct UpdateInfo
{
	std::string version; // "1.52.1"
	std::string notes;   // what changed since this build, all newer releases, cp1251 plain text
	std::string zipUrl;  // the package of the newest release
	std::string pageUrl; // its page on GitHub
};

namespace Updater
{
	void StartCheck();              // once per run, in the background; nothing for a dev build
	bool IsChecking();
	const UpdateInfo* GetUpdate();  // after the check: the newest release if it is newer, or NULL
	bool Install(const UpdateInfo &info); // starts update.ps1; the game must quit then
	void OpenPage(const UpdateInfo &info);
}

// end of file
