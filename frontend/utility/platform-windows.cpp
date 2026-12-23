/******************************************************************************
    Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "platform.hpp"
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>

#include <OBSApp.hpp>

#include <util/windows/ComPtr.hpp>
#include <util/windows/WinHandle.hpp>
#include <util/windows/win-version.h>

#include <Dwmapi.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace std;

extern bool portable_mode;
extern int GetConfigPath(char *path, size_t size, const char *name);

static inline bool check_path(const char *data, const char *path, string &output)
{
	ostringstream str;
	str << path << data;
	output = str.str();

	blog(LOG_DEBUG, "Attempted path: %s", output.c_str());

	return os_file_exists(output.c_str());
}

bool GetDataFilePath(const char *data, string &output)
{
	if (check_path(data, "data/obs-studio/", output)) {
		return true;
	}

	return check_path(data, OBS_DATA_PATH "/obs-studio/", output);
}

string GetDefaultVideoSavePath()
{
	wchar_t path_utf16[MAX_PATH];
	char path_utf8[MAX_PATH] = {};

	SHGetFolderPathW(NULL, CSIDL_MYVIDEO, NULL, SHGFP_TYPE_CURRENT, path_utf16);

	os_wcs_to_utf8(path_utf16, wcslen(path_utf16), path_utf8, MAX_PATH);
	return string(path_utf8);
}

static vector<string> GetUserPreferredLocales()
{
	vector<string> result;

	ULONG num, length = 0;
	if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num, nullptr, &length)) {
		return result;
	}

	vector<wchar_t> buffer(length);
	if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num, &buffer.front(), &length)) {
		return result;
	}

	result.reserve(num);
	auto start = begin(buffer);
	auto end_ = end(buffer);
	decltype(start) separator;
	while ((separator = find(start, end_, 0)) != end_) {
		if (result.size() == num) {
			break;
		}

		char conv[MAX_PATH] = {};
		os_wcs_to_utf8(&*start, separator - start, conv, MAX_PATH);

		result.emplace_back(conv);

		start = separator + 1;
	}

	return result;
}

vector<string> GetPreferredLocales()
{
	vector<string> windows_locales = GetUserPreferredLocales();
	auto obs_locales = GetLocaleNames();
	auto windows_to_obs = [&obs_locales](string windows) {
		string lang_match;

		for (auto &locale_pair : obs_locales) {
			auto &locale = locale_pair.first;
			if (locale == windows.substr(0, locale.size())) {
				return locale;
			}

			if (lang_match.size()) {
				continue;
			}

			if (locale.substr(0, 2) == windows.substr(0, 2)) {
				lang_match = locale;
			}
		}

		return lang_match;
	};

	vector<string> result;
	result.reserve(obs_locales.size());

	for (const string &locale : windows_locales) {
		string match = windows_to_obs(locale);
		if (!match.size()) {
			continue;
		}

		if (find(begin(result), end(result), match) != end(result)) {
			continue;
		}

		result.emplace_back(match);
	}

	return result;
}

uint32_t GetWindowsVersion()
{
	static uint32_t ver = 0;

	if (ver == 0) {
		struct win_version_info ver_info;

		get_win_ver(&ver_info);
		ver = (ver_info.major << 8) | ver_info.minor;
	}

	return ver;
}

uint32_t GetWindowsBuild()
{
	static uint32_t build = 0;

	if (build == 0) {
		struct win_version_info ver_info;

		get_win_ver(&ver_info);
		build = ver_info.build;
	}

	return build;
}

bool IsAlwaysOnTop(QWidget *window)
{
	DWORD exStyle = GetWindowLong((HWND)window->winId(), GWL_EXSTYLE);
	return (exStyle & WS_EX_TOPMOST) != 0;
}

void SetAlwaysOnTop(QWidget *window, bool enable)
{
	HWND hwnd = (HWND)window->winId();
	SetWindowPos(hwnd, enable ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void SetProcessPriority(const char *priority)
{
	if (!priority) {
		return;
	}

	if (strcmp(priority, "High") == 0) {
		SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
	} else if (strcmp(priority, "AboveNormal") == 0) {
		SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
	} else if (strcmp(priority, "Normal") == 0) {
		SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
	} else if (strcmp(priority, "BelowNormal") == 0) {
		SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
	} else if (strcmp(priority, "Idle") == 0) {
		SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
	}
}

void SetWin32DropStyle(QWidget *window)
{
	HWND hwnd = (HWND)window->winId();
	LONG_PTR ex_style = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
	ex_style |= WS_EX_ACCEPTFILES;
	SetWindowLongPtr(hwnd, GWL_EXSTYLE, ex_style);
}

bool SetDisplayAffinitySupported(void)
{
	static bool checked = false;
	static bool supported;

	/* this has to be version gated as setting WDA_EXCLUDEFROMCAPTURE on
	   older Windows builds behaves like WDA_MONITOR (black box) */

	if (!checked) {
		if (GetWindowsVersion() > 0x0A00 || GetWindowsVersion() == 0x0A00 && GetWindowsBuild() >= 19041) {
			supported = true;
		} else {
			supported = false;
		}

		checked = true;
	}

	return supported;
}

bool DisableAudioDucking(bool disable)
{
	ComPtr<IMMDeviceEnumerator> devEmum;
	ComPtr<IMMDevice> device;
	ComPtr<IAudioSessionManager2> sessionManager2;
	ComPtr<IAudioSessionControl> sessionControl;
	ComPtr<IAudioSessionControl2> sessionControl2;

	HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
					  __uuidof(IMMDeviceEnumerator), (void **)&devEmum);
	if (FAILED(result)) {
		return false;
	}

	result = devEmum->GetDefaultAudioEndpoint(eRender, eConsole, &device);
	if (FAILED(result)) {
		return false;
	}

	result = device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
				  (void **)&sessionManager2);
	if (FAILED(result)) {
		return false;
	}

	result = sessionManager2->GetAudioSessionControl(nullptr, 0, &sessionControl);
	if (FAILED(result)) {
		return false;
	}

	result = sessionControl->QueryInterface(&sessionControl2);
	if (FAILED(result)) {
		return false;
	}

	result = sessionControl2->SetDuckingPreference(disable);
	return SUCCEEDED(result);
}

struct RunOnceMutexData {
	WinHandle handle;

	inline RunOnceMutexData(HANDLE h) : handle(h) {}
};

RunOnceMutex::RunOnceMutex(RunOnceMutex &&rom)
{
	delete data;
	data = rom.data;
	rom.data = nullptr;
}

RunOnceMutex::~RunOnceMutex()
{
	delete data;
}

RunOnceMutex &RunOnceMutex::operator=(RunOnceMutex &&rom)
{
	delete data;
	data = rom.data;
	rom.data = nullptr;
	return *this;
}

RunOnceMutex CheckIfAlreadyRunning(bool &already_running)
{
	string name;

	if (!portable_mode) {
		name = "OBSStudioCore";
	} else {
		char path[500];
		char absPath[512];
		*path = 0;
		*absPath = 0;
		GetAppConfigPath(path, sizeof(path), "");
		os_get_abs_path(path, absPath, sizeof(absPath));
		name = "OBSStudioPortable";
		name += absPath;
	}

	BPtr<wchar_t> wname;
	os_utf8_to_wcs_ptr(name.c_str(), name.size(), &wname);

	if (wname) {
		wchar_t *temp = wname;
		while (*temp) {
			if (!iswalnum(*temp)) {
				*temp = L'_';
			}
			temp++;
		}
	}

	HANDLE h = OpenMutexW(SYNCHRONIZE, false, wname.Get());
	already_running = !!h;

	if (!already_running) {
		h = CreateMutexW(nullptr, false, wname.Get());
	}

	RunOnceMutex rom(h ? new RunOnceMutexData(h) : nullptr);
	return rom;
}

struct MonitorData {
	const wchar_t *id;
	MONITORINFOEX info;
	bool found;
};

static BOOL CALLBACK GetMonitorCallback(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
	MonitorData *data = (MonitorData *)param;

	if (GetMonitorInfoW(monitor, &data->info)) {
		if (wcscmp(data->info.szDevice, data->id) == 0) {
			data->found = true;
			return false;
		}
	}

	return true;
}

/* Based on https://www.winehq.org/pipermail/wine-devel/2008-September/069387.html */
typedef const char *(CDECL *WINEGETVERSION)(void);
bool IsRunningOnWine()
{
	WINEGETVERSION func;
	HMODULE nt;

	nt = GetModuleHandleW(L"ntdll");
	if (!nt) {
		return false;
	}

	func = (WINEGETVERSION)GetProcAddress(nt, "wine_get_version");
	if (func) {
		blog(LOG_WARNING, "Running on Wine version \"%s\"", func());
		return true;
	}

	return false;
}

HWND hwnd;
void TaskbarOverlayInit()
{
	hwnd = (HWND)App()->GetMainWindow()->winId();
}

void TaskbarOverlaySetStatus(TaskbarOverlayStatus status)
{
	ITaskbarList4 *taskbarIcon;
	auto hr = CoCreateInstance(CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbarIcon));

	if (FAILED(hr)) {
		taskbarIcon->Release();
		return;
	}

	hr = taskbarIcon->HrInit();

	if (FAILED(hr)) {
		taskbarIcon->Release();
		return;
	}

	QIcon qicon;
	switch (status) {
	case TaskbarOverlayStatusActive:
		qicon = QIcon::fromTheme("obs-active", QIcon(":/res/images/active.png"));
		break;
	case TaskbarOverlayStatusPaused:
		qicon = QIcon::fromTheme("obs-paused", QIcon(":/res/images/paused.png"));
		break;
	case TaskbarOverlayStatusInactive:
		taskbarIcon->SetOverlayIcon(hwnd, nullptr, nullptr);
		taskbarIcon->Release();
		return;
	}

	HICON hicon = nullptr;
	if (!qicon.isNull()) {
		Q_GUI_EXPORT HICON qt_pixmapToWinHICON(const QPixmap &p);
		hicon = qt_pixmapToWinHICON(qicon.pixmap(GetSystemMetrics(SM_CXSMICON)));
		if (!hicon) {
			return;
		}
	}

	taskbarIcon->SetOverlayIcon(hwnd, hicon, nullptr);
	DestroyIcon(hicon);
	taskbarIcon->Release();
}

bool HighContrastEnabled()
{
	HIGHCONTRAST hc = {};
	hc.cbSize = sizeof(HIGHCONTRAST);

	if (SystemParametersInfo(SPI_GETHIGHCONTRAST, hc.cbSize, &hc, 0)) {
		return hc.dwFlags & HCF_HIGHCONTRASTON;
	}

	return false;
}


static DWORD_PTR GetTargetCpuMaskWindows(int mode, DWORD_PTR sysMask)
{
	if (mode < 1 || mode > 4) return sysMask;
	DWORD len = 0;
	GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
	if (len == 0) return sysMask;
	std::vector<uint8_t> buf(len);
	auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data());
	if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &len)) return sysMask;
	DWORD_PTR allMask = 0, physMask = 0, pCoreMask = 0, eCoreMask = 0;
	BYTE maxEff = 0;
	for (DWORD off = 0; off < len; ) {
		auto *cur = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
		if (cur->Relationship == RelationProcessorCore && cur->Processor.GroupCount > 0 && cur->Processor.GroupMask[0].Group == 0 && cur->Processor.EfficiencyClass > maxEff)
			maxEff = cur->Processor.EfficiencyClass;
		off += cur->Size;
	}
	for (DWORD off = 0; off < len; ) {
		auto *cur = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
		if (cur->Relationship == RelationProcessorCore && cur->Processor.GroupCount > 0 && cur->Processor.GroupMask[0].Group == 0) {
			KAFFINITY m = cur->Processor.GroupMask[0].Mask;
			if (m != 0) {
				allMask |= m; physMask |= (m & (~m + 1));
				if (maxEff > 0) { if (cur->Processor.EfficiencyClass == maxEff) pCoreMask |= m; else eCoreMask |= m; }
			}
		}
		off += cur->Size;
	}
	DWORD_PTR res = sysMask;
	if (mode == 1 && physMask != 0) res = physMask;
	else if (mode == 2 && (allMask & ~physMask) != 0) res = (allMask & ~physMask);
	else if (mode == 3 && pCoreMask != 0) res = pCoreMask;
	else if (mode == 4 && eCoreMask != 0) res = eCoreMask;
	return res ? res : sysMask;
}

void SetCpuThreadMode(int mode)
{
	DWORD_PTR procMask = 0, sysMask = 0;
	if (GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask))
		SetProcessAffinityMask(GetCurrentProcess(), GetTargetCpuMaskWindows(mode, sysMask));
}

static void ApplyStartupVramEnvWin()
{
	wchar_t appData[MAX_PATH] = {0};
	if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) == 0) return;
	std::wstring bd = std::wstring(appData) + L"\\obs-studio\\basic\\profiles";
	WIN32_FIND_DATAW fd{};
	HANDLE hFind = FindFirstFileW((bd + L"\\*").c_str(), &fd);
	if (hFind == INVALID_HANDLE_VALUE) return;
	uint32_t limitMB = 0;
	do {
		if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
			std::wstring ini = bd + L"\\" + fd.cFileName + L"\\basic.ini";
			FILE *f = _wfopen(ini.c_str(), L"r");
			if (!f) continue;
			char line[512];
			while (fgets(line, sizeof(line), f)) {
				if (strncmp(line, "VRAMLimitMB=", 12) == 0) {
					uint32_t v = (uint32_t)strtoul(line + 12, nullptr, 10);
					if (v > 0 && (limitMB == 0 || v < limitMB)) limitMB = v;
				}
			}
			fclose(f);
		}
	} while (FindNextFileW(hFind, &fd));
	FindClose(hFind);
	bool offloadToRam = false;
	for (const wchar_t *fn : {L"\\obs-studio\\user.ini", L"\\obs-studio\\global.ini"}) if (FILE *gf = _wfopen((std::wstring(appData) + fn).c_str(), L"r")) { char ln[256]; while (fgets(ln, sizeof(ln), gf)) if (strncmp(ln, "EncodetronOffloadToRam=true", 27) == 0) offloadToRam = true; fclose(gf); }
	if (offloadToRam) { limitMB = 0; SetEnvironmentVariableW(L"ENCODETRON_VRAM_LIMIT_MB", nullptr); }
	if (offloadToRam || (limitMB > 0 && limitMB <= 256)) {
		SetEnvironmentVariableW(L"QT_QUICK_BACKEND", L"software");
		if (offloadToRam || limitMB <= 192) { SetEnvironmentVariableW(L"QT_OPENGL", L"software"); SetEnvironmentVariableW(L"QSG_RHI_BACKEND", L"software"); if (!offloadToRam) SetEnvironmentVariableW(L"ENCODETRON_VRAM_LIMIT_MB", L"1"); }
	}
}

void ApplyStartupCpuIsolation(int argc, char *argv[])
{
	ApplyStartupVramEnvWin();
	(void)argc; (void)argv;
	std::vector<std::wstring> paths;
	wchar_t exePath[MAX_PATH] = {0};
	if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
		std::wstring dir(exePath); size_t pos = dir.find_last_of(L"\\/");
		if (pos != std::wstring::npos) paths.push_back(dir.substr(0, pos) + L"\\..\\..\\config\\obs-studio\\global.ini");
	}
	wchar_t appData[MAX_PATH] = {0};
	if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) > 0) paths.push_back(std::wstring(appData) + L"\\obs-studio\\global.ini");
	int mode = 0;
	for (const auto &p : paths) {
		FILE *f = _wfopen(p.c_str(), L"r");
		if (!f) continue;
		char line[512]; bool inGeneral = false;
		while (fgets(line, sizeof(line), f)) {
			if (line[0] == '[') { inGeneral = (strncmp(line, "[General]", 9) == 0); continue; }
			if (inGeneral && strncmp(line, "CpuThreadMode=", 14) == 0) { mode = atoi(line + 14); break; }
		}
		fclose(f);
		if (mode >= 1 && mode <= 4) break;
	}
	if (mode >= 1 && mode <= 4) SetCpuThreadMode(mode);
}

bool LaunchProgramOnOppositeCores(const std::string &program, const std::string &args, int encodetronThreadMode, uint32_t programVramLimitMB, bool programVramSpillover)
{
	if (program.empty()) return false;
	int targetMode = (encodetronThreadMode == 1) ? 2 : ((encodetronThreadMode == 2) ? 1 : ((encodetronThreadMode == 3) ? 4 : ((encodetronThreadMode == 4) ? 3 : 0)));
	DWORD_PTR procMask = 0, sysMask = 0;
	DWORD_PTR targetMask = GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask) ? GetTargetCpuMaskWindows(targetMode, sysMask) : 0;
	std::string fullCmd = "\"" + program + "\"" + (args.empty() ? "" : " " + args);
	int wlen = MultiByteToWideChar(CP_UTF8, 0, fullCmd.c_str(), -1, nullptr, 0);
	if (wlen <= 0) return false;
	std::vector<wchar_t> wcmd(wlen);
	MultiByteToWideChar(CP_UTF8, 0, fullCmd.c_str(), -1, wcmd.data(), wlen);
	SetEnvironmentVariableA("ENCODETRON_VRAM_LIMIT_MB", nullptr);
	SetEnvironmentVariableA("QT_QUICK_BACKEND", nullptr);
	SetEnvironmentVariableA("QSG_RHI_BACKEND", nullptr);
	SetEnvironmentVariableA("QT_OPENGL", nullptr);
	SetEnvironmentVariableA("ENCODETRON_PROGRAM_VRAM_SPILLOVER", (programVramLimitMB > 0 && programVramSpillover) ? "1" : "0");
	if (programVramLimitMB > 0) {
		std::string mbStr = std::to_string(programVramLimitMB);
		std::string dxvkCfg = "dxgi.maxDeviceMemory = " + mbStr + (programVramSpillover ? "" : "; dxgi.maxSharedMemory = 0");
		SetEnvironmentVariableA("DXVK_CONFIG", dxvkCfg.c_str());
		if (!programVramSpillover) SetEnvironmentVariableA("MESA_OVERRIDE_VRAM_SIZE", mbStr.c_str());
		char la[MAX_PATH]={0};if(GetEnvironmentVariableA("LOCALAPPDATA",la,MAX_PATH)>0){std::string ed=std::string(la)+"\\Encodetron";CreateDirectoryA(ed.c_str(),0);if(FILE *ef=fopen((ed+"\\encodetron_vram.conf").c_str(),"w")){fprintf(ef,"%u %d\n",programVramLimitMB,programVramSpillover?1:0);fclose(ef);}}
		wchar_t exeP[MAX_PATH]={0};GetModuleFileNameW(0,exeP,MAX_PATH);std::wstring dir(exeP);dir=dir.substr(0,dir.find_last_of(L"\\/"));SetEnvironmentVariableW(L"VK_ADD_IMPLICIT_LAYER_PATH",dir.c_str());HANDLE hf=CreateFileW((dir+L"\\encodetron_vram.json").c_str(),GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0);if(hf!=INVALID_HANDLE_VALUE){const char *js="{\"file_format_version\":\"1.0.0\",\"layer\":{\"name\":\"VK_LAYER_ENCODETRON_vram_limit\",\"type\":\"GLOBAL\",\"library_path\":\".\\\\VkLayer_encodetron_vram.dll\",\"api_version\":\"1.3.0\",\"implementation_version\":\"1\",\"description\":\"Encodetron VRAM Cap\",\"disable_environment\":{\"DISABLE_ENCODETRON_VRAM\":\"1\"},\"functions\":{\"vkGetInstanceProcAddr\":\"my_gipa\",\"vkGetDeviceProcAddr\":\"my_gdpa\"}}}";DWORD bw=0;WriteFile(hf,js,(DWORD)strlen(js),&bw,0);CloseHandle(hf);}
		SetEnvironmentVariableA("__GL_VidMemLimit", mbStr.c_str());
		SetEnvironmentVariableA("ENCODETRON_PROGRAM_VRAM_LIMIT_MB", mbStr.c_str());
	}
	STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
	if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) return false;
	if (targetMask != 0) SetProcessAffinityMask(pi.hProcess, targetMask);
	if(programVramLimitMB>0){wchar_t ep[MAX_PATH]={0};GetModuleFileNameW(0,ep,MAX_PATH);std::wstring dp(ep);dp=dp.substr(0,dp.find_last_of(L"\\/"))+L"\\encodetron_dx_vram.dll";size_t sz=(dp.size()+1)*sizeof(wchar_t);void *rm=VirtualAllocEx(pi.hProcess,0,sz,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);if(rm&&WriteProcessMemory(pi.hProcess,rm,dp.c_str(),sz,0)){HANDLE rt=CreateRemoteThread(pi.hProcess,0,0,(LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"LoadLibraryW"),rm,0,0);if(rt){WaitForSingleObject(rt,3000);CloseHandle(rt);}}}
	ResumeThread(pi.hThread); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
	return true;
}
