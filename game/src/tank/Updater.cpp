// Updater.cpp

#include "stdafx.h"
#include "Updater.h"

#include "core/debug.h"

#include <winhttp.h>

// stdafx.h defines NONLS, which hides these (kernel32)
extern "C" __declspec(dllimport) int WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, int, LPWSTR, int);
extern "C" __declspec(dllimport) int WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);
#include <atomic>
#include <thread>

namespace
{

const unsigned int CODEPAGE_UTF8 = 65001; // CP_UTF8

enum { CHECK_IDLE, CHECK_RUNNING, CHECK_DONE };
std::atomic<int> g_state(CHECK_IDLE);
UpdateInfo g_update;
bool g_hasUpdate = false;
std::string g_log; // written by the checking thread, printed by the main one (the console is not thread safe)

// "1.52.0" or "v1.52.0" -> {1, 52, 0}; empty for anything else ("dev")
std::vector<int> ParseVersion(const std::string &str)
{
	std::vector<int> result;
	size_t i = (!str.empty() && 'v' == str[0]) ? 1 : 0;
	while( i < str.size() )
	{
		if( !isdigit((unsigned char) str[i]) )
			return std::vector<int>();
		int n = 0;
		while( i < str.size() && isdigit((unsigned char) str[i]) )
			n = n * 10 + (str[i++] - '0');
		result.push_back(n);
		if( i < str.size() && '.' != str[i++] )
			return std::vector<int>();
	}
	return result;
}

void AppendUtf8(std::string &out, unsigned int cp)
{
	if( cp < 0x80 )
		out += (char) cp;
	else if( cp < 0x800 )
	{
		out += (char) (0xc0 | (cp >> 6));
		out += (char) (0x80 | (cp & 0x3f));
	}
	else if( cp < 0xd800 || cp > 0xdfff )
	{
		out += (char) (0xe0 | (cp >> 12));
		out += (char) (0x80 | ((cp >> 6) & 0x3f));
		out += (char) (0x80 | (cp & 0x3f));
	}
	else
		out += '?'; // half of a surrogate pair (emoji): the game's font has no such characters anyway
}

// The string value of the next "key" at or after pos; pos moves past it.
// Enough for the GitHub API answers: no need for a full JSON parser here.
bool JsonString(const std::string &json, const char *key, size_t &pos, std::string &value)
{
	const std::string pattern = std::string("\"") + key + "\"";
	size_t p = json.find(pattern, pos);
	if( std::string::npos == p )
		return false;
	p += pattern.size();
	while( p < json.size() && strchr(" \t\r\n:", json[p]) )
		++p;
	pos = p;
	if( p >= json.size() || '"' != json[p] )
		return false; // null
	value.clear();
	for( ++p; p < json.size() && '"' != json[p]; ++p )
	{
		char c = json[p];
		if( '\\' == c && p + 1 < json.size() )
		{
			switch( c = json[++p] )
			{
			case 'n': value += '\n'; break;
			case 't': value += ' '; break;
			case 'r': case 'b': case 'f': break;
			case 'u':
				if( p + 4 < json.size() )
				{
					AppendUtf8(value, strtoul(json.substr(p + 1, 4).c_str(), NULL, 16));
					p += 4;
				}
				break;
			default: value += c; // \" \\ \/
			}
		}
		else
			value += c;
	}
	pos = p;
	return true;
}

std::string Utf8ToCp1251(const std::string &str)
{
	int n = MultiByteToWideChar(CODEPAGE_UTF8, 0, str.c_str(), (int) str.size(), NULL, 0);
	if( n <= 0 )
		return std::string();
	std::wstring wide(n, L'\0');
	MultiByteToWideChar(CODEPAGE_UTF8, 0, str.c_str(), (int) str.size(), &wide[0], n);
	for( wchar_t &c: wide )
		if( 0x2014 == c || 0x2013 == c ) c = L'-'; // the font has no dashes
		else if( 0x00ab == c || 0x00bb == c || 0x201c == c || 0x201d == c ) c = L'"';
		else if( 0x00d7 == c ) c = L'x'; // 350×350
	int m = WideCharToMultiByte(1251, 0, wide.c_str(), n, NULL, 0, "?", NULL);
	std::string result(m, '\0');
	WideCharToMultiByte(1251, 0, wide.c_str(), n, &result[0], m, "?", NULL);
	return result;
}

// The release notes are the version's part of CHANGELOG.md followed by "## ..." sections for
// the release page (how to install): keep the part before them, without the markdown marks.
std::string NotesText(const std::string &body)
{
	std::string result;
	std::istringstream in(body);
	std::string line;
	while( std::getline(in, line) )
	{
		if( !line.empty() && '\r' == line.back() )
			line.pop_back();
		if( 0 == line.compare(0, 3, "## ") )
			break;
		if( 0 == line.compare(0, 4, "<!--") )
			continue;
		size_t hashes = line.find_first_not_of('#');
		if( hashes > 0 && hashes != std::string::npos && ' ' == line[hashes] )
			line.erase(0, hashes + 1); // "### Сеть" -> "Сеть"
		std::string clean;
		for( size_t i = 0; i < line.size(); ++i )
		{
			if( '`' == line[i] || ('*' == line[i] && i + 1 < line.size() && '*' == line[i + 1] && ++i) )
				continue; // `code`, **bold**
			clean += line[i];
		}
		result += clean;
		result += '\n';
	}
	while( !result.empty() && '\n' == result.back() )
		result.pop_back();
	return result;
}

bool HttpGet(const wchar_t *host, const wchar_t *path, std::string &out)
{
	bool ok = false;
	HINTERNET session = WinHttpOpen(L"tzod-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
	                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if( !session )
		return false;
	WinHttpSetTimeouts(session, 5000, 5000, 10000, 10000);
	HINTERNET connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
	HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path, NULL, WINHTTP_NO_REFERER,
	                                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
	if( request
	    && WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", (DWORD) -1,
	                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
	    && WinHttpReceiveResponse(request, NULL) )
	{
		DWORD status = 0, size = sizeof(status);
		WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
		DWORD avail = 0;
		while( WinHttpQueryDataAvailable(request, &avail) && avail )
		{
			size_t n = out.size();
			out.resize(n + avail);
			DWORD read = 0;
			if( !WinHttpReadData(request, &out[n], avail, &read) )
				break;
			out.resize(n + read);
		}
		ok = (200 == status);
		if( !ok )
			g_log = "update check: HTTP " + std::to_string(status);
	}
	else
	{
		g_log = "update check: no connection, error " + std::to_string(GetLastError());
	}
	if( request ) WinHttpCloseHandle(request);
	if( connect ) WinHttpCloseHandle(connect);
	WinHttpCloseHandle(session);
	return ok;
}

void Check()
{
	const std::vector<int> current = ParseVersion(TZOD_VERSION);
	std::wstring path = L"/repos/" TZOD_REPO L"/releases?per_page=30";
	std::string json;
	if( HttpGet(L"api.github.com", path.c_str(), json) )
	{
		// the releases, newest first; each object has its tag_name before its prerelease flag,
		// assets and body, so the part between two tag_names belongs to one release
		std::vector<size_t> starts;
		for( size_t p = json.find("\"tag_name\""); std::string::npos != p; p = json.find("\"tag_name\"", p + 1) )
			starts.push_back(p);
		starts.push_back(json.size());
		std::vector<int> newest;
		for( size_t i = 0; i + 1 < starts.size(); ++i )
		{
			const std::string part = json.substr(starts[i], starts[i + 1] - starts[i]);
			size_t pos = 0;
			std::string tag, body, url;
			JsonString(part, "tag_name", pos, tag);
			const std::vector<int> version = ParseVersion(tag);
			if( version.empty() || version <= current || std::string::npos != part.find("\"prerelease\": true")
			    || std::string::npos != part.find("\"prerelease\":true") )
				continue;
			if( newest.empty() ) // the first one is the newest
			{
				for( size_t p = 0; JsonString(part, "browser_download_url", p, url); )
					if( url.size() > 4 && 0 == url.compare(url.size() - 4, 4, ".zip") )
					{
						g_update.zipUrl = url;
						break;
					}
				if( g_update.zipUrl.empty() )
					continue; // the package is not uploaded yet
				newest = version;
				g_update.version = tag.substr('v' == tag[0] ? 1 : 0);
				g_update.pageUrl = "https://github.com/" TZOD_REPO "/releases/tag/" + tag;
			}
			pos = 0;
			JsonString(part, "body", pos, body);
			if( !g_update.notes.empty() )
				g_update.notes += "\n\n";
			g_update.notes += "[" + tag.substr('v' == tag[0] ? 1 : 0) + "]\n" + Utf8ToCp1251(NotesText(body));
		}
		g_hasUpdate = !newest.empty();
		g_log = g_hasUpdate ? "update check: version " + g_update.version + " is available" : "update check: no newer version";
	}
	g_state = CHECK_DONE;
}

} // namespace

void Updater::StartCheck()
{
	if( CHECK_IDLE != g_state )
		return;
	if( ParseVersion(TZOD_VERSION).empty() )
	{
		g_state = CHECK_DONE; // a dev build: there is nothing to compare with
		return;
	}
	g_state = CHECK_RUNNING;
	std::thread(Check).detach();
}

bool Updater::IsChecking()
{
	if( CHECK_RUNNING == g_state )
		return true;
	if( !g_log.empty() )
	{
		TRACE("%s", g_log.c_str());
		g_log.clear();
	}
	return false;
}

const UpdateInfo* Updater::GetUpdate()
{
	return (CHECK_DONE == g_state && g_hasUpdate) ? &g_update : NULL;
}

bool Updater::Install(const UpdateInfo &info)
{
	char exe[MAX_PATH];
	GetModuleFileName(NULL, exe, MAX_PATH);
	std::string dir = exe;
	dir.resize(dir.find_last_of("\\/"));
	const std::string script = dir + "\\update.ps1";
	if( INVALID_FILE_ATTRIBUTES == GetFileAttributes(script.c_str()) )
	{
		TRACE("update: no %s", script.c_str());
		return false;
	}
	std::ostringstream cmd;
	cmd << "powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" << script << "\""
	    << " -GamePid " << GetCurrentProcessId()
	    << " -Url \"" << info.zipUrl << "\""
	    << " -Dir \"" << dir << "\"";
	std::string line = cmd.str();
	STARTUPINFO si = { sizeof(si) };
	PROCESS_INFORMATION pi;
	if( !CreateProcess(NULL, &line[0], NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, dir.c_str(), &si, &pi) )
	{
		TRACE("update: could not start powershell (error %u)", GetLastError());
		return false;
	}
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	TRACE("update: installing version %s", info.version.c_str());
	return true;
}

void Updater::OpenPage(const UpdateInfo &info)
{
	ShellExecute(NULL, "open", info.pageUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

// end of file
