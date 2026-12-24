#include <sys/stat.h>
/******************************************************************************
    Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>
    Copyright (C) 2014 by Zachary Lund <admin@computerquip.com>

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

#include <OBSApp.hpp>

#include <obs-config.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <QDBusConnection>
#include <QDBusReply>

#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <condition_variable>
#include <mutex>
#endif
#include <sstream>
#include <string>
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <thread>
#endif
#include <vector>

#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <fcntl.h>
#include <sys/param.h>
#include <sys/queue.h>
#include <sys/socket.h>
#include <libprocstat.h>
#include <pthread_np.h>
#endif
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <sys/param.h>
#endif
#ifdef __linux__
#include <sys/socket.h>
#endif
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <sys/sysctl.h>
#endif
#ifdef __linux__
#include <sys/un.h>
#endif
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <sys/user.h>
#endif
#include <unistd.h>

using std::ostringstream;
using std::string;
using std::vector;

#ifdef __linux__
void CheckIfAlreadyRunning(bool &already_running)
{
	int uniq = socket(AF_LOCAL, SOCK_DGRAM | SOCK_CLOEXEC, 0);

	if (uniq == -1) {
		blog(LOG_ERROR, "Failed to check for running instance, socket: %d", errno);
		already_running = 0;
		return;
	}

	struct sockaddr_un bindInfo;
	memset(&bindInfo, 0, sizeof(sockaddr_un));
	bindInfo.sun_family = AF_LOCAL;
	auto bindInfoStrlen = snprintf(bindInfo.sun_path + 1, sizeof(bindInfo.sun_path) - 1, "%s %d %s",
				       "/com/obsproject", getpid(), App()->GetVersionString().c_str());

	int bindErr = bind(uniq, (struct sockaddr *)&bindInfo, sizeof(sa_family_t) + 1 + bindInfoStrlen);
	already_running = bindErr == 0 ? 0 : 1;

	if (already_running) {
		return;
	}

	FILE *fp = fopen("/proc/net/unix", "re");

	if (fp == NULL) {
		return;
	}

	char *line = NULL;
	size_t n = 0;
	int obsCnt = 0;
	while (getdelim(&line, &n, ' ', fp) != EOF) {
		line[strcspn(line, "\n")] = '\0';
		if (*line == '@') {
			if (strstr(line, "@/com/obsproject") != NULL) {
				++obsCnt;
			}
		}
	}
	already_running = obsCnt == 1 ? 0 : 1;
	free(line);
	fclose(fp);
}
#endif
#if defined(__FreeBSD__) || defined(__DragonFly__)
struct RunOnce {
	std::thread thr;
	static const char *thr_name;
	std::condition_variable cv;
	std::condition_variable wait_cv;
	std::mutex mtx;
	bool exiting = false;
	bool name_changed = false;

	void thr_proc()
	{
		std::unique_lock<std::mutex> lk(mtx);
		pthread_set_name_np(pthread_self(), thr_name);
		name_changed = true;
		wait_cv.notify_all();
		cv.wait(lk, [this]() { return exiting; });
	}

	~RunOnce()
	{
		if (thr.joinable()) {
			std::unique_lock<std::mutex> lk(mtx);
			exiting = true;
			cv.notify_one();
			lk.unlock();
			thr.join();
		}
	}
} RO;
const char *RunOnce::thr_name = "OBS runonce";

void CheckIfAlreadyRunning(bool &already_running)
{
	std::string tmpfile_name = "/tmp/obs-studio.lock." + std::to_string(geteuid());
	int fd = open(tmpfile_name.c_str(), O_RDWR | O_CREAT | O_EXLOCK, 0600);
	if (fd == -1) {
		already_running = true;
		return;
	}

	already_running = false;

	procstat *ps = procstat_open_sysctl();
	unsigned int count;
	auto procs = procstat_getprocs(ps, KERN_PROC_UID | KERN_PROC_INC_THREAD, geteuid(), &count);
	for (unsigned int i = 0; i < count; i++) {
		if (!strncmp(procs[i].ki_tdname, RunOnce::thr_name, sizeof(procs[i].ki_tdname))) {
			already_running = true;
			break;
		}
	}
	procstat_freeprocs(ps, procs);
	procstat_close(ps);

	RO.thr = std::thread(std::mem_fn(&RunOnce::thr_proc), &RO);

	{
		std::unique_lock<std::mutex> lk(RO.mtx);
		RO.wait_cv.wait(lk, []() { return RO.name_changed; });
	}

	unlink(tmpfile_name.c_str());
	close(fd);
}
#endif

static inline bool check_path(const char *data, const char *path, string &output)
{
	ostringstream str;
	str << path << data;
	output = str.str();

	blog(LOG_DEBUG, "Attempted path: %s", output.c_str());

	return (access(output.c_str(), R_OK) == 0);
}

#define INSTALL_DATA_PATH OBS_INSTALL_PREFIX "/" OBS_DATA_PATH "/obs-studio/"

bool GetDataFilePath(const char *data, string &output)
{
	char *data_path = getenv("OBS_DATA_PATH");
	if (data_path != NULL) {
		if (check_path(data, data_path, output)) {
			return true;
		}
	}

	char *relative_data_path = os_get_executable_path_ptr("../" OBS_DATA_PATH "/obs-studio/");

	if (relative_data_path) {
		bool result = check_path(data, relative_data_path, output);
		bfree(relative_data_path);

		if (result) {
			return true;
		}
	}

	if (check_path(data, OBS_DATA_PATH "/obs-studio/", output)) {
		return true;
	}

	if (check_path(data, INSTALL_DATA_PATH, output)) {
		return true;
	}

	return false;
}

string GetDefaultVideoSavePath()
{
	return string(getenv("HOME"));
}

vector<string> GetPreferredLocales()
{
	vector<string> matched;
	string messages = setlocale(LC_MESSAGES, NULL);
	if (!messages.size() || messages == "C" || messages == "POSIX") {
		return {};
	}

	if (messages.size() > 2) {
		messages[2] = '-';
	}

	for (auto &locale_pair : GetLocaleNames()) {
		auto &locale = locale_pair.first;
		if (locale == messages.substr(0, locale.size())) {
			return {locale};
		}

		if (locale.substr(0, 2) == messages.substr(0, 2)) {
			matched.push_back(locale);
		}
	}

	return matched;
}

bool IsAlwaysOnTop(QWidget *window)
{
	return (window->windowFlags() & Qt::WindowStaysOnTopHint) != 0;
}

void SetAlwaysOnTop(QWidget *window, bool enable)
{
	Qt::WindowFlags flags = window->windowFlags();

	if (enable) {
		flags |= Qt::WindowStaysOnTopHint;
	} else {
		flags &= ~Qt::WindowStaysOnTopHint;
	}

	window->setWindowFlags(flags);
	window->show();
}

bool SetDisplayAffinitySupported(void)
{
	// Not implemented yet
	return false;
}

// Not implemented yet
void TaskbarOverlayInit() {}
void TaskbarOverlaySetStatus(TaskbarOverlayStatus) {}

bool HighContrastEnabled()
{
	QDBusReply<QVariant> reply;
	QDBusMessage msgXdpSettingsVersion = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop",
									    "/org/freedesktop/portal/desktop",
									    "org.freedesktop.DBus.Properties", "Get");
	msgXdpSettingsVersion << "org.freedesktop.portal.Settings"
			      << "version";

	reply = QDBusConnection::sessionBus().call(msgXdpSettingsVersion);

	if (!reply.isValid()) {
		blog(LOG_WARNING, "Get on org.freedesktop.portal.Settings returned an invalid reply");
		return false;
	}

	/* NOTE: org.freedesktop.portal.Settings got its contrast settings after
	 * the ReadOne method. So assumes that if ReadOne is not available, contrast
	 * isn't available either. */
	if (uint32_t version = reply.value().toUInt() < 2) {
		blog(LOG_WARNING, "org.freedesktop.portal.Settings version %u does not support ReadOne", version);
		return false;
	}

	/* NOTE: If contrast is not available if will return 0 (false). */
	QDBusMessage msgXdpSettingsContrast =
		QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
					       "org.freedesktop.portal.Settings", "ReadOne");

	msgXdpSettingsContrast << "org.freedesktop.appearance"
			       << "contrast";

	reply = QDBusConnection::sessionBus().call(msgXdpSettingsContrast);

	if (!reply.isValid()) {
		blog(LOG_WARNING, "ReadOne on org.freedesktop.portal.Settings returned an invalid reply");
		return false;
	}

	return reply.value().toUInt() != 0;
}


#include <sched.h>
#include <dirent.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>


static void ParseCpuListString(const char *str, std::set<int> &out)
{
	if (!str) return;
	const char *p = str;
	while (*p) {
		while (*p == ' ' || *p == '\n' || *p == ',') p++;
		if (!*p) break;
		char *end = nullptr;
		int a = (int)strtol(p, &end, 10);
		if (end == p) break;
		p = end;
		if (*p == '-') {
			p++;
			int b = (int)strtol(p, &end, 10);
			p = end;
			for (int i = a; i <= b && i < CPU_SETSIZE; ++i)
				if (i >= 0) out.insert(i);
		} else if (a >= 0 && a < CPU_SETSIZE) {
			out.insert(a);
		}
	}
}

static std::set<int> GetTargetCpuSetLinux(int mode)
{
	std::set<int> allCpus, physCpus, pCores, eCores;
	if (DIR *cpuDir = opendir("/sys/devices/system/cpu")) {
		struct dirent *ent;
		long maxCap = -1;
		std::vector<std::pair<int, long>> caps;
		while ((ent = readdir(cpuDir)) != nullptr) {
			if (strncmp(ent->d_name, "cpu", 3) != 0 || ent->d_name[3] < '0' || ent->d_name[3] > '9') continue;
			int cpuId = atoi(ent->d_name + 3);
			if (cpuId < 0 || cpuId >= CPU_SETSIZE) continue;
			allCpus.insert(cpuId);
			char path[512];
			snprintf(path, sizeof(path), "/sys/devices/system/cpu/%s/topology/thread_siblings_list", ent->d_name);
			if (FILE *f = fopen(path, "r")) {
				int firstCpu = -1;
				if (fscanf(f, "%d", &firstCpu) == 1 && firstCpu >= 0 && firstCpu < CPU_SETSIZE)
					physCpus.insert(firstCpu);
				fclose(f);
			}
			long cap = -1;
			snprintf(path, sizeof(path), "/sys/devices/system/cpu/%s/cpu_capacity", ent->d_name);
			if (FILE *f = fopen(path, "r")) {
				if (fscanf(f, "%ld", &cap) != 1) cap = -1;
				fclose(f);
			}
			if (cap < 0) {
				snprintf(path, sizeof(path), "/sys/devices/system/cpu/%s/cpufreq/cpuinfo_max_freq", ent->d_name);
				if (FILE *f = fopen(path, "r")) {
					if (fscanf(f, "%ld", &cap) != 1) cap = -1;
					fclose(f);
				}
			}
			if (cap > 0) {
				caps.push_back({cpuId, cap});
				if (cap > maxCap) maxCap = cap;
			}
		}
		closedir(cpuDir);

		char buf[1024] = {0};
		if (FILE *fc = fopen("/sys/devices/cpu_core/cpus", "r")) {
			if (fgets(buf, sizeof(buf), fc)) ParseCpuListString(buf, pCores);
			fclose(fc);
		}
		memset(buf, 0, sizeof(buf));
		if (FILE *fa = fopen("/sys/devices/cpu_atom/cpus", "r")) {
			if (fgets(buf, sizeof(buf), fa)) ParseCpuListString(buf, eCores);
			fclose(fa);
		}
		if (pCores.empty() && eCores.empty() && maxCap > 0) {
			for (const auto &kv : caps) {
				if (kv.second >= maxCap) pCores.insert(kv.first);
				else eCores.insert(kv.first);
			}
		}
	}

	if (mode == 1 && !physCpus.empty()) return physCpus;
	if (mode == 2 && !allCpus.empty()) {
		std::set<int> virt;
		for (int c : allCpus) if (!physCpus.count(c)) virt.insert(c);
		return virt.empty() ? allCpus : virt;
	}
	if (mode == 3 && !pCores.empty()) return pCores;
	if (mode == 4 && !eCores.empty()) return eCores;
	return allCpus;
}

void SetCpuThreadMode(int mode)
{
	cpu_set_t cpuset;
	CPU_ZERO(&cpuset);
	for (int c : GetTargetCpuSetLinux(mode)) CPU_SET(c, &cpuset);
	if (CPU_COUNT(&cpuset) == 0) return;
	sched_setaffinity(0, sizeof(cpu_set_t), &cpuset);
	if (DIR *taskDir = opendir("/proc/self/task")) {
		struct dirent *tent;
		while ((tent = readdir(taskDir)) != nullptr) {
			pid_t tid = (pid_t)atoi(tent->d_name);
			if (tid > 0) syscall(SYS_sched_setaffinity, tid, sizeof(cpu_set_t), &cpuset);
		}
		closedir(taskDir);
	}
}

static int ReadStartupCpuThreadModeLinux()
{
	std::vector<std::string> paths;
	char exePath[512] = {0};
	ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
	if (len > 0) {
		exePath[len] = '\0';
		std::string dir(exePath);
		size_t pos = dir.find_last_of('/');
		if (pos != std::string::npos) paths.push_back(dir.substr(0, pos) + "/../../config/obs-studio/global.ini");
	}
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	if (xdg && *xdg) paths.push_back(std::string(xdg) + "/obs-studio/global.ini");
	else if (home && *home) paths.push_back(std::string(home) + "/.config/obs-studio/global.ini");
	for (const auto &p : paths) {
		FILE *f = fopen(p.c_str(), "r");
		if (!f) continue;
		char line[512]; bool inGeneral = false; int mode = 0;
		while (fgets(line, sizeof(line), f)) {
			if (line[0] == '[') { inGeneral = (strncmp(line, "[General]", 9) == 0); continue; }
			if (inGeneral && strncmp(line, "CpuThreadMode=", 14) == 0) { mode = atoi(line + 14); break; }
		}
		fclose(f);
		if (mode >= 1 && mode <= 4) return mode;
	}
	return 0;
}

static void ApplyStartupVramEnvLinux()
{
	std::vector<std::string> baseDirs;
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	if (xdg && *xdg) baseDirs.push_back(std::string(xdg) + "/obs-studio/basic/profiles");
	else if (home && *home) baseDirs.push_back(std::string(home) + "/.config/obs-studio/basic/profiles");
	uint32_t limitMB = 0;
	for (const auto &bd : baseDirs) {
		DIR *d = opendir(bd.c_str());
		if (!d) continue;
		struct dirent *ent;
		while ((ent = readdir(d)) != nullptr) {
			if (ent->d_name[0] == '.') continue;
			std::string ini = bd + "/" + ent->d_name + "/basic.ini";
			FILE *f = fopen(ini.c_str(), "r");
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
		closedir(d);
	}
	bool offloadToRam = false;
	for (const auto &b : baseDirs) for (const char *fn : {"/obs-studio/user.ini", "/obs-studio/global.ini"}) if (FILE *gf = fopen((b + fn).c_str(), "r")) { char ln[256]; while (fgets(ln, sizeof(ln), gf)) if (strncmp(ln, "EncodetronOffloadToRam=true", 27) == 0) offloadToRam = true; fclose(gf); }
	if (offloadToRam && limitMB > 0) { char vb[32]; snprintf(vb, sizeof(vb), "%u", limitMB); setenv("ENCODETRON_VRAM_LIMIT_MB", vb, 1); }
	if (offloadToRam || (limitMB > 0 && limitMB <= 256)) {
		setenv("QT_QUICK_BACKEND", "software", 1);
		if (offloadToRam || limitMB <= 192) {
			setenv("QT_OPENGL", "software", 1);
			setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
			setenv("MESA_GL_VERSION_OVERRIDE", "3.3", 1);
			setenv("MESA_GLSL_VERSION_OVERRIDE", "330", 1);
			setenv("__GLX_VENDOR_LIBRARY_NAME", "mesa", 1);
			setenv("__EGL_VENDOR_LIBRARY_FILENAMES", "/usr/share/glvnd/egl_vendor.d/50_mesa.json", 1);
			setenv("CUDA_VISIBLE_DEVICES", "", 1);
			setenv("VK_ICD_FILENAMES", "/usr/share/vulkan/icd.d/lvp_icd.x86_64.json", 1);
		}
	}
}

static bool ReadStartupVramCompressLinux()
{
	std::vector<std::string> baseDirs;
	if (const char *xdg = getenv("XDG_CONFIG_HOME"); xdg && *xdg) baseDirs.push_back(xdg);
	if (const char *home = getenv("HOME"); home && *home) baseDirs.push_back(std::string(home) + "/.config");
	bool comp = false, isAdv = false;
	for (const auto &b : baseDirs) for (const char *fn : {"/obs-studio/user.ini", "/obs-studio/global.ini"}) {
		if (FILE *f = fopen((b + fn).c_str(), "r")) {
			char ln[256];
			while (fgets(ln, sizeof(ln), f)) if (strncmp(ln, "EncodetronVramCompress=true", 27) == 0) comp = true;
			fclose(f);
		}
	}
	for (const auto &b : baseDirs) {
		if (DIR *pd = opendir((b + "/obs-studio/basic/profiles").c_str())) {
			while (struct dirent *pe = readdir(pd)) {
				if (pe->d_name[0] == 46) continue;
				if (FILE *bf = fopen((b + "/obs-studio/basic/profiles/" + pe->d_name + "/basic.ini").c_str(), "r")) {
					char ln[256];
					while (fgets(ln, sizeof(ln), bf)) if (strncmp(ln, "Mode=Advanced", 13) == 0) isAdv = true;
					fclose(bf);
				}
			}
			closedir(pd);
		}
	}
	return comp || !isAdv;
}

void ApplyStartupCpuIsolation(int argc, char *argv[])
{
	ApplyStartupVramEnvLinux();
	int mode = ReadStartupCpuThreadModeLinux();
	bool comp = ReadStartupVramCompressLinux();
	if (comp) setenv("ENCODETRON_VRAM_COMPRESS", "1", 1);
	bool needCpu = (mode >= 1 && mode <= 4);
	bool needMem = comp;
	if (!needCpu && !needMem) return;
	if (getenv("ENCODETRON_SCOPE_WRAPPED") != nullptr) {
		unsetenv("ENCODETRON_SCOPE_WRAPPED");
		if (needCpu) SetCpuThreadMode(mode);
		return;
	}
	std::vector<std::string> props;
	if (needCpu) {
		std::string cpuList;
		for (int c : GetTargetCpuSetLinux(mode)) { if (!cpuList.empty()) cpuList += ","; cpuList += std::to_string(c); }
		if (!cpuList.empty()) props.push_back("AllowedCPUs=" + cpuList);
	}
	if (needMem) {
		uint64_t outW = 1920, outH = 1080; double yuvBpp = 1.5; uint64_t laFrames = 120;
		std::vector<std::string> bDirs;
		if (const char *xdg = getenv("XDG_CONFIG_HOME"); xdg && *xdg) bDirs.push_back(xdg);
		if (const char *home = getenv("HOME"); home && *home) bDirs.push_back(std::string(home) + "/.config");
		for (const auto &b : bDirs) {
			std::string profDir = b + "/obs-studio/basic/profiles";
			if (DIR *pd = opendir(profDir.c_str())) {
				while (struct dirent *pe = readdir(pd)) {
					if (pe->d_name[0] == 46) continue;
					std::string baseP = profDir + "/" + pe->d_name;
					if (FILE *bf = fopen((baseP + "/basic.ini").c_str(), "r")) {
						char ln[256];
						while (fgets(ln, sizeof(ln), bf)) {
							unsigned int v = 0; char cf[64] = {0};
							if (sscanf(ln, "OutputCX=%u", &v) == 1 && v > 0) outW = v;
							else if (sscanf(ln, "OutputCY=%u", &v) == 1 && v > 0) outH = v;
							else if (sscanf(ln, "ColorFormat=%63s", cf) == 1) {
								if (strcmp(cf, "I422") == 0) yuvBpp = 2.0;
								else if (strcmp(cf, "P010") == 0 || strcmp(cf, "I010") == 0 || strcmp(cf, "I444") == 0) yuvBpp = 3.0;
								else if (strcmp(cf, "P216") == 0 || strcmp(cf, "I216") == 0) yuvBpp = 4.0;
								else if (strcmp(cf, "P416") == 0 || strcmp(cf, "B416") == 0 || strcmp(cf, "RGBA") == 0) yuvBpp = 6.0;
							}
						}
						fclose(bf);
					}
					for (const char *efn : {"/streamEncoder.json", "/recordEncoder.json"}) {
						if (FILE *ef = fopen((baseP + efn).c_str(), "r")) {
							char buf[8192]; size_t nr = fread(buf, 1, sizeof(buf) - 1, ef); buf[nr] = 0; fclose(ef);
							uint64_t rcL = 0, syL = 0;
							for (const char *k : {"rc-lookahead", "lookahead"}) if (const char *p = strstr(buf, k)) { while (*p && (*p < 48 || *p > 57)) p++; if (*p) rcL = strtoull(p, NULL, 10); }
							if (const char *p = strstr(buf, "sync-lookahead")) { while (*p && (*p < 48 || *p > 57)) p++; if (*p) syL = strtoull(p, NULL, 10); }
							if (rcL > 0 || syL > 0) { uint64_t tot = rcL + (syL > 0 ? syL : rcL); if (tot > laFrames) laFrames = tot; }
						}
					}
				}
				closedir(pd);
			}
		}
		double uncompMB = ((double)outW * (double)outH * yuvBpp * (double)laFrames * 1.25) / 1048576.0 + 1024.0;
		uint64_t capMB = (uint64_t)(uncompMB * 0.55);
		long pages = sysconf(_SC_PHYS_PAGES), psz = sysconf(_SC_PAGESIZE);
		uint64_t maxSysMB = (pages > 0 && psz > 0) ? (((uint64_t)pages * (uint64_t)psz) / 1048576ULL * 45ULL) / 100ULL : 12288ULL;
		if (capMB < 3072ULL) capMB = 3072ULL;
		if (capMB > maxSysMB) capMB = maxSysMB;
		setenv("ENCODETRON_MEM_CAP_MB", std::to_string(capMB).c_str(), 1);
		props.push_back("MemoryHigh=" + std::to_string(capMB * 9ULL / 10ULL) + "M");
		props.push_back("MemoryMax=" + std::to_string(capMB) + "M");
		bool hasZram = false;
		if (FILE *sf = fopen("/proc/swaps", "r")) { char sl[256]; while (fgets(sl, sizeof(sl), sf)) if (strstr(sl, "zram")) hasZram = true; fclose(sf); }
		props.push_back(hasZram ? "MemorySwapMax=32G" : "MemorySwapMax=0");
	}
	if (props.empty()) return;
	setenv("ENCODETRON_SCOPE_WRAPPED", "1", 1);
	std::vector<char *> args = {const_cast<char *>("systemd-run"), const_cast<char *>("--user"), const_cast<char *>("--scope")};
	for (const auto &pr : props) { args.push_back(const_cast<char *>("-p")); args.push_back(const_cast<char *>(pr.c_str())); }
	for (int i = 0; i < argc; i++) args.push_back(argv[i]);
	args.push_back(nullptr);
	execvp("systemd-run", args.data());
	if (needCpu) SetCpuThreadMode(mode);
}

static std::vector<std::string> SplitArgsSimple(const std::string &args)
{
	std::vector<std::string> out; std::string cur; bool inQ = false; char qC = 0;
	for (char c : args) {
		if (inQ) { if (c == qC) inQ = false; else cur.push_back(c); }
		else if (c == '"' || c == '\'') { inQ = true; qC = c; }
		else if (c == ' ' || c == '\t') { if (!cur.empty()) { out.push_back(cur); cur.clear(); } }
		else cur.push_back(c);
	}
	if (!cur.empty()) out.push_back(cur);
	return out;
}

bool LaunchProgramOnOppositeCores(const std::string &program, const std::string &args, int encodetronThreadMode, uint32_t programVramLimitMB, bool programVramSpillover)
{
	if (program.empty()) return false;
	int targetMode = (encodetronThreadMode == 1) ? 2 : ((encodetronThreadMode == 2) ? 1 : ((encodetronThreadMode == 3) ? 4 : ((encodetronThreadMode == 4) ? 3 : 0)));
	std::string cpuList;
	if (targetMode >= 1 && targetMode <= 4) {
		for (int c : GetTargetCpuSetLinux(targetMode)) { if (!cpuList.empty()) cpuList += ","; cpuList += std::to_string(c); }
	}
	std::vector<std::string> cmdTokens = (program.size() > 8 && program.substr(program.size() - 8) == ".desktop") ? std::vector<std::string>{"gio", "launch", program} : std::vector<std::string>{program};
	for (const auto &a : SplitArgsSimple(args)) cmdTokens.push_back(a);
	pid_t pid = fork();
	if (pid < 0) return false;
	if (pid == 0) {
		setsid(); unsetenv("ENCODETRON_CPUS_ISOLATED");
		for (const char *v : {"ENCODETRON_VRAM_LIMIT_MB", "LIBGL_ALWAYS_SOFTWARE", "MESA_GL_VERSION_OVERRIDE", "MESA_GLSL_VERSION_OVERRIDE", "__GLX_VENDOR_LIBRARY_NAME", "__EGL_VENDOR_LIBRARY_FILENAMES", "CUDA_VISIBLE_DEVICES", "VK_ICD_FILENAMES", "QT_QUICK_BACKEND", "QSG_RHI_BACKEND", "QT_OPENGL", "QT_SCALE_FACTOR", "QT_WAYLAND_DISABLE_WINDOWDECORATION"})
			unsetenv(v);
		if (const char *h = getenv("HOME")) { if (FILE *ef = fopen((std::string(h) + "/.config/encodetron_vram.conf").c_str(), "w")) { fprintf(ef, "%u %d\n", programVramLimitMB, programVramSpillover ? 1 : 0); fclose(ef); } if (programVramLimitMB == 0) unlink((std::string(h) + "/.config/dxvk.conf").c_str()); }
		setenv("ENCODETRON_PROGRAM_VRAM_SPILLOVER", (programVramLimitMB > 0 && programVramSpillover) ? "1" : "0", 1);
	if (programVramLimitMB > 0) {
			std::string mbStr = std::to_string(programVramLimitMB);
			std::string dxvkCfg = programVramSpillover ? ("dxgi.maxDeviceMemory = " + mbStr + ", dxvk.enableMemoryDefrag = True") : ("dxgi.maxDeviceMemory = " + mbStr + ", dxgi.maxSharedMemory = 0, dxvk.enableMemoryDefrag = True, dxgi.maxMemoryBudget = " + mbStr);
			if (!programVramSpillover) { setenv("MESA_OVERRIDE_VRAM_SIZE", mbStr.c_str(), 1); setenv("__GL_VidMemLimit", mbStr.c_str(), 1); }
			setenv("DXVK_CONFIG", dxvkCfg.c_str(), 1);
			const char *homeDir = getenv("HOME");
			std::string cfgPath = (homeDir && *homeDir) ? (std::string(homeDir) + "/.config/dxvk.conf") : "/tmp/dxvk.conf";
			if (FILE *df = fopen(cfgPath.c_str(), "w")) {
				if (programVramSpillover) fprintf(df, "dxgi.maxDeviceMemory = %u\ndxvk.enableMemoryDefrag = True\n", programVramLimitMB); else fprintf(df, "dxgi.maxDeviceMemory = %u\ndxgi.maxMemoryBudget = %u\ndxgi.maxSharedMemory = 0\ndxvk.enableMemoryDefrag = True\n", programVramLimitMB, programVramLimitMB);
				fclose(df);
				setenv("DXVK_CONFIG_FILE", cfgPath.c_str(), 1);
			}
			setenv("VKD3D_CONFIG", "no_upload_hvv", 1);
			if (!programVramSpillover) setenv("LD_PRELOAD", "libencodetron_gl_vram.so", 1);
			if (const char *h = getenv("HOME")) { std::string d = std::string(h) + "/.local/share/vulkan/implicit_layer.d"; mkdir((std::string(h)+"/.local").c_str(),0755);mkdir((std::string(h)+"/.local/share").c_str(),0755);mkdir((std::string(h)+"/.local/share/vulkan").c_str(),0755);mkdir(d.c_str(),0755);setenv("VK_ADD_IMPLICIT_LAYER_PATH",d.c_str(),1); if (FILE *jf = fopen((d + "/encodetron_vram.json").c_str(), "w")) { fprintf(jf, "{\"file_format_version\":\"1.0.0\",\"layer\":{\"name\":\"VK_LAYER_ENCODETRON_vram_limit\",\"type\":\"GLOBAL\",\"library_path\":\"libVkLayer_encodetron_vram.so\",\"api_version\":\"1.3.0\",\"implementation_version\":\"1\",\"description\":\"Encodetron VRAM Cap\",\"disable_environment\":{\"DISABLE_ENCODETRON_VRAM\":\"1\"},\"functions\":{\"vkGetInstanceProcAddr\":\"my_gipa\",\"vkGetDeviceProcAddr\":\"my_gdpa\"}}}"); fclose(jf); } }
			if (!programVramSpillover) setenv("LD_PRELOAD", "libencodetron_gl_vram.so", 1);
			setenv("ENCODETRON_PROGRAM_VRAM_LIMIT_MB", mbStr.c_str(), 1);
			if(const char *h=getenv("HOME")){std::string d=std::string(h)+"/.local/share/vulkan/implicit_layer.d";mkdir((std::string(h)+"/.local").c_str(),0755);mkdir((std::string(h)+"/.local/share").c_str(),0755);mkdir((std::string(h)+"/.local/share/vulkan").c_str(),0755);mkdir(d.c_str(),0755);setenv("VK_ADD_IMPLICIT_LAYER_PATH",d.c_str(),1);if(FILE *jf=fopen((d+"/encodetron_vram.json").c_str(),"w")){fprintf(jf,"{\"file_format_version\":\"1.0.0\",\"layer\":{\"name\":\"VK_LAYER_ENCODETRON_vram_limit\",\"type\":\"GLOBAL\",\"library_path\":\"libVkLayer_encodetron_vram.so\",\"api_version\":\"1.3.0\",\"implementation_version\":\"1\",\"description\":\"Encodetron VRAM Cap\",\"disable_environment\":{\"DISABLE_ENCODETRON_VRAM\":\"1\"},\"functions\":{\"vkGetInstanceProcAddr\":\"my_gipa\",\"vkGetDeviceProcAddr\":\"my_gdpa\"}}}");fclose(jf);}}
		}
		if (!cpuList.empty()) {
			std::string prop = "AllowedCPUs=" + cpuList;
			std::vector<char *> sArgs = {const_cast<char *>("systemd-run"), const_cast<char *>("--user"), const_cast<char *>("--scope"), const_cast<char *>("-p"), const_cast<char *>(prop.c_str())};
			for (auto &t : cmdTokens) sArgs.push_back(const_cast<char *>(t.c_str()));
			sArgs.push_back(nullptr);
			execvp("systemd-run", sArgs.data());
		}
		std::vector<char *> dArgs;
		for (auto &t : cmdTokens) dArgs.push_back(const_cast<char *>(t.c_str()));
		dArgs.push_back(nullptr);
		execvp(dArgs[0], dArgs.data());
		_exit(127);
	}
	return true;
}
