// VRUpdateCheck.cpp: asks GitHub in the background whether a newer release of the VR mod is out
//
// One HTTPS request to the GitHub API for the latest release, on its own thread so a slow or missing
// connection never holds the game up. Its tag_name is compared with AVP2VR_VERSION; nothing is sent
// but the request itself. The thread keeps cshell.dll loaded until it's done (FreeLibraryAndExitThread),
// so the game quitting mid-request can't leave it running in unloaded code.

#include "VRUpdateCheck.h"

#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#pragma comment(lib, "wininet.lib")

void VRLog(const char *szFormat, ...);

namespace
{
	const char *c_szApiUrl = "https://api.github.com/repos/Bassquake/Aliens-Versus-Predator-2-and-Primal-Hunt-VR/releases/latest";

	// Set by the thread: s_szLatest is written before s_nState
	enum { STATE_IDLE, STATE_RUNNING, STATE_FAILED, STATE_UP_TO_DATE, STATE_NEWER };
	volatile LONG s_nState = STATE_IDLE;
	char s_szLatest[32] = "";

	bool s_bLogged = false;
	bool s_bPopupShown = false;

	// "v0.6.1" -> {0,6,1,0}; anything after the numbers ("-beta") is ignored
	void ParseVersion(const char *sz, int nPart[4])
	{
		nPart[0] = nPart[1] = nPart[2] = nPart[3] = 0;
		while(*sz == 'v' || *sz == 'V' || *sz == ' ')
			sz++;
		for(int i = 0; i < 4 && *sz >= '0' && *sz <= '9'; i++)
		{
			nPart[i] = atoi(sz);
			while(*sz >= '0' && *sz <= '9')
				sz++;
			if(*sz != '.')
				break;
			sz++;
		}
	}

	bool IsNewer(const char *szLatest, const char *szCurrent)
	{
		int a[4], b[4];
		ParseVersion(szLatest, a);
		ParseVersion(szCurrent, b);
		for(int i = 0; i < 4; i++)
		{
			if(a[i] != b[i])
				return a[i] > b[i];
		}
		return false;
	}

	// The value of "tag_name" in the release JSON
	bool FindTag(const char *szJson, char *szOut, int nOut)
	{
		const char *p = strstr(szJson, "\"tag_name\"");
		if(!p) return false;
		p = strchr(p + 10, ':');
		if(!p) return false;
		p = strchr(p, '"');
		if(!p) return false;
		p++;
		int n = 0;
		while(*p && *p != '"' && n < nOut - 1)
			szOut[n++] = *p++;
		szOut[n] = 0;
		return *p == '"' && n > 0;
	}

	bool Fetch(char *szBuf, int nBuf)
	{
		bool bOk = false;
		HINTERNET hNet = InternetOpenA("AVP2VR-UpdateCheck", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
		if(!hNet)
			return false;
		DWORD dwTimeout = 8000;
		InternetSetOptionA(hNet, INTERNET_OPTION_CONNECT_TIMEOUT, &dwTimeout, sizeof(dwTimeout));
		InternetSetOptionA(hNet, INTERNET_OPTION_RECEIVE_TIMEOUT, &dwTimeout, sizeof(dwTimeout));
		InternetSetOptionA(hNet, INTERNET_OPTION_SEND_TIMEOUT, &dwTimeout, sizeof(dwTimeout));

		// GitHub's API wants a User-Agent (set above) and answers JSON
		const char *szHeaders = "Accept: application/vnd.github+json\r\n";
		HINTERNET hUrl = InternetOpenUrlA(hNet, c_szApiUrl, szHeaders, (DWORD)-1,
			INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES |
			INTERNET_FLAG_NO_UI, 0);
		if(hUrl)
		{
			DWORD dwStatus = 0, dwLen = sizeof(dwStatus);
			if(HttpQueryInfoA(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &dwStatus, &dwLen, NULL) &&
				dwStatus == 200)
			{
				int nTotal = 0;
				DWORD dwRead = 0;
				while(nTotal < nBuf - 1 && InternetReadFile(hUrl, szBuf + nTotal, nBuf - 1 - nTotal, &dwRead) && dwRead)
					nTotal += dwRead;
				szBuf[nTotal] = 0;
				bOk = nTotal > 0;
			}
			InternetCloseHandle(hUrl);
		}
		InternetCloseHandle(hNet);
		return bOk;
	}

	DWORD WINAPI CheckThread(LPVOID pModule)
	{
		// The release JSON is a few KB (more with long notes); tag_name comes near the start
		static char s_szJson[64 * 1024];
		char szTag[32];
		LONG nResult = STATE_FAILED;
		if(Fetch(s_szJson, sizeof(s_szJson)) && FindTag(s_szJson, szTag, sizeof(szTag)))
		{
			strcpy(s_szLatest, szTag);
			nResult = IsNewer(szTag, AVP2VR_VERSION) ? STATE_NEWER : STATE_UP_TO_DATE;
		}
		InterlockedExchange(&s_nState, nResult);
		FreeLibraryAndExitThread((HMODULE)pModule, 0);
		return 0;
	}

	// Logs the outcome once, from the game's thread (VRLog isn't thread-safe)
	LONG GetState()
	{
		LONG nState = InterlockedCompareExchange(&s_nState, 0, 0);
		if(!s_bLogged && nState >= STATE_FAILED)
		{
			s_bLogged = true;
			if(nState == STATE_FAILED)
				VRLog("Update check: couldn't reach GitHub (this is version %s)", AVP2VR_VERSION);
			else
				VRLog("Update check: latest release %s, this is %s%s", s_szLatest, AVP2VR_VERSION,
					nState == STATE_NEWER ? " - update available" : "");
		}
		return nState;
	}
}

void VRUpdate_Start()
{
	if(InterlockedCompareExchange(&s_nState, STATE_RUNNING, STATE_IDLE) != STATE_IDLE)
		return;

	// A reference to cshell.dll for the thread, let go as it exits
	HMODULE hModule = NULL;
	if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)&VRUpdate_Start, &hModule))
	{
		InterlockedExchange(&s_nState, STATE_FAILED);
		return;
	}
	HANDLE hThread = CreateThread(NULL, 0, CheckThread, hModule, 0, NULL);
	if(hThread)
		CloseHandle(hThread);
	else
	{
		FreeLibrary(hModule);
		InterlockedExchange(&s_nState, STATE_FAILED);
	}
}

const char* VRUpdate_GetNewVersion()
{
	return GetState() == STATE_NEWER ? s_szLatest : 0;
}

bool VRUpdate_TakePopup()
{
	if(s_bPopupShown || !VRUpdate_GetNewVersion())
		return false;
	s_bPopupShown = true;
	return true;
}
