#include "EncodetronUpdater.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QStandardPaths>
#include <QUrl>

#include <json11.hpp>

using namespace json11;

namespace EncodetronUpdater {

void CheckForUpdates(QWidget *parent)
{
	auto *nam = new QNetworkAccessManager(parent);
	QNetworkRequest req((QUrl("https://api.github.com/repos/KenIowns/Encodetron/releases")));
	req.setRawHeader("User-Agent", "Encodetron-Updater");
	req.setRawHeader("Accept", "application/vnd.github+json");

	QNetworkReply *reply = nam->get(req);
	QObject::connect(reply, &QNetworkReply::finished, parent, [parent, nam, reply]() {
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError) {
			QMessageBox::warning(parent, "Encodetron Updater",
			                     QString("Failed to check releases:\n%1").arg(reply->errorString()));
			nam->deleteLater();
			return;
		}

		std::string err;
		Json parsed = Json::parse(reply->readAll().toStdString(), err);
		const Json::array &releases = parsed.array_items();
		if (!err.empty() || releases.empty()) {
			QMessageBox::information(parent, "Encodetron Updater", "No releases found yet.");
			nam->deleteLater();
			return;
		}

		const Json &latest = releases[0];
		QString tag = QString::fromStdString(latest["tag_name"].string_value());
		QString title = QString::fromStdString(latest["name"].string_value());
		QString htmlUrl = QString::fromStdString(latest["html_url"].string_value());
		if (htmlUrl.isEmpty())
			htmlUrl = "https://github.com/KenIowns/Encodetron/releases";

		QString assetName;
		QString assetUrl;
		double assetMb = 0.0;

		for (const Json &a : latest["assets"].array_items()) {
			QString n = QString::fromStdString(a["name"].string_value());
			QString u = QString::fromStdString(a["browser_download_url"].string_value());
			double sz = static_cast<double>(a["size"].number_value()) / (1024.0 * 1024.0);
#ifdef _WIN32
			if (n.endsWith(".zip", Qt::CaseInsensitive) && n.contains("Windows", Qt::CaseInsensitive)) {
				assetName = n;
				assetUrl = u;
				assetMb = sz;
				break;
			}
#elif defined(__linux__)
			if (n.endsWith(".AppImage", Qt::CaseInsensitive)) {
				assetName = n;
				assetUrl = u;
				assetMb = sz;
				break;
			}
#endif
		}

		QMessageBox box(parent);
		box.setWindowTitle("Encodetron Updater");
		box.setIcon(QMessageBox::Information);
		QString info = QString("<b>Current Version:</b> Pre-Release 1.0.0<br>"
		                       "<b>Latest Release:</b> %1 (%2)<br>")
		                       .arg(tag, title);
		if (!assetName.isEmpty()) {
			info += QString("<b>Package:</b> %1 (%2 MB)").arg(assetName).arg(assetMb, 0, 'f', 1);
		}
		box.setText(info);

		QPushButton *dlBtn = nullptr;
		if (!assetUrl.isEmpty()) {
			dlBtn = box.addButton("Download Latest Release", QMessageBox::AcceptRole);
		}
		QPushButton *webBtn = box.addButton("Open Releases Page", QMessageBox::ActionRole);
		box.addButton(QMessageBox::Close);
		box.exec();

		if (box.clickedButton() == webBtn) {
			QDesktopServices::openUrl(QUrl(htmlUrl));
			nam->deleteLater();
			return;
		}

		if (!dlBtn || box.clickedButton() != dlBtn) {
			nam->deleteLater();
			return;
		}

		QString dlDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
		if (dlDir.isEmpty())
			dlDir = QDir::homePath();
		QString outPath = QDir(dlDir).filePath(assetName);

		auto *outFile = new QFile(outPath, parent);
		if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			QMessageBox::warning(parent, "Encodetron Updater",
			                     QString("Cannot write to:\n%1").arg(outPath));
			delete outFile;
			nam->deleteLater();
			return;
		}

		auto *prog = new QProgressDialog(QString("Downloading %1...").arg(assetName), "Cancel", 0, 100, parent);
		prog->setWindowTitle("Downloading Encodetron Update");
		prog->setWindowModality(Qt::WindowModal);
		prog->setMinimumDuration(0);
		prog->setValue(0);

		QNetworkRequest dlReq((QUrl(assetUrl)));
		dlReq.setRawHeader("User-Agent", "Encodetron-Updater");
		QNetworkReply *dlReply = nam->get(dlReq);

		QObject::connect(dlReply, &QNetworkReply::readyRead, parent, [outFile, dlReply]() {
			outFile->write(dlReply->readAll());
		});

		QObject::connect(dlReply, &QNetworkReply::downloadProgress, parent,
		                 [prog](qint64 rec, qint64 tot) {
			                 if (tot > 0) {
				                 prog->setValue(static_cast<int>((rec * 100) / tot));
			                 }
		                 });

		QObject::connect(prog, &QProgressDialog::canceled, dlReply, &QNetworkReply::abort);

		QObject::connect(dlReply, &QNetworkReply::finished, parent,
		                 [parent, nam, dlReply, outFile, prog, outPath]() {
			                 prog->close();
			                 prog->deleteLater();
			                 outFile->write(dlReply->readAll());
			                 outFile->close();
			                 outFile->deleteLater();
			                 dlReply->deleteLater();
			                 nam->deleteLater();

			                 if (dlReply->error() != QNetworkReply::NoError) {
				                 QFile::remove(outPath);
				                 if (dlReply->error() != QNetworkReply::OperationCanceledError) {
					                 QMessageBox::warning(parent, "Encodetron Updater",
					                                      QString("Download failed:\n%1").arg(dlReply->errorString()));
				                 }
				                 return;
			                 }

#ifdef __linux__
			                 QFile::setPermissions(outPath, QFile::permissions(outPath) | QFileDevice::ExeOwner |
			                                                        QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
			                 QMessageBox doneBox(parent);
			                 doneBox.setWindowTitle("Update Downloaded");
			                 doneBox.setIcon(QMessageBox::Information);
			                 doneBox.setText(QString("Saved latest release to:<br><b>%1</b>").arg(outPath));
			                 QPushButton *openBtn = doneBox.addButton("Open Folder", QMessageBox::ActionRole);
#ifdef __linux__
			                 QPushButton *runBtn = doneBox.addButton("Launch AppImage", QMessageBox::AcceptRole);
#endif
			                 doneBox.addButton(QMessageBox::Ok);
			                 doneBox.exec();

			                 if (doneBox.clickedButton() == openBtn) {
				                 QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outPath).absolutePath()));
			                 }
#ifdef __linux__
			                 else if (doneBox.clickedButton() == runBtn) {
				                 QProcess::startDetached(outPath, QStringList());
			                 }
#endif
		                 });
	});
}

} // namespace EncodetronUpdater
