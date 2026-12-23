#include <sys/stat.h>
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
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#import "platform.hpp"

#import <OBSApp.hpp>

#import <util/threading.h>

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <dlfcn.h>

using namespace std;

bool isInBundle()
{
    NSRunningApplication *app = [NSRunningApplication currentApplication];
    return [app bundleIdentifier] != nil;
}

bool GetDataFilePath(const char *data, string &output)
{
    NSURL *bundleUrl = [[NSBundle mainBundle] bundleURL];
    NSString *path = [[bundleUrl path] stringByAppendingFormat:@"/%@/%s", @"Contents/Resources", data];
    output = path.UTF8String;

    return !access(output.c_str(), R_OK);
}

void CheckIfAlreadyRunning(bool &already_running)
{
    NSString *bundleId = [[NSBundle mainBundle] bundleIdentifier];

    NSUInteger appCount = [[NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId] count];

    already_running = appCount > 1;
}

string GetDefaultVideoSavePath()
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSURL *url = [fm URLForDirectory:NSMoviesDirectory inDomain:NSUserDomainMask appropriateForURL:nil create:true
                               error:nil];

    if (!url)
        return getenv("HOME");

    return url.path.fileSystemRepresentation;
}

vector<string> GetPreferredLocales()
{
    NSArray *preferred = [NSLocale preferredLanguages];

    auto locales = GetLocaleNames();
    auto lang_to_locale = [&locales](string lang) -> string {
        string lang_match = "";

        for (const auto &locale : locales) {
            if (locale.first == lang.substr(0, locale.first.size()))
                return locale.first;

            if (!lang_match.size() && locale.first.substr(0, 2) == lang.substr(0, 2))
                lang_match = locale.first;
        }

        return lang_match;
    };

    vector<string> result;
    result.reserve(preferred.count);

    for (NSString *lang in preferred) {
        string locale = lang_to_locale(lang.UTF8String);
        if (!locale.size())
            continue;

        if (find(begin(result), end(result), locale) != end(result))
            continue;

        result.emplace_back(locale);
    }

    return result;
}

bool IsAlwaysOnTop(QWidget *window)
{
    return (window->windowFlags() & Qt::WindowStaysOnTopHint) != 0;
}

void disableColorSpaceConversion(QWidget *window)
{
    NSView *view = (__bridge NSView *) reinterpret_cast<void *>(window->winId());
    view.window.colorSpace = NSColorSpace.sRGBColorSpace;
}

void SetAlwaysOnTop(QWidget *window, bool enable)
{
    Qt::WindowFlags flags = window->windowFlags();

    if (enable) {
        NSView *view = (__bridge NSView *) reinterpret_cast<void *>(window->winId());

        [[view window] setLevel:NSScreenSaverWindowLevel];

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

typedef void (*set_int_t)(int);

void EnableOSXVSync(bool enable)
{
    static bool initialized = false;
    static bool valid = false;
    static set_int_t set_debug_options = nullptr;
    static set_int_t deferred_updates = nullptr;

    if (!initialized) {
        void *quartzCore = dlopen("/System/Library/Frameworks/"
                                  "QuartzCore.framework/QuartzCore",
                                  RTLD_LAZY);
        if (quartzCore) {
            set_debug_options = (set_int_t) dlsym(quartzCore, "CGSSetDebugOptions");
            deferred_updates = (set_int_t) dlsym(quartzCore, "CGSDeferredUpdates");

            valid = set_debug_options && deferred_updates;
        }

        initialized = true;
    }

    if (valid) {
        set_debug_options(enable ? 0 : 0x08000000);
        deferred_updates(enable ? 1 : 0);
    }
}

void EnableOSXDockIcon(bool enable)
{
    if (enable)
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    else
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
}

@interface DockView : NSView {
      @private
    QIcon _icon;
}
@end

@implementation DockView

- (id)initWithIcon:(QIcon)icon
{
    self = [super init];
    _icon = icon;
    return self;
}

- (void)drawRect:(NSRect)dirtyRect
{
    CGSize size = dirtyRect.size;

    /* Draw regular app icon */
    NSImage *appIcon = [[NSWorkspace sharedWorkspace] iconForFile:[[NSBundle mainBundle] bundlePath]];
    [appIcon drawInRect:CGRectMake(0, 0, size.width, size.height)];

    /* Draw small icon on top */
    float iconSize = 0.45;
    CGImageRef image = _icon.pixmap(size.width, size.height).toImage().toCGImage();
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    CGContextDrawImage(
        context, CGRectMake(size.width * (1 - iconSize), 0, size.width * iconSize, size.height * iconSize), image);
    CGImageRelease(image);
}

@end

MacPermissionStatus CheckPermissionWithPrompt(MacPermissionType type, bool prompt_for_permission)
{
    __block MacPermissionStatus permissionResponse = kPermissionNotDetermined;

    switch (type) {
        case kAudioDeviceAccess: {
            AVAuthorizationStatus audioStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];

            if (audioStatus == AVAuthorizationStatusNotDetermined && prompt_for_permission) {
                os_event_t *block_finished;
                os_event_init(&block_finished, OS_EVENT_TYPE_MANUAL);
                [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                         completionHandler:^(BOOL granted __attribute((unused))) {
                                             os_event_signal(block_finished);
                                         }];
                os_event_wait(block_finished);
                os_event_destroy(block_finished);
                audioStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
            }

            permissionResponse = (MacPermissionStatus) audioStatus;

            blog(LOG_INFO, "[macOS] Permission for audio device access %s.",
                 permissionResponse == kPermissionAuthorized ? "granted" : "denied");

            break;
        }
        case kVideoDeviceAccess: {
            AVAuthorizationStatus videoStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];

            if (videoStatus == AVAuthorizationStatusNotDetermined && prompt_for_permission) {
                os_event_t *block_finished;
                os_event_init(&block_finished, OS_EVENT_TYPE_MANUAL);
                [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                                         completionHandler:^(BOOL granted __attribute((unused))) {
                                             os_event_signal(block_finished);
                                         }];

                os_event_wait(block_finished);
                os_event_destroy(block_finished);
                videoStatus = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
            }

            permissionResponse = (MacPermissionStatus) videoStatus;

            blog(LOG_INFO, "[macOS] Permission for video device access %s.",
                 permissionResponse == kPermissionAuthorized ? "granted" : "denied");

            break;
        }
        case kScreenCapture: {
            permissionResponse = (CGPreflightScreenCaptureAccess() ? kPermissionAuthorized : kPermissionDenied);

            if (permissionResponse != kPermissionAuthorized && prompt_for_permission) {
                permissionResponse = (CGRequestScreenCaptureAccess() ? kPermissionAuthorized : kPermissionDenied);
            }

            blog(LOG_INFO, "[macOS] Permission for screen capture %s.",
                 permissionResponse == kPermissionAuthorized ? "granted" : "denied");

            break;
        }
        case kInputMonitoring: {
            permissionResponse = (CGPreflightListenEventAccess() ? kPermissionAuthorized : kPermissionDenied);

            if (permissionResponse != kPermissionAuthorized && prompt_for_permission) {
                permissionResponse = (CGRequestListenEventAccess() ? kPermissionAuthorized : kPermissionDenied);
            }

            blog(LOG_INFO, "[macOS] Permission for input monitoring %s.",
                 permissionResponse == kPermissionAuthorized ? "granted" : "denied");
            break;
        }
    }

    return permissionResponse;
}

void OpenMacOSPrivacyPreferences(const char *tab)
{
    NSURL *url = [NSURL
        URLWithString:[NSString
                          stringWithFormat:@"x-apple.systempreferences:com.apple.preference.security?Privacy_%s", tab]];
    [[NSWorkspace sharedWorkspace] openURL:url];
}

void SetMacOSDarkMode(bool dark)
{
    if (dark) {
        NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    } else {
        NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    }
}

void TaskbarOverlayInit() {}

void TaskbarOverlaySetStatus(TaskbarOverlayStatus status)
{
    QIcon icon;
    if (status == TaskbarOverlayStatusActive)
        icon = QIcon::fromTheme("obs-active", QIcon(":/res/images/active_mac.png"));
    else if (status == TaskbarOverlayStatusPaused)
        icon = QIcon::fromTheme("obs-paused", QIcon(":/res/images/paused_mac.png"));

    NSDockTile *tile = [NSApp dockTile];
    [tile setContentView:[[DockView alloc] initWithIcon:icon]];
    [tile display];
}

/*
 * This custom NSApplication subclass makes the app compatible with CEF. Qt
 * also has an NSApplication subclass, but it doesn't conflict thanks to Qt
 * using arcane magic to hook into the NSApplication superclass itself if the
 * program has its own NSApplication subclass.
 */

@protocol CrAppProtocol
- (BOOL)isHandlingSendEvent;
@end

@interface OBSApplication : NSApplication <CrAppProtocol>
@property (nonatomic, getter=isHandlingSendEvent) BOOL handlingSendEvent;
@end

@implementation OBSApplication

- (void)sendEvent:(NSEvent *)event
{
    _handlingSendEvent = YES;
    [super sendEvent:event];
    _handlingSendEvent = NO;
}

@end

void InstallNSThreadLocks()
{
    [[NSThread new] start];

    if ([NSThread isMultiThreaded] != 1) {
        abort();
    }
}

void InstallNSApplicationSubclass()
{
    [OBSApplication sharedApplication];
}

bool HighContrastEnabled()
{
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldIncreaseContrast];
}



#include <pthread/qos.h>
#include <mach/mach.h>
#include <mach/thread_policy.h>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static void ApplyMacThreadPolicy(int mode)
{
	if (mode == 3) {
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
	} else if (mode == 4) {
		pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND, 0);
	} else if (mode == 1) {
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#if defined(__x86_64__)
		thread_affinity_policy_data_t policy = {1};
		thread_policy_set(mach_thread_self(), THREAD_AFFINITY_POLICY, (thread_policy_t)&policy, THREAD_AFFINITY_POLICY_COUNT);
#endif
	} else if (mode == 2) {
		pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#if defined(__x86_64__)
		thread_affinity_policy_data_t policy = {2};
		thread_policy_set(mach_thread_self(), THREAD_AFFINITY_POLICY, (thread_policy_t)&policy, THREAD_AFFINITY_POLICY_COUNT);
#endif
	} else {
		pthread_set_qos_class_self_np(QOS_CLASS_DEFAULT, 0);
	}
}

#include <dirent.h>
static void ApplyStartupVramEnvMac()
{
	const char *home = getenv("HOME");
	if (!home || !*home) return;
	std::string bd = std::string(home) + "/Library/Application Support/obs-studio/basic/profiles";
	DIR *d = opendir(bd.c_str());
	if (!d) return;
	uint32_t limitMB = 0;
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
	bool offloadToRam = false;
	for (const char *fn : {"/Library/Application Support/obs-studio/user.ini", "/Library/Application Support/obs-studio/global.ini"}) if (FILE *gf = fopen((std::string(home) + fn).c_str(), "r")) { char ln[256]; while (fgets(ln, sizeof(ln), gf)) if (strncmp(ln, "EncodetronOffloadToRam=true", 27) == 0) offloadToRam = true; fclose(gf); }
	if (offloadToRam) { limitMB = 0; unsetenv("ENCODETRON_VRAM_LIMIT_MB"); setenv("QT_QUICK_BACKEND", "software", 1); setenv("QSG_RHI_BACKEND", "software", 1); setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1); }
	if (limitMB > 0) {
		char vbuf[32];
		snprintf(vbuf, sizeof(vbuf), "%u", limitMB);
		setenv("ENCODETRON_VRAM_LIMIT_MB", vbuf, 1);
		if (limitMB <= 256) {
			setenv("QT_QUICK_BACKEND", "software", 1);
			setenv("QSG_RHI_BACKEND", "software", 1);
			if (limitMB <= 192) setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
		}
	}
}

void ApplyStartupCpuIsolation(int argc, char *argv[])
{
	ApplyStartupVramEnvMac();
	(void)argc; (void)argv;
	const char *home = getenv("HOME");
	if (!home || !*home) return;
	std::string p = std::string(home) + "/Library/Application Support/obs-studio/global.ini";
	FILE *f = fopen(p.c_str(), "r");
	if (!f) return;
	char line[512]; bool inGeneral = false; int mode = 0;
	while (fgets(line, sizeof(line), f)) {
		if (line[0] == '[') { inGeneral = (strncmp(line, "[General]", 9) == 0); continue; }
		if (inGeneral && strncmp(line, "CpuThreadMode=", 14) == 0) { mode = atoi(line + 14); break; }
	}
	fclose(f);
	if (mode >= 1 && mode <= 4) ApplyMacThreadPolicy(mode);
}

void SetCpuThreadMode(int mode)
{
	ApplyMacThreadPolicy(mode);
}

#include <unistd.h>
bool LaunchProgramOnOppositeCores(const std::string &program, const std::string &args, int encodetronThreadMode, uint32_t programVramLimitMB, bool programVramSpillover)
{
	if (program.empty()) return false;
	int targetMode = (encodetronThreadMode == 1) ? 2 : ((encodetronThreadMode == 2) ? 1 : ((encodetronThreadMode == 3) ? 4 : ((encodetronThreadMode == 4) ? 3 : 0)));
	bool isApp = (program.size() > 4 && program.substr(program.size() - 4) == ".app");
	pid_t pid = fork();
	if (pid < 0) return false;
	if (pid == 0) {
		setsid();
		setenv("ENCODETRON_PROGRAM_VRAM_SPILLOVER", (programVramLimitMB > 0 && programVramSpillover) ? "1" : "0", 1);
	if (programVramLimitMB > 0) {
			std::string mbStr = std::to_string(programVramLimitMB);
			std::string dxvkCfg = "dxgi.maxDeviceMemory = " + mbStr + "; dxgi.maxSharedMemory = 0";
			setenv("DXVK_CONFIG", dxvkCfg.c_str(), 1);
			setenv("ENCODETRON_PROGRAM_VRAM_LIMIT_MB", mbStr.c_str(), 1);
			if (!programVramSpillover) setenv("MESA_OVERRIDE_VRAM_SIZE", mbStr.c_str(), 1);
			if (const char *h = getenv("HOME")) { std::string cd = std::string(h) + "/.config"; mkdir(cd.c_str(), 0755); if (FILE *ef = fopen((cd + "/encodetron_vram.conf").c_str(), "w")) { fprintf(ef, "%u %d\n", programVramLimitMB, programVramSpillover ? 1 : 0); fclose(ef); } }
			setenv("DYLD_INSERT_LIBRARIES", "libencodetron_gl_vram.dylib:libencodetron_metal_vram.dylib", 1);
			if (const char *h = getenv("HOME")) { std::string d = std::string(h) + "/.local/share/vulkan/implicit_layer.d"; mkdir((std::string(h)+"/.local").c_str(),0755);mkdir((std::string(h)+"/.local/share").c_str(),0755);mkdir((std::string(h)+"/.local/share/vulkan").c_str(),0755);mkdir(d.c_str(),0755);setenv("VK_ADD_IMPLICIT_LAYER_PATH",d.c_str(),1); if (FILE *jf = fopen((d + "/encodetron_vram.json").c_str(), "w")) { fprintf(jf, "{\"file_format_version\":\"1.0.0\",\"layer\":{\"name\":\"VK_LAYER_ENCODETRON_vram_limit\",\"type\":\"GLOBAL\",\"library_path\":\"libVkLayer_encodetron_vram.dylib\",\"api_version\":\"1.3.0\",\"implementation_version\":\"1\",\"description\":\"Encodetron VRAM Cap\",\"disable_environment\":{\"DISABLE_ENCODETRON_VRAM\":\"1\"},\"functions\":{\"vkGetInstanceProcAddr\":\"my_gipa\",\"vkGetDeviceProcAddr\":\"my_gdpa\"}}}"); fclose(jf); } }
			setenv("MESA_OVERRIDE_VRAM_SIZE", mbStr.c_str(), 1);
			setenv("DYLD_INSERT_LIBRARIES","libencodetron_gl_vram.dylib:libencodetron_metal_vram.dylib",1);system("mkdir -p ~/.local/share/vulkan/implicit_layer.d");if(const char *h=getenv("HOME")){std::string jp=std::string(h)+"/.local/share/vulkan/implicit_layer.d/encodetron_vram.json";if(FILE *jf=fopen(jp.c_str(),"w")){fprintf(jf,"{\"file_format_version\":\"1.0.0\",\"layer\":{\"name\":\"VK_LAYER_ENCODETRON_vram_limit\",\"type\":\"GLOBAL\",\"library_path\":\"libVkLayer_encodetron_vram.dylib\",\"api_version\":\"1.3.0\",\"implementation_version\":\"1\",\"description\":\"Encodetron VRAM Cap\",\"disable_environment\":{\"DISABLE_ENCODETRON_VRAM\":\"1\"},\"functions\":{\"vkGetInstanceProcAddr\":\"my_gipa\",\"vkGetDeviceProcAddr\":\"my_gdpa\"}}}");fclose(jf);}}
		}
		std::vector<std::string> tokens;
		if (targetMode == 2 || targetMode == 4) { tokens.push_back("taskpolicy"); tokens.push_back("-b"); }
		else if (targetMode == 3) { tokens.push_back("taskpolicy"); tokens.push_back("-B"); }
		if (isApp) {
			tokens.push_back("open"); tokens.push_back("-a"); tokens.push_back(program);
			if (!args.empty()) { tokens.push_back("--args"); tokens.push_back(args); }
		} else {
			tokens.push_back(program);
			if (!args.empty()) tokens.push_back(args);
		}
		std::vector<char *> argv;
		for (auto &t : tokens) argv.push_back(const_cast<char *>(t.c_str()));
		argv.push_back(nullptr);
		execvp(argv[0], argv.data());
		_exit(127);
	}
	return true;
}
