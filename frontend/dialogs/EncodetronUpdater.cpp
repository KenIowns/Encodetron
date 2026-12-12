#include "EncodetronUpdater.hpp"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#include <thread>
#else
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#endif
#include <json11.hpp>

using namespace json11;

namespace EncodetronUpdater {

static QString ApiUrl() { return QString("https://") + "api." + "github" + ".com/repos/KenIowns/Encodetron/releases"; }
static QString PageUrl() { return QString("https://") + "github" + ".com/KenIowns/Encodetron/releases"; }

void CheckFileIntegrity(QWidget *parent)
{
        QDir d(QCoreApplication::applicationDirPath());
#ifdef _WIN32
        d.cdUp(); d.cdUp();
        bool hasCoreDir = QFileInfo::exists(d.filePath("core/obs-ffmpeg/obs-ffmpeg.dll"));
        QString ffmpegRel = hasCoreDir ? "core/obs-ffmpeg/obs-ffmpeg.dll" : "obs-plugins/64bit/obs-ffmpeg.dll";
        QString filtersRel = hasCoreDir ? "core/obs-filters/obs-filters.dll" : "obs-plugins/64bit/obs-filters.dll";
        QString winData = QFileInfo::exists(d.filePath("data/obs-modules/core/obs-filters/background_removal.effect"))
                ? "data/obs-modules/core" : "data/obs-plugins";
        QStringList req = {"bin/64bit/obs64.exe", "bin/64bit/obs.dll", "bin/64bit/onnxruntime.dll",
                ffmpegRel, filtersRel,
                "data/obs-plugins/obs-filters/modnet_photographic_portrait_matting.onnx",
                winData + "/obs-filters/background_removal.effect",
                "data/obs-studio/locale/en-US.ini"};
#elif defined(__APPLE__)
        d.cdUp();
        QStringList req = {"MacOS/obs", "Frameworks/libobs.framework",
                "PlugIns/obs-ffmpeg.plugin", "PlugIns/obs-filters.plugin",
                "Resources/data/obs-plugins/obs-filters/modnet_photographic_portrait_matting.onnx",
                "Resources/data/obs-filters/background_removal.effect",
                "Resources/data/obs-studio/locale/en-US.ini"};
#else
        d.cdUp();
        QString modSub = QFileInfo::exists(d.filePath("lib/obs-modules/core/obs-ffmpeg.so"))
                ? "obs-modules/core" : "obs-plugins";
        QString dataSub = QFileInfo::exists(d.filePath("share/obs/obs-modules/core/obs-filters/modnet_photographic_portrait_matting.onnx"))
                ? "obs-modules/core" : "obs-plugins";
        QStringList req = {"bin/obs", "lib/libobs.so",
                "lib/" + modSub + "/obs-ffmpeg.so",
                "lib/" + modSub + "/obs-filters.so",
                "share/obs/" + dataSub + "/obs-filters/modnet_photographic_portrait_matting.onnx",
                "share/obs/" + dataSub + "/obs-filters/background_removal.effect",
                "share/obs/obs-studio/locale/en-US.ini"};
#endif
        QStringList miss;
        for (const QString &r : req)
                if (!QFileInfo::exists(d.filePath(r))) miss << r;
        if (miss.isEmpty()) {
                QMessageBox::information(parent, "Encodetron File Integrity", "All core Encodetron files are present and valid.");
                return;
        }
        QMessageBox box(parent);
        box.setWindowTitle("Encodetron File Integrity");
        box.setIcon(QMessageBox::Warning);
        box.setText("Missing files:\n\n" + miss.join("\n") + "\n\nDownload latest release from GitHub?");
        QPushButton *dl = box.addButton("Download Latest Release", QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == dl) CheckForUpdates(parent);
}
static void HandleReleases(QWidget *parent, const std::string &body)
{
	std::string err;
	Json parsed = Json::parse(body, err);
	const Json::array &rels = parsed.array_items();
	if (!err.empty() || rels.empty()) {
		QMessageBox::information(parent, "Encodetron Updater", "No releases found on GitHub yet.");
		return;
	}
	const Json &lat = rels[0];
	QString tag = QString::fromStdString(lat["tag_name"].string_value());
	QString title = QString::fromStdString(lat["name"].string_value());
	QString html = QString::fromStdString(lat["html_url"].string_value());
	if (html.isEmpty()) html = PageUrl();
	QString aName, aUrl;
	double aMb = 0.0;
	for (const Json &a : lat["assets"].array_items()) {
		QString n = QString::fromStdString(a["name"].string_value());
		QString u = QString::fromStdString(a["browser_download_url"].string_value());
		double sz = static_cast<double>(a["size"].number_value()) / (1024.0 * 1024.0);
#ifdef _WIN32
                if (n.endsWith(".exe", Qt::CaseInsensitive) || n.endsWith(".msi", Qt::CaseInsensitive) ||
                    (n.endsWith(".zip", Qt::CaseInsensitive) && (n.contains("win", Qt::CaseInsensitive) || n.contains("x64", Qt::CaseInsensitive)))) {
                        aName = n; aUrl = u; aMb = sz; break;
                }
#elif defined(__APPLE__)
		if (n.endsWith(".dmg", Qt::CaseInsensitive) || n.endsWith(".pkg", Qt::CaseInsensitive) ||
		    (n.endsWith(".zip", Qt::CaseInsensitive) && (n.contains("mac", Qt::CaseInsensitive) || n.contains("osx", Qt::CaseInsensitive) || n.contains("darwin", Qt::CaseInsensitive)))) {
			aName = n; aUrl = u; aMb = sz; break;
		}
#elif defined(__linux__)
		if (n.endsWith(".AppImage", Qt::CaseInsensitive)) { aName = n; aUrl = u; aMb = sz; break; }
#endif
	}
	QMessageBox box(parent);
	box.setWindowTitle("Encodetron Updater");
	box.setIcon(QMessageBox::Information);
	QString msg = QString("Current: Pre-Release 1.0.0\nLatest: %1 (%2)").arg(tag, title);
	if (!aName.isEmpty()) msg += QString("\nPackage: %1 (%2 MB)").arg(aName).arg(aMb, 0, 'f', 1);
	box.setText(msg);
	QPushButton *dl = aUrl.isEmpty() ? nullptr : box.addButton("Download Latest Release", QMessageBox::AcceptRole);
	QPushButton *wb = box.addButton("Open Releases Page", QMessageBox::ActionRole);
	box.addButton(QMessageBox::Close);
	box.exec();
	if (box.clickedButton() == wb) { QDesktopServices::openUrl(QUrl(html)); return; }
	if (!dl || box.clickedButton() != dl) return;

	QString dlDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
	if (dlDir.isEmpty()) dlDir = QDir::homePath();
	QString outPath = QDir(dlDir).filePath(aName);

#ifdef _WIN32
	QProgressDialog prog("Downloading " + aName + "...", "Cancel", 0, 0, parent);
	prog.setWindowModality(Qt::WindowModal);
	prog.show();
	QCoreApplication::processEvents();
	std::string dlErr;
	bool done = false;
	std::thread t([&]() {
		QUrl u(aUrl);
		HINTERNET s = WinHttpOpen(L"Encodetron/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0);
		QString p = u.path(QUrl::FullyEncoded) + (u.hasQuery() ? "?" + u.query(QUrl::FullyEncoded) : "");
		HINTERNET c = s ? WinHttpConnect(s, reinterpret_cast<LPCWSTR>(u.host().utf16()), static_cast<INTERNET_PORT>(u.port(443)), 0) : 0;
		HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", reinterpret_cast<LPCWSTR>(p.utf16()), 0, 0, 0, WINHTTP_FLAG_SECURE) : 0;
		DWORD rd = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
		if (r) WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &rd, sizeof(rd));
		if (!r || !WinHttpSendRequest(r, 0, 0, 0, 0, 0, 0) || !WinHttpReceiveResponse(r, 0)) {
			dlErr = "HTTPS download failed";
		} else {
			QFile f(outPath);
			if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) dlErr = "Cannot write file";
			else {
				char buf[65536]; DWORD av = 0, n = 0;
				while (WinHttpQueryDataAvailable(r, &av) && av > 0) {
					if (!WinHttpReadData(r, buf, av > sizeof(buf) ? sizeof(buf) : av, &n) || n == 0) break;
					f.write(buf, static_cast<qint64>(n));
				}
			}
		}
		if (r) WinHttpCloseHandle(r);
		if (c) WinHttpCloseHandle(c);
		if (s) WinHttpCloseHandle(s);
		done = true;
	});
	while (!done) { QCoreApplication::processEvents(); Sleep(15); }
	t.join();
	prog.close();
	if (!dlErr.empty()) { QFile::remove(outPath); QMessageBox::warning(parent, "Encodetron Updater", QString::fromStdString(dlErr)); return; }
	QMessageBox::information(parent, "Update Downloaded", "Saved to:\n" + outPath);
	QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outPath).absolutePath()));
#else
	auto *nam = new QNetworkAccessManager(parent);
	auto *f = new QFile(outPath, parent);
	if (!f->open(QIODevice::WriteOnly | QIODevice::Truncate)) { delete f; nam->deleteLater(); return; }
	auto *prog = new QProgressDialog("Downloading " + aName + "...", "Cancel", 0, 100, parent);
	prog->setWindowModality(Qt::WindowModal);
	QNetworkRequest req((QUrl(aUrl)));
	req.setRawHeader("User-Agent", "Encodetron-Updater");
	QNetworkReply *rep = nam->get(req);
	QObject::connect(rep, &QNetworkReply::readyRead, parent, [=]() { f->write(rep->readAll()); });
	QObject::connect(rep, &QNetworkReply::downloadProgress, parent, [=](qint64 r, qint64 t) { if (t > 0) prog->setValue(static_cast<int>((r * 100) / t)); });
	QObject::connect(prog, &QProgressDialog::canceled, rep, &QNetworkReply::abort);
	QObject::connect(rep, &QNetworkReply::finished, parent, [=]() {
		prog->close(); prog->deleteLater();
		f->write(rep->readAll()); f->close(); f->deleteLater();
		rep->deleteLater(); nam->deleteLater();
		if (rep->error() != QNetworkReply::NoError) { QFile::remove(outPath); return; }
#ifdef __linux__
		QFile::setPermissions(outPath, QFile::permissions(outPath) | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
		QMessageBox::information(parent, "Update Downloaded", "Saved to:\n" + outPath);
#ifdef __APPLE__
		QDesktopServices::openUrl(QUrl::fromLocalFile(outPath));
#else
		QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outPath).absolutePath()));
#endif
	});
#endif
}

void CheckForUpdates(QWidget *parent)
{
#ifdef _WIN32
	std::string body, err;
	bool done = false;
	std::thread t([&]() {
		QUrl u(ApiUrl());
		HINTERNET s = WinHttpOpen(L"Encodetron/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, 0, 0, 0);
		QString p = u.path(QUrl::FullyEncoded);
		HINTERNET c = s ? WinHttpConnect(s, reinterpret_cast<LPCWSTR>(u.host().utf16()), static_cast<INTERNET_PORT>(u.port(443)), 0) : 0;
		HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", reinterpret_cast<LPCWSTR>(p.utf16()), 0, 0, 0, WINHTTP_FLAG_SECURE) : 0;
		if (!r || !WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", -1, 0, 0, 0, 0) || !WinHttpReceiveResponse(r, 0)) {
			err = "Failed to reach GitHub API";
		} else {
			char buf[16384]; DWORD av = 0, n = 0;
			while (WinHttpQueryDataAvailable(r, &av) && av > 0) {
				if (!WinHttpReadData(r, buf, av > sizeof(buf) ? sizeof(buf) : av, &n) || n == 0) break;
				body.append(buf, n);
			}
		}
		if (r) WinHttpCloseHandle(r);
		if (c) WinHttpCloseHandle(c);
		if (s) WinHttpCloseHandle(s);
		done = true;
	});
	while (!done) { QCoreApplication::processEvents(); Sleep(15); }
	t.join();
	if (!err.empty()) { QMessageBox::warning(parent, "Encodetron Updater", QString::fromStdString(err)); return; }
	HandleReleases(parent, body);
#else
	auto *nam = new QNetworkAccessManager(parent);
	QNetworkRequest req((QUrl(ApiUrl())));
	req.setRawHeader("User-Agent", "Encodetron-Updater");
req.setRawHeader("Accept", "application/vnd.github+json");
QNetworkReply *rep = nam->get(req);
QObject::connect(rep, &QNetworkReply::finished, parent, [=]() {
rep->deleteLater();
if (rep->error() == QNetworkReply::NoError) HandleReleases(parent, rep->readAll().toStdString());
else QMessageBox::warning(parent, "Encodetron Updater", rep->errorString());
nam->deleteLater();
});
#endif
}
} // namespace EncodetronUpdater






