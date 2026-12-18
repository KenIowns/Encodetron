#include <QProgressDialog>
#ifdef __clang__
#pragma clang diagnostic ignored "-Wunreachable-code"
#endif
#include <QColorDialog>
#pragma warning(disable : 4068 4996)
#include <QPointer>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QDesktopServices>
#include <QClipboard>
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#include "OBSBasicControls.hpp"
#include <qt-wrappers.hpp>
#include "OBSQTDisplay.hpp"
#include "OBSBasic.hpp"
#include "qt-wrappers.hpp"
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDockWidget>
#include <QMainWindow>
#include <QScrollArea>
#include <QStatusBar>
#include <QCryptographicHash>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

#include "moc_OBSBasicControls.cpp"

static obs_scene_t *g_encodetronStudioScene = nullptr;
extern "C" obs_scene_t *EncodetronGetStudioPreviewScene() { return g_encodetronStudioScene; }
namespace {
struct MediaAsset {
	QString path;
	QString name;
	int64_t durationMs = 0;
	bool audioOnly = false;
	bool isImage = false;
};

static QVector<float> extractAudioWaveformPeaks(const QString &path)
{
	QVector<float> peaks;
	if (path.isEmpty())
		return peaks;
	QProcess p;
	p.start("ffmpeg", {"-nostdin", "-v", "error", "-vn", "-i", path, "-ac", "1", "-ar", "2000", "-f", "s16le", "-"});
	if (!p.waitForFinished(15000))
		return peaks;
	QByteArray raw = p.readAllStandardOutput();
	const int16_t *samples = reinterpret_cast<const int16_t *>(raw.constData());
	int totalSamples = raw.size() / 2;
	if (totalSamples <= 0)
		return peaks;
	const int bins = 600;
	int step = std::max(1, totalSamples / bins);
	peaks.reserve(bins);
	float globalMax = 0.001f;
	for (int b = 0; b < bins; ++b) {
		int start = b * step;
		int end = std::min(totalSamples, start + step);
		int maxAmp = 0;
		for (int i = start; i < end; ++i) {
			int a = std::abs((int)samples[i]);
			if (a > maxAmp) maxAmp = a;
		}
		float v = maxAmp / 32768.0f;
		if (v > globalMax) globalMax = v;
		peaks.push_back(v);
	}
	/* Normalize visual display if quiet recording so waveform is always clearly visible */
	float norm = (globalMax > 0.005f && globalMax < 0.4f) ? (0.85f / globalMax) : 1.0f;
	for (float &v : peaks)
		v = std::clamp(v * norm, 0.06f, 1.0f);
	return peaks;
}

struct TimelineClip {
	int assetIndex = 0;
	int track = 0; /* 0=V1 Main, 1=V2 PiP, 2=A1 Audio, 3=A2 Voice, 4=T1 Text, 5=V3 Image */
	int64_t startMs = 0;
	int64_t endMs = 0;
	int64_t timelinePosMs = 0;
	double gainDb = 0.0;
	QString overlayText;
	QString fontFamily = "Sans Serif";
	int fontSize = 56;
	double opacity = 1.0;
	double contrast = 0.0;
	double brightness = 0.0;
	double saturation = 0.0;
	double gamma = 0.0;
	double hueShift = 0.0;
	QString lutPath;
	double scale = 1.0;
	double posX = 0.0;
	double posY = 0.0;
	double rotation = 0.0;
	double speed = 1.0;
	bool keyframeAnim = false;
	double endScale = 1.0;
	double endPosX = 0.0;
	double endPosY = 0.0;
	double endRotation = 0.0;
	double endOpacity = 1.0;
	double tiltX = 0.0;
	double tiltY = 0.0;
	double endTiltX = 0.0;
	double endTiltY = 0.0;
	double tiltZ = 0.0;
	double endTiltZ = 0.0;
	double tiltZ2 = 0.0;
	double endTiltZ2 = 0.0;
	int extrudeDepth = 8;
	uint32_t textColor = 0xFFFFFFFF;
};

class MultiTrackTimelineWidget : public QWidget {
public:
	explicit MultiTrackTimelineWidget(QWidget *parent = nullptr) : QWidget(parent)
	{
		setMinimumHeight(340);
		setMouseTracking(true);
		setAcceptDrops(true);
		setCursor(Qt::PointingHandCursor);
	}

	int64_t durationMs = 0;
	int64_t currentMs = 0;
	int fadeMs = 500;
	int64_t vfxStartMs = -1, vfxEndMs = -1;
	int selectedClip = -1;
	QList<MediaAsset> assets;
	QList<TimelineClip> clips;
	std::function<void(int64_t)> onSeek;
	std::function<void(int)> onClipSelected;
	std::function<void()> onClipsEdited;
	std::function<void()> onBeforeEdit;
	std::function<void(const QStringList &, int, int64_t)> onFilesDropped;
	int dragMode = 0;
	double dragStartX = 0;
	int64_t origPos = 0, origIn = 0, origOut = 0, dragSpanMs = 0;

	int64_t effectiveSpanMs() const { int64_t m = totalTimelineMs(); return (dragMode > 0 && dragSpanMs > 0) ? dragSpanMs : std::max<int64_t>(m, 1000); }
	int64_t totalTimelineMs() const
	{
		int64_t maxEnd = durationMs;
		for (const auto &c : clips) {
			int64_t len = std::max((int64_t)50, c.endMs - c.startMs);
			maxEnd = std::max(maxEnd, c.timelinePosMs + len);
		}
		return maxEnd;
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		QRect outer = rect().adjusted(4, 4, -4, -4);
		p.setPen(QPen(QColor(85, 90, 102), 1));
		p.setBrush(QColor(22, 25, 32));
		p.drawRoundedRect(outer, 6, 6);

		int64_t spanMs = totalTimelineMs() > 0 ? effectiveSpanMs() : 0;
		if (spanMs <= 0) {
			p.setPen(QColor(150, 155, 165));
			p.drawText(outer, Qt::AlignCenter,
				   "1. + Add Media Files  →  2. Arrange on T1 / V3 / V1 / V2 / A1 / A2 or Record Voiceover  →  3. Fast Export");
			return;
		}

		const char *trackNames[6] = {"T1 Text", "V3 Image", "V1 Main", "V2 PiP", "A1 Audio", "A2 Voice"};
		const QColor trackColors[6] = {
			QColor(135, 85, 225, 225), QColor(35, 185, 195, 220), QColor(42, 165, 95, 215),
			QColor(55, 130, 230, 215), QColor(195, 130, 45, 215), QColor(185, 65, 135, 215),
		};

		int labelW = 68;
		QRect tracksRect = outer.adjusted(labelW, 4, -6, -4);
		int laneH = tracksRect.height() / 6;

		auto xForMs = [&](int64_t ms) -> int {
			double ratio = std::clamp((double)ms / (double)spanMs, 0.0, 1.0);
			return tracksRect.left() + (int)(ratio * tracksRect.width());
		};

		for (int t = 0; t < 6; t++) {
			int y = tracksRect.top() + t * laneH;
			QRect lblR(outer.left() + 6, y + 2, labelW - 10, laneH - 4);
			p.setPen(QColor(185, 192, 205));
			p.drawText(lblR, Qt::AlignVCenter | Qt::AlignLeft, trackNames[t]);

			QRect laneR(tracksRect.left(), y + 2, tracksRect.width(), laneH - 4);
			p.setPen(QPen(QColor(48, 53, 64), 1));
			p.setBrush(QColor(30, 34, 43));
			p.drawRoundedRect(laneR, 4, 4);
		}

		int laneOf[6] = {2, 3, 4, 5, 0, 1};
		for (qsizetype i = 0; i < clips.size(); i++) {
			const auto &c = clips[i];
			int t = laneOf[std::clamp(c.track, 0, 5)];
			int y = tracksRect.top() + t * laneH;
			int x1 = xForMs(c.timelinePosMs);
			int x2 = xForMs(c.timelinePosMs + std::max((int64_t)50, c.endMs - c.startMs));
			QRect cr(x1 + 1, y + 4, std::max(4, x2 - x1 - 2), laneH - 8);
			p.setPen(QPen(i == selectedClip ? QColor(255, 230, 90) : QColor(220, 230, 245, 160),
				      i == selectedClip ? 2 : 1));
			p.setBrush(trackColors[t]);
			p.drawRoundedRect(cr, 4, 4);

			if ((c.track == 2 || c.track == 3) && c.assetIndex >= 0 && c.assetIndex < assets.size() && cr.width() > 16) {
			static QHash<QString, QVector<float>> waveCache;
			const QString &ap = assets[c.assetIndex].path;
			if (!waveCache.contains(ap)) {
				auto res = extractAudioWaveformPeaks(ap);
				if (!res.isEmpty())
					waveCache.insert(ap, res);
			}
			if (waveCache.contains(ap)) {
				const auto &pk = waveCache[ap];
				p.setPen(QPen(QColor(255, 255, 255, 210), 1));
				int midY = cr.center().y();
				int halfH = std::max(3, (cr.height() - 4) / 2);
				float gainMul = (float)std::pow(10.0, c.gainDb / 20.0);
				int w = cr.width();
				for (int px = 1; px < w - 1; px += 2) {
					int idx = std::min((int)pk.size() - 1, (px * (int)pk.size()) / w);
					int barH = std::clamp((int)(pk[idx] * gainMul * halfH), 2, halfH);
					p.drawLine(cr.left() + px, midY - barH, cr.left() + px, midY + barH);
				}
			}
		}
		if (cr.width() > 36 && (c.track == 4 || (c.assetIndex >= 0 && c.assetIndex < assets.size()))) {
			p.setPen(Qt::white);
			QString kfTag = c.keyframeAnim ? " 🔑" : "";
			p.drawText(cr.adjusted(5, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
				   QString("#%1 %2%3").arg(i + 1).arg(c.track == 4 ? c.overlayText : assets[c.assetIndex].name, kfTag));
		}
		}

		if (vfxStartMs >= 0) {
			int vx1 = xForMs(vfxStartMs);
			if (vfxEndMs > vfxStartMs) {
				int vx2 = xForMs(vfxEndMs);
				QRect vxR(vx1, tracksRect.top(), std::max(4, vx2 - vx1), tracksRect.height());
				p.setPen(QPen(QColor(110, 215, 255, 220), 2, Qt::DashLine));
				p.setBrush(QColor(80, 195, 255, 45));
				p.drawRect(vxR);
				p.setPen(QColor(160, 230, 255));
				p.drawText(vxR.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft, "✨ VFX");
			} else {
				p.setPen(QPen(QColor(110, 215, 255, 230), 2, Qt::DashLine));
				p.drawLine(vx1, tracksRect.top() - 2, vx1, tracksRect.bottom() + 2);
			}
		}

		int cx = xForMs(currentMs);
		p.setPen(QPen(QColor(255, 65, 65), 2));
		p.drawLine(cx, tracksRect.top() - 2, cx, tracksRect.bottom() + 2);
	}

	void mousePressEvent(QMouseEvent *e) override
	{
		if (e->button() != Qt::LeftButton)
			return;
		QRect tr = rect().adjusted(72, 8, -10, -8);
		int64_t sp = effectiveSpanMs();
		int laneOf[6] = {2, 3, 4, 5, 0, 1};
		for (int i = (int)clips.size() - 1; i >= 0; i--) {
			int y = tr.top() + laneOf[std::clamp(clips[i].track, 0, 5)] * (tr.height() / 6);
			int x1 = tr.left() + (int)(std::clamp((double)clips[i].timelinePosMs / sp, 0.0, 1.0) * tr.width());
			int x2 = tr.left() + (int)(std::clamp((double)(clips[i].timelinePosMs + std::max<int64_t>(50, clips[i].endMs - clips[i].startMs)) / sp, 0.0, 1.0) * tr.width());
			QRect cr(x1, y + 4, std::max(8, x2 - x1), tr.height() / 6 - 8);
			if (cr.contains(e->position().toPoint())) {
				selectedClip = i;
				dragStartX = e->position().x();
				dragSpanMs = sp;
				origPos = clips[i].timelinePosMs;
				origIn = clips[i].startMs;
				origOut = clips[i].endMs;
				int edgeW = cr.width() >= 28 ? 4 : 0; dragMode = (edgeW > 0 && e->position().x() - cr.left() <= edgeW) ? 2 : ((edgeW > 0 && cr.right() - e->position().x() <= edgeW) ? 3 : 1);
				if (onClipSelected)
					onClipSelected(i);
				update();
				return;
			}
		}
		dragMode = 4;
		handleSeek(e->position().x());
	}

	void mouseMoveEvent(QMouseEvent *e) override
	{
		if (!(e->buttons() & Qt::LeftButton))
			return;
		if (dragMode == 4) {
			handleSeek(e->position().x());
			return;
		}
		if (selectedClip < 0 || selectedClip >= clips.size())
			return;
		QRect tr = rect().adjusted(72, 8, -10, -8);
		int64_t sp = effectiveSpanMs();
		int64_t dMs = (int64_t)(((e->position().x() - dragStartX) / std::max(1, tr.width())) * sp);
		auto &cl = clips[selectedClip];
		if (dragMode == 1) {
			int64_t np = std::max<int64_t>(0, origPos + dMs);
			if (cl.assetIndex < 0) {
					cl.track = 4;
				} else {
					int lane = std::clamp((int)((e->position().y() - tr.top()) / std::max(1, tr.height() / 6)), 0, 5);
					int trkOf[6] = {4, 5, 0, 1, 2, 3};
					cl.track = trkOf[lane];
				}
			int64_t clLen = std::max<int64_t>(50, cl.endMs - cl.startMs);
			for (int j = 0; j < clips.size(); j++) {
				if (j == selectedClip || clips[j].track != cl.track)
					continue;
				int64_t oS = clips[j].timelinePosMs;
				int64_t oE = oS + std::max<int64_t>(50, clips[j].endMs - clips[j].startMs);
				if (cl.track == 4 && std::abs(np - oS) < 250)
					np = oS;
				else if (std::abs(np - oE) < 250)
					np = oE;
				else if (std::abs((np + clLen) - oS) < 250)
					np = std::max<int64_t>(0, oS - clLen);
			}
			cl.timelinePosMs = np;
		} else if (dragMode == 2) {
			int64_t k = std::clamp(dMs, std::max(-origIn, -origPos), (origOut - origIn) - 100);
			cl.startMs = origIn + k;
			cl.timelinePosMs = origPos + k;
		} else if (dragMode == 3) {
			cl.endMs = std::max(cl.startMs + 100, origOut + dMs);
		}
		update();
	}

	void mouseReleaseEvent(QMouseEvent *) override
	{
		dragMode = 0;
		dragSpanMs = 0;
		if (onClipsEdited)
			onClipsEdited();
		update();
	}

	void dragEnterEvent(QDragEnterEvent *e) override
	{
		if (e->mimeData()->hasUrls())
			e->acceptProposedAction();
	}

	void dropEvent(QDropEvent *e) override
	{
		QStringList ps;
		for (const QUrl &u : e->mimeData()->urls())
			if (u.isLocalFile())
				ps.append(u.toLocalFile());
		if (ps.isEmpty() || !onFilesDropped)
			return;
		QRect tr = rect().adjusted(72, 8, -10, -8);
		int dl = std::clamp((int)((e->position().y() - tr.top()) / std::max(1, tr.height() / 6)), 0, 5);
		int dTrk[6] = {4, 5, 0, 1, 2, 3};
		int64_t pos = (int64_t)(std::clamp((e->position().x() - tr.left()) / std::max(1, tr.width()), 0.0, 1.0) * effectiveSpanMs());
		onFilesDropped(ps, dTrk[dl], pos);
	}

private:
	void handleSeek(double x)
	{
		int64_t sp = totalTimelineMs();
		if (sp > 0 && onSeek) {
			QRect tr = rect().adjusted(72, 8, -10, -8);
			onSeek((int64_t)(std::clamp((x - tr.left()) / std::max(1, tr.width()), 0.0, 1.0) * sp));
		}
	}
};


static QString encodetronStudioLogDir()
{
	char logDir[512];
	if (GetAppConfigPath(logDir, sizeof(logDir), "obs-studio/logs/video-studio") <= 0)
		return QDir::tempPath() + "/encodetron-video-studio-logs";
	QString dir = QString::fromUtf8(logDir);
	QDir().mkpath(dir);
	return dir;
}

static QString encodetronStudioLogFile()
{
	return encodetronStudioLogDir() + "/video-studio.log";
}

static void encodetronStudioLog(const QString &msg)
{
	const QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz") + " | " + msg;
	blog(LOG_INFO, "[Video Studio] %s", msg.toUtf8().constData());
	QFile f(encodetronStudioLogFile());
	if (f.open(QIODevice::Append | QIODevice::Text)) {
		QTextStream out(&f);
		out << line << "\n";
	}
}


static QString readCurrentObsLogText()
{
	char obsLogDir[512];
	if (GetAppConfigPath(obsLogDir, sizeof(obsLogDir), "obs-studio/logs") <= 0)
		return "Could not locate Encodetron logs directory.";
	QDir d(QString::fromUtf8(obsLogDir));
	const QStringList logs = d.entryList(QStringList() << "*.txt" << "*.log", QDir::Files, QDir::Time);
	if (logs.isEmpty())
		return "No Encodetron log files found in: " + d.absolutePath();
	QFile lf(d.filePath(logs.first()));
	if (!lf.open(QIODevice::ReadOnly | QIODevice::Text))
		return "Failed to open log file: " + d.filePath(logs.first());
	return QString::fromUtf8(lf.readAll());
}

static void openEncodetronObsLogViewerDialog(QWidget *parent)
{
	auto *dlg = new QDialog(parent);
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setWindowTitle("Encodetron Log Viewer");
	dlg->resize(920, 560);
	auto *lay = new QVBoxLayout(dlg);
	auto *edit = new QPlainTextEdit(dlg);
	edit->setReadOnly(true);
	edit->setPlainText(readCurrentObsLogText());
	edit->moveCursor(QTextCursor::End);
	lay->addWidget(edit);

	auto *btnRow = new QHBoxLayout();
	auto *refreshBtn = new QPushButton("Refresh", dlg);
	auto *openFolderBtn = new QPushButton("Open Encodetron Logs Folder", dlg);
	auto *copyBtn = new QPushButton("Copy Logs", dlg);
	auto *closeBtn = new QPushButton("Close", dlg);
	btnRow->addWidget(refreshBtn);
	btnRow->addWidget(openFolderBtn);
	btnRow->addWidget(copyBtn);
	btnRow->addStretch();
	btnRow->addWidget(closeBtn);
	lay->addLayout(btnRow);

	QObject::connect(refreshBtn, &QPushButton::clicked, dlg, [edit]() {
		edit->setPlainText(readCurrentObsLogText());
		edit->moveCursor(QTextCursor::End);
	});
	QObject::connect(openFolderBtn, &QPushButton::clicked, dlg, []() {
		char obsLogDir[512];
		if (GetAppConfigPath(obsLogDir, sizeof(obsLogDir), "obs-studio/logs") > 0)
			QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromUtf8(obsLogDir)));
	});
	QObject::connect(copyBtn, &QPushButton::clicked, dlg, [edit]() {
		if (auto *cb = QGuiApplication::clipboard())
			cb->setText(edit->toPlainText());
	});
	QObject::connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
	dlg->show();
}

static void openEncodetronVideoStudioLogsDialog(QWidget *parent)
{
	encodetronStudioLog("Opened Video Studio Logs viewer");
	QString content;
	QFile f(encodetronStudioLogFile());
	if (f.open(QIODevice::ReadOnly | QIODevice::Text))
		content = QString::fromUtf8(f.readAll());

	char obsLogDir[512];
	if (GetAppConfigPath(obsLogDir, sizeof(obsLogDir), "obs-studio/logs") > 0) {
		QDir d(QString::fromUtf8(obsLogDir));
		const QStringList logs = d.entryList(QStringList() << "*.txt" << "*.log", QDir::Files, QDir::Time);
		if (!logs.isEmpty()) {
			QFile lf(d.filePath(logs.first()));
			if (lf.open(QIODevice::ReadOnly | QIODevice::Text)) {
				const QString all = QString::fromUtf8(lf.readAll());
				QStringList matched;
				for (const QString &l : all.split('\n')) {
					if (l.contains("Video Studio", Qt::CaseInsensitive) || l.contains("Encodetron", Qt::CaseInsensitive) || l.contains("Studio A", Qt::CaseInsensitive))
						matched << l;
				}
				if (!matched.isEmpty()) {
					content += "\n--- Current Encodetron Session Video Studio Entries ---\n" + matched.join("\n") + "\n";
				}
			}
		}
	}
	if (content.trimmed().isEmpty())
		content = "No Video Studio log entries recorded yet.\nLog directory: " + encodetronStudioLogDir();

	auto *dlg = new QDialog(parent);
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setWindowTitle("Video Studio Logs");
	dlg->resize(820, 480);
	auto *lay = new QVBoxLayout(dlg);
	auto *edit = new QPlainTextEdit(dlg);
	edit->setReadOnly(true);
	edit->setPlainText(content);
	edit->moveCursor(QTextCursor::End);
	lay->addWidget(edit);

	auto *btnRow = new QHBoxLayout();
	auto *openFolderBtn = new QPushButton("Open Video Studio Logs Folder", dlg);
	auto *copyBtn = new QPushButton("Copy Logs", dlg);
	auto *closeBtn = new QPushButton("Close", dlg);
	btnRow->addWidget(openFolderBtn);
	btnRow->addWidget(copyBtn);
	btnRow->addStretch();
	btnRow->addWidget(closeBtn);
	lay->addLayout(btnRow);

	QObject::connect(openFolderBtn, &QPushButton::clicked, dlg, []() {
		QDesktopServices::openUrl(QUrl::fromLocalFile(encodetronStudioLogDir()));
	});
	QObject::connect(copyBtn, &QPushButton::clicked, dlg, [edit]() {
		if (auto *cb = QGuiApplication::clipboard())
			cb->setText(edit->toPlainText());
	});
	QObject::connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
	dlg->show();
}

class EncodetronVideoStudioDialog : public QWidget {
public:
	explicit EncodetronVideoStudioDialog(QWidget *parent = nullptr) : QWidget(parent)
	{
		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(6, 4, 6, 4);
	root->setSpacing(5);

		auto *mediaRow = new QHBoxLayout();
		auto *addFilesBtn = new QPushButton("+ Add Media Files...", this);
		assetCombo = new QComboBox(this);
		assetCombo->setMinimumWidth(220);
		connect(assetCombo, &QComboBox::currentIndexChanged, this, [this](int idx) { selectAssetForPreview(idx); });

		auto *remMediaBtn = new QPushButton("🗑 Remove Media", this);
		connect(remMediaBtn, &QPushButton::clicked, this, [this]() {
			int idx = assetCombo->currentIndex();
			if (idx < 0 || idx >= assets.size())
				return;
			pushUndo();
			QString delPath = assets[idx].path;
			for (int i = (int)clips.size() - 1; i >= 0; i--) {
				if (clips[i].assetIndex == idx)
					clips.removeAt(i);
				else if (clips[i].assetIndex > idx)
					clips[i].assetIndex--;
			}
			assets.removeAt(idx);
for (int k = 0; k < 6; k++)
auxAssetIdx[k] = -1;
QSignalBlocker sb(assetCombo);
assetCombo->removeItem(idx);
for (int i = 0; i < assetCombo->count(); i++)
assetCombo->setItemData(i, i);
int nextIdx = std::min(idx, (int)assets.size() - 1);
assetCombo->setCurrentIndex(nextIdx);
sb.unblock();
if (nextIdx >= 0) {
selectAssetForPreview(nextIdx);
} else {
activeAssetIdx = -1;
timelinePlayMs = 0;
timelinePlaying = false;
}
removeUnusedStudioSources(delPath);
refreshList();
		qApp->installEventFilter(this);
updateUi();
statusLabel->setText(QString("Media removed (%1 file(s) remaining).").arg(assets.size()));
});
recVoiceBtn = new QPushButton("● Record Voiceover (Mic)", this);
connect(recVoiceBtn, &QPushButton::clicked, this, [this]() { toggleVoiceoverRecord(); });
auto *saveProjBtn = new QPushButton("💾 Save .ETM", this);
auto *loadProjBtn = new QPushButton("📂 Load .ETM", this);
connect(saveProjBtn, &QPushButton::clicked, this, [this]() { saveProjectAsDialog(); });
connect(loadProjBtn, &QPushButton::clicked, this, [this]() { loadProjectFromDialog(); });
auto *scSave = new QShortcut(QKeySequence::Save, this);
scSave->setContext(Qt::WidgetWithChildrenShortcut);
connect(scSave, &QShortcut::activated, this, [this]() { saveProjectAsDialog(); });
mediaRow->addWidget(addFilesBtn);
mediaRow->addWidget(saveProjBtn);
mediaRow->addWidget(loadProjBtn);
mediaRow->addWidget(new QLabel("Active Clip:", this));
mediaRow->addWidget(assetCombo, 1);
auto *fileFiltersBtn = new QPushButton("🎛 File Filters", this);
fileFiltersBtn->setToolTip("Open native Encodetron Filters for the selected Media File (applies to all clips using this file)");
connect(fileFiltersBtn, &QPushButton::clicked, this, [this]() { openActiveAssetFilters(); });
mediaRow->addWidget(remMediaBtn);
mediaRow->addWidget(fileFiltersBtn);
mediaRow->addWidget(recVoiceBtn);
root->addLayout(mediaRow);
timelineBar = new MultiTrackTimelineWidget(this);
timelineBar->onSeek = [this](int64_t tMs) {
timelinePlayMs = std::max<int64_t>(0, tMs);
syncAllTracksAt(timelinePlayMs);
};
timelineBar->onClipSelected = [this](int i) {
if (i >= 0 && i < clips.size() && opacitySpin) { isSyncingClipUi = true; opacitySpin->setValue((int)std::lround(clips[i].opacity * 100.0)); isSyncingClipUi = false; }
if (i >= 0 && i < clipList->count())
clipList->setCurrentRow(i);
};
timelineBar->onBeforeEdit = [this]() { pushUndo(); };
timelineBar->onClipsEdited = [this]() {
	clips = timelineBar->clips;
	refreshList();
	syncAllTracksAt(timelinePlayMs);
	saveProjectAutoBackup();
};
timelineBar->onFilesDropped = [this](const QStringList &ps, int t, int64_t pos) { pushUndo();
for (const QString &f : ps) {
bool im = isImagePath(f);
int64_t pd = probeDurationMs(f);
if (im && pd <= 0)
pd = 4000;
MediaAsset a{f, QFileInfo(f).fileName(), pd, isAudioOnlyPath(f), im};
assets.append(a);
int ai = (int)assets.size() - 1;
assetCombo->addItem(QString("[%1] %2").arg(ai + 1).arg(a.name), ai);
int64_t d = a.durationMs > 0 ? a.durationMs : 5000;
int trk = a.isImage ? 5 : (a.audioOnly && (t < 2 || t > 3) ? 2 : t);
clips.append({ai, trk, 0, d, pos, 0.0, {}, "Sans Serif", 56});
if (trk == 0 && !a.audioOnly)
clips.append({ai, 2, 0, d, pos, 0.0, {}, "Sans Serif", 56});
pos += d;
}
refreshList();
updateUi();
};
root->addWidget(timelineBar);
auto *navRow = new QHBoxLayout();
playPauseBtn = new QPushButton("▶", this);
auto *b5 = new QPushButton("-5s", this);
auto *b1 = new QPushButton("-1s", this);
auto *f1 = new QPushButton("+1s", this);
auto *f5 = new QPushButton("+5s", this);
timeLabel = new QLabel("00:00.0 / 00:00.0", this);
undoBtn = new QPushButton("↶ Undo", this);
redoBtn = new QPushButton("↷ Redo", this);
undoBtn->setEnabled(false);
redoBtn->setEnabled(false);
auto *copyBtn = new QPushButton("📋 Copy", this);
pasteBtn = new QPushButton("📥 Paste", this);
pasteBtn->setEnabled(false);
connect(undoBtn, &QPushButton::clicked, this, [this]() { undo(); });
connect(redoBtn, &QPushButton::clicked, this, [this]() { redo(); });
connect(copyBtn, &QPushButton::clicked, this, [this]() { copySelectedClip(); });
connect(pasteBtn, &QPushButton::clicked, this, [this]() { pasteClipboardClip(); });
auto *scUndo = new QShortcut(QKeySequence::Undo, this);
scUndo->setContext(Qt::WidgetWithChildrenShortcut);
connect(scUndo, &QShortcut::activated, this, [this]() { undo(); });
auto *scRedo = new QShortcut(QKeySequence::Redo, this);
scRedo->setContext(Qt::WidgetWithChildrenShortcut);
connect(scRedo, &QShortcut::activated, this, [this]() { redo(); });
auto *scRedoY = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this);
scRedoY->setContext(Qt::WidgetWithChildrenShortcut);
connect(scRedoY, &QShortcut::activated, this, [this]() { redo(); });
auto *scCopy = new QShortcut(QKeySequence::Copy, this);
scCopy->setContext(Qt::WidgetWithChildrenShortcut);
connect(scCopy, &QShortcut::activated, this, [this]() { if (!textInput->hasFocus()) copySelectedClip(); });
auto *scPaste = new QShortcut(QKeySequence::Paste, this);
scPaste->setContext(Qt::WidgetWithChildrenShortcut);
connect(scPaste, &QShortcut::activated, this, [this]() { if (!textInput->hasFocus()) pasteClipboardClip(); });
auto *scDel = new QShortcut(QKeySequence::Delete, this);
scDel->setContext(Qt::WidgetWithChildrenShortcut);
connect(scDel, &QShortcut::activated, this, [this]() { if (!textInput->hasFocus()) deleteSelectedClip(); });
navRow->setSpacing(2);
for (QPushButton *nb : {playPauseBtn, b5, b1, f1, f5, undoBtn, redoBtn, copyBtn, pasteBtn}) {
        if (!nb) continue;
        nb->setMaximumHeight(22);
        nb->setStyleSheet("padding: 1px 4px;");
}
if (undoBtn) { undoBtn->setText("↶"); undoBtn->setToolTip("Undo (Ctrl+Z)"); }
if (redoBtn) { redoBtn->setText("↷"); redoBtn->setToolTip("Redo (Ctrl+Y)"); }
if (copyBtn) { copyBtn->setText("📋"); copyBtn->setToolTip("Copy Clip (Ctrl+C)"); }
if (pasteBtn) { pasteBtn->setText("📥"); pasteBtn->setToolTip("Paste Clip (Ctrl+V)"); }
navRow->setSpacing(2);
for (QPushButton *nb : {playPauseBtn, b5, b1, f1, f5, undoBtn, redoBtn, copyBtn, pasteBtn}) {
        if (!nb) continue;
        nb->setMaximumHeight(22);
        nb->setStyleSheet("padding: 1px 4px;");
}
if (undoBtn) { undoBtn->setText("↶"); undoBtn->setToolTip("Undo (Ctrl+Z)"); }
if (redoBtn) { redoBtn->setText("↷"); redoBtn->setToolTip("Redo (Ctrl+Y)"); }
if (copyBtn) { copyBtn->setText("📋"); copyBtn->setToolTip("Copy Clip (Ctrl+C)"); }
if (pasteBtn) { pasteBtn->setText("📥"); pasteBtn->setToolTip("Paste Clip (Ctrl+V)"); }
if (playPauseBtn) { playPauseBtn->setToolTip("Play / Pause (Space)"); playPauseBtn->setMaximumWidth(32); }
navRow->addWidget(playPauseBtn);
navRow->addWidget(b5);
navRow->addWidget(b1);
navRow->addWidget(f1);
navRow->addWidget(f5);
navRow->addWidget(undoBtn);
navRow->addWidget(redoBtn);
navRow->addWidget(copyBtn);
navRow->addWidget(pasteBtn);
auto *vfxTitle = new QLabel("<b>✨ VFX:</b>", this);
vfxTitle->setStyleSheet("color: #7cc4ff; padding-left: 2px;");
brightnessCombo = new QComboBox(this);
brightnessCombo->addItem("Auto (Original)", 0);
brightnessCombo->addItem("HDR → SDR (+Light)", 1);
brightnessCombo->addItem("HDR → SDR (+Strong)", 2);
brightnessCombo->setMaximumWidth(86);
brightnessCombo->setMaximumWidth(92);
connect(brightnessCombo, &QComboBox::currentIndexChanged, this, [this](int idx) { applyStudioBrightness(idx); saveStudioPrefs(); });
transTypeCombo = new QComboBox(this);
transTypeCombo->addItem("Crossfade (Image)", "fade");
transTypeCombo->addItem("Black ↔ Video", "fadeblack");
transTypeCombo->addItem("White ↔ Video", "fadewhite");
transTypeCombo->addItem("Wipe / Peel Left", "wipeleft");
transTypeCombo->addItem("Wipe / Peel Right", "wiperight");
transTypeCombo->addItem("Slide Left", "slideleft");
transTypeCombo->addItem("Slide Right", "slideright");
transTypeCombo->addItem("Rotation / Swirl", "radial");
transTypeCombo->addItem("Zoom In", "zoomin");
transTypeCombo->addItem("Circle Wipe", "circleopen");
transTypeCombo->setToolTip("Transition / Fade In & Out Effect");
transTypeCombo->setMaximumWidth(95);
transTypeCombo->setMaximumWidth(105);

fadeCombo = new QComboBox(this);
fadeCombo->addItem("Hard Cut (0s)", 0);
fadeCombo->addItem("0.3s", 300);
fadeCombo->addItem("0.5s", 500);
fadeCombo->addItem("1.0s", 1000);
fadeCombo->addItem("1.5s", 1500);
fadeCombo->addItem("2.0s", 2000);
fadeCombo->setCurrentIndex(2);
fadeCombo->setMaximumWidth(56);
fadeCombo->setMaximumWidth(62);


transDirCombo = new QComboBox(this);
transDirCombo->addItem("Start Only (Fade In)", "in");
transDirCombo->addItem("End Only (Fade Out)", "out");
transDirCombo->addItem("Start + End", "both");
transDirCombo->setToolTip("Apply effect only at Start (Fade In), only at End (Fade Out), or Both");
transDirCombo->setMaximumWidth(84);
transDirCombo->setMaximumWidth(95);
connect(transDirCombo, &QComboBox::currentIndexChanged, this, [this](int) { syncAllTracksAt(currentPlayheadMs); saveStudioPrefs(); });
navRow->addWidget(vfxTitle);
navRow->addWidget(transTypeCombo);
navRow->addWidget(fadeCombo);
navRow->addWidget(transDirCombo);
auto *setVfxInBtn = new QPushButton("[VFX", this); setVfxInBtn->setMaximumHeight(22); setVfxInBtn->setStyleSheet("padding: 1px 4px;");
auto *setVfxOutBtn = new QPushButton("VFX]", this); setVfxOutBtn->setMaximumHeight(22); setVfxOutBtn->setStyleSheet("padding: 1px 4px;");
auto *clrVfxBtn = new QPushButton("↺", this);
setVfxInBtn->setToolTip("Set VFX start point to current playhead position");
setVfxOutBtn->setToolTip("Set VFX end point to current playhead position");
clrVfxBtn->setToolTip("Reset custom VFX range back to Auto (clip start/end)");
clrVfxBtn->setStyleSheet("padding: 1px 4px;");
clrVfxBtn->setMaximumWidth(32);
vfxRangeLabel = new QLabel("VFX: Auto", this);
vfxRangeLabel->setStyleSheet("color: #9ad8ff; padding: 0 4px;");
auto updateVfxRangeUi = [this]() {
        if (timelineBar) {
                timelineBar->vfxStartMs = vfxStartMs;
                timelineBar->vfxEndMs = vfxEndMs;
                timelineBar->update();
        }
        if (vfxRangeLabel) {
                if (vfxStartMs >= 0 && vfxEndMs > vfxStartMs) {
                        auto fmtT = [](int64_t ms) {
                                int s = (int)(ms / 1000);
                                int d = (int)((ms % 1000) / 100);
                                return QString("%1:%2.%3").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0')).arg(d);
                        };
                        vfxRangeLabel->setText(QString("VFX: %1 → %2").arg(fmtT(vfxStartMs), fmtT(vfxEndMs)));
                } else {
                        vfxRangeLabel->setText("VFX: Auto");
                }
        }
        syncAllTracksAt(currentPlayheadMs);
};
connect(setVfxInBtn, &QPushButton::clicked, this, [this, updateVfxRangeUi]() {
        vfxStartMs = currentPlayheadMs;
        int64_t defLen = std::max<int64_t>(500, fadeCombo ? fadeCombo->currentData().toInt() : 500);
        if (vfxEndMs <= vfxStartMs)
                vfxEndMs = vfxStartMs + defLen;
        if (fadeCombo && fadeCombo->currentData().toInt() == 0)
                fadeCombo->setCurrentIndex(2);
        updateVfxRangeUi();
});
connect(setVfxOutBtn, &QPushButton::clicked, this, [this, updateVfxRangeUi]() {
        vfxEndMs = currentPlayheadMs;
        int64_t defLen = std::max<int64_t>(500, fadeCombo ? fadeCombo->currentData().toInt() : 500);
        if (vfxStartMs < 0 || vfxStartMs >= vfxEndMs)
                vfxStartMs = std::max<int64_t>(0, vfxEndMs - defLen);
        if (fadeCombo && fadeCombo->currentData().toInt() == 0)
                fadeCombo->setCurrentIndex(2);
        updateVfxRangeUi();
});
connect(clrVfxBtn, &QPushButton::clicked, this, [this, updateVfxRangeUi]() {
        vfxStartMs = -1;
        vfxEndMs = -1;
        updateVfxRangeUi();
});
navRow->addWidget(setVfxInBtn);
navRow->addWidget(setVfxOutBtn);
navRow->addWidget(clrVfxBtn);
navRow->addWidget(vfxRangeLabel);
navRow->addWidget(brightnessCombo);
auto *rippleDelBtn = new QPushButton("⌫ Ripple Del", this);
rippleDelBtn->setToolTip("Delete selected clip and close gap on track (Shift+Del)");
auto *colorToggleBtn = new QPushButton("🎨 Color & Transform", this);
colorToggleBtn->setCheckable(true);
colorToggleBtn->setToolTip("Toggle DaVinci Color Grading, 3D LUT, Transform & Speed controls");

navRow->addWidget(timeLabel);
root->addLayout(navRow);

auto *gradeDrawer = new QWidget(this);
gradeDrawer->setVisible(false);
gradeDrawer->setStyleSheet("background-color: #181a1f; border: 1px solid #30343f; border-radius: 4px; padding: 4px;");
auto *gdLayout = new QHBoxLayout(gradeDrawer);
gdLayout->setContentsMargins(6, 4, 6, 4);
gdLayout->setSpacing(6);

auto makeGradeSpin = [&](const QString &lbl, double minV, double maxV, double step, double defV) {
	gdLayout->addWidget(new QLabel(lbl, gradeDrawer));
	auto *sb = new QDoubleSpinBox(gradeDrawer);
	sb->setRange(minV, maxV);
	sb->setSingleStep(step);
	sb->setValue(defV);
	sb->setMaximumWidth(64);
	gdLayout->addWidget(sb);
	return sb;
};

auto *spContrast = makeGradeSpin("Contrast:", -1.0, 1.0, 0.05, 0.0);
auto *spLift = makeGradeSpin("Lift:", -1.0, 1.0, 0.05, 0.0);
auto *spGamma = makeGradeSpin("Gamma:", -1.0, 1.0, 0.05, 0.0);
auto *spSat = makeGradeSpin("Sat:", -1.0, 1.0, 0.05, 0.0);
auto *spHue = makeGradeSpin("Hue:", -180.0, 180.0, 2.0, 0.0);
auto *spScale = makeGradeSpin("Zoom:", 0.1, 5.0, 0.05, 1.0);
auto *spPosX = makeGradeSpin("X:", -8192.0, 8192.0, 10.0, 0.0);
auto *spPosY = makeGradeSpin("Y:", -8192.0, 8192.0, 10.0, 0.0);
auto *spRot = makeGradeSpin("Rot:", -180.0, 180.0, 1.0, 0.0);
auto *spSpeed = makeGradeSpin("Speed:", 0.25, 4.0, 0.25, 1.0);
auto *lutBtn = new QPushButton("3D LUT...", gradeDrawer);
auto *lutClrBtn = new QPushButton("✖", gradeDrawer);
lutClrBtn->setMaximumWidth(24);
auto *kfSetStartBtn = new QPushButton("🔑 Keyframe Start", gradeDrawer);
kfSetStartBtn->setToolTip("Capture current Canvas Position/Zoom/Rot/3D as Start Keyframe");
auto *kfSetEndBtn = new QPushButton("🔑 Keyframe End", gradeDrawer);
kfSetEndBtn->setToolTip("Capture current Zoom/X/Y/Rot as End Keyframe for smooth animation");
auto *kfClrBtn = new QPushButton("✖ KF", gradeDrawer);
kfClrBtn->setMaximumWidth(46);
auto *scopesToggleBtn = new QPushButton("📊 Scopes", gradeDrawer);
scopesToggleBtn->setCheckable(true);
gdLayout->addWidget(lutBtn);
gdLayout->addWidget(lutClrBtn);
auto makeAngleSpin = [&](const QString &lbl) {
        auto *sb = makeGradeSpin(lbl, 0.0, 360.0, 5.0, 0.0);
        connect(sb, &QDoubleSpinBox::valueChanged, this, [sb](double v) {
                if (v >= 360.0 || v < 0.0) {
                        double w = std::fmod(v, 360.0);
                        if (w < 0.0) w += 360.0;
                        if (std::abs(w - 360.0) < 0.005) w = 0.0;
                        sb->blockSignals(true);
                        sb->setValue(w);
                        sb->blockSignals(false);
                }
        });
        return sb;
};
auto *spTiltX = makeAngleSpin("3D TiltX:");
auto *spTiltY = makeAngleSpin("3D TiltY:");
auto *spTiltZ = makeAngleSpin("3D Z1:");
auto *spTiltZ2 = makeAngleSpin("3D Z2:");
auto *spExtrude = makeGradeSpin("3D Depth:", 0.0, 30.0, 1.0, 8.0);
auto *txtColorBtn = new QPushButton("🎨 Text Color", gradeDrawer);
txtColorBtn->setToolTip("Choose 3D Text Color for T1 Text clip");
gdLayout->addWidget(txtColorBtn);
gdLayout->addWidget(kfSetStartBtn);
gdLayout->addWidget(kfSetEndBtn);
gdLayout->addWidget(kfClrBtn);
gdLayout->addWidget(scopesToggleBtn);

auto apply3dToSelected = [this, spTiltX, spTiltY, spTiltZ, spTiltZ2, spExtrude]() {
        if (isSyncingClipUi) return;
        int idx = (timelineBar && timelineBar->selectedClip >= 0) ? timelineBar->selectedClip : (clipList ? clipList->currentRow() : -1);
        if (idx < 0 || idx >= clips.size() || clips[idx].track != 4) {
                int hitTxt = -1;
                for (int i = 0; i < clips.size(); i++) {
                        if (clips[i].track == 4 && currentPlayheadMs >= clips[i].timelinePosMs &&
                            currentPlayheadMs < clips[i].timelinePosMs + std::max<int64_t>(50, clips[i].endMs - clips[i].startMs)) {
                                hitTxt = i;
                                break;
                        }
                }
                if (hitTxt >= 0) idx = hitTxt;
        }
        if (idx < 0 || idx >= clips.size() || clips[idx].track != 4) {
                QString tx = textInput ? textInput->text().trimmed() : QString();
                if (tx.isEmpty()) { tx = "3D TEXT"; if (textInput) textInput->setText(tx); }
                TimelineClip tc;
                tc.assetIndex = -1; tc.track = 4; tc.startMs = 0; tc.endMs = 4000; tc.timelinePosMs = currentPlayheadMs;
                tc.overlayText = tx;
                tc.fontFamily = fontCombo ? fontCombo->currentFont().family() : "Sans Serif";
                tc.fontSize = fontSpin ? std::max(64, fontSpin->value()) : 120;
                tc.extrudeDepth = (int)std::lround(spExtrude->value());
                obs_video_info ovi;
                if (obs_get_video_info(&ovi)) {
                        tc.posX = (double)ovi.base_width * 0.5 - 120.0;
                        tc.posY = (double)ovi.base_height * 0.5 - 820.0;
                }
                clips.append(tc);
                idx = (int)clips.size() - 1;
                if (timelineBar) { timelineBar->clips = clips; timelineBar->selectedClip = idx; timelineBar->update(); }
                refreshList();
        }
	int64_t kd = std::max<int64_t>(50, clips[idx].endMs - clips[idx].startMs);
        double uNow = std::clamp((double)(currentPlayheadMs - clips[idx].timelinePosMs) / (double)kd, 0.0, 1.0);
        if (!clips[idx].keyframeAnim || uNow < 0.5) {
                clips[idx].tiltX = spTiltX->value();
                clips[idx].tiltY = spTiltY->value();
                clips[idx].tiltZ = spTiltZ->value();
		clips[idx].tiltZ2 = spTiltZ2->value();
        }
        if (!clips[idx].keyframeAnim || uNow >= 0.5) {
                clips[idx].endTiltX = spTiltX->value();
                clips[idx].endTiltY = spTiltY->value();
                clips[idx].endTiltZ = spTiltZ->value();
		clips[idx].endTiltZ2 = spTiltZ2->value();
        }
        clips[idx].extrudeDepth = (int)std::lround(spExtrude->value());
	if (timelineBar) timelineBar->clips = clips;
	syncAllTracksAt(currentPlayheadMs);
};
for (auto *sb : {spTiltX, spTiltY, spTiltZ, spTiltZ2, spExtrude})
	connect(sb, &QDoubleSpinBox::valueChanged, this, apply3dToSelected);

connect(txtColorBtn, &QPushButton::clicked, this, [this]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size()) return;
	QColor initC = QColor::fromRgba(clips[idx].textColor);
	QColor chosen = QColorDialog::getColor(initC, this, "Select 3D Text Color");
	if (chosen.isValid()) {
		pushUndo();
		uint32_t abgr = ((uint32_t)chosen.alpha() << 24) |
				((uint32_t)chosen.blue() << 16) |
				((uint32_t)chosen.green() << 8) |
				(uint32_t)chosen.red();
		clips[idx].textColor = abgr;
		if (timelineBar) timelineBar->clips = clips;
		syncAllTracksAt(currentPlayheadMs);
	}
});
root->addWidget(gradeDrawer);

class LiveVideoScopeWidget : public QWidget {
public:
	explicit LiveVideoScopeWidget(QWidget *parent = nullptr) : QWidget(parent)
	{
		setFixedHeight(120);
		buf = QImage(360, 110, QImage::Format_RGB32);
		buf.fill(QColor(12, 14, 18));
	}
	bool paradeMode = true;
	QImage buf;
	void analyze(const QImage &srcImg)
	{
		if (srcImg.isNull()) return;
		const int w = 360, h = 110;
		buf.fill(QColor(12, 14, 18));
		QImage sc = srcImg.scaled(w, h, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_RGB32);
		int third = w / 3;
		for (int y = 0; y < h; ++y) {
			const QRgb *row = reinterpret_cast<const QRgb *>(sc.constScanLine(y));
			for (int x = 0; x < w; ++x) {
				int r = qRed(row[x]), g = qGreen(row[x]), b = qBlue(row[x]);
				if (paradeMode) {
					int xr = x / 3, xg = third + x / 3, xb = 2 * third + x / 3;
					int yr = h - 1 - (r * (h - 1)) / 255;
					int yg = h - 1 - (g * (h - 1)) / 255;
					int yb = h - 1 - (b * (h - 1)) / 255;
					QRgb cr = buf.pixel(xr, yr); buf.setPixel(xr, yr, qRgb(std::min(255, qRed(cr) + 45), qGreen(cr), qBlue(cr)));
					QRgb cg = buf.pixel(xg, yg); buf.setPixel(xg, yg, qRgb(qRed(cg), std::min(255, qGreen(cg) + 45), qBlue(cg)));
					QRgb cb = buf.pixel(xb, yb); buf.setPixel(xb, yb, qRgb(qRed(cb), qGreen(cb), std::min(255, qBlue(cb) + 45)));
				} else {
					int luma = (int)(0.2126 * r + 0.7152 * g + 0.0722 * b);
					int yl = h - 1 - (luma * (h - 1)) / 255;
					QRgb cl = buf.pixel(x, yl); buf.setPixel(x, yl, qRgb(std::min(255, qRed(cl) + 35), std::min(255, qGreen(cl) + 45), std::min(255, qBlue(cl) + 35)));
				}
			}
		}
		update();
	}
protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.drawImage(rect(), buf);
		p.setPen(QColor(65, 72, 85));
		p.drawRect(rect().adjusted(0, 0, -1, -1));
		for (int i = 1; i <= 3; ++i)
			p.drawLine(0, (height() * i) / 4, width(), (height() * i) / 4);
		p.setPen(QColor(190, 200, 215));
		p.drawText(8, 16, paradeMode ? "RGB PARADE (100 IRE)" : "LUMA WAVEFORM (100 IRE)");
	}
	void mousePressEvent(QMouseEvent *) override { paradeMode = !paradeMode; update(); }
};

auto *scopeDrawer = new QWidget(this);
scopeDrawer->setVisible(false);
auto *scLayout = new QHBoxLayout(scopeDrawer);
scLayout->setContentsMargins(6, 2, 6, 2);
auto *liveScope = new LiveVideoScopeWidget(scopeDrawer);
auto *scopeHint = new QLabel("📊 Realtime Videoscope (Click to toggle: RGB Parade / Waveform)", scopeDrawer);
scopeHint->setStyleSheet("color: #9ad8ff; font-size: 11px;");
scLayout->addWidget(liveScope, 1);
scLayout->addWidget(scopeHint);
root->addWidget(scopeDrawer);

connect(scopesToggleBtn, &QPushButton::toggled, scopeDrawer, &QWidget::setVisible);

auto *scopeTimer = new QTimer(this);
scopeTimer->setInterval(120);
connect(scopeTimer, &QTimer::timeout, this, [this, scopeDrawer, liveScope]() {
	if (!scopeDrawer->isVisible()) return;
	if (QWidget *topWin = window()) {
		QPixmap pm = topWin->grab(QRect(0, 0, topWin->width(), std::max(120, topWin->height() / 2)));
		liveScope->analyze(pm.toImage());
	}
});
scopeTimer->start();

connect(kfSetStartBtn, &QPushButton::clicked, this, [this, spScale, spPosX, spPosY, spRot, spTiltX, spTiltY, spTiltZ, spTiltZ2]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size()) return;
	pushUndo();
	bool wasAnim = clips[idx].keyframeAnim;
	clips[idx].keyframeAnim = true;
	clips[idx].scale = spScale->value();
	clips[idx].rotation = spRot->value();
	clips[idx].tiltX = spTiltX->value();
	clips[idx].tiltY = spTiltY->value();
	isSyncingClipUi = true;
	spPosX->setValue(clips[idx].posX);
	spPosY->setValue(clips[idx].posY);
	isSyncingClipUi = false;
	if (!wasAnim || clips[idx].endScale <= 0.01) {
		clips[idx].endScale = clips[idx].scale;
		clips[idx].endPosX = clips[idx].posX;
		clips[idx].endPosY = clips[idx].posY;
		clips[idx].endRotation = clips[idx].rotation;
		clips[idx].endOpacity = clips[idx].opacity;
		clips[idx].endTiltX = clips[idx].tiltX;
		clips[idx].endTiltY = clips[idx].tiltY;
		clips[idx].endTiltZ = clips[idx].tiltZ;
		clips[idx].endTiltZ2 = clips[idx].tiltZ2;
	}
	if (timelineBar) { timelineBar->clips = clips; timelineBar->update(); }
	refreshList();
	syncAllTracksAt(currentPlayheadMs);
	statusLabel->setText("🔑 Start Keyframe set!");
});

connect(kfSetEndBtn, &QPushButton::clicked, this, [this, spScale, spPosX, spPosY, spRot, spTiltX, spTiltY, spTiltZ, spTiltZ2]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size()) return;
	pushUndo();
	double curCanvasX = clips[idx].posX;
	double curCanvasY = clips[idx].posY;
	if (privateScene) {
		if (obs_sceneitem_t *ti = obs_scene_find_source(privateScene, "Encodetron Studio Text")) {
			vec2 pNow; obs_sceneitem_get_pos(ti, &pNow);
			curCanvasX = pNow.x - 120.0;
			curCanvasY = pNow.y - 820.0;
		}
	}
	clips[idx].keyframeAnim = true;
	clips[idx].endScale = spScale->value();
	clips[idx].endPosX = curCanvasX;
	clips[idx].endPosY = curCanvasY;
	clips[idx].endRotation = spRot->value();
	clips[idx].endOpacity = clips[idx].opacity;
	clips[idx].endTiltX = spTiltX->value();
	clips[idx].endTiltY = spTiltY->value();
	clips[idx].endTiltZ = spTiltZ->value();
		clips[idx].endTiltZ2 = spTiltZ2->value();
	isSyncingClipUi = true;
	spPosX->setValue(clips[idx].posX);
	spPosY->setValue(clips[idx].posY);
	isSyncingClipUi = false;
	if (timelineBar) { timelineBar->clips = clips; timelineBar->update(); }
	refreshList();
	syncAllTracksAt(currentPlayheadMs);
	statusLabel->setText("🔑 End Keyframe set!");
});

connect(kfClrBtn, &QPushButton::clicked, this, [this]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size()) return;
	pushUndo();
	clips[idx].keyframeAnim = false;
	if (timelineBar) { timelineBar->clips = clips; timelineBar->update(); }
	refreshList();
	syncAllTracksAt(currentPlayheadMs);
	statusLabel->setText("✖ Keyframe animation cleared.");
});

connect(colorToggleBtn, &QPushButton::toggled, gradeDrawer, &QWidget::setVisible);

auto applyGradeToSelected = [this, spContrast, spLift, spGamma, spSat, spHue, spScale, spPosX, spPosY, spRot, spSpeed]() {
        if (isSyncingClipUi)
                return;
        int idx = timelineBar ? timelineBar->selectedClip : -1;
        if (idx < 0 || idx >= clips.size()) {
                for (int i = (int)clips.size() - 1; i >= 0; i--) {
                        int64_t len = std::max<int64_t>(50, clips[i].endMs - clips[i].startMs);
                        if (currentPlayheadMs >= clips[i].timelinePosMs && currentPlayheadMs <= clips[i].timelinePosMs + len + 50) {
                                idx = i;
                                break;
                        }
                }
        }
        if (idx < 0 || idx >= clips.size())
                return;
	clips[idx].contrast = spContrast->value();
	clips[idx].brightness = spLift->value();
	clips[idx].gamma = spGamma->value();
	clips[idx].saturation = spSat->value();
	clips[idx].hueShift = spHue->value();
	clips[idx].scale = spScale->value();
	clips[idx].posX = spPosX->value();
	clips[idx].posY = spPosY->value();
	clips[idx].rotation = spRot->value();
	clips[idx].speed = spSpeed->value();
	if (timelineBar)
		timelineBar->clips = clips;
	syncAllTracksAt(currentPlayheadMs);
};

for (auto *sb : {spContrast, spLift, spGamma, spSat, spHue, spScale, spPosX, spPosY, spRot, spSpeed})
	connect(sb, &QDoubleSpinBox::valueChanged, this, applyGradeToSelected);

connect(lutBtn, &QPushButton::clicked, this, [this]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size())
		return;
	QString lp = QFileDialog::getOpenFileName(this, "Load 3D LUT (.cube)", QString(), "3D LUT (*.cube *.png)");
	if (!lp.isEmpty()) {
		pushUndo();
		clips[idx].lutPath = lp;
		if (timelineBar) timelineBar->clips = clips;
		syncAllTracksAt(currentPlayheadMs);
	}
});

connect(lutClrBtn, &QPushButton::clicked, this, [this]() {
	int idx = timelineBar ? timelineBar->selectedClip : -1;
	if (idx < 0 || idx >= clips.size())
		return;
	pushUndo();
	clips[idx].lutPath.clear();
	if (timelineBar) timelineBar->clips = clips;
	syncAllTracksAt(currentPlayheadMs);
});

auto syncGradeUiFromClip = [this, spContrast, spLift, spGamma, spSat, spHue, spScale, spPosX, spPosY, spRot, spSpeed, spTiltX, spTiltY, spTiltZ, spTiltZ2, spExtrude](int i) {
	if (i < 0 || i >= clips.size())
		return;
	isSyncingClipUi = true;
	spContrast->setValue(clips[i].contrast);
	spLift->setValue(clips[i].brightness);
	spGamma->setValue(clips[i].gamma);
	spSat->setValue(clips[i].saturation);
	spHue->setValue(clips[i].hueShift);
	spScale->setValue(clips[i].scale);
	spPosX->setValue(clips[i].posX);
	spPosY->setValue(clips[i].posY);
	spRot->setValue(clips[i].rotation);
	spSpeed->setValue(clips[i].speed);
	spTiltX->setValue(clips[i].tiltX);
	spTiltY->setValue(clips[i].tiltY);
   spTiltZ->setValue(clips[i].tiltZ);
	spTiltZ2->setValue(clips[i].tiltZ2);
	spExtrude->setValue(clips[i].extrudeDepth);
	isSyncingClipUi = false;
};

auto oldSelCb = timelineBar->onClipSelected;
timelineBar->onClipSelected = [oldSelCb, syncGradeUiFromClip](int i) {
	if (oldSelCb) oldSelCb(i);
	syncGradeUiFromClip(i);
};

auto doRazorSplit = [this]() {
	int sel = timelineBar ? timelineBar->selectedClip : -1;
	bool didSplit = false;
	QList<TimelineClip> added;
	for (int i = 0; i < clips.size(); ++i) {
		if (sel >= 0 && i != sel)
			continue;
		int64_t cStart = clips[i].timelinePosMs;
		int64_t cDur = std::max<int64_t>(50, clips[i].endMs - clips[i].startMs);
		if (currentPlayheadMs > cStart + 40 && currentPlayheadMs < cStart + cDur - 40) {
			if (!didSplit) { pushUndo(); didSplit = true; }
			int64_t off = currentPlayheadMs - cStart;
			TimelineClip right = clips[i];
			right.timelinePosMs = currentPlayheadMs;
			right.startMs += off;
			clips[i].endMs = clips[i].startMs + off;
			added.append(right);
		}
	}
	if (didSplit) {
		clips.append(added);
		if (timelineBar) { timelineBar->clips = clips; timelineBar->update(); }
		refreshList();
		syncAllTracksAt(currentPlayheadMs);
		statusLabel->setText("✂ Clip split at playhead.");
	}
};

auto doRippleDelete = [this]() {
	int row = timelineBar && timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
	if (row < 0 || row >= clips.size())
		return;
	pushUndo();
	TimelineClip rem = clips[row];
	int64_t remLen = std::max<int64_t>(50, rem.endMs - rem.startMs);
	clips.removeAt(row);
	for (auto &c : clips) {
		if (c.track == rem.track && c.timelinePosMs >= rem.timelinePosMs + remLen)
			c.timelinePosMs -= remLen;
	}
	if (timelineBar) {
		timelineBar->clips = clips;
		timelineBar->selectedClip = std::min(row, (int)clips.size() - 1);
		timelineBar->update();
	}
	refreshList();
	syncAllTracksAt(currentPlayheadMs);
	statusLabel->setText("⌫ Ripple deleted clip and closed gap.");
};

connect(rippleDelBtn, &QPushButton::clicked, this, doRippleDelete);

auto *scSplit = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_K), this);
scSplit->setContext(Qt::WidgetWithChildrenShortcut);
connect(scSplit, &QShortcut::activated, this, doRazorSplit);

auto *scRipple = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete), this);
scRipple->setContext(Qt::WidgetWithChildrenShortcut);
connect(scRipple, &QShortcut::activated, this, doRippleDelete);

auto *scShuttleK = new QShortcut(QKeySequence(Qt::Key_K), this);
scShuttleK->setContext(Qt::WidgetWithChildrenShortcut);
connect(scShuttleK, &QShortcut::activated, this, [this]() {
	if (textInput && textInput->hasFocus()) return;
	if (timelinePlaying && playPauseBtn) playPauseBtn->click();
});

auto *scShuttleL = new QShortcut(QKeySequence(Qt::Key_L), this);
scShuttleL->setContext(Qt::WidgetWithChildrenShortcut);
connect(scShuttleL, &QShortcut::activated, this, [this]() {
	if (textInput && textInput->hasFocus()) return;
	if (!timelinePlaying && playPauseBtn) playPauseBtn->click();
	else { timelinePlayMs += 1000; syncAllTracksAt(timelinePlayMs); }
});

auto *scShuttleJ = new QShortcut(QKeySequence(Qt::Key_J), this);
scShuttleJ->setContext(Qt::WidgetWithChildrenShortcut);
connect(scShuttleJ, &QShortcut::activated, this, [this]() {
	if (textInput && textInput->hasFocus()) return;
	timelinePlayMs = std::max<int64_t>(0, timelinePlayMs - 1000);
	syncAllTracksAt(timelinePlayMs);
});

auto *scStepL = new QShortcut(QKeySequence(Qt::Key_Left), this);
scStepL->setContext(Qt::WidgetWithChildrenShortcut);
connect(scStepL, &QShortcut::activated, this, [this]() {
	if (textInput && textInput->hasFocus()) return;
	timelinePlayMs = std::max<int64_t>(0, timelinePlayMs - 16);
	syncAllTracksAt(timelinePlayMs);
});

auto *scStepR = new QShortcut(QKeySequence(Qt::Key_Right), this);
scStepR->setContext(Qt::WidgetWithChildrenShortcut);
connect(scStepR, &QShortcut::activated, this, [this]() {
	if (textInput && textInput->hasFocus()) return;
	timelinePlayMs += 16;
	syncAllTracksAt(timelinePlayMs);
});
auto *cutRow = navRow;
auto *setInBtn = new QPushButton("[In", this);
setInBtn->setToolTip("Set Clip In-Point");
auto *setOutBtn = new QPushButton("Out]", this);
setOutBtn->setToolTip("Set Clip Out-Point");
trackCombo = new QComboBox(this);
trackCombo->addItem("V1", 0);
trackCombo->addItem("V2", 1);
trackCombo->addItem("A1", 2);
trackCombo->addItem("A2", 3);
trackCombo->addItem("V3", 5);
trackCombo->setMaximumWidth(52);
gainSpin = new QDoubleSpinBox(this);
gainSpin->setRange(-30.0, 18.0);
gainSpin->setValue(0.0);
gainSpin->setSuffix("dB");
gainSpin->setMaximumWidth(64);
opacitySpin = new QSpinBox(this);
opacitySpin->setRange(0, 100);
opacitySpin->setValue(100);
opacitySpin->setPrefix("α");
opacitySpin->setSuffix("%");
opacitySpin->setMaximumWidth(58);
connect(opacitySpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
        if (isSyncingClipUi)
                return;
        int idx = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
        if (idx >= 0 && idx < clips.size()) {
                pushUndo();
                clips[idx].opacity = std::clamp(val / 100.0, 0.0, 1.0);
                syncAllTracksAt(timelinePlayMs);
                refreshList();
        }
});
auto *addClipBtn = new QPushButton("+Add", this); addClipBtn->setToolTip("Add Clip");
auto *splitBtn = new QPushButton("✂", this); splitBtn->setToolTip("Split Clip at Playhead (Ctrl+K)");
auto *delBtn = new QPushButton("🗑", this); delBtn->setToolTip("Remove Selected Clip (Del)");
auto *clrBtn = new QPushButton("Clr", this); clrBtn->setToolTip("Clear All Clips");
rangeLabel = new QLabel("00:00.0 → End", this);
rangeLabel->setMaximumWidth(115);

colorToggleBtn->setText("🎨3D"); colorToggleBtn->setToolTip("Color Grading, 3D Text, 3D Tilt, Keyframes & Scopes");
rippleDelBtn->setText("⌫"); rippleDelBtn->setToolTip("Ripple Delete Clip (Shift+Del)");
auto *filtersBtn = new QPushButton("🎛", this);
filtersBtn->setToolTip("Open all native Encodetron Video & Audio Filters for the selected Clip/Source");
connect(filtersBtn, &QPushButton::clicked, this, [this]() { openStudioTrackFilters(); });

auto *trkZoomInBtn = new QPushButton("↕+", this);
trkZoomInBtn->setMaximumWidth(26);
trkZoomInBtn->setToolTip("Increase Timeline Track Height");
auto *trkZoomOutBtn = new QPushButton("↕-", this);
trkZoomOutBtn->setMaximumWidth(26);
trkZoomOutBtn->setToolTip("Decrease Timeline Track Height");
connect(trkZoomInBtn, &QPushButton::clicked, this, [this]() {
        if (timelineBar) timelineBar->setMinimumHeight(std::min(720, timelineBar->minimumHeight() + 60));
});
connect(trkZoomOutBtn, &QPushButton::clicked, this, [this]() {
        if (timelineBar) timelineBar->setMinimumHeight(std::max(180, timelineBar->minimumHeight() - 60));
});

for (QPushButton *cb : {setInBtn, setOutBtn, filtersBtn, colorToggleBtn, rippleDelBtn, trkZoomInBtn, trkZoomOutBtn, addClipBtn, splitBtn, delBtn, clrBtn}) {
        cb->setMaximumHeight(22);
        cb->setStyleSheet("padding: 1px 4px;");
}

cutRow->addWidget(setInBtn);
cutRow->addWidget(setOutBtn);
cutRow->addWidget(trackCombo);
cutRow->addWidget(gainSpin);
cutRow->addWidget(opacitySpin);
cutRow->addWidget(filtersBtn);
cutRow->addWidget(colorToggleBtn);
cutRow->addWidget(rippleDelBtn);
cutRow->addWidget(trkZoomInBtn);
cutRow->addWidget(trkZoomOutBtn);
cutRow->addWidget(addClipBtn);
cutRow->addWidget(splitBtn);
cutRow->addWidget(delBtn);
cutRow->addWidget(clrBtn);

const char *tn[6] = {"🔊V1", "🔊V2", "🔊A1", "🔊A2", "", "🔊V3"};
for (int t : {0, 1, 2, 3, 5}) {
        trackMuteBtn[t] = new QPushButton(tn[t], this);
        trackMuteBtn[t]->setCheckable(true);
        trackMuteBtn[t]->setMaximumWidth(38);
        trackMuteBtn[t]->setMaximumHeight(22);
        trackMuteBtn[t]->setStyleSheet("padding: 1px 3px;");
        connect(trackMuteBtn[t], &QPushButton::toggled, this, [this, t](bool m) {
                trackMuted[t] = m;
                QString lbl = t == 5 ? "V3" : (t < 2 ? QString("V%1").arg(t + 1) : QString("A%1").arg(t - 1));
                trackMuteBtn[t]->setText(m ? QString("🔇%1").arg(lbl) : QString("🔊%1").arg(lbl));
                applyLiveAudioLevels();
        });
        cutRow->addWidget(trackMuteBtn[t]);
}
volSlider = new QSlider(Qt::Horizontal, this);
volSlider->setRange(0, 200);
volSlider->setValue(100);
volSlider->setMaximumWidth(64);
volLabel = new QLabel("100%", this);
volLabel->setMaximumWidth(38);
cutRow->addWidget(volSlider);
cutRow->addWidget(volLabel);
cutRow->addWidget(rangeLabel, 1);
/* merged into navRow */
connect(volSlider, &QSlider::valueChanged, this, [this](int v) {
volLabel->setText(QString("%1%").arg(v));
int idx = timelineBar->selectedClip;
if (idx >= 0 && idx < clips.size()) {
clips[idx].gainDb = v <= 0 ? -60.0 : 20.0 * std::log10(v / 100.0);
gainSpin->setValue(clips[idx].gainDb);
refreshList();
}
applyLiveAudioLevels();
});


auto *txtRow = new QHBoxLayout();
textInput = new QLineEdit(this);
textInput->setPlaceholderText("Overlay-Text eingeben (erscheint über dem Video auf Spur T1 Text)...");
fontCombo = new QFontComboBox(this);
fontCombo->setMaximumWidth(170);
fontSpin = new QSpinBox(this);
fontSpin->setRange(8, 8192);
fontSpin->setKeyboardTracking(false);
fontSpin->setValue(56);
fontSpin->setSuffix(" px");
connect(textInput, &QLineEdit::textEdited, this, [this](const QString &tx) {
int sel = (timelineBar && timelineBar->selectedClip >= 0) ? timelineBar->selectedClip : (clipList ? clipList->currentRow() : -1);
if (sel >= 0 && sel < clips.size() && clips[sel].track == 4) {
clips[sel].overlayText = tx;
refreshList();
syncAllTracksAt(currentPlayheadMs);
saveStudioPrefs();
}
});
connect(fontCombo, &QFontComboBox::currentFontChanged, this, [this](const QFont &fn) {
int sel = (timelineBar && timelineBar->selectedClip >= 0) ? timelineBar->selectedClip : (clipList ? clipList->currentRow() : -1);
if (sel >= 0 && sel < clips.size() && clips[sel].track == 4) {
clips[sel].fontFamily = fn.family();
refreshList();
syncAllTracksAt(currentPlayheadMs);
saveStudioPrefs();
}
});
connect(fontSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int sz) {
int sel = (timelineBar && timelineBar->selectedClip >= 0) ? timelineBar->selectedClip : (clipList ? clipList->currentRow() : -1);
if (sel >= 0 && sel < clips.size() && clips[sel].track == 4) {
clips[sel].fontSize = sz;
syncAllTracksAt(currentPlayheadMs);
saveStudioPrefs();
}
});
auto *addTxtBtn = new QPushButton("+ Add T1 Text", this);
connect(addTxtBtn, &QPushButton::clicked, this, [this]() {
QString tx = textInput->text().trimmed();
if (tx.isEmpty())
return;
pushUndo();
int64_t pos = std::max(nextTrackEndMs(4), currentPlayheadMs);
TimelineClip tc;
tc.assetIndex = -1;
tc.track = 4;
tc.startMs = 0;
tc.endMs = 4000;
tc.timelinePosMs = pos;
tc.overlayText = tx;
tc.fontFamily = fontCombo->currentFont().family();
tc.fontSize = fontSpin->value();
{
        obs_video_info ovi;
        if (obs_get_video_info(&ovi)) {
                tc.posX = (double)ovi.base_width * 0.5 - 120.0;
                tc.posY = (double)ovi.base_height * 0.5 - 820.0;
        }
}
clips.append(tc);
if (timelineBar) timelineBar->selectedClip = (int)clips.size() - 1;
refreshList();
updateUi();
syncAllTracksAt(currentPlayheadMs);
saveStudioPrefs();
saveProjectAutoBackup();
});
txtDepthSpin = new QSpinBox(this);
txtDepthSpin->setRange(0, 256);
txtDepthSpin->setKeyboardTracking(false);
txtDepthSpin->setValue(18);
txtDepthSpin->setPrefix("3D: ");
txtDepthSpin->setSuffix(" px");
connect(txtDepthSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int d) {
        int sel = (timelineBar && timelineBar->selectedClip >= 0) ? timelineBar->selectedClip : (clipList ? clipList->currentRow() : -1);
        if (sel >= 0 && sel < clips.size() && clips[sel].track == 4) {
                clips[sel].extrudeDepth = d;
                syncAllTracksAt(currentPlayheadMs);
                saveProjectAutoBackup();
        }
});
auto *add3dTxtBtn = new QPushButton("🧊 + Add 3D Text", this);
connect(add3dTxtBtn, &QPushButton::clicked, this, [this]() {
        QString tx = textInput->text().trimmed();
        if (tx.isEmpty()) { tx = "3D TEXT"; textInput->setText(tx); }
        pushUndo();
        int64_t pos = std::max(nextTrackEndMs(4), currentPlayheadMs);
        TimelineClip tc;
        tc.assetIndex = -1; tc.track = 4; tc.startMs = 0; tc.endMs = 4000; tc.timelinePosMs = pos;
        tc.overlayText = tx; tc.fontFamily = fontCombo->currentFont().family();
        tc.fontSize = std::max(64, fontSpin->value());
        tc.extrudeDepth = std::max(16, txtDepthSpin ? txtDepthSpin->value() : 20);
        tc.tiltX = -12.0; tc.tiltY = 16.0;
        {
                obs_video_info ovi;
                if (obs_get_video_info(&ovi)) {
                        tc.posX = (double)ovi.base_width * 0.5 - 120.0;
                        tc.posY = (double)ovi.base_height * 0.5 - 820.0;
                }
        }
        clips.append(tc);
        int newIdx = (int)clips.size() - 1;
        if (timelineBar) {
                timelineBar->clips = clips;
                timelineBar->selectedClip = newIdx;
                if (timelineBar->onClipSelected) timelineBar->onClipSelected(newIdx);
        }
        refreshList(); updateUi(); syncAllTracksAt(currentPlayheadMs); saveStudioPrefs(); saveProjectAutoBackup();
});
txtRow->addWidget(new QLabel("T1 Text:", this));
txtRow->addWidget(textInput, 1);
txtRow->addWidget(fontCombo);
txtRow->addWidget(fontSpin);
txtRow->addWidget(txtDepthSpin);
txtRow->addWidget(addTxtBtn);
txtRow->addWidget(add3dTxtBtn);
root->addLayout(txtRow);
clipList = new QListWidget(this);
clipList->setMaximumHeight(64);
connect(clipList, &QListWidget::currentRowChanged, this, [this](int r) {
if (timelineBar->dragMode == 0 && r >= 0) {
timelineBar->selectedClip = r;
if (r >= 0 && r < clips.size() && opacitySpin) { isSyncingClipUi = true; opacitySpin->setValue((int)std::lround(clips[r].opacity * 100.0)); isSyncingClipUi = false; }
if (timelineBar->selectedClip >= 0 && timelineBar->selectedClip < clipList->count()) clipList->setCurrentRow(timelineBar->selectedClip);
timelineBar->update();
}
});
root->addWidget(clipList);
auto *encOptsRow = new QHBoxLayout();
rateCtrlCombo = new QComboBox(this);
rateCtrlCombo->setMaximumWidth(145);
rateCtrlCombo->addItem("Rate: Recording Tab", "auto");
rateCtrlCombo->addItem("CRF", "CRF");
rateCtrlCombo->addItem("CQP", "CQP");
rateCtrlCombo->addItem("CBR (kbps)", "CBR");
rateCtrlCombo->addItem("VBR (kbps)", "VBR");
rateCtrlCombo->addItem("Lossless", "LOSSLESS");
rateValSpin = new QSpinBox(this);
rateValSpin->setRange(0, 250000);
rateValSpin->setValue(18);
rateValSpin->setMaximumWidth(95);
rateValSpin->setToolTip("CRF/CQP (0-51) or Bitrate in kbps (e.g. 12000)");
presetCombo = new QComboBox(this);
presetCombo->setMaximumWidth(120);
presetCombo->addItem("Preset: Auto", "auto");
for (const char *pr : {"ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow", "p1", "p2", "p3", "p4", "p5", "p6", "p7", "0", "2", "4", "6", "8", "10"})
	presetCombo->addItem(pr, pr);
tuneCombo = new QComboBox(this);
tuneCombo->setMaximumWidth(115);
tuneCombo->addItem("Tune: Auto", "auto");
for (const char *tn : {"hq", "ll", "ull", "lossless", "film", "animation", "grain", "stillimage", "fastdecode", "zerolatency", "psnr", "ssim"})
	tuneCombo->addItem(tn, tn);
profileCombo = new QComboBox(this);
profileCombo->setMaximumWidth(120);
profileCombo->addItem("Profile: Auto", "auto");
for (const char *pf : {"baseline", "main", "main10", "main12", "high", "high10", "high422", "high444p"})
	profileCombo->addItem(pf, pf);
customFfmpegInput = new QLineEdit(this);
customFfmpegInput->setPlaceholderText("Custom FFmpeg params (e.g. -x265-params aq-mode=3 -g 120)...");
encOptsRow->addWidget(rateCtrlCombo);
encOptsRow->addWidget(rateValSpin);
encOptsRow->addWidget(presetCombo);
encOptsRow->addWidget(tuneCombo);
encOptsRow->addWidget(profileCombo);
encOptsRow->addWidget(customFfmpegInput, 1);
root->addLayout(encOptsRow);
updateCompatibleDropdowns();
auto *expRow = new QHBoxLayout();
exportBtn = new QPushButton("⚡ Fast Multi-Track Export", this);
exportBtn->setMinimumHeight(32);
stopBtn = new QPushButton("■ Stop", this);
stopBtn->setEnabled(false);
progressBar = new QProgressBar(this);
progressBar->setRange(0, 100);
vCodecCombo = new QComboBox(this);
aCodecCombo = new QComboBox(this);
vCodecCombo->setMaximumWidth(155);
aCodecCombo->setMaximumWidth(135);
queryAllFfmpegEncoders(cachedVideoEncoders, cachedAudioEncoders);
cachedPixFmts = queryAllFfmpegPixFmts();
bitDepthCombo = new QComboBox(this);
bitDepthCombo->setMaximumWidth(88);
bitDepthCombo->addItem("8 Bit", 8);
bitDepthCombo->addItem("10 Bit", 10);
bitDepthCombo->addItem("12 Bit", 12);
bitDepthCombo->addItem("14 Bit", 14);
bitDepthCombo->addItem("16 Bit", 16);
pixFmtCombo = new QComboBox(this);
pixFmtCombo->setMaximumWidth(145);
updateCompatibleDropdowns();
expRow->addWidget(vCodecCombo);
expRow->addWidget(aCodecCombo);
expRow->addWidget(bitDepthCombo);
expRow->addWidget(pixFmtCombo);
connect(vCodecCombo, &QComboBox::currentIndexChanged, this, [this](int) { updateCompatibleDropdowns(); saveStudioPrefs(); });
connect(aCodecCombo, &QComboBox::currentIndexChanged, this, [this](int) { updateCompatibleDropdowns(); saveStudioPrefs(); });
connect(bitDepthCombo, &QComboBox::currentIndexChanged, this, [this](int) { updateCompatibleDropdowns(); saveStudioPrefs(); });
connect(pixFmtCombo, &QComboBox::currentIndexChanged, this, [this](int) { saveStudioPrefs(); });
connect(transTypeCombo, &QComboBox::currentIndexChanged, this, [this](int) { syncAllTracksAt(currentPlayheadMs); saveStudioPrefs(); });
connect(fadeCombo, &QComboBox::currentIndexChanged, this, [this](int) { syncAllTracksAt(currentPlayheadMs); saveStudioPrefs(); });
connect(rateCtrlCombo, &QComboBox::currentIndexChanged, this, [this](int) { saveStudioPrefs(); });
connect(rateValSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) { saveStudioPrefs(); });
connect(presetCombo, &QComboBox::currentIndexChanged, this, [this](int) { saveStudioPrefs(); });
connect(tuneCombo, &QComboBox::currentIndexChanged, this, [this](int) { saveStudioPrefs(); });
connect(profileCombo, &QComboBox::currentIndexChanged, this, [this](int) { saveStudioPrefs(); });
connect(customFfmpegInput, &QLineEdit::editingFinished, this, [this]() { saveStudioPrefs(); });
expRow->addWidget(exportBtn);
expRow->addWidget(stopBtn);
expRow->addWidget(progressBar, 1);
root->addLayout(expRow);

statusLabel = new QLabel("Ready.", this);
statusLabel->setWordWrap(true);
root->addWidget(statusLabel);
pollTimer = new QTimer(this);
pollTimer->setInterval(30);
connect(addFilesBtn, &QPushButton::clicked, this, [this]() { addMediaFiles(); });
connect(playPauseBtn, &QPushButton::clicked, this, [this]() { togglePlayPause(); });
connect(b5, &QPushButton::clicked, this, [this]() { stepBy(-5000); });
connect(b1, &QPushButton::clicked, this, [this]() { stepBy(-1000); });
connect(f1, &QPushButton::clicked, this, [this]() { stepBy(1000); });
connect(f5, &QPushButton::clicked, this, [this]() { stepBy(5000); });
connect(setInBtn, &QPushButton::clicked, this, [this]() {
inMs = timelinePlayMs;
updateUi();
});
connect(setOutBtn, &QPushButton::clicked, this, [this]() {
outMs = timelinePlayMs;
updateUi();
});
connect(addClipBtn, &QPushButton::clicked, this, [this]() { addCurrentSelectionToTrack(); });
connect(splitBtn, &QPushButton::clicked, this, [this]() {
int i = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
int64_t ph = timelineBar->currentMs;
if (i >= 0 && i < clips.size() && ph > clips[i].timelinePosMs + 50 &&
ph < clips[i].timelinePosMs + (clips[i].endMs - clips[i].startMs) - 50) {
pushUndo();
TimelineClip r = clips[i];
int64_t sp = r.startMs + (ph - r.timelinePosMs);
clips[i].endMs = sp;
r.startMs = sp;
r.timelinePosMs = ph;
clips.insert(i + 1, r);
timelineBar->selectedClip = i + 1;
refreshList();
updateUi();
}
});
connect(delBtn, &QPushButton::clicked, this, [this]() {
int row = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
if (row >= 0 && row < clips.size()) {
pushUndo();
clips.removeAt(row);
timelineBar->selectedClip = std::min(row, (int)clips.size() - 1);
refreshList();
updateUi();
}
});
connect(clrBtn, &QPushButton::clicked, this, [this]() {
pushUndo();
clips.clear();
removeUnusedStudioSources("");
refreshList();
updateUi();
});
connect(exportBtn, &QPushButton::clicked, this, [this]() { startFastMultiTrackExport(); });
connect(stopBtn, &QPushButton::clicked, this, [this]() { abortFastOfflineExport(); });
connect(pollTimer, &QTimer::timeout, this, [this]() { onTick(); });
const char *mn = nullptr, *mi = nullptr;
obs_get_audio_monitoring_device(&mn, &mi);
if (!mi || !*mi || strcmp(mi, "none") == 0)
obs_set_audio_monitoring_device("Default", "default");
pollTimer->start();
		if (OBSSourceAutoRelease oldSc = obs_get_source_by_name("Encodetron Studio A")) obs_source_remove(oldSc);
		loadStudioPrefs();
		autoReloadLatestProject();
}
~EncodetronVideoStudioDialog() override
{
saveProjectAutoBackup();
unloadPrivateStudio();
if (voiceRecProc) {
voiceRecProc->kill();
delete voiceRecProc;
}
if (exportProc) {
exportProc->kill();
delete exportProc;
}
}
private:
static bool fileHasAudioStream(const QString &path)
{
	QProcess pr;
#ifdef _WIN32
	pr.start(findEncodetronTool("ffprobe"), {"-v", "error", "-select_streams", "a:0", "-show_entries", "stream=codec_type", "-of", "csv=p=0", path});
#else
	pr.start("/usr/bin/env", {"-u", "LD_LIBRARY_PATH", "-u", "LD_PRELOAD", findEncodetronTool("ffprobe"), "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=codec_type", "-of", "csv=p=0", path});
#endif
	pr.waitForFinished(1500);
	return !pr.readAllStandardOutput().trimmed().isEmpty();
}
static QString resolveFontFile(const QString &family)
{
	QProcess pr;
	pr.start("/usr/bin/env", {"-u", "LD_LIBRARY_PATH", "-u", "LD_PRELOAD", "fc-match", "-f", "%{file}", family});
	pr.waitForFinished(1000);
	QString f = QString::fromUtf8(pr.readAllStandardOutput()).trimmed();
	return QFileInfo::exists(f) ? f : QString();
}
static QStringList queryEncoderSupportedPixFmts(const QString &enc)
{
	QStringList out;
	QString ff = findEncodetronTool("ffmpeg");
	QProcess pr;
#ifdef _WIN32
	pr.start(ff, {"-hide_banner", "-h", QString("encoder=%1").arg(enc)});
#else
	pr.start("/usr/bin/env", {"-i", "PATH=/opt/encodetron/bin:/usr/local/sbin:/usr/local/bin:/usr/bin:/bin", ("LD_LIBRARY_PATH=" + QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib"), ff, "-hide_banner", "-h", QString("encoder=%1").arg(enc)});
#endif
	if (!pr.waitForFinished(1500))
		return out;
	for (const QByteArray &raw : pr.readAllStandardOutput().split('\n')) {
		QString line = QString::fromUtf8(raw).trimmed();
		if (line.startsWith("Supported pixel formats:")) {
			QString rest = line.mid(24).trimmed();
			for (const QString &tok : rest.split(' ', Qt::SkipEmptyParts))
				if (!out.contains(tok)) out << tok;
		}
	}
	return out;
}
static int pixFmtBitDepth(const QString &pf)
{
	if (pf.contains("16le") || pf.contains("16be") || pf == "rgb48le" || pf == "bgr48le" || pf == "rgba64le" || pf == "bgra64le" || pf == "gray16le" || pf == "ya16le")
		return 16;
	if (pf.contains("14le") || pf.contains("14be") || pf == "gray14le")
		return 14;
	if (pf.contains("12le") || pf.contains("12be") || pf == "gray12le")
		return 12;
	if (pf.contains("10le") || pf.contains("10be") || pf == "p010le" || pf == "p210le" || pf == "p410le" || pf == "x2rgb10le" || pf == "gray10le")
		return 10;
	return 8;
}
static QStringList queryAllFfmpegPixFmts()
{
	QStringList out;
	QString ff = findEncodetronTool("ffmpeg");
	QProcess pr;
#ifdef _WIN32
	pr.start(ff, {"-hide_banner", "-pix_fmts"});
#else
	pr.start("/usr/bin/env", {"-i", "PATH=/opt/encodetron/bin:/usr/local/sbin:/usr/local/bin:/usr/bin:/bin", ("LD_LIBRARY_PATH=" + QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib"), ff, "-hide_banner", "-pix_fmts"});
#endif
	if (!pr.waitForFinished(3000)) {
		out << "yuv420p" << "yuv422p" << "yuv444p" << "yuv420p10le" << "yuv422p10le" << "yuv444p10le" << "yuv420p12le" << "yuv422p12le" << "yuv444p12le" << "p010le" << "nv12" << "rgba";
		return out;
	}
	for (const QByteArray &raw : pr.readAllStandardOutput().split('\n')) {
		QString line = QString::fromUtf8(raw).trimmed();
		if (line.size() < 7 || line[5] != ' ' || line[1] != 'O')
			continue;
		QString rest = line.mid(6).trimmed();
		int sp = rest.indexOf(' ');
		QString name = sp > 0 ? rest.left(sp) : rest;
		if (!name.isEmpty() && name != "NAME" && !out.contains(name))
			out << name;
	}
	return out;
}
static void queryAllFfmpegEncoders(QStringList &vEncs, QStringList &aEncs)
{
	QString ff = findEncodetronTool("ffmpeg");
	QProcess pr;
#ifdef _WIN32
	pr.start(ff, {"-hide_banner", "-encoders"});
#else
	pr.start("/usr/bin/env", {"-i", "PATH=/opt/encodetron/bin:/usr/local/sbin:/usr/local/bin:/usr/bin:/bin", ("LD_LIBRARY_PATH=" + QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib"), ff, "-hide_banner", "-encoders"});
#endif
	if (pr.waitForFinished(3000)) {
	for (const QByteArray &raw : pr.readAllStandardOutput().split('\n')) {
		QString line = QString::fromUtf8(raw).trimmed();
		if (line.size() < 8 || line[6] != ' ')
			continue;
		QChar kind = line[0];
		if (kind != 'V' && kind != 'A')
			continue;
		QString rest = line.mid(7).trimmed();
		int sp = rest.indexOf(' ');
		QString name = sp > 0 ? rest.left(sp) : rest;
		if (name.isEmpty() || name == "=" || name == "libx264")
			continue;
		if (kind == 'V' && !vEncs.contains(name)) vEncs << name;
		else if (kind == 'A' && !aEncs.contains(name)) aEncs << name;
	}
	}
	if (vEncs.isEmpty())
		vEncs << "h264_nvenc" << "hevc_nvenc" << "av1_nvenc" << "libx265" << "libsvtav1" << "libaom-av1" << "libvvenc" << "av1_vulkan" << "hevc_vulkan" << "h264_vulkan" << "prores_ks" << "ffv1";
	if (aEncs.isEmpty())
		aEncs << "aac" << "libopus" << "flac" << "pcm_s16le" << "ac3" << "libmp3lame";
}
static QString pickWorkingVideoEncoder(const QString &preferred)
{
	QStringList candidates;
	if (!preferred.isEmpty()) candidates << preferred;
	for (const char *cand : {"h264_nvenc", "hevc_nvenc", "libx265", "libsvtav1", "mpeg4"})
		if (!candidates.contains(cand)) candidates << cand;
	QString ff = findEncodetronTool("ffmpeg");
	for (const QString &enc : candidates) {
		QProcess pr;
		QStringList encArgs;
		encArgs << "-hide_banner" << "-loglevel" << "error"
		        << "-f" << "lavfi" << "-i" << "color=c=black:s=64x64:d=0.05"
		        << "-c:v" << enc << "-pix_fmt" << "yuv420p" << "-f" << "null" << "-";
#ifdef _WIN32
		pr.start(ff, encArgs);
#else
		QStringList testArgs;
		testArgs << "-i" << "PATH=/opt/encodetron/bin:/usr/local/sbin:/usr/local/bin:/usr/bin:/bin" << ("LD_LIBRARY_PATH=" + QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib") << ff << encArgs;
		pr.start("/usr/bin/env", testArgs);
#endif
		if (pr.waitForFinished(2500) && pr.exitStatus() == QProcess::NormalExit && pr.exitCode() == 0)
			return enc;
	}
	return "mpeg4";
}
static QString buildFfmpegFiltersFromObsSource(obs_source_t *src, bool isAudio)
{
	if (!src)
		return {};
	struct Ctx {
		QStringList chain;
		bool audio;
	} ctx{{}, isAudio};
	obs_source_enum_filters(src, [](obs_source_t *, obs_source_t *flt, void *param) {
		if (!obs_source_enabled(flt))
			return;
		auto *c = static_cast<Ctx *>(param);
		const char *id = obs_source_get_id(flt);
		const char *fname = obs_source_get_name(flt);
		if (!id || (fname && (strcmp(fname, "Encodetron Studio Color") == 0 || strcmp(fname, "Encodetron Studio Opacity") == 0)))
			return;
		OBSDataAutoRelease st = obs_source_get_settings(flt);
		if (!c->audio) {
			if (strcmp(id, "color_filter") == 0 || strcmp(id, "color_filter_v2") == 0) {
				double br = obs_data_get_double(st, "brightness");
				double ct = 1.0 + obs_data_get_double(st, "contrast");
				double sat = 1.0 + obs_data_get_double(st, "saturation");
				double gm = std::max(0.1, 1.0 + obs_data_get_double(st, "gamma"));
				double opNorm = 1.0;
				if (obs_data_has_user_value(st, "opacity")) {
					opNorm = (strcmp(id, "color_filter_v2") == 0) ? obs_data_get_double(st, "opacity") : (obs_data_get_int(st, "opacity") / 100.0);
				}
				c->chain << QString("eq=brightness=%1:contrast=%2:saturation=%3:gamma=%4").arg(br, 0, 'f', 3).arg(ct, 0, 'f', 3).arg(sat, 0, 'f', 3).arg(gm, 0, 'f', 3);
				if (opNorm < 0.999)
					c->chain << QString("format=yuva420p,colorchannelmixer=aa=%1").arg(std::clamp(opNorm, 0.0, 1.0), 0, 'f', 3);
			} else if (strcmp(id, "sharpness_filter") == 0 || strcmp(id, "sharpness_filter_v2") == 0) {
				double sh = std::clamp(obs_data_get_double(st, "sharpness") * 2.5, 0.0, 2.5);
				c->chain << QString("unsharp=5:5:%1:5:5:0.0").arg(sh, 0, 'f', 2);
			} else if (strcmp(id, "crop_filter") == 0) {
				int l = (int)obs_data_get_int(st, "left"), r = (int)obs_data_get_int(st, "right");
				int t = (int)obs_data_get_int(st, "top"), b = (int)obs_data_get_int(st, "bottom");
				if (l > 0 || r > 0 || t > 0 || b > 0)
					c->chain << QString("crop=iw-%1-%2:ih-%3-%4:%1:%3").arg(l).arg(r).arg(t).arg(b);
			} else if (strcmp(id, "chroma_key_filter_v2") == 0 || strcmp(id, "chroma_key_filter") == 0) {
				double sim = std::clamp(obs_data_get_int(st, "similarity") / 1000.0, 0.01, 0.8);
				double bl = std::clamp(obs_data_get_int(st, "blend") / 1000.0, 0.0, 0.5);
				c->chain << QString("chromakey=0x00FF00:%1:%2").arg(sim, 0, 'f', 3).arg(bl, 0, 'f', 3);
			}
		} else {
			if (strcmp(id, "gain_filter") == 0) {
				double db = obs_data_get_double(st, "db");
				c->chain << QString("volume=%1dB").arg(db, 0, 'f', 1);
			} else if (strcmp(id, "limiter_filter") == 0) {
				double thr = obs_data_get_double(st, "threshold");
				c->chain << QString("alimiter=limit=%1dB").arg(thr, 0, 'f', 1);
			} else if (strcmp(id, "compressor_filter") == 0) {
				double ratio = std::max(1.0, obs_data_get_double(st, "ratio"));
				double thr = obs_data_get_double(st, "threshold");
				c->chain << QString("acompressor=threshold=%1dB:ratio=%2").arg(thr, 0, 'f', 1).arg(ratio, 0, 'f', 1);
			}
		}
	}, &ctx);
	return ctx.chain.isEmpty() ? QString() : ("," + ctx.chain.join(","));
}
static QString findEncodetronTool(const QString &name)
{
#ifdef _WIN32
	QString exe = name + ".exe";
	QString appLocal = QCoreApplication::applicationDirPath() + "/" + exe;
	if (QFileInfo::exists(appLocal))
		return appLocal;
	QString subBin = QCoreApplication::applicationDirPath() + "/bin/" + exe;
	if (QFileInfo::exists(subBin))
		return subBin;
	QDir walk(QCoreApplication::applicationDirPath());
	for (int up = 0; up < 6; up++) {
		QDir depDir(walk.filePath(".deps"));
		if (depDir.exists()) {
			for (const QString &sub : depDir.entryList({"obs-deps-*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
				QString cand = depDir.filePath(sub + "/bin/" + exe);
				if (QFileInfo::exists(cand))
					return cand;
			}
			QDir btbn(depDir.filePath("btbn-ffmpeg-extract"));
			if (btbn.exists()) {
				for (const QString &sub : btbn.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
					QString cand = btbn.filePath(sub + "/bin/" + exe);
					if (QFileInfo::exists(cand))
						return cand;
				}
			}
		}
		if (!walk.cdUp())
			break;
	}
	QString found = QStandardPaths::findExecutable(exe);
	return found.isEmpty() ? exe : found;
#else
	QString appLocal = QCoreApplication::applicationDirPath() + "/" + name;
	if (QFileInfo::exists(appLocal))
		return appLocal;
	QString optBin = "/opt/encodetron/bin/" + name;
	if (QFileInfo::exists(optBin))
		return optBin;
	QString found = QStandardPaths::findExecutable(name);
	if (!found.isEmpty())
		return found;
	QString usrBin = "/usr/bin/" + name;
	if (QFileInfo::exists(usrBin))
		return usrBin;
	return name;
#endif
}
static QProcessEnvironment cleanToolEnv()
{
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifndef _WIN32
	env.insert("LD_LIBRARY_PATH", QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib:" + env.value("LD_LIBRARY_PATH"));
	env.insert("DYLD_LIBRARY_PATH", QCoreApplication::applicationDirPath() + "/../Frameworks:/opt/homebrew/lib:/usr/local/lib:" + env.value("DYLD_LIBRARY_PATH"));
	env.remove("LD_PRELOAD");
#endif
	return env;
}
static bool isImagePath(const QString &p)
{
QString e = QFileInfo(p).suffix().toLower();
return e == "png" || e == "jpg" || e == "jpeg" || e == "webp" || e == "bmp" || e == "gif";
}
static bool isAudioOnlyPath(const QString &p)
{
QString e = QFileInfo(p).suffix().toLower();
return e == "wav" || e == "mp3" || e == "aac" || e == "ogg" || e == "flac" || e == "m4a" || e == "opus";
}
static int64_t probeDurationMs(const QString &path)
{
if (isImagePath(path))
return 4000;
QProcess pr;
pr.start("ffprobe", {"-v", "error", "-show_entries", "format=duration", "-of", "default=noprint_wrappers=1:nokey=1", path});
if (!pr.waitForFinished(3000))
return 0;
bool ok = false;
double sec = QString::fromUtf8(pr.readAllStandardOutput()).trimmed().toDouble(&ok);
return ok && sec > 0.0 ? (int64_t)(sec * 1000.0) : 0;
}
static QString fmtMs(int64_t ms)
{
if (ms < 0)
ms = 0;
int64_t totalSec = ms / 1000;
int tenths = (int)((ms % 1000) / 100);
return QString("%1:%2.%3").arg((int)(totalSec / 60), 2, 10, QChar('0')).arg((int)(totalSec % 60), 2, 10, QChar('0')).arg(tenths);
}
static const char *deckSourceName(int deck)
{
static const char *b[6] = {"Encodetron Studio V1", "Encodetron Studio V2", "Encodetron Studio A1",
"Encodetron Studio A2", "Encodetron Studio Text", "Encodetron Studio V3"};
return b[std::clamp(deck, 0, 5)];
}
void removeUnusedStudioSources(const QString &delPath)
{
const char *sNames[6] = {"Encodetron Studio V1", "Encodetron Studio V2", "Encodetron Studio A1",
"Encodetron Studio A2", "Encodetron Studio Text", "Encodetron Studio V3"};
int trkMap[6] = {0, 1, 2, 3, 4, 5};
OBSSourceAutoRelease scA = obs_get_source_by_name("Encodetron Studio A");
OBSSourceAutoRelease scCur = obs_frontend_get_current_scene();
for (int si = 0; si < 6; si++) {
bool stillUsed = false;
for (const auto &cl : clips)
if (cl.track == trkMap[si]) {
stillUsed = true;
break;
}
OBSSourceAutoRelease src = obs_get_source_by_name(sNames[si]);
if (!src)
continue;
OBSDataAutoRelease st = obs_source_get_settings(src);
QString f1 = QString::fromUtf8(obs_data_get_string(st, "local_file"));
QString f2 = QString::fromUtf8(obs_data_get_string(st, "file"));
if (!stillUsed || assets.isEmpty() || (!delPath.isEmpty() && (f1 == delPath || f2 == delPath))) {
obs_source_media_stop(src);
obs_source_set_enabled(src, false);
for (obs_source_t *scSrc : {scA.Get(), scCur.Get()}) {
obs_scene_t *scene = scSrc ? obs_scene_from_source(scSrc) : nullptr;
if (!scene)
continue;
while (obs_sceneitem_t *it = obs_scene_find_source(scene, sNames[si]))
obs_sceneitem_remove(it);
}
obs_source_remove(src);
}
}
}
OBSSource getDeckSource(int deck, bool createIfMissing)
{
	if (deck < 0 || deck >= 6)
		return nullptr;
	if (privateDecks[deck] || !createIfMissing)
		return privateDecks[deck];
	if (!privateScene)
		privateScene = obs_scene_create_private("Encodetron Studio Private");
        if (privateScene && !obs_scene_find_source(privateScene, "Encodetron Studio Black BG")) {
                obs_video_info ovi;
                uint32_t bw = 1920, bh = 1080;
                if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
                        bw = ovi.base_width;
                        bh = ovi.base_height;
                }
                OBSDataAutoRelease bst = obs_data_create();
                obs_data_set_int(bst, "color", 0xFF000000);
                obs_data_set_int(bst, "width", bw);
                obs_data_set_int(bst, "height", bh);
                OBSSourceAutoRelease bgSrc = obs_source_create_private("color_source_v3", "Encodetron Studio Black BG", bst);
                if (bgSrc) {
                        obs_sceneitem_t *bgItem = obs_scene_add(privateScene, bgSrc);
                        if (bgItem)
                                obs_sceneitem_set_order(bgItem, OBS_ORDER_MOVE_BOTTOM);
                }
        }
	const char *srcName = deckSourceName(deck);
	OBSDataAutoRelease settings = obs_data_create();
	obs_data_set_bool(settings, "is_local_file", true);
	obs_data_set_bool(settings, "looping", deck == 5);
	obs_data_set_bool(settings, "clear_on_media_end", false);
	obs_data_set_bool(settings, "restart_on_activate", false);
	obs_data_set_bool(settings, "hw_decode", false);
	OBSSourceAutoRelease src = obs_source_create_private(deck == 5 ? "image_source" : "ffmpeg_source", srcName, settings);
	if (src) {
		obs_source_set_monitoring_enabled(src, true);
		obs_source_set_audio_mixers(src, 0);
		obs_sceneitem_t *item = obs_scene_add(privateScene, src);
                if (item && (deck == 2 || deck == 3))
                        obs_sceneitem_set_visible(item, false);
		obs_video_info ovi;
		if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
			vec2 bounds;
			vec2_set(&bounds, (float)ovi.base_width, (float)ovi.base_height);
			obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
			obs_sceneitem_set_bounds(item, &bounds);
			if (deck == 1) {
				vec2 pipB, pipP;
				vec2_set(&pipB, ovi.base_width * 0.30f, ovi.base_height * 0.30f);
				vec2_set(&pipP, ovi.base_width * 0.68f, ovi.base_height * 0.68f);
				obs_sceneitem_set_bounds(item, &pipB);
				obs_sceneitem_set_pos(item, &pipP);
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
			} else if (deck == 5) {
				vec2 imgB, imgP;
				vec2_set(&imgB, ovi.base_width * 0.45f, ovi.base_height * 0.45f);
				vec2_set(&imgP, ovi.base_width * 0.275f, ovi.base_height * 0.25f);
				obs_sceneitem_set_bounds(item, &imgB);
				obs_sceneitem_set_pos(item, &imgP);
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
			}
		}
		privateDecks[deck] = src.Get();
	}
	return privateDecks[deck];
}
public:
void ensurePrivateBlackScene()
{
        if (!privateScene)
                privateScene = obs_scene_create_private("Encodetron Studio Private");
        if (privateScene && !obs_scene_find_source(privateScene, "Encodetron Studio Black BG")) {
                obs_video_info ovi;
                uint32_t bw = 1920, bh = 1080;
                if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
                        bw = ovi.base_width;
                        bh = ovi.base_height;
                }
                OBSDataAutoRelease bst = obs_data_create();
                obs_data_set_int(bst, "color", 0xFF000000);
                obs_data_set_int(bst, "width", bw);
                obs_data_set_int(bst, "height", bh);
                OBSSourceAutoRelease bgSrc = obs_source_create_private("color_source_v3", "Encodetron Studio Black BG", bst);
                if (bgSrc) {
                        obs_sceneitem_t *bgItem = obs_scene_add(privateScene, bgSrc);
                        if (bgItem)
                                obs_sceneitem_set_order(bgItem, OBS_ORDER_MOVE_BOTTOM);
                }
        }
}
void switchToStudioScene()
{
        if (isStudioOpen) {
                ensurePrivateBlackScene();
                if (privateScene) {
                        if (obs_frontend_preview_program_mode_active())
                                obs_frontend_set_preview_program_mode(false);
                        g_encodetronStudioScene = privateScene;
                        obs_set_output_source(0, obs_scene_get_source(privateScene));
			syncAllTracksAt(timelinePlayMs);
                }
        }
}
public:
bool isStudioOpen = false;
bool hasInitialReloaded = false;
bool filterSyncPending = false;
int64_t currentTimelinePos() const { return timelinePlayMs; }
OBSSource getAssetFilterHolder(int ai)
{
	if (ai < 0 || ai >= assets.size())
		return nullptr;
	QString key = assets[ai].path;
	if (assetFilterHolders.contains(key) && assetFilterHolders[key])
		return assetFilterHolders[key];
	OBSDataAutoRelease st = obs_data_create();
	const char *id = assets[ai].isImage ? "image_source" : "ffmpeg_source";
	obs_data_set_string(st, assets[ai].isImage ? "file" : "local_file", key.toUtf8().constData());
	OBSSourceAutoRelease src = obs_source_create_private(id, QString("File: %1").arg(assets[ai].name).toUtf8().constData(), st);
	if (src) {
		obs_source_set_muted(src, true);
		obs_source_media_play_pause(src, true);
		assetFilterHolders.insert(key, src.Get());
	}
	return assetFilterHolders.value(key);
}
OBSSource getClipFilterHolder(int clipIdx)
{
	if (clipIdx < 0 || clipIdx >= clips.size())
		return nullptr;
	const auto &cl = clips[clipIdx];
	QString key = QString("%1|%2|%3|%4").arg(cl.track).arg(cl.assetIndex).arg(cl.timelinePosMs).arg(cl.startMs);
	if (clipFilterHolders.contains(key) && clipFilterHolders[key])
		return clipFilterHolders[key];
	OBSDataAutoRelease st = obs_data_create();
	const char *id = "ffmpeg_source";
	if (cl.track == 4) {
		id = "text_ft2_source_v2";
		obs_data_set_string(st, "text", cl.overlayText.toUtf8().constData());
	} else if (cl.assetIndex >= 0 && cl.assetIndex < assets.size()) {
		id = assets[cl.assetIndex].isImage ? "image_source" : "ffmpeg_source";
		obs_data_set_string(st, assets[cl.assetIndex].isImage ? "file" : "local_file", assets[cl.assetIndex].path.toUtf8().constData());
	}
	OBSSourceAutoRelease src = obs_source_create_private(id, QString("Clip #%1").arg(clipIdx + 1).toUtf8().constData(), st);
	if (src) {
		obs_source_set_muted(src, true);
		obs_source_media_play_pause(src, true);
		clipFilterHolders.insert(key, src.Get());
	}
	return clipFilterHolders.value(key);
}
static void onStudioHolderFilterUpdated(void *param, calldata_t *)
{
	auto *self = static_cast<EncodetronVideoStudioDialog *>(param);
	if (!self)
		return;
	QMetaObject::invokeMethod(self, [self]() {
		if (!self->filterSyncPending) {
			self->filterSyncPending = true;
			QTimer::singleShot(35, self, [self]() {
				self->filterSyncPending = false;
				for (int k = 0; k < 6; k++)
					self->lastMirroredClip[k] = -2;
				self->syncAllTracksAt(self->currentTimelinePos());
			});
		}
	}, Qt::QueuedConnection);
}
static void attachFilterListenersToHolder(obs_source_t *holder, EncodetronVideoStudioDialog *self)
{
	if (!holder || !self)
		return;
	signal_handler_t *sh = obs_source_get_signal_handler(holder);
	signal_handler_disconnect(sh, "filter_add", onStudioHolderFilterUpdated, self);
	signal_handler_disconnect(sh, "filter_remove", onStudioHolderFilterUpdated, self);
	signal_handler_disconnect(sh, "reorder_filters", onStudioHolderFilterUpdated, self);
	signal_handler_connect(sh, "filter_add", onStudioHolderFilterUpdated, self);
	signal_handler_connect(sh, "filter_remove", onStudioHolderFilterUpdated, self);
	signal_handler_connect(sh, "reorder_filters", onStudioHolderFilterUpdated, self);
	obs_source_enum_filters(holder, [](obs_source_t *, obs_source_t *flt, void *param) {
		signal_handler_t *fsh = obs_source_get_signal_handler(flt);
		signal_handler_disconnect(fsh, "update", onStudioHolderFilterUpdated, param);
		signal_handler_disconnect(fsh, "enable", onStudioHolderFilterUpdated, param);
		signal_handler_connect(fsh, "update", onStudioHolderFilterUpdated, param);
		signal_handler_connect(fsh, "enable", onStudioHolderFilterUpdated, param);
	}, self);
}
void mirrorFiltersToDeck(obs_source_t *dst, obs_source_t *fileHolder, obs_source_t *clipHolder)
{
	if (!dst)
		return;
	if (fileHolder) attachFilterListenersToHolder(fileHolder, this);
	if (clipHolder) attachFilterListenersToHolder(clipHolder, this);

	struct DesiredFlt { QString name; QString id; obs_data_t *settings; bool enabled; };
	QList<DesiredFlt> desired;
	auto collectFrom = [&desired](obs_source_t *holder) {
		if (!holder)
			return;
		obs_source_enum_filters(holder, [](obs_source_t *, obs_source_t *flt, void *param) {
			auto *list = static_cast<QList<DesiredFlt> *>(param);
			const char *id = obs_source_get_id(flt);
			const char *nm = obs_source_get_name(flt);
			if (!id || !nm)
				return;
			list->append({QString::fromUtf8(nm), QString::fromUtf8(id), obs_source_get_settings(flt), obs_source_enabled(flt)});
		}, &desired);
	};
	collectFrom(fileHolder);
	collectFrom(clipHolder);

	// Remove only filters on dst that are no longer in desired list
	struct RmCtx { QList<obs_source_t *> toRemove; const QList<DesiredFlt> *des; } rm{{}, &desired};
	obs_source_enum_filters(dst, [](obs_source_t *, obs_source_t *flt, void *param) {
		const char *fn = obs_source_get_name(flt);
		if (!fn || strcmp(fn, "Encodetron Studio Color") == 0 || strcmp(fn, "Encodetron Studio Opacity") == 0 || strcmp(fn, "Encodetron Studio Grade") == 0 || strcmp(fn, "Encodetron Studio LUT") == 0)
			return;
		auto *ctx = static_cast<RmCtx *>(param);
		QString qn = QString::fromUtf8(fn);
		QString qid = QString::fromUtf8(obs_source_get_id(flt));
		bool keep = false;
		for (const auto &d : *ctx->des) {
			if (d.name == qn && d.id == qid) { keep = true; break; }
		}
		if (!keep)
			ctx->toRemove.append(flt);
	}, &rm);
	for (obs_source_t *f : rm.toRemove)
		obs_source_filter_remove(dst, f);

	// Update existing filters IN-PLACE (zero GPU shader recreation!) or create if new
	for (auto &d : desired) {
		QByteArray nmUtf8 = d.name.toUtf8();
		QByteArray idUtf8 = d.id.toUtf8();
		OBSSourceAutoRelease existing = obs_source_get_filter_by_name(dst, nmUtf8.constData());
		if (existing && strcmp(obs_source_get_id(existing), idUtf8.constData()) == 0) {
			obs_source_update(existing, d.settings);
			obs_source_set_enabled(existing, d.enabled);
		} else {
			OBSSourceAutoRelease dup = obs_source_create_private(idUtf8.constData(), nmUtf8.constData(), d.settings);
			if (dup) {
				obs_source_set_enabled(dup, d.enabled);
				obs_source_filter_add(dst, dup);
			}
		}
		obs_data_release(d.settings);
	}
}
void openActiveAssetFilters()
{
	int ai = assetCombo ? assetCombo->currentIndex() : activeAssetIdx;
	if (OBSSource holder = getAssetFilterHolder(ai)) {
		if (ai >= 0 && ai < assets.size() && !assets[ai].isImage) {
			obs_source_media_play_pause(holder, true);
			obs_source_media_set_time(holder, std::max<int64_t>(0, timelinePlayMs));
		}
		attachFilterListenersToHolder(holder, this);
		obs_frontend_open_source_filters(holder);
		lastMirroredClip[0] = lastMirroredClip[1] = lastMirroredClip[2] = lastMirroredClip[3] = lastMirroredClip[4] = lastMirroredClip[5] = -2;
	}
}
void openStudioTrackFilters()
{
	int idx = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
	if (idx >= 0 && idx < clips.size()) {
		if (OBSSource holder = getClipFilterHolder(idx)) {
			int ai = clips[idx].assetIndex;
			if (clips[idx].track != 4 && ai >= 0 && ai < assets.size() && !assets[ai].isImage) {
				int64_t rel = std::max<int64_t>(clips[idx].startMs, clips[idx].startMs + std::max<int64_t>(0, timelinePlayMs - clips[idx].timelinePosMs));
				obs_source_media_play_pause(holder, true);
				obs_source_media_set_time(holder, rel);
			}
			attachFilterListenersToHolder(holder, this);
			obs_frontend_open_source_filters(holder);
			int trk = clips[idx].track;
			if (trk >= 0 && trk < 6)
				lastMirroredClip[trk] = -2;
			return;
		}
	}
	int trk = trackCombo ? trackCombo->currentData().toInt() : 0;
	if (OBSSource src = getDeckSource(trk, true))
		obs_frontend_open_source_filters(src);
}
void unloadPrivateStudio()
{
	isStudioOpen = false;
	g_encodetronStudioScene = nullptr;
	timelinePlaying = false;
	if (OBSSourceAutoRelease curMain = obs_frontend_get_current_scene())
		obs_set_output_source(0, curMain);
	if (playPauseBtn)
		playPauseBtn->setText("▶");
	for (int k = 0; k < 6; k++) {
		if (privateDecks[k]) {
			obs_source_media_stop(privateDecks[k]);
			privateDecks[k] = nullptr;
		}
		auxAssetIdx[k] = -1;
	}
	if (privateText3dShadowSrc) { privateText3dShadowSrc = nullptr; }
	if (privateTextSrc) { privateTextSrc = nullptr; }
	assetFilterHolders.clear();
	clipFilterHolders.clear();
	for (int k = 0; k < 6; k++) lastMirroredClip[k] = -1;
	if (privateScene) {
		obs_scene_release(privateScene);
		privateScene = nullptr;
	}
}
private:
void applyStudioBrightness(int mode)
{
	OBSSource src = getDeckSource(0, false);
	if (!src)
		return;
	OBSSourceAutoRelease flt = obs_source_get_filter_by_name(src, "Encodetron Studio Color");
	if (mode <= 0) {
		if (flt)
			obs_source_filter_remove(src, flt);
		return;
	}
	if (!flt) {
		OBSDataAutoRelease st = obs_data_create();
		flt = obs_source_create_private("color_filter_v2", "Encodetron Studio Color", st);
		if (flt)
			obs_source_filter_add(src, flt);
	}
	if (flt) {
		OBSDataAutoRelease st = obs_data_create();
		obs_data_set_double(st, "gamma", mode == 1 ? 0.36 : 0.55);
		obs_data_set_double(st, "brightness", mode == 1 ? 0.08 : 0.15);
		obs_data_set_double(st, "contrast", mode == 1 ? 0.06 : 0.10);
		obs_source_update(flt, st);
	}
}
static QString ensureObsAlphaImagePath(const QString &path)
{
	QString ext = QFileInfo(path).suffix().toLower();
	if (ext == "png" || ext == "webp" || ext == "tga" || ext == "gif" || ext == "bmp")
		return path;
	QString cacheDir = QDir::tempPath() + "/encodetron_alpha_cache";
	QDir().mkpath(cacheDir);
	QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex();
	QString cachedPng = QString("%1/%2.png").arg(cacheDir, QString::fromLatin1(hash));
	if (!QFileInfo::exists(cachedPng) || QFileInfo(path).lastModified() > QFileInfo(cachedPng).lastModified()) {
		QProcess pr;
		pr.setProcessEnvironment(cleanToolEnv());
		pr.start(findEncodetronTool("ffmpeg"), {"-y", "-hide_banner", "-loglevel", "error", "-i", path, "-frames:v", "1", "-pix_fmt", "rgba", cachedPng});
		pr.waitForFinished(5000);
	}
	return QFileInfo::exists(cachedPng) ? cachedPng : path;
}
void loadFileIntoDeck(int deck, const QString &path)
{
	OBSSource src = getDeckSource(deck, true);
	if (!src)
		return;
	OBSDataAutoRelease st = obs_source_get_settings(src);
	if (deck == 5) {
		QString imgPath = ensureObsAlphaImagePath(path);
		obs_data_set_string(st, "file", imgPath.toUtf8().constData());
	} else {
		obs_data_set_string(st, "local_file", path.toUtf8().constData());
	}
	obs_source_update(src, st);
}
void addMediaFiles()
{
QStringList files = QFileDialog::getOpenFileNames(
this, "Select Video, Audio or Image Files",
QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
"Media Files (.mp4 *.mkv *.mov *.webm *.avi *.ts *.flv *.mp3 *.wav *.aac *.ogg *.flac *.m4a *.png *.jpg *.jpeg *.webp *.bmp .gif);;All Files ()");
if (files.isEmpty())
return;
int firstNew = (int)assets.size();
auto ensureStudioBt2020Clip = [this](const QString &srcPath) -> QString {
if (qApp && qApp->property("encodetronStudioExpertNoConvert").toBool())
return srcPath;
if (isAudioOnlyPath(srcPath) || isImagePath(srcPath))
return srcPath;
struct obs_video_info ovi = {};
obs_get_video_info(&ovi);
bool isHdrMix = (ovi.colorspace == VIDEO_CS_2100_PQ || ovi.colorspace == VIDEO_CS_2100_HLG);
if (!isHdrMix && OBSBasic::Get()) {
const char *dr = config_get_string(OBSBasic::Get()->Config(), "Video", "DynamicRange");
if (dr && astrcmpi(dr, "HDR") == 0)
isHdrMix = true;
}
QProcess probe;
probe.start(findEncodetronTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries", "stream=color_primaries,color_transfer,color_space,color_range", "-of", "default=noprint_wrappers=1", srcPath});
probe.waitForFinished(5000);
const QString out = QString::fromUtf8(probe.readAllStandardOutput()).toLower();
QString prim, trc, spc, rng;
for (const QString &line : out.split('\n')) {
if (line.startsWith("color_primaries=")) prim = line.mid(16).trimmed();
else if (line.startsWith("color_transfer=")) trc = line.mid(15).trimmed();
else if (line.startsWith("color_space=")) spc = line.mid(12).trimmed();
else if (line.startsWith("color_range=")) rng = line.mid(12).trimmed();
}
if (isHdrMix) {
if (prim == "bt2020" && trc == "smpte2084" && spc == "bt2020nc")
return srcPath;
} else {
if (prim == "bt2020" && (trc == "bt2020-12" || trc == "bt2020-10") && spc == "bt2020nc")
return srcPath;
}
QDir convDir(encodetronStudioLogDir() + "/converted_clips");
convDir.mkpath(".");
const QFileInfo fi(srcPath);
const QString dstPath = convDir.filePath(QString("%1_%2_%3.mkv").arg(fi.completeBaseName()).arg(isHdrMix ? "hdr_pq" : "sdr_2020").arg(QDateTime::currentMSecsSinceEpoch()));
const bool srcIsHdr = (trc == "smpte2084" || trc == "arib-std-b67");
QString inPrim = (prim == "bt2020" || prim == "bt709" || prim == "smpte170m" || prim == "bt470bg") ? prim : (srcIsHdr ? "bt2020" : "bt709");
QString inTrc = (trc == "smpte2084" || trc == "arib-std-b67" || trc == "bt2020-12" || trc == "bt2020-10" || trc == "bt709" || trc == "iec61966-2-1" || trc == "smpte170m") ? trc : (srcIsHdr ? "smpte2084" : "bt709");
QString inSpc = (spc == "bt2020nc" || spc == "bt709" || spc == "smpte170m" || spc == "bt470bg") ? spc : (srcIsHdr ? "bt2020nc" : "bt709");
const bool isFullRange = (rng == "pc" || rng == "jpeg" || rng == "full");
const QString zRng = isFullRange ? "full" : "limited";
const QString ffRng = isFullRange ? "pc" : "tv";
QString vf;
if (isHdrMix) {
vf = srcIsHdr
? QString("zscale=primariesin=%1:transferin=%2:matrixin=%3:rangein=%4:primaries=bt2020:transfer=smpte2084:matrix=bt2020nc:range=%4,format=yuv444p10le").arg(inPrim, inTrc, inSpc, zRng)
: QString("zscale=primariesin=%1:transferin=%2:matrixin=%3:rangein=%4:primaries=bt2020:transfer=smpte2084:matrix=bt2020nc:npl=80:range=%4,format=yuv444p10le").arg(inPrim, inTrc, inSpc, zRng);
} else {
vf = srcIsHdr
? QString("zscale=primariesin=%1:transferin=%2:matrixin=%3:rangein=%4:t=linear:npl=100,format=gbrpf32le,zscale=p=bt2020,tonemap=hable:desat=0,zscale=t=bt2020-12:m=bt2020nc:r=%4,format=yuv444p10le").arg(inPrim, inTrc, inSpc, zRng)
: QString("zscale=primariesin=%1:transferin=%2:matrixin=%3:rangein=%4:primaries=bt2020:transfer=bt2020-12:matrix=bt2020nc:range=%4,format=yuv444p10le").arg(inPrim, inTrc, inSpc, zRng);
}
QStringList args = {"-y", "-i", srcPath, "-vf", vf, "-c:v", "libx264", "-crf", "12", "-preset", "veryfast", "-color_primaries", "bt2020", "-color_trc", isHdrMix ? "smpte2084" : "bt2020-12", "-colorspace", "bt2020nc", "-color_range", ffRng, "-c:a", "copy", dstPath};
const int64_t totalDurMs = probeDurationMs(srcPath);
QProgressDialog prog(QString("Converting %1 to %2 (BT.2020 10-Bit)...").arg(fi.fileName()).arg(isHdrMix ? "HDR PQ" : "SDR"), "Cancel", 0, totalDurMs > 0 ? 100 : 0, this);
prog.setWindowTitle("Encodetron — BT.2020 Clip Converter");
prog.setWindowModality(Qt::WindowModal);
prog.setMinimumDuration(0);
prog.show();
QProcess conv;
QEventLoop loop;
bool canceled = false;
QObject::connect(&prog, &QProgressDialog::canceled, &loop, [&]() { canceled = true; conv.kill(); loop.quit(); });
QObject::connect(&conv, &QProcess::readyReadStandardError, &loop, [&]() {
const QString errChunk = QString::fromUtf8(conv.readAllStandardError());
if (totalDurMs > 0) {
const int ti = errChunk.lastIndexOf("time=");
if (ti >= 0) {
const QStringList parts = errChunk.mid(ti + 5, 11).split(':');
if (parts.size() == 3) {
const double secs = parts[0].toDouble() * 3600.0 + parts[1].toDouble() * 60.0 + parts[2].toDouble();
prog.setValue(qBound(1, (int)((secs * 1000.0 * 100.0) / (double)totalDurMs), 99));
}
}
}
});
QObject::connect(&conv, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), &loop, &QEventLoop::quit);
conv.start(findEncodetronTool("ffmpeg"), args);
loop.exec();
prog.close();
if (!canceled && conv.exitStatus() == QProcess::NormalExit && conv.exitCode() == 0 && QFileInfo::exists(dstPath)) {
encodetronStudioLog(QString("Converted %1 -> %2").arg(srcPath, dstPath));
return dstPath;
}
if (canceled && QFileInfo::exists(dstPath)) QFile::remove(dstPath);
encodetronStudioLog(QString("Conversion fallback/canceled for %1").arg(srcPath));
return srcPath;
};
for (const QString &rawF : files) {
const QString f = ensureStudioBt2020Clip(rawF);
MediaAsset a{f, QFileInfo(rawF).fileName(), probeDurationMs(f), isAudioOnlyPath(f), isImagePath(f)};
assets.append(a);
int idx = (int)assets.size() - 1;
assetCombo->addItem(QString("[%1] %2").arg(idx + 1).arg(a.name), idx);
int64_t ad = a.durationMs > 0 ? a.durationMs : 4000;
if (a.isImage) {
clips.append({idx, 5, 0, ad, std::max(nextTrackEndMs(5), currentPlayheadMs), 0.0, {}, "Sans Serif", 56});
} else if (a.audioOnly) {
clips.append({idx, 2, 0, ad, nextTrackEndMs(2), 0.0, {}, "Sans Serif", 56});
} else {
int64_t vp = nextTrackEndMs(0);
clips.append({idx, 0, 0, ad, vp, 0.0, {}, "Sans Serif", 56});
clips.append({idx, 2, 0, ad, vp, 0.0, {}, "Sans Serif", 56});
}
}
assetCombo->setCurrentIndex(firstNew);
selectAssetForPreview(firstNew);
refreshList();
updateUi();
saveProjectAutoBackup();
}
void selectAssetForPreview(int idx)
{
if (idx < 0 || idx >= assets.size())
return;
activeAssetIdx = idx;
const auto &a = assets[idx];
switchToStudioScene();
if (a.isImage) {
trackCombo->setCurrentIndex(4);
} else if (a.audioOnly) {
trackCombo->setCurrentIndex(2);
} else {
loadFileIntoDeck(0, a.path);
if (brightnessCombo)
applyStudioBrightness(brightnessCombo->currentIndex());
trackCombo->setCurrentIndex(0);
}
inMs = 0;
outMs = 0;
updateUi();
}
int64_t nextTrackEndMs(int track) const
{
int64_t endPos = 0;
for (const auto &c : clips)
if (c.track == track)
endPos = std::max(endPos, c.timelinePosMs + std::max<int64_t>(50, c.endMs - c.startMs));
return endPos;
}
void addCurrentSelectionToTrack()
{
if (activeAssetIdx < 0 || activeAssetIdx >= assets.size())
return;
int64_t dur = assets[activeAssetIdx].durationMs;
if (dur <= 0)
dur = 4000;
int64_t segEnd = (outMs > 0) ? outMs : dur;
if (segEnd <= inMs)
return;
int track = trackCombo->currentData().toInt();
int64_t pos = (track == 0) ? nextTrackEndMs(0) : std::max(nextTrackEndMs(track), currentPlayheadMs);
TimelineClip tc{activeAssetIdx, track, inMs, segEnd, pos, gainSpin->value(), {}, "Sans Serif", 56};
clips.append(tc);
if (tc.track == 0 && !assets[tc.assetIndex].audioOnly && !assets[tc.assetIndex].isImage) {
TimelineClip ac = tc;
ac.track = 2;
clips.append(ac);
}
inMs = 0;
outMs = 0;
refreshList();
updateUi();
}
void toggleVoiceoverRecord()
{
if (voiceRecProc) {
voiceRecProc->write("q\n");
voiceRecProc->closeWriteChannel();
if (!voiceRecProc->waitForFinished(4000)) {
voiceRecProc->terminate();
voiceRecProc->waitForFinished(1000);
}
delete voiceRecProc;
voiceRecProc = nullptr;
recVoiceBtn->setText("● Record Voiceover (Mic)");
recVoiceBtn->setStyleSheet("");
QFileInfo fi(voiceRecPath);
if (fi.exists() && fi.size() > 1024) {
int64_t dur = probeDurationMs(voiceRecPath);
if (dur <= 0)
dur = std::max<int64_t>(500, QDateTime::currentMSecsSinceEpoch() - voiceRecStartEpochMs);
MediaAsset a{voiceRecPath, fi.fileName(), dur, true, false};
assets.append(a);
int aIdx = (int)assets.size() - 1;
assetCombo->addItem(QString("[%1] %2").arg(aIdx + 1).arg(a.name), aIdx);
clips.append({aIdx, 3, 0, dur, std::max(voiceRecAnchorMs, nextTrackEndMs(3)), gainSpin->value(), {}, "Sans Serif", 56});
refreshList();
updateUi();
statusLabel->setText(QString("🎙 Voiceover saved in Recording Location & added to A2 (%1)!").arg(fmtMs(dur)));
}
return;
}
QString recDir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
if (config_t *cfg = obs_frontend_get_profile_config()) {
const char *m = config_get_string(cfg, "Output", "Mode");
bool adv = m && strcmp(m, "Advanced") == 0;
const char *fp = config_get_string(cfg, adv ? "AdvOut" : "SimpleOutput", adv ? "RecFilePath" : "FilePath");
if (fp && *fp)
recDir = QString::fromUtf8(fp);
}
QDir().mkpath(recDir);
voiceRecPath = QString("%1/voiceover_%2.wav").arg(recDir, QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss"));
voiceRecAnchorMs = currentPlayheadMs;
voiceRecStartEpochMs = QDateTime::currentMSecsSinceEpoch();
voiceRecProc = new QProcess(this);
{ QProcessEnvironment env = QProcessEnvironment::systemEnvironment(); env.insert("LD_LIBRARY_PATH", QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib:" + env.value("LD_LIBRARY_PATH")); env.remove("LD_PRELOAD"); voiceRecProc->setProcessEnvironment(env); }
voiceRecProc->start(findEncodetronTool("ffmpeg"), {"-y", "-hide_banner", "-loglevel", "error", "-f", "pulse", "-i", "default", "-ar", "48000", "-ac", "2", "-c:a", "pcm_s16le", voiceRecPath});
recVoiceBtn->setText("■ Stop Voiceover Rec");
recVoiceBtn->setStyleSheet("QPushButton { background-color: #b82828; color: white; font-weight: bold; }");
}
void togglePlayPause()
{
int64_t endMs = 0;
for (const auto &cl : clips)
endMs = std::max(endMs, cl.timelinePosMs + std::max<int64_t>(50, cl.endMs - cl.startMs));
if (endMs <= 0)
return;
if (!timelinePlaying) {
if (timelinePlayMs >= endMs - 150 || timelinePlayMs < 0)
timelinePlayMs = 0;
for (int k = 0; k < 6; k++)
auxAssetIdx[k] = -1;
switchToStudioScene();
}
timelinePlaying = !timelinePlaying;
syncAllTracksAt(timelinePlayMs);
}
void updateCompatibleDropdowns()
{
	if (!vCodecCombo || !aCodecCombo || !bitDepthCombo || !pixFmtCombo)
		return;
	int bd = bitDepthCombo->currentData().toInt();
	QString prevV = vCodecCombo->currentData().toString();
	QString prevA = aCodecCombo->currentData().toString();
	QString prevPf = pixFmtCombo->currentData().toString();
	QSignalBlocker sbV(vCodecCombo), sbA(aCodecCombo), sbPf(pixFmtCombo);

	// 1. Filter Video Codecs that support the chosen bit-depth
	vCodecCombo->clear();
	vCodecCombo->addItem("Video: Recording Tab", "auto");
	for (const QString &vc : cachedVideoEncoders) {
		vCodecCombo->addItem(QString("V: %1").arg(vc), vc);
	}
	int vi = vCodecCombo->findData(prevV);
	vCodecCombo->setCurrentIndex(vi >= 0 ? vi : 0);
	QString activeV = vCodecCombo->currentData().toString();

	// 2. Filter Audio Codecs compatible with the target container of activeV
	bool isMov = activeV.startsWith("prores") || activeV == "dnxhd";
	bool isMkv = activeV == "ffv1" || activeV == "libvvenc" || activeV.startsWith("libvpx") || activeV == "huffyuv" || activeV == "ffvhuff" || activeV == "utvideo";
	aCodecCombo->clear();
	aCodecCombo->addItem("Audio: Recording Tab", "auto");
	for (const QString &ac : cachedAudioEncoders) {
		bool ok = true;
		if (isMov) {
			ok = ac.startsWith("pcm_") || ac == "aac" || ac == "alac" || ac == "libmp3lame" || ac == "ac3" || ac == "eac3";
		} else if (!isMkv) {
			ok = ac == "aac" || ac == "libopus" || ac == "opus" || ac == "libmp3lame" || ac == "ac3" || ac == "eac3" || ac == "alac" || ac == "flac" || ac.startsWith("pcm_");
		}
		if (ok)
			aCodecCombo->addItem(QString("A: %1").arg(ac), ac);
	}
	int ai = aCodecCombo->findData(prevA);
	aCodecCombo->setCurrentIndex(ai >= 0 ? ai : 0);

	// 3. Filter Pixel Formats matching both Bit-Depth AND active Video Codec
	pixFmtCombo->clear();
	pixFmtCombo->addItem("PixFmt: Auto (Bit)", "auto");
	QStringList allowedPfs = cachedPixFmts;
	if (activeV != "auto" && encoderPixFmtCache.contains(activeV) && !encoderPixFmtCache[activeV].isEmpty())
		allowedPfs = encoderPixFmtCache[activeV];
	for (const QString &pf : allowedPfs) {
		if (pixFmtBitDepth(pf) == bd && cachedPixFmts.contains(pf))
			pixFmtCombo->addItem(pf, pf);
	}
	int pfi = pixFmtCombo->findData(prevPf);
	pixFmtCombo->setCurrentIndex(pfi >= 0 ? pfi : 0);

	// 4. Filter Preset, Tune & Profile specifically for the active Video Codec
	if (presetCombo && tuneCombo && profileCombo) {
		QString prevPr = presetCombo->currentData().toString();
		QString prevTn = tuneCombo->currentData().toString();
		QString prevProf = profileCombo->currentData().toString();
		QSignalBlocker sbPr(presetCombo), sbTn(tuneCombo), sbProf(profileCombo);
		presetCombo->clear();
		tuneCombo->clear();
		profileCombo->clear();
		presetCombo->addItem("Preset: Auto", "auto");
		tuneCombo->addItem("Tune: Auto", "auto");
		profileCombo->addItem("Profile: Auto", "auto");

		QString effV = activeV;
		if (effV == "auto") {
			if (config_t *cfg = obs_frontend_get_profile_config()) {
				const char *mode = config_get_string(cfg, "Output", "Mode");
				bool adv = mode && strcmp(mode, "Advanced") == 0;
				const char *sec = adv ? "AdvOut" : "SimpleOutput";
				const char *enc = config_get_string(cfg, sec, "RecEncoder");
				if (!enc || !*enc) enc = config_get_string(cfg, sec, "StreamEncoder");
				if (enc) {
					QString es = QString::fromUtf8(enc).toLower();
					if (es.contains("nvenc") && (es.contains("hevc") || es.contains("h265"))) effV = "hevc_nvenc";
					else if (es.contains("nvenc") && es.contains("av1")) effV = "av1_nvenc";
					else if (es.contains("nvenc")) effV = "h264_nvenc";
					else if (es.contains("vvenc") || es.contains("vvc") || es.contains("h266")) effV = "libvvenc";
					else if (es.contains("av1_vulkan")) effV = "av1_vulkan";
					else if (es.contains("hevc_vulkan")) effV = "hevc_vulkan";
					else if (es.contains("h264_vulkan")) effV = "h264_vulkan";
					else if (es.contains("prores")) effV = "prores_ks";
					else if (es.contains("av1")) effV = "libsvtav1";
					else if (es.contains("ffv1")) effV = "ffv1";
					else effV = "libx265";
				}
			}
		}

		QStringList presets, tunes, profiles;
		if (effV.endsWith("_nvenc")) {
			presets << "p1" << "p2" << "p3" << "p4" << "p5" << "p6" << "p7";
			tunes << "hq" << "ll" << "ull" << "lossless";
			if (effV == "hevc_nvenc") profiles << "main" << "main10" << "rext";
			else if (effV == "av1_nvenc") profiles << "main";
			else profiles << "baseline" << "main" << "high" << "high444p";
		} else if (effV == "libx265") {
			presets << "ultrafast" << "superfast" << "veryfast" << "faster" << "fast" << "medium" << "slow" << "slower" << "veryslow" << "placebo";
			tunes << "lossless" << "psnr" << "ssim" << "grain" << "zerolatency" << "fastdecode" << "animation";
			profiles << "main" << "main10" << "main12" << "main422-10" << "main422-12" << "main444-8" << "main444-10" << "main444-12";
		} else if (effV == "libsvtav1" || effV == "libaom-av1") {
			presets << "0" << "1" << "2" << "3" << "4" << "5" << "6" << "7" << "8" << "9" << "10" << "11" << "12";
			tunes << "lossless" << "vq" << "psnr" << "ssim";
			profiles << "main" << "high" << "professional";
		} else if (effV == "libvvenc") {
			presets << "faster" << "fast" << "medium" << "slow" << "slower";
			profiles << "auto" << "main10" << "main10_444";
		} else if (effV.endsWith("_vulkan")) {
			profiles << "main" << "main10" << "high";
		} else if (effV.startsWith("prores")) {
			profiles << "proxy" << "lt" << "standard" << "hq" << "4444" << "4444xq";
		} else if (effV.contains("vaapi") || effV.contains("qsv") || effV.contains("amf")) {
			presets << "veryfast" << "faster" << "fast" << "medium" << "slow" << "veryslow";
			profiles << "main" << "main10" << "high";
		}

		for (const QString &x : presets) presetCombo->addItem(x, x);
		for (const QString &x : tunes) tuneCombo->addItem(x, x);
		for (const QString &x : profiles) profileCombo->addItem(x, x);
		int ipr = presetCombo->findData(prevPr); presetCombo->setCurrentIndex(ipr >= 0 ? ipr : 0);
		int itn = tuneCombo->findData(prevTn); tuneCombo->setCurrentIndex(itn >= 0 ? itn : 0);
		int ipf = profileCombo->findData(prevProf); profileCombo->setCurrentIndex(ipf >= 0 ? ipf : 0);
	}
}
void saveStudioPrefs()
{
	if (isAutoLoading)
		return;
	if (config_t *cfg = obs_frontend_get_profile_config()) {
		if (vCodecCombo) config_set_string(cfg, "EncodetronVideoStudio", "vCodec", vCodecCombo->currentData().toString().toUtf8().constData());
		if (aCodecCombo) config_set_string(cfg, "EncodetronVideoStudio", "aCodec", aCodecCombo->currentData().toString().toUtf8().constData());
		if (bitDepthCombo) config_set_int(cfg, "EncodetronVideoStudio", "bitDepth", bitDepthCombo->currentData().toInt());
		if (pixFmtCombo) config_set_string(cfg, "EncodetronVideoStudio", "pixFmt", pixFmtCombo->currentData().toString().toUtf8().constData());
		if (brightnessCombo) config_set_int(cfg, "EncodetronVideoStudio", "brightnessIndex", brightnessCombo->currentIndex());
		if (transTypeCombo) config_set_string(cfg, "EncodetronVideoStudio", "transType", transTypeCombo->currentData().toString().toUtf8().constData());
		if (transDirCombo) config_set_string(cfg, "EncodetronVideoStudio", "transDir", transDirCombo->currentData().toString().toUtf8().constData());
		if (fadeCombo) config_set_int(cfg, "EncodetronVideoStudio", "fadeIndex", fadeCombo->currentIndex());
		if (volSlider) config_set_int(cfg, "EncodetronVideoStudio", "masterVolume", volSlider->value());
		if (rateCtrlCombo) config_set_string(cfg, "EncodetronVideoStudio", "rateCtrl", rateCtrlCombo->currentData().toString().toUtf8().constData());
		if (rateValSpin) config_set_int(cfg, "EncodetronVideoStudio", "rateVal", rateValSpin->value());
		if (presetCombo) config_set_string(cfg, "EncodetronVideoStudio", "preset", presetCombo->currentData().toString().toUtf8().constData());
		if (tuneCombo) config_set_string(cfg, "EncodetronVideoStudio", "tune", tuneCombo->currentData().toString().toUtf8().constData());
		if (profileCombo) config_set_string(cfg, "EncodetronVideoStudio", "profile", profileCombo->currentData().toString().toUtf8().constData());
		if (customFfmpegInput) config_set_string(cfg, "EncodetronVideoStudio", "customFfmpeg", customFfmpegInput->text().toUtf8().constData());
		config_save_safe(cfg, "tmp", nullptr);
	}
}
void loadStudioPrefs()
{
	config_t *cfg = obs_frontend_get_profile_config();
	if (!cfg)
		return;
	int savedBd = (int)config_get_int(cfg, "EncodetronVideoStudio", "bitDepth");
	if (savedBd > 0) { int bi = bitDepthCombo->findData(savedBd); if (bi >= 0) bitDepthCombo->setCurrentIndex(bi); }
	updateCompatibleDropdowns();
	QSignalBlocker b1(vCodecCombo), b2(aCodecCombo), b3(bitDepthCombo), b4(pixFmtCombo), b5(brightnessCombo), b6(fadeCombo), b7(volSlider), b8(transTypeCombo), b9(transDirCombo);
	if (const char *vc = config_get_string(cfg, "EncodetronVideoStudio", "vCodec")) {
		int i = vCodecCombo->findData(QString::fromUtf8(vc));
		if (i >= 0) vCodecCombo->setCurrentIndex(i);
	}
	if (const char *ac = config_get_string(cfg, "EncodetronVideoStudio", "aCodec")) {
		int i = aCodecCombo->findData(QString::fromUtf8(ac));
		if (i >= 0) aCodecCombo->setCurrentIndex(i);
	}
	int bd = (int)config_get_int(cfg, "EncodetronVideoStudio", "bitDepth");
	if (bd > 0) {
		int i = bitDepthCombo->findData(bd);
		if (i >= 0) bitDepthCombo->setCurrentIndex(i);
	}
	if (const char *pf = config_get_string(cfg, "EncodetronVideoStudio", "pixFmt")) {
		int i = pixFmtCombo->findData(QString::fromUtf8(pf));
		if (i >= 0) pixFmtCombo->setCurrentIndex(i);
	}
	if (config_has_user_value(cfg, "EncodetronVideoStudio", "brightnessIndex")) {
		int bi = (int)config_get_int(cfg, "EncodetronVideoStudio", "brightnessIndex");
		if (bi >= 0 && bi < brightnessCombo->count()) { brightnessCombo->setCurrentIndex(bi); applyStudioBrightness(bi); }
	}
	if (config_has_user_value(cfg, "EncodetronVideoStudio", "fadeIndex")) {
		if (const char *tt = config_get_string(cfg, "EncodetronVideoStudio", "transType")) { int ti = transTypeCombo->findData(QString::fromUtf8(tt)); if (ti >= 0) transTypeCombo->setCurrentIndex(ti); }
	if (const char *td = config_get_string(cfg, "EncodetronVideoStudio", "transDir")) { int tdi = transDirCombo->findData(QString::fromUtf8(td)); if (tdi >= 0) transDirCombo->setCurrentIndex(tdi); }
	int fi = (int)config_get_int(cfg, "EncodetronVideoStudio", "fadeIndex");
		if (fi >= 0 && fi < fadeCombo->count()) fadeCombo->setCurrentIndex(fi);
	}
	if (config_has_user_value(cfg, "EncodetronVideoStudio", "masterVolume")) {
		int mv = (int)config_get_int(cfg, "EncodetronVideoStudio", "masterVolume");
		volSlider->setValue(mv);
		if (volLabel) volLabel->setText(QString("%1%").arg(mv));
	}
	if (const char *rc = config_get_string(cfg, "EncodetronVideoStudio", "rateCtrl")) { int i = rateCtrlCombo->findData(QString::fromUtf8(rc)); if (i >= 0) rateCtrlCombo->setCurrentIndex(i); }
	if (config_has_user_value(cfg, "EncodetronVideoStudio", "rateVal")) rateValSpin->setValue((int)config_get_int(cfg, "EncodetronVideoStudio", "rateVal"));
	if (const char *pr = config_get_string(cfg, "EncodetronVideoStudio", "preset")) { int i = presetCombo->findData(QString::fromUtf8(pr)); if (i >= 0) presetCombo->setCurrentIndex(i); }
	if (const char *tn = config_get_string(cfg, "EncodetronVideoStudio", "tune")) { int i = tuneCombo->findData(QString::fromUtf8(tn)); if (i >= 0) tuneCombo->setCurrentIndex(i); }
	if (const char *pf = config_get_string(cfg, "EncodetronVideoStudio", "profile")) { int i = profileCombo->findData(QString::fromUtf8(pf)); if (i >= 0) profileCombo->setCurrentIndex(i); }
	updateCompatibleDropdowns();
	if (const char *pr = config_get_string(cfg, "EncodetronVideoStudio", "preset")) { int i = presetCombo->findData(QString::fromUtf8(pr)); if (i >= 0) presetCombo->setCurrentIndex(i); }
	if (const char *tn = config_get_string(cfg, "EncodetronVideoStudio", "tune")) { int i = tuneCombo->findData(QString::fromUtf8(tn)); if (i >= 0) tuneCombo->setCurrentIndex(i); }
	if (const char *pf = config_get_string(cfg, "EncodetronVideoStudio", "profile")) { int i = profileCombo->findData(QString::fromUtf8(pf)); if (i >= 0) profileCombo->setCurrentIndex(i); }
	if (const char *cf = config_get_string(cfg, "EncodetronVideoStudio", "customFfmpeg")) customFfmpegInput->setText(QString::fromUtf8(cf));
}
QString projectBackupDir() const
{
	QString base = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
	if (base.isEmpty())
		base = QDir::homePath() + "/Videos";
	QString dir = QDir(base).filePath("Encodetron_Projects");
	QDir().mkpath(dir);
	return dir;
}
bool writeProjectEtmFile(const QString &filePath)
{
	QJsonObject root;
	root["format"] = "EncodetronTimelineMedia";
	root["version"] = 1;
	root["savedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
	root["activeAssetIdx"] = activeAssetIdx;
	root["timelinePlayMs"] = (qint64)timelinePlayMs;
	if (brightnessCombo) root["brightnessIndex"] = brightnessCombo->currentIndex();
	if (fadeCombo) root["fadeIndex"] = fadeCombo->currentIndex();
	if (volSlider) root["masterVolume"] = volSlider->value();
	if (vCodecCombo) root["vCodec"] = vCodecCombo->currentData().toString();
	if (aCodecCombo) root["aCodec"] = aCodecCombo->currentData().toString();
	if (bitDepthCombo) root["bitDepth"] = bitDepthCombo->currentData().toInt();
	if (pixFmtCombo) root["pixFmt"] = pixFmtCombo->currentData().toString();
	if (rateCtrlCombo) root["rateCtrl"] = rateCtrlCombo->currentData().toString();
	if (rateValSpin) root["rateVal"] = rateValSpin->value();
	if (presetCombo) root["preset"] = presetCombo->currentData().toString();
	if (tuneCombo) root["tune"] = tuneCombo->currentData().toString();
	if (profileCombo) root["profile"] = profileCombo->currentData().toString();
	if (customFfmpegInput) root["customFfmpeg"] = customFfmpegInput->text();
	QJsonArray muteArr;
	for (int t = 0; t < 6; t++) muteArr.append(trackMuted[t]);
	root["trackMuted"] = muteArr;
	QJsonArray assetArr;
	for (const auto &a : assets) {
		QJsonObject ao;
		ao["path"] = a.path;
		ao["name"] = a.name;
		ao["durationMs"] = (qint64)a.durationMs;
		ao["audioOnly"] = a.audioOnly;
		ao["isImage"] = a.isImage;
		assetArr.append(ao);
	}
	root["assets"] = assetArr;
	QJsonArray clipArr;
	for (const auto &cl : clips) {
		QJsonObject co;
		co["assetIndex"] = cl.assetIndex;
		co["track"] = cl.track;
		co["startMs"] = (qint64)cl.startMs;
		co["endMs"] = (qint64)cl.endMs;
		co["timelinePosMs"] = (qint64)cl.timelinePosMs;
		co["gainDb"] = cl.gainDb;
		co["opacity"] = cl.opacity;
		co["overlayText"] = cl.overlayText;
		co["fontFamily"] = cl.fontFamily;
		co["fontSize"] = cl.fontSize;
		co["contrast"] = cl.contrast;
		co["brightness"] = cl.brightness;
		co["saturation"] = cl.saturation;
		co["gamma"] = cl.gamma;
		co["hueShift"] = cl.hueShift;
		co["lutPath"] = cl.lutPath;
		co["scale"] = cl.scale;
		co["posX"] = cl.posX;
		co["posY"] = cl.posY;
		co["rotation"] = cl.rotation;
		co["speed"] = cl.speed;
		co["keyframeAnim"] = cl.keyframeAnim;
		co["endScale"] = cl.endScale;
		co["endPosX"] = cl.endPosX;
		co["endPosY"] = cl.endPosY;
		co["endRotation"] = cl.endRotation;
co["endOpacity"] = cl.endOpacity;
		co["tiltX"] = cl.tiltX;
		co["tiltY"] = cl.tiltY;
		co["endTiltX"] = cl.endTiltX;
		co["endTiltY"] = cl.endTiltY;
                co["tiltZ"] = cl.tiltZ;
                co["tiltZ2"] = cl.tiltZ2;
                co["endTiltZ"] = cl.endTiltZ;
                co["endTiltZ2"] = cl.endTiltZ2;
		co["extrudeDepth"] = cl.extrudeDepth;
		co["textColor"] = (qint64)cl.textColor;
		
clipArr.append(co);
	}
	if (textInput && !textInput->text().trimmed().isEmpty()) {
        root["draftOverlayText"] = textInput->text().trimmed();
        bool hasT4 = false;
        for (const auto &cl : clips) if (cl.track == 4) { hasT4 = true; break; }
        if (!hasT4) {
                QJsonObject tco;
                tco["assetIndex"] = -1;
                tco["track"] = 4;
                tco["startMs"] = 0;
                tco["endMs"] = 4000;
                tco["timelinePosMs"] = 0;
                tco["gainDb"] = 0.0;
                tco["opacity"] = 1.0;
                tco["overlayText"] = textInput->text().trimmed();
                tco["fontFamily"] = fontCombo ? fontCombo->currentFont().family() : "Sans Serif";
                tco["fontSize"] = fontSpin ? fontSpin->value() : 56;
                clipArr.append(tco);
        }
}
root["clips"] = clipArr;
	QFile f(filePath);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	f.close();
	return true;
}
bool loadProjectEtmFile(const QString &filePath, bool silent = false)
{
	QFile f(filePath);
	if (!f.open(QIODevice::ReadOnly))
		return false;
	QJsonParseError err;
	QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
	f.close();
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return false;
	QJsonObject root = doc.object();
	assets.clear();
	clips.clear();
	for (int k = 0; k < 6; k++) auxAssetIdx[k] = -1;
	QSignalBlocker sbCombo(assetCombo);
	assetCombo->clear();
	QVector<int> remap;
	QJsonArray assetArr = root["assets"].toArray();
	remap.resize(assetArr.size());
	for (int i = 0; i < assetArr.size(); i++) {
		QJsonObject ao = assetArr[i].toObject();
		QString path = ao["path"].toString();
		if (!QFileInfo::exists(path)) {
			remap[i] = -1;
			continue;
		}
		MediaAsset a;
		a.path = path;
		a.name = ao["name"].toString(QFileInfo(path).fileName());
		a.durationMs = (int64_t)ao["durationMs"].toInteger(probeDurationMs(path));
		a.audioOnly = ao["audioOnly"].toBool(isAudioOnlyPath(path));
		a.isImage = ao["isImage"].toBool(isImagePath(path));
		int newIdx = (int)assets.size();
		remap[i] = newIdx;
		assets.append(a);
		assetCombo->addItem(QString("[%1] %2").arg(newIdx + 1).arg(a.name), newIdx);
	}
	QJsonArray clipArr = root["clips"].toArray();
	for (int i = 0; i < clipArr.size(); i++) {
		QJsonObject co = clipArr[i].toObject();
		int trk = co["track"].toInt(0);
		int oldAi = co["assetIndex"].toInt(-1);
		int newAi = -1;
		if (trk != 4) {
			if (oldAi < 0 || oldAi >= remap.size() || remap[oldAi] < 0)
				continue;
			newAi = remap[oldAi];
		}
		TimelineClip cl;
		cl.assetIndex = newAi;
		cl.track = trk;
		cl.startMs = (int64_t)co["startMs"].toInteger(0);
		cl.endMs = (int64_t)co["endMs"].toInteger(4000);
		cl.timelinePosMs = (int64_t)co["timelinePosMs"].toInteger(0);
		cl.gainDb = co["gainDb"].toDouble(0.0);
		cl.opacity = co["opacity"].toDouble(1.0);
		cl.overlayText = co["overlayText"].toString();
		cl.fontFamily = co["fontFamily"].toString("Sans Serif");
		cl.fontSize = co["fontSize"].toInt(56);
		cl.contrast = co["contrast"].toDouble(0.0);
		cl.brightness = co["brightness"].toDouble(0.0);
		cl.saturation = co["saturation"].toDouble(0.0);
		cl.gamma = co["gamma"].toDouble(0.0);
		cl.hueShift = co["hueShift"].toDouble(0.0);
		cl.lutPath = co["lutPath"].toString();
		cl.scale = co["scale"].toDouble(1.0);
		cl.posX = co["posX"].toDouble(0.0);
		cl.posY = co["posY"].toDouble(0.0);
		cl.rotation = co["rotation"].toDouble(0.0);
		cl.speed = co["speed"].toDouble(1.0);
cl.keyframeAnim = co["keyframeAnim"].toBool(false);
cl.endScale = co["endScale"].toDouble(cl.scale);
cl.endPosX = co["endPosX"].toDouble(cl.posX);
cl.endPosY = co["endPosY"].toDouble(cl.posY);
cl.endRotation = co["endRotation"].toDouble(cl.rotation);
cl.endOpacity = co["endOpacity"].toDouble(cl.opacity);
cl.tiltX = co["tiltX"].toDouble(0.0);
cl.tiltY = co["tiltY"].toDouble(0.0);
cl.endTiltX = co["endTiltX"].toDouble(cl.tiltX);
cl.endTiltY = co["endTiltY"].toDouble(cl.tiltY);
                cl.tiltZ = co["tiltZ"].toDouble(0.0);
                cl.tiltZ2 = co["tiltZ2"].toDouble(0.0);
                cl.endTiltZ = co["endTiltZ"].toDouble(cl.tiltZ);
                cl.endTiltZ2 = co["endTiltZ2"].toDouble(cl.tiltZ2);
cl.extrudeDepth = co["extrudeDepth"].toInt(8);
cl.textColor = (uint32_t)co["textColor"].toInteger(0xFFFFFFFF);

clips.append(cl);
	}
	sbCombo.unblock();
	int savedActive = root["activeAssetIdx"].toInt(0);
	int nextActive = (savedActive >= 0 && savedActive < remap.size() && remap[savedActive] >= 0) ? remap[savedActive] : (assets.isEmpty() ? -1 : 0);
	assetCombo->setCurrentIndex(nextActive);
	if (nextActive >= 0) selectAssetForPreview(nextActive);
else activeAssetIdx = -1;
bool restoredTxt = false;
for (int i = 0; i < clips.size(); i++) {
        if (clips[i].track == 4) {
                if (textInput) textInput->setText(clips[i].overlayText);
                if (fontCombo && !clips[i].fontFamily.isEmpty()) fontCombo->setCurrentFont(QFont(clips[i].fontFamily));
                if (fontSpin && clips[i].fontSize > 0) fontSpin->setValue(clips[i].fontSize);
                if (timelineBar && clips.size() == 1) timelineBar->selectedClip = i;
                restoredTxt = true;
                break;
        }
}
if (!restoredTxt && textInput && root.contains("draftOverlayText"))
        textInput->setText(root["draftOverlayText"].toString());
	if (brightnessCombo && root.contains("brightnessIndex")) brightnessCombo->setCurrentIndex(root["brightnessIndex"].toInt(0));
	if (fadeCombo && root.contains("fadeIndex")) fadeCombo->setCurrentIndex(root["fadeIndex"].toInt(0));
	if (volSlider && root.contains("masterVolume")) volSlider->setValue(root["masterVolume"].toInt(100));
	if (vCodecCombo && root.contains("vCodec")) { int i = vCodecCombo->findData(root["vCodec"].toString()); if (i >= 0) vCodecCombo->setCurrentIndex(i); }
	if (aCodecCombo && root.contains("aCodec")) { int i = aCodecCombo->findData(root["aCodec"].toString()); if (i >= 0) aCodecCombo->setCurrentIndex(i); }
	if (bitDepthCombo && root.contains("bitDepth")) { int i = bitDepthCombo->findData(root["bitDepth"].toInt(8)); if (i >= 0) bitDepthCombo->setCurrentIndex(i); }
	if (pixFmtCombo && root.contains("pixFmt")) { int i = pixFmtCombo->findData(root["pixFmt"].toString()); if (i >= 0) pixFmtCombo->setCurrentIndex(i); }
	if (rateCtrlCombo && root.contains("rateCtrl")) { int i = rateCtrlCombo->findData(root["rateCtrl"].toString()); if (i >= 0) rateCtrlCombo->setCurrentIndex(i); }
	if (rateValSpin && root.contains("rateVal")) rateValSpin->setValue(root["rateVal"].toInt(18));
	if (presetCombo && root.contains("preset")) { int i = presetCombo->findData(root["preset"].toString()); if (i >= 0) presetCombo->setCurrentIndex(i); }
	if (tuneCombo && root.contains("tune")) { int i = tuneCombo->findData(root["tune"].toString()); if (i >= 0) tuneCombo->setCurrentIndex(i); }
	if (profileCombo && root.contains("profile")) { int i = profileCombo->findData(root["profile"].toString()); if (i >= 0) profileCombo->setCurrentIndex(i); }
	if (customFfmpegInput && root.contains("customFfmpeg")) customFfmpegInput->setText(root["customFfmpeg"].toString());
	QJsonArray muteArr = root["trackMuted"].toArray();
	for (int t = 0; t < std::min<int>(6, (int)muteArr.size()); t++) {
		trackMuted[t] = muteArr[t].toBool(false);
		if (trackMuteBtn[t]) trackMuteBtn[t]->setChecked(trackMuted[t]);
	}
	timelinePlayMs = (int64_t)root["timelinePlayMs"].toInteger(0);
	currentPlayheadMs = timelinePlayMs;
	timelinePlaying = false;
	refreshList();
	updateUi();
	syncAllTracksAt(timelinePlayMs);
	if (!silent)
		statusLabel->setText(QString("📂 Projekt geladen: %1 (%2 Clip(s))").arg(QFileInfo(filePath).fileName()).arg(clips.size()));
	return true;
}
void saveProjectAutoBackup()
{
	if (isAutoLoading)
		return;
	QString dir = projectBackupDir();
	QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
	QString verPath = QDir(dir).filePath(QString("projectV(%1).ETM").arg(stamp));
	QString latestPath = QDir(dir).filePath("latest_project.ETM");
	writeProjectEtmFile(verPath);
	writeProjectEtmFile(latestPath);
	if (!activeProjectEtmPath.isEmpty()) writeProjectEtmFile(activeProjectEtmPath);
	QDir d(dir);
	QStringList backups = d.entryList({"projectV(*).ETM"}, QDir::Files, QDir::Name);
	while (backups.size() > 30) {
		d.remove(backups.takeFirst());
	}
}
public: void autoReloadLatestProject()
{
	QString dir = projectBackupDir();
	QString latestPath = QDir(dir).filePath("latest_project.ETM");
	if (!QFileInfo::exists(latestPath)) {
		QStringList backups = QDir(dir).entryList({"projectV(*).ETM"}, QDir::Files, QDir::Name);
		if (!backups.isEmpty())
			latestPath = QDir(dir).filePath(backups.last());
	}
	if (QFileInfo::exists(latestPath)) {
		isAutoLoading = true;
		bool ok = loadProjectEtmFile(latestPath, true);
		isAutoLoading = false;
		if (ok && latestPath != QDir(dir).filePath("latest_project.ETM"))
			activeProjectEtmPath = latestPath;
		if (ok && (!assets.isEmpty() || !clips.isEmpty()))
			statusLabel->setText(QString("🔄 Auto-Reload: %1 (%2 Clip(s) wiederhergestellt)").arg(QFileInfo(latestPath).fileName()).arg(clips.size()));
	}
}
void saveProjectAsDialog()
{
	QString dir = projectBackupDir();
	QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
	QString dst = QFileDialog::getSaveFileName(this, "Save Encodetron Project (.ETM)",
		QDir(dir).filePath(QString("projectV(%1).ETM").arg(stamp)),
		"Encodetron Timeline Media (*.ETM)");
	if (dst.isEmpty())
		return;
	if (!dst.endsWith(".ETM", Qt::CaseInsensitive))
		dst += ".ETM";
	if (writeProjectEtmFile(dst)) { activeProjectEtmPath = dst; statusLabel->setText(QString("💾 Projekt gespeichert: %1").arg(dst)); }
}
void loadProjectFromDialog()
{
	QString dir = projectBackupDir();
	QString src = QFileDialog::getOpenFileName(this, "Load Encodetron Project (.ETM)", dir,
		"Encodetron Timeline Media (*.ETM);;All Files (*)");
	if (src.isEmpty())
		return;
	isAutoLoading = true;
	if (loadProjectEtmFile(src, false)) activeProjectEtmPath = src;
	isAutoLoading = false;
}
void copySelectedClip()
{
	int i = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
	if (i < 0 || i >= clips.size())
		return;
	clipboardClip = clips[i];
	hasClipboardClip = true;
	if (pasteBtn)
		pasteBtn->setEnabled(true);
	statusLabel->setText(QString("📋 Clip #%1 kopiert (Strg+C).").arg(i + 1));
}
void pasteClipboardClip()
{
	if (!hasClipboardClip)
		return;
	pushUndo();
	TimelineClip nc = clipboardClip;
	int64_t len = std::max<int64_t>(50, nc.endMs - nc.startMs);
	nc.timelinePosMs = std::max<int64_t>(0, currentPlayheadMs);
	clips.append(nc);
	timelineBar->selectedClip = (int)clips.size() - 1;
	refreshList();
	updateUi();
	statusLabel->setText(QString("📥 Clip bei %1 eingefügt (Strg+V, Dauer %2).").arg(fmtMs(nc.timelinePosMs), fmtMs(len)));
}
void deleteSelectedClip()
{
	int row = timelineBar->selectedClip >= 0 ? timelineBar->selectedClip : clipList->currentRow();
	if (row < 0 || row >= clips.size())
		return;
	pushUndo();
	clips.removeAt(row);
	timelineBar->selectedClip = std::min(row, (int)clips.size() - 1);
	refreshList();
	updateUi();
	statusLabel->setText("🗑 Clip entfernt (Entf).");
}
void pushUndo()
{
	undoStack.append(clips);
	if (undoStack.size() > 60)
		undoStack.removeFirst();
	redoStack.clear();
	if (undoBtn) undoBtn->setEnabled(!undoStack.isEmpty());
	if (redoBtn) redoBtn->setEnabled(false);
	saveProjectAutoBackup();
}
void undo()
{
	if (undoStack.isEmpty())
		return;
	redoStack.append(clips);
	clips = undoStack.takeLast();
	timelineBar->selectedClip = std::min(timelineBar->selectedClip, (int)clips.size() - 1);
	if (undoBtn) undoBtn->setEnabled(!undoStack.isEmpty());
	if (redoBtn) redoBtn->setEnabled(!redoStack.isEmpty());
	refreshList();
	updateUi();
	statusLabel->setText("↶ Rückgängig (Strg+Z)");
}
void redo()
{
	if (redoStack.isEmpty())
		return;
	undoStack.append(clips);
	clips = redoStack.takeLast();
	timelineBar->selectedClip = std::min(timelineBar->selectedClip, (int)clips.size() - 1);
	if (undoBtn) undoBtn->setEnabled(!undoStack.isEmpty());
	if (redoBtn) redoBtn->setEnabled(!redoStack.isEmpty());
	refreshList();
	updateUi();
	statusLabel->setText("↷ Wiederhergestellt (Strg+Y)");
}
void stepBy(int64_t deltaMs)
{
int64_t endMs = 0;
for (const auto &cl : clips)
endMs = std::max(endMs, cl.timelinePosMs + std::max<int64_t>(50, cl.endMs - cl.startMs));
timelinePlayMs = std::clamp(timelinePlayMs + deltaMs, (int64_t)0, std::max<int64_t>(endMs, 5000));
syncAllTracksAt(timelinePlayMs);
}
void applyLiveAudioLevels()
{
float g = (volSlider ? volSlider->value() : 100) / 100.0f;
for (int t : {0, 1, 2, 3, 5}) {
OBSSourceAutoRelease s = getDeckSource(t, false);
if (!s)
continue;
obs_source_set_monitoring_enabled(s, timelinePlaying);
obs_source_set_muted(s, (!timelinePlaying || t == 0 || t == 1) ? true : trackMuted[t]);
obs_source_set_volume(s, timelinePlaying ? g : 0.0f);
}
}
public:

	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		if (!this->isVisible())
			return QWidget::eventFilter(obj, ev);
		QWidget *wObj = qobject_cast<QWidget *>(obj);
		bool isPreviewCanvas = wObj && (wObj->objectName() == "preview" || wObj->inherits("OBSQTDisplay") ||
		                               (wObj->parentWidget() && (wObj->parentWidget()->objectName() == "preview" || wObj->parentWidget()->inherits("OBSQTDisplay"))));
		if (isPreviewCanvas) {
			if (ev->type() == QEvent::MouseButtonPress) {
				auto *me = static_cast<QMouseEvent *>(ev);
				if (me->button() == Qt::LeftButton) {
					int hitT = -1;
					for (int i = 0; i < clips.size(); i++) {
						int64_t len = std::max<int64_t>(50, clips[i].endMs - clips[i].startMs);
						if (clips[i].track == 4 && currentPlayheadMs >= clips[i].timelinePosMs &&
						    currentPlayheadMs <= clips[i].timelinePosMs + len + 50) {
							hitT = i;
							break;
						}
					}
					if (hitT >= 0) {
						canvasDraggingText = true;
						canvasDragClipIdx = hitT;
						canvasDragStartGlobal = me->globalPosition().toPoint();
						int64_t kd = std::max<int64_t>(50, clips[hitT].endMs - clips[hitT].startMs);
						double u = std::clamp((double)(currentPlayheadMs - clips[hitT].timelinePosMs) / (double)kd, 0.0, 1.0);
						if (clips[hitT].keyframeAnim && u >= 0.5) {
							canvasDragOrigX = clips[hitT].endPosX;
							canvasDragOrigY = clips[hitT].endPosY;
						} else {
							canvasDragOrigX = clips[hitT].posX;
							canvasDragOrigY = clips[hitT].posY;
						}
						if (timelineBar) {
							timelineBar->selectedClip = hitT;
							timelineBar->update();
						}
						return true;
					}
				}
			} else if (ev->type() == QEvent::MouseMove && canvasDraggingText) {
				auto *me = static_cast<QMouseEvent *>(ev);
				if (canvasDragClipIdx >= 0 && canvasDragClipIdx < clips.size()) {
					obs_video_info ovi;
					double scaleX = 2.0, scaleY = 2.0;
					if (wObj->width() > 0 && wObj->height() > 0 && obs_get_video_info(&ovi)) {
						scaleX = (double)ovi.base_width / (double)wObj->width();
						scaleY = (double)ovi.base_height / (double)wObj->height();
					}
					QPoint delta = me->globalPosition().toPoint() - canvasDragStartGlobal;
					double nx = canvasDragOrigX + delta.x() * scaleX;
					double ny = canvasDragOrigY + delta.y() * scaleY;
					int64_t kd = std::max<int64_t>(50, clips[canvasDragClipIdx].endMs - clips[canvasDragClipIdx].startMs);
					double u = std::clamp((double)(currentPlayheadMs - clips[canvasDragClipIdx].timelinePosMs) / (double)kd, 0.0, 1.0);
					if (clips[canvasDragClipIdx].keyframeAnim && u >= 0.5) {
						clips[canvasDragClipIdx].endPosX = nx;
						clips[canvasDragClipIdx].endPosY = ny;
					} else {
						clips[canvasDragClipIdx].posX = nx;
						clips[canvasDragClipIdx].posY = ny;
						if (!clips[canvasDragClipIdx].keyframeAnim) {
							clips[canvasDragClipIdx].endPosX = nx;
							clips[canvasDragClipIdx].endPosY = ny;
						}
					}
					if (timelineBar) timelineBar->clips = clips;
					syncAllTracksAt(currentPlayheadMs);
					return true;
				}
			} else if (ev->type() == QEvent::MouseButtonRelease && canvasDraggingText) {
				canvasDraggingText = false;
				canvasDragClipIdx = -1;
				return true;
			}
		}
		return QWidget::eventFilter(obj, ev);
	}

	void syncAllTracksAt(int64_t curMs)
{
float masterG = (volSlider ? volSlider->value() : 100) / 100.0f;
for (int t : {0, 1, 2, 3, 5}) {
int hit = -1;
for (int i = 0; i < clips.size(); i++) {
int64_t len = std::max<int64_t>(50, clips[i].endMs - clips[i].startMs);
if (clips[i].track == t && curMs >= clips[i].timelinePosMs && curMs < clips[i].timelinePosMs + len) {
hit = i;
break;
}
}
OBSSourceAutoRelease st = getDeckSource(t, hit >= 0);
if (!st)
continue;
obs_source_set_monitoring_enabled(st, timelinePlaying);
obs_source_set_audio_mixers(st, 0);
obs_source_set_muted(st, (!timelinePlaying || t == 0 || t == 1) ? true : trackMuted[t]);
if (hit < 0) {
if (obs_source_media_get_state(st) == OBS_MEDIA_STATE_PLAYING)
obs_source_media_play_pause(st, true);
obs_source_set_enabled(st, false);
if (privateScene) {
if (obs_sceneitem_t *it = obs_scene_find_source(privateScene, deckSourceName(t)))
obs_sceneitem_set_visible(it, false);
}
continue;
}
obs_source_set_enabled(st, true);
if (privateScene) {
if (obs_sceneitem_t *it = obs_scene_find_source(privateScene, deckSourceName(t)))
obs_sceneitem_set_visible(it, t != 2 && t != 3);
}
int ai = clips[hit].assetIndex;
if (ai >= 0 && ai < assets.size() && auxAssetIdx[t] != ai) {
auxAssetIdx[t] = ai;
loadFileIntoDeck(t, assets[ai].path);
}
if (lastMirroredClip[t] != hit) {
lastMirroredClip[t] = hit;
mirrorFiltersToDeck(st, getAssetFilterHolder(ai), getClipFilterHolder(hit));
}
int64_t realDur = obs_source_media_get_duration(st);
if (realDur > 5000 && ai >= 0 && ai < assets.size() && assets[ai].durationMs <= 5000) {
	assets[ai].durationMs = realDur;
	for (auto &cl : clips) {
		if (cl.assetIndex == ai && cl.startMs == 0 && cl.endMs == 5000)
			cl.endMs = realDur;
	}
}
bool isImgClip = (t == 5) || (ai >= 0 && ai < assets.size() && assets[ai].isImage);
int64_t target = clips[hit].startMs + (curMs - clips[hit].timelinePosMs);
enum obs_media_state mst = obs_source_media_get_state(st);
if (isImgClip) {
	if (mst != OBS_MEDIA_STATE_PLAYING)
		obs_source_media_restart(st);
} else {
	if (timelinePlaying) {
		if (mst == OBS_MEDIA_STATE_ENDED || mst == OBS_MEDIA_STATE_STOPPED)
			obs_source_media_restart(st);
		if (mst != OBS_MEDIA_STATE_PLAYING)
			obs_source_media_play_pause(st, false);
	} else if (mst == OBS_MEDIA_STATE_PLAYING) {
		obs_source_media_play_pause(st, true);
	}
	if (std::abs(obs_source_media_get_time(st) - target) > 180)
		obs_source_media_set_time(st, target);
}
if (privateScene && (t == 1 || t == 5)) {
	if (obs_sceneitem_t *it = obs_scene_find_source(privateScene, deckSourceName(t)))
		obs_sceneitem_set_order(it, OBS_ORDER_MOVE_TOP);
}
obs_source_set_volume(st, timelinePlaying ? ((float)std::pow(10.0, clips[hit].gainDb / 20.0) * masterG) : 0.0f);
if (t == 0 || t == 1 || t == 5) {
	double op = std::clamp(clips[hit].opacity, 0.0, 1.0);
        double whiteBoost = 0.0;
        if ((t == 0 || t == 1 || t == 5) && privateScene) {
                if (t == 0) {
                        if (obs_sceneitem_t *bgIt = obs_scene_find_source(privateScene, "Encodetron Studio Black BG")) {
                                obs_video_info bovi;
                                if (obs_get_video_info(&bovi) && bovi.base_width > 0 && bovi.base_height > 0) {
                                        obs_source_t *bgS = obs_sceneitem_get_source(bgIt);
                                        OBSDataAutoRelease bst = obs_source_get_settings(bgS);
                                        if (obs_data_get_int(bst, "width") != bovi.base_width || obs_data_get_int(bst, "height") != bovi.base_height) {
                                                obs_data_set_int(bst, "width", bovi.base_width);
                                                obs_data_set_int(bst, "height", bovi.base_height);
                                                obs_data_set_int(bst, "color", 0xFF000000);
                                                obs_source_update(bgS, bst);
                                        }
                                }
                                obs_sceneitem_set_order(bgIt, OBS_ORDER_MOVE_BOTTOM);
                        }
                }
                obs_sceneitem_t *it0 = obs_scene_find_source(privateScene, deckSourceName(t));
                obs_video_info ovi;
                if (it0 && obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
                        const int fMs = fadeCombo ? fadeCombo->currentData().toInt() : 0;
                        const QString tType = transTypeCombo ? transTypeCombo->currentData().toString() : "fade";
                        const QString tDir = transDirCombo ? transDirCombo->currentData().toString() : "in";
                        const bool allowIn = (tDir == "both" || tDir == "in");
                        const bool allowOut = (tDir == "both" || tDir == "out");
                        const int64_t cStart = clips[hit].timelinePosMs;
                        const int64_t cDur = std::max<int64_t>(50, clips[hit].endMs - clips[hit].startMs);
                        const int64_t cEnd = cStart + cDur;
                        double p = 1.0;
                        bool isIn = false;
                        if (vfxStartMs >= 0 && vfxEndMs > vfxStartMs) {
                                if (curMs >= vfxStartMs && curMs <= vfxEndMs) {
                                        const double u = std::clamp((double)(curMs - vfxStartMs) / (double)(vfxEndMs - vfxStartMs), 0.0, 1.0);
                                        if (tDir == "in") {
                                                p = u;
                                                isIn = true;
                                        } else if (tDir == "out") {
                                                p = 1.0 - u;
                                                isIn = false;
                                        } else {
                                                if (u < 0.5) {
                                                        p = 1.0 - 2.0 * u;
                                                        isIn = false;
                                                } else {
                                                        p = 2.0 * (u - 0.5);
                                                        isIn = true;
                                                }
                                        }
                                } else if (tDir == "in" && curMs < vfxStartMs) {
                                        p = 0.0;
                                        isIn = true;
                                } else if (tDir == "out" && curMs > vfxEndMs) {
                                        p = 0.0;
                                        isIn = false;
                                }
                        } else {
                                const int64_t effF = std::min<int64_t>(fMs, (allowIn && allowOut) ? (cDur / 2) : cDur);
                                if (allowIn && effF > 0 && curMs - cStart < effF) {
                                        p = std::clamp((double)(curMs - cStart) / (double)effF, 0.0, 1.0);
                                        isIn = true;
                                } else if (allowOut && effF > 0 && cEnd - curMs < effF) {
                                        p = std::clamp((double)(cEnd - curMs) / (double)effF, 0.0, 1.0);
                                        isIn = false;
                                }
                        }

                        float baseX = 0.0f, baseY = 0.0f;
                        float baseW = (float)ovi.base_width, baseH = (float)ovi.base_height;
                        if (t == 1) {
                                baseX = ovi.base_width * 0.68f;
                                baseY = ovi.base_height * 0.68f;
                                baseW = ovi.base_width * 0.30f;
                                baseH = ovi.base_height * 0.30f;
                        } else if (t == 5) {
                                baseX = ovi.base_width * 0.275f;
                                baseY = ovi.base_height * 0.25f;
                                baseW = ovi.base_width * 0.45f;
                                baseH = ovi.base_height * 0.45f;
                        }

                        vec2 pos0, bounds0;
                        vec2_set(&pos0, baseX, baseY);
                        vec2_set(&bounds0, baseW, baseH);
                        float rot0 = 0.0f;
                        obs_sceneitem_crop crop0 = {0, 0, 0, 0};
                        if (p < 0.999) {
                                const double inv = 1.0 - p;
                                if (tType == "fadewhite") {
                                        if (t == 0)
                                                whiteBoost = inv;
                                        else
                                                op *= p;
                                } else {
                                        op *= p;
                                        if (tType == "wipeleft") {
                                                if (isIn) crop0.right = (int)(baseW * inv);
                                                else crop0.left = (int)(baseW * inv);
                                        } else if (tType == "wiperight") {
                                                if (isIn) crop0.left = (int)(baseW * inv);
                                                else crop0.right = (int)(baseW * inv);
                                        } else if (tType == "slideleft") {
                                                pos0.x = baseX + (float)((isIn ? 1.0 : -1.0) * ovi.base_width * inv);
                                        } else if (tType == "slideright") {
                                                pos0.x = baseX + (float)((isIn ? -1.0 : 1.0) * ovi.base_width * inv);
                                        } else if (tType == "radial") {
                                                rot0 = (float)((isIn ? -180.0 : 180.0) * inv);
                                                const float sc = (float)(0.20 + 0.80 * p);
                                                vec2_set(&bounds0, baseW * sc, baseH * sc);
                                                vec2_set(&pos0, baseX + (baseW - bounds0.x) * 0.5f, baseY + (baseH - bounds0.y) * 0.5f);
                                        } else if (tType == "zoomin" || tType == "circleopen") {
                                                const float sc = (float)(0.20 + 0.80 * p);
                                                vec2_set(&bounds0, baseW * sc, baseH * sc);
                                                vec2_set(&pos0, baseX + (baseW - bounds0.x) * 0.5f, baseY + (baseH - bounds0.y) * 0.5f);
                                        }
                                }
                        }
                        if (!((QApplication::mouseButtons() & Qt::LeftButton) && !(timelineBar && timelineBar->underMouse()))) {

                        	obs_sceneitem_set_crop(it0, &crop0);

                        	obs_sceneitem_set_rot(it0, rot0);

                        	obs_sceneitem_set_bounds(it0, &bounds0);

                        	obs_sceneitem_set_pos(it0, &pos0);

                        }
                }
        }
        if (t == 0 && privateScene) {
                obs_sceneitem_t *wIt = obs_scene_find_source(privateScene, "Encodetron Studio White Overlay");
                if (whiteBoost <= 0.001) {
                        if (wIt)
                                obs_sceneitem_set_visible(wIt, false);
                } else {
                        obs_video_info wovi;
                        uint32_t ww = 1920, wh = 1080;
                        if (obs_get_video_info(&wovi) && wovi.base_width > 0 && wovi.base_height > 0) {
                                ww = wovi.base_width;
                                wh = wovi.base_height;
                        }
                        if (!wIt) {
                                OBSDataAutoRelease wst = obs_data_create();
                                obs_data_set_int(wst, "color", 0xFFFFFFFF);
                                obs_data_set_int(wst, "width", ww);
                                obs_data_set_int(wst, "height", wh);
                                OBSSourceAutoRelease wSrc = obs_source_create_private("color_source_v3", "Encodetron Studio White Overlay", wst);
                                if (wSrc)
                                        wIt = obs_scene_add(privateScene, wSrc);
                        }
                        if (wIt) {
                                obs_source_t *wS = obs_sceneitem_get_source(wIt);
                                OBSDataAutoRelease wst = obs_source_get_settings(wS);
                                obs_data_set_int(wst, "color", 0xFFFFFFFF);
                                obs_data_set_int(wst, "width", ww);
                                obs_data_set_int(wst, "height", wh);
                                obs_source_update(wS, wst);
                                OBSSourceAutoRelease wOp = obs_source_get_filter_by_name(wS, "Encodetron White Opacity");
                                if (!wOp) {
                                        OBSDataAutoRelease ost = obs_data_create();
                                        wOp = obs_source_create_private("color_filter_v2", "Encodetron White Opacity", ost);
                                        if (wOp)
                                                obs_source_filter_add(wS, wOp);
                                }
                                if (wOp) {
                                        OBSDataAutoRelease ost = obs_source_get_settings(wOp);
                                        obs_data_set_double(ost, "opacity", std::clamp(whiteBoost, 0.0, 1.0));
                                        obs_source_update(wOp, ost);
                                }
                                obs_sceneitem_set_visible(wIt, true);
                                obs_sceneitem_set_order(wIt, OBS_ORDER_MOVE_TOP);
                        }
                }
        }
        OBSSourceAutoRelease opFlt = obs_source_get_filter_by_name(st, "Encodetron Studio Opacity");
	if (op >= 0.999) {
		if (opFlt)
			obs_source_filter_remove(st, opFlt);
	} else {
		if (!opFlt) {
			OBSDataAutoRelease fst = obs_data_create();
			opFlt = obs_source_create_private("color_filter_v2", "Encodetron Studio Opacity", fst);
			if (opFlt)
				obs_source_filter_add(st, opFlt);
		}
		if (opFlt) {
			OBSDataAutoRelease fst = obs_source_get_settings(opFlt);
			obs_data_set_double(fst, "opacity", op);
			obs_source_update(opFlt, fst);
		}
	}
	const auto &gc = clips[hit];
	bool hasGrade = (std::abs(gc.contrast) > 0.001 || std::abs(gc.brightness) > 0.001 || std::abs(gc.saturation) > 0.001 || std::abs(gc.gamma) > 0.001 || std::abs(gc.hueShift) > 0.001);
	OBSSourceAutoRelease grdFlt = obs_source_get_filter_by_name(st, "Encodetron Studio Grade");
	if (!hasGrade) {
		if (grdFlt)
			obs_source_filter_remove(st, grdFlt);
	} else {
		if (!grdFlt) {
			OBSDataAutoRelease gst = obs_data_create();
			grdFlt = obs_source_create_private("color_filter_v2", "Encodetron Studio Grade", gst);
			if (grdFlt)
				obs_source_filter_add(st, grdFlt);
		}
		if (grdFlt) {
			OBSDataAutoRelease gst = obs_data_create();
			obs_data_set_double(gst, "contrast", gc.contrast);
			obs_data_set_double(gst, "brightness", gc.brightness);
			obs_data_set_double(gst, "saturation", gc.saturation);
			obs_data_set_double(gst, "gamma", gc.gamma);
obs_data_set_double(gst, "hue_shift", gc.hueShift);
obs_source_update(grdFlt, gst);
}
}
OBSSourceAutoRelease lutFlt = obs_source_get_filter_by_name(st, "Encodetron Studio LUT");
if (gc.lutPath.isEmpty()) {
if (lutFlt)
obs_source_filter_remove(st, lutFlt);
} else {
if (!lutFlt) {
OBSDataAutoRelease lst = obs_data_create();
lutFlt = obs_source_create_private("clut_filter", "Encodetron Studio LUT", lst);
if (lutFlt)
obs_source_filter_add(st, lutFlt);
}
if (lutFlt) {
OBSDataAutoRelease lst = obs_data_create();
obs_data_set_string(lst, "image_path", gc.lutPath.toUtf8().constData());
obs_source_update(lutFlt, lst);
}
}
if (privateScene) {
		if (obs_sceneitem_t *trIt = obs_scene_find_source(privateScene, deckSourceName(t))) {
			double curScale = gc.scale;
			double curX = gc.posX;
			double curY = gc.posY;
			double curRot = gc.rotation;
			if (gc.keyframeAnim) {
				const int64_t kfStart = gc.timelinePosMs;
				const int64_t kfDur = std::max<int64_t>(50, gc.endMs - gc.startMs);
				double u = std::clamp((double)(curMs - kfStart) / (double)kfDur, 0.0, 1.0);
				double smooth = u * u * (3.0 - 2.0 * u);
				curScale = gc.scale + (gc.endScale - gc.scale) * smooth;
				curX = gc.posX + (gc.endPosX - gc.posX) * smooth;
				curY = gc.posY + (gc.endPosY - gc.posY) * smooth;
				curRot = gc.rotation + (gc.endRotation - gc.rotation) * smooth;
			}
			double curTiltX = gc.tiltX;
			double curTiltY = gc.tiltY;
			if (gc.keyframeAnim) {
				const int64_t kfStart = gc.timelinePosMs;
				const int64_t kfDur = std::max<int64_t>(50, gc.endMs - gc.startMs);
				double u = std::clamp((double)(curMs - kfStart) / (double)kfDur, 0.0, 1.0);
				double smooth = u * u * (3.0 - 2.0 * u);
				curTiltX = gc.tiltX + (gc.endTiltX - gc.tiltX) * smooth;
				curTiltY = gc.tiltY + (gc.endTiltY - gc.tiltY) * smooth;
			}
			vec2 sc;
			vec2_set(&sc, (float)curScale, (float)curScale);
			obs_sceneitem_set_scale(trIt, &sc);
			if (OBSSource deckSrc = obs_sceneitem_get_source(trIt)) {
				OBSSourceAutoRelease tf = obs_source_get_filter_by_name(deckSrc, "Encodetron 3D Tilt");
				if (std::abs(curTiltX) > 0.01 || std::abs(curTiltY) > 0.01) {
					if (!tf) {
						OBSDataAutoRelease ts = obs_data_create();
						tf = obs_source_create_private("encodetron_3d_tilt_filter", "Encodetron 3D Tilt", ts);
						if (tf) obs_source_filter_add(deckSrc, tf);
					}
					if (tf) {
						OBSDataAutoRelease ts = obs_data_create();
						obs_data_set_double(ts, "tilt_x", curTiltX);
						obs_data_set_double(ts, "tilt_y", curTiltY);
						obs_data_set_double(ts, "fov", 2.2);
						obs_source_update(tf, ts);
					}
				} else if (tf) {
					obs_source_filter_remove(deckSrc, tf);
				}
			}
			if ((QApplication::mouseButtons() & Qt::LeftButton) && !(timelineBar && timelineBar->underMouse())) {

				vec2 draggedPos;

				obs_sceneitem_get_pos(trIt, &draggedPos);

				clips[hit].posX = draggedPos.x;

				clips[hit].posY = draggedPos.y;



			} else {

				vec2 ps;

				vec2_set(&ps, (float)curX, (float)curY);

				obs_sceneitem_set_pos(trIt, &ps);

			}
			obs_sceneitem_set_rot(trIt, (float)curRot);
		}
	}
if (std::abs(gc.speed - 1.0) > 0.01) {
OBSDataAutoRelease mst = obs_source_get_settings(st);
int spdPct = (int)std::lround(gc.speed * 100.0);
if (obs_data_get_int(mst, "speed_percent") != spdPct) {
obs_data_set_int(mst, "speed_percent", spdPct);
obs_source_update(st, mst);
}
}
}
}
QList<int> hitTs;
for (int i = 0; i < clips.size(); i++) {
	if (clips[i].track == 4 && curMs >= clips[i].timelinePosMs &&
	    curMs < clips[i].timelinePosMs + std::max<int64_t>(50, clips[i].endMs - clips[i].startMs)) {
		hitTs.append(i);
	}
}
int hitT = hitTs.isEmpty() ? -1 : hitTs.first();
if (privateScene) {
	static QVector<OBSSource> extraTextSrcs(8, nullptr);
	for (int slot = 0; slot < 8; slot++) {
		char ename[64];
		snprintf(ename, sizeof(ename), "Encodetron Studio Extra Text %d", slot);
		int cIdx = (slot + 1 < hitTs.size()) ? hitTs[slot + 1] : -1;
		if (cIdx >= 0) {
			if (!extraTextSrcs[slot]) {
				OBSDataAutoRelease stE = obs_data_create();
				OBSSourceAutoRelease cE = obs_source_create_private("text_ft2_source_v2", ename, stE);
				if (cE) {
					obs_scene_add(privateScene, cE);
					extraTextSrcs[slot] = cE.Get();
				}
			} else if (!obs_scene_find_source(privateScene, ename)) {
				obs_scene_add(privateScene, extraTextSrcs[slot]);
			}
			if (extraTextSrcs[slot]) {
				const auto &etc = clips[cIdx];
				OBSDataAutoRelease stE = obs_source_get_settings(extraTextSrcs[slot]);
				obs_data_set_string(stE, "text", etc.overlayText.toUtf8().constData());
				uint32_t cBaseE = etc.textColor;
				int rE = cBaseE & 0xFF, gE = (cBaseE >> 8) & 0xFF, bE = (cBaseE >> 16) & 0xFF;
				uint32_t cTopE = 0xFF000000u | (std::min(255, bE + 52) << 16) | (std::min(255, gE + 52) << 8) | std::min(255, rE + 52);
				OBSDataAutoRelease foE = obs_data_create();
				obs_data_set_string(foE, "face", etc.fontFamily.toUtf8().constData());
				obs_data_set_int(foE, "size", std::min(512, etc.fontSize));
				obs_data_set_int(stE, "opacity", (int)std::lround(std::clamp(etc.opacity, 0.0, 1.0) * 100.0));
				obs_data_set_int(stE, "color1", cTopE);
				obs_data_set_int(stE, "color2", cBaseE);
				obs_data_set_bool(stE, "outline", etc.extrudeDepth > 0);
				obs_data_set_int(stE, "outline_size", std::clamp(etc.extrudeDepth / 18 + 2, 2, 10));
				obs_data_set_int(stE, "outline_color", 0xFF101828);
				obs_data_set_bool(stE, "drop_shadow", etc.extrudeDepth > 0);
				obs_data_set_obj(stE, "font", foE);
				obs_source_update(extraTextSrcs[slot], stE);
				{
                                        static QVector<OBSSource> cachedExTiltFlt(8, nullptr);
                                        static obs_source_t *cachedExTiltOwner[8] = {nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
                                        if (extraTextSrcs[slot].Get() != cachedExTiltOwner[slot] || !cachedExTiltFlt[slot]) {
                                                OBSDataAutoRelease etfd = obs_data_create();
                                                OBSSourceAutoRelease newEtf = obs_source_create_private("encodetron_3d_tilt_filter", "Encodetron 3D Tilt", etfd);
                                                if (newEtf) {
                                                        obs_source_filter_add(extraTextSrcs[slot], newEtf);
                                                        cachedExTiltFlt[slot] = newEtf.Get();
                                                        cachedExTiltOwner[slot] = extraTextSrcs[slot].Get();
                                                }
                                        }
                                        if (cachedExTiltFlt[slot]) {
                                                OBSDataAutoRelease etfd = obs_data_create();
                                                obs_data_set_double(etfd, "tilt_x", etc.tiltX);
                                                obs_data_set_double(etfd, "tilt_y", etc.tiltY);
                                                obs_data_set_double(etfd, "tilt_z1", etc.tiltZ);
		obs_data_set_double(etfd, "tilt_z2", etc.tiltZ2);
                                                obs_data_set_double(etfd, "fov", 3.8);
                                                obs_data_set_double(etfd, "extrude_depth", (double)etc.extrudeDepth);
                                                obs_source_update(cachedExTiltFlt[slot], etfd);
                                        }
                                }
				if (obs_sceneitem_t *eit = obs_scene_find_source(privateScene, ename)) {
					static int lastExClip[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
					static double lastExX[8] = {-9e9,-9e9,-9e9,-9e9,-9e9,-9e9,-9e9,-9e9};
					static double lastExY[8] = {-9e9,-9e9,-9e9,-9e9,-9e9,-9e9,-9e9,-9e9};
					double hm = (etc.fontSize > 512) ? ((double)etc.fontSize / 512.0) : 1.0;
					double ex = 120.0 + etc.posX, ey = 820.0 + etc.posY;
					vec2 curEp; obs_sceneitem_get_pos(eit, &curEp);
					if (lastExClip[slot] == cIdx && lastExX[slot] > -8e9 &&
					    (std::abs((double)curEp.x - lastExX[slot]) > 0.5 || std::abs((double)curEp.y - lastExY[slot]) > 0.5)) {
						ex = curEp.x; ey = curEp.y;
						clips[cIdx].posX = ex - 120.0;
						clips[cIdx].posY = ey - 820.0;
						if (timelineBar && cIdx < timelineBar->clips.size()) {
							timelineBar->clips[cIdx].posX = clips[cIdx].posX;
							timelineBar->clips[cIdx].posY = clips[cIdx].posY;
						}
						lastExX[slot] = ex; lastExY[slot] = ey;
					} else {
						vec2 ep; vec2_set(&ep, (float)ex, (float)ey);
						vec2 es; vec2_set(&es, (float)(etc.scale * hm ),
						                       (float)(etc.scale * hm ));
						obs_sceneitem_set_visible(eit, true);
						obs_sceneitem_set_alignment(eit, OBS_ALIGN_CENTER);
						obs_sceneitem_set_pos(eit, &ep);
						obs_sceneitem_set_scale(eit, &es);
						obs_sceneitem_set_rot(eit, (float)etc.rotation);
						obs_sceneitem_set_order(eit, OBS_ORDER_MOVE_TOP);
						lastExClip[slot] = cIdx; lastExX[slot] = ex; lastExY[slot] = ey;
					}
				}
			}
		} else if (obs_sceneitem_t *eit = obs_scene_find_source(privateScene, ename)) {
			obs_sceneitem_set_visible(eit, false);
		}
	}
}
if (privateScene && hitT >= 0) {
        if (false) for (int L = 15; L >= 0; L--) {
                char lname[64];
                snprintf(lname, sizeof(lname), "Encodetron Studio Text 3D L%d", L);
                if (!privateText3dLayers[L]) {
                        OBSDataAutoRelease stL = obs_data_create();
                        OBSSourceAutoRelease cL = obs_source_create_private("text_ft2_source_v2", lname, stL);
                        if (cL) {
                                obs_scene_add(privateScene, cL);
                                privateText3dLayers[L] = cL.Get();
                        }
                } else if (!obs_scene_find_source(privateScene, lname)) {
                        obs_scene_add(privateScene, privateText3dLayers[L]);
                }
        }
}
if (privateTextSrc && privateScene && hitT >= 0 && !obs_scene_find_source(privateScene, "Encodetron Studio Text")) {
        obs_scene_add(privateScene, privateTextSrc);
}
if (!privateTextSrc && hitT >= 0) {
        if (!privateScene)
                privateScene = obs_scene_create_private("Encodetron Studio Private");
        if (false) for (int L = 15; L >= 0; L--) {
                char lname[64];
                snprintf(lname, sizeof(lname), "Encodetron Studio Text 3D L%d", L);
                if (!privateText3dLayers[L]) {
                        OBSDataAutoRelease stL = obs_data_create();
                        OBSSourceAutoRelease cL = obs_source_create_private("text_ft2_source_v2", lname, stL);
                        if (cL) {
                                obs_scene_add(privateScene, cL);
                                privateText3dLayers[L] = cL.Get();
                        }
                }
        }
        OBSDataAutoRelease st = obs_data_create();
        OBSSourceAutoRelease created = obs_source_create_private("text_ft2_source_v2", "Encodetron Studio Text", st);
        if (created) {
                obs_source_inc_showing(created);
                obs_source_inc_active(created);
                obs_sceneitem_t *it = obs_scene_add(privateScene, created);
                vec2 p;
                vec2_set(&p, 120.0f, 820.0f);
                obs_sceneitem_set_pos(it, &p);
                obs_sceneitem_set_order(it, OBS_ORDER_MOVE_TOP);
                privateTextSrc = created.Get();
        }
}
OBSSource ts = privateTextSrc;
if (privateScene && hitT < 0) {
        if (obs_sceneitem_t *txtIt = obs_scene_find_source(privateScene, "Encodetron Studio Text")) {
                obs_sceneitem_set_visible(txtIt, false);
                obs_sceneitem_select(txtIt, false);
        }
}
if (ts && hitT >= 0) {
        OBSDataAutoRelease st = obs_source_get_settings(ts);
        if (hitT >= 0) obs_data_set_string(st, "text", clips[hitT].overlayText.toUtf8().constData());
        if (hitT >= 0) {
                const auto &tc = clips[hitT];
                uint32_t cBase = tc.textColor;
                int r0 = cBase & 0xFF, g0 = (cBase >> 8) & 0xFF, b0 = (cBase >> 16) & 0xFF;
                uint32_t cTop = 0xFF000000u | (std::min(255, b0 + 52) << 16) | (std::min(255, g0 + 52) << 8) | std::min(255, r0 + 52);
                OBSDataAutoRelease fo = obs_data_create();
                obs_data_set_string(fo, "face", tc.fontFamily.toUtf8().constData());
                obs_data_set_int(fo, "size", std::min(512, tc.fontSize));
                obs_data_set_int(st, "opacity", (int)std::lround(std::clamp(tc.opacity, 0.0, 1.0) * 100.0));
                obs_data_set_int(st, "color1", cTop);
                obs_data_set_int(st, "color2", cBase);
                obs_data_set_bool(st, "outline", tc.extrudeDepth > 0);
                obs_data_set_int(st, "outline_size", std::clamp(tc.extrudeDepth / 18 + 2, 2, 10));
                obs_data_set_int(st, "outline_color", 0xFF101828);
                obs_data_set_bool(st, "drop_shadow", tc.extrudeDepth > 0);
                obs_data_set_obj(st, "font", fo);
                static QString lastMainTxtKey;
                static obs_source_t *lastMainTxtPtr = nullptr;
                QString curMainTxtKey = QString("%1|%2|%3|%4|%5|%6")
                        .arg(tc.overlayText).arg(tc.fontFamily).arg(tc.fontSize)
                        .arg(cBase).arg((int)std::lround(tc.opacity * 100.0));
                if (ts.Get() != lastMainTxtPtr || curMainTxtKey != lastMainTxtKey) {
                        obs_source_update(ts, st);
                        lastMainTxtPtr = ts.Get();
                        lastMainTxtKey = curMainTxtKey;
                }

                double curScale = tc.scale, curX = 120.0 + tc.posX, curY = 820.0 + tc.posY;
                double curRot = tc.rotation, curTX = tc.tiltX, curTY = tc.tiltY, curTZ = tc.tiltZ, curTZ2 = tc.tiltZ2;
                if (tc.keyframeAnim) {
                        const int64_t kfStart = tc.timelinePosMs;
                        const int64_t kfDur = std::max<int64_t>(50, tc.endMs - tc.startMs);
                        double u = std::clamp((double)(curMs - kfStart) / (double)kfDur, 0.0, 1.0);
                        double smooth = u * u * (3.0 - 2.0 * u);
                        curScale = tc.scale + (tc.endScale - tc.scale) * smooth;
                        curX = 120.0 + tc.posX + (tc.endPosX - tc.posX) * smooth;
                        curY = 820.0 + tc.posY + (tc.endPosY - tc.posY) * smooth;
                        curRot = tc.rotation + (tc.endRotation - tc.rotation) * smooth;
                        curTX = tc.tiltX + (tc.endTiltX - tc.tiltX) * u;
                        curTY = tc.tiltY + (tc.endTiltY - tc.tiltY) * u;
                        curTZ = tc.tiltZ + (tc.endTiltZ - tc.tiltZ) * u;
		curTZ2 = tc.tiltZ2 + (tc.endTiltZ2 - tc.tiltZ2) * u;
                }
                const double deg2rad = 3.14159265358979323846 / 180.0;
                double hiResMul = (tc.fontSize > 512) ? ((double)tc.fontSize / 512.0) : 1.0;
                double sx = curScale * hiResMul ;
                double sy = curScale * hiResMul ;

                if (privateScene) {
                        if (obs_sceneitem_t *txtIt = obs_scene_find_source(privateScene, "Encodetron Studio Text")) {
                                static int lastDraggedClip = -1;
                                static double lastSetTxtX = -999999.0, lastSetTxtY = -999999.0;
                                vec2 dragP;
                                obs_sceneitem_get_pos(txtIt, &dragP);
                                if (lastDraggedClip == hitT && lastSetTxtX > -900000.0 &&
                                    (std::abs((double)dragP.x - lastSetTxtX) > 0.5 || std::abs((double)dragP.y - lastSetTxtY) > 0.5)) {
                                        curX = dragP.x;
                                        curY = dragP.y;
                                        int64_t kfDurD = std::max<int64_t>(50, clips[hitT].endMs - clips[hitT].startMs);
                                        double uDrag = std::clamp((double)(curMs - clips[hitT].timelinePosMs) / (double)kfDurD, 0.0, 1.0);
                                        if (clips[hitT].keyframeAnim && uDrag >= 0.5) {
                                                clips[hitT].endPosX = dragP.x - 120.0;
                                                clips[hitT].endPosY = dragP.y - 820.0;
                                        } else {
                                                clips[hitT].posX = dragP.x - 120.0;
                                                clips[hitT].posY = dragP.y - 820.0;
                                                if (!clips[hitT].keyframeAnim) {
                                                        clips[hitT].endPosX = clips[hitT].posX;
                                                        clips[hitT].endPosY = clips[hitT].posY;
                                                }
                                        }
                                        if (timelineBar && hitT < timelineBar->clips.size()) {
                                                timelineBar->clips[hitT].posX = clips[hitT].posX;
                                                timelineBar->clips[hitT].posY = clips[hitT].posY;
                                                timelineBar->clips[hitT].endPosX = clips[hitT].endPosX;
                                                timelineBar->clips[hitT].endPosY = clips[hitT].endPosY;
                                        }
                                }
                                obs_sceneitem_set_visible(txtIt, true);
                                obs_sceneitem_set_alignment(txtIt, OBS_ALIGN_CENTER);
                                vec2 p; vec2_set(&p, (float)curX, (float)curY);
                                vec2 s; vec2_set(&s, (float)sx, (float)sy);
                                obs_sceneitem_set_pos(txtIt, &p);
                                obs_sceneitem_set_scale(txtIt, &s);
                                obs_sceneitem_set_rot(txtIt, (float)curRot);
                                obs_sceneitem_set_order(txtIt, OBS_ORDER_MOVE_TOP);
                                lastDraggedClip = hitT;
                                lastSetTxtX = curX;
                                lastSetTxtY = curY;
                        }
                        {
                                OBSSourceAutoRelease tf = obs_source_get_filter_by_name(ts, "Encodetron 3D Tilt");
                                if (!tf) {
                                        OBSDataAutoRelease tfd = obs_data_create();
                                        tf = obs_source_create("encodetron_3d_tilt_filter", "Encodetron 3D Tilt", tfd, nullptr);
                                        if (tf) obs_source_filter_add(ts, tf);
                                }
                                if (tf) {
                                        OBSDataAutoRelease tfd = obs_data_create();
                                        obs_data_set_double(tfd, "tilt_x", curTX);
                                        obs_data_set_double(tfd, "tilt_y", curTY);
                                        obs_data_set_double(tfd, "tilt_z1", curTZ);
		obs_data_set_double(tfd, "tilt_z2", curTZ2);
                                        obs_data_set_double(tfd, "fov", 3.8);
                                        obs_data_set_double(tfd, "extrude_depth", (double)tc.extrudeDepth);
                                        obs_source_update(tf, tfd);
                                }
                        }
                        float depth = (float)tc.extrudeDepth;
float dirX = 0.48f + (float)std::sin(curTY * deg2rad) * 1.15f;
float dirY = 0.54f + (float)std::sin(curTX * deg2rad) * 1.15f;
if (false) for (int L = 15; L >= 0; L--) {
        OBSSource lSrc = privateText3dLayers[L];
        if (!lSrc) continue;
        bool activeLayer = (depth > 0.0f);
        obs_source_set_enabled(lSrc, activeLayer);
        if (!activeLayer) continue;
        float frac = (float)(L + 1) / 16.0f;
        float shade = 0.14f + 0.50f * (1.0f - frac);
        uint32_t sideCol = 0xFF000000u |
                ((uint32_t)std::clamp((int)(b0 * shade), 10, 255) << 16) |
                ((uint32_t)std::clamp((int)(g0 * shade), 10, 255) << 8) |
                (uint32_t)std::clamp((int)(r0 * shade), 10, 255);
        OBSDataAutoRelease lSt = obs_source_get_settings(lSrc);
        obs_data_set_string(lSt, "text", tc.overlayText.toUtf8().constData());
        OBSDataAutoRelease lFo = obs_data_create();
        obs_data_set_string(lFo, "face", tc.fontFamily.toUtf8().constData());
        obs_data_set_int(lFo, "size", tc.fontSize);
        obs_data_set_int(lSt, "opacity", (int)std::lround(std::clamp(tc.opacity, 0.0, 1.0) * 100.0));
        obs_data_set_int(lSt, "color1", sideCol);
        obs_data_set_int(lSt, "color2", sideCol);
        obs_data_set_bool(lSt, "outline", false);
        obs_data_set_obj(lSt, "font", lFo);
        obs_source_update(lSrc, lSt);

        OBSSourceAutoRelease ltf = obs_source_get_filter_by_name(lSrc, "Encodetron 3D Tilt");
        if (std::abs(curTX) > 0.01 || std::abs(curTY) > 0.01) {
                if (!ltf) {
                        OBSDataAutoRelease ltfd = obs_data_create();
                        ltf = obs_source_create_private("encodetron_3d_tilt_filter", "Encodetron 3D Tilt", ltfd);
                        if (ltf) obs_source_filter_add(lSrc, ltf);
                }
                if (ltf) {
                        OBSDataAutoRelease ltfd = obs_data_create();
                        obs_data_set_double(ltfd, "tilt_x", curTX);
                        obs_data_set_double(ltfd, "tilt_y", curTY);
                        obs_data_set_double(ltfd, "fov", 2.2);
                        obs_source_update(ltf, ltfd);
                }
        } else if (ltf) {
                obs_source_filter_remove(lSrc, ltf);
        }

        char lname[64];
        snprintf(lname, sizeof(lname), "Encodetron Studio Text 3D L%d", L);
        if (obs_sceneitem_t *lIt = obs_scene_find_source(privateScene, lname)) {
                vec2 lp; vec2_set(&lp, (float)curX + depth * frac * dirX, (float)curY + depth * frac * dirY);
                vec2 ls; vec2_set(&ls, (float)sx, (float)sy);
                obs_sceneitem_set_pos(lIt, &lp);
                obs_sceneitem_set_scale(lIt, &ls);
                obs_sceneitem_set_rot(lIt, (float)curRot);
                obs_sceneitem_set_order(lIt, OBS_ORDER_MOVE_TOP);
        }
}
if (obs_sceneitem_t *topTxtIt = obs_scene_find_source(privateScene, "Encodetron Studio Text"))
        obs_sceneitem_set_order(topTxtIt, OBS_ORDER_MOVE_TOP);
}
}
obs_source_update(ts, st);
if (hitT >= 0 && lastMirroredClip[4] != hitT) { lastMirroredClip[4] = hitT; mirrorFiltersToDeck(ts, nullptr, getClipFilterHolder(hitT)); }
obs_source_set_enabled(ts, hitT >= 0);
if (hitT < 0) {
for (int L = 0; L < 16; L++)
if (privateText3dLayers[L]) obs_source_set_enabled(privateText3dLayers[L], false);
}
}
}
void refreshList()
{
const char *tLbl[6] = {"V1 Main", "V2 PiP", "A1 Audio", "A2 Voice", "T1 Text", "V3 Image"};
QSignalBlocker sbList(clipList);
clipList->clear();
for (qsizetype i = 0; i < clips.size(); i++) {
const auto &c = clips[i];
QString mName = c.track == 4 ? QString("%1 [%2]").arg(c.overlayText, c.fontFamily)
: ((c.assetIndex >= 0 && c.assetIndex < assets.size()) ? assets[c.assetIndex].name : "Media");
clipList->addItem(QString("#%1 [%2]  %3  |  %4 → %5  @ %6  (%7 dB)")
.arg(i + 1)
.arg(tLbl[std::clamp(c.track, 0, 5)], mName, fmtMs(c.startMs), fmtMs(c.endMs), fmtMs(c.timelinePosMs))
.arg(c.gainDb, 0, 'f', 1));
}
timelineBar->assets = assets;
timelineBar->clips = clips;
timelineBar->update();
}
void updateUi()
{
rangeLabel->setText(QString("Start: %1 ──▶ End: %2").arg(fmtMs(inMs), outMs > 0 ? fmtMs(outMs) : "End"));
timelineBar->assets = assets;
timelineBar->clips = clips;
timelineBar->update();
}
void startFastMultiTrackExport()
{
if (exportProc || clips.isEmpty())
return;
timelinePlaying = false;
QList<TimelineClip> v1Clips, v2Clips, v3Clips, audioClips, txtClips;
for (const auto &c : clips) {
if (c.track == 0)
v1Clips.append(c);
else if (c.track == 1)
v2Clips.append(c);
else if (c.track == 5)
v3Clips.append(c);
else if (c.track == 2 || c.track == 3)
audioClips.append(c);
else if (c.track == 4)
txtClips.append(c);
}
if (v1Clips.isEmpty())
return;
std::sort(v1Clips.begin(), v1Clips.end(), [](const TimelineClip &a, const TimelineClip &b) { return a.timelinePosMs < b.timelinePosMs; });
QString defDir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
QString vcodec = "libx265", acodec = "aac", rateCtrl = "CRF", recExt = "mp4";
int recBitrate = 12000, recCqp = 18, audBitrate = 320;
if (config_t *cfg = obs_frontend_get_profile_config()) {
	const char *mode = config_get_string(cfg, "Output", "Mode");
	bool adv = mode && strcmp(mode, "Advanced") == 0;
	const char *sec = adv ? "AdvOut" : "SimpleOutput";
	const char *fp = config_get_string(cfg, sec, adv ? "RecFilePath" : "FilePath");
	if (fp && *fp) defDir = QString::fromUtf8(fp);
	const char *fmt = config_get_string(cfg, sec, adv ? "RecFormat2" : "RecFormat");
	if (fmt && (strcmp(fmt, "mkv") == 0 || strcmp(fmt, "matroska") == 0)) recExt = "mkv";
	else if (fmt && strcmp(fmt, "mov") == 0) recExt = "mov";
	const char *recType = adv ? config_get_string(cfg, "AdvOut", "RecType") : nullptr;
	if (recType && strcmp(recType, "FFmpeg") == 0) {
		if (const char *ffv = config_get_string(cfg, "AdvOut", "FFVEncoder")) if (*ffv && strcmp(ffv, "libx264") != 0) vcodec = QString::fromUtf8(ffv);
		if (const char *ffa = config_get_string(cfg, "AdvOut", "FFAEncoder")) if (*ffa) acodec = QString::fromUtf8(ffa);
		int fvb = (int)config_get_int(cfg, "AdvOut", "FFVBitrate"); if (fvb > 0) { recBitrate = fvb; rateCtrl = "VBR"; }
		int fab = (int)config_get_int(cfg, "AdvOut", "FFABitrate"); if (fab > 0) audBitrate = fab;
		recExt = "mkv";
	} else {
		const char *enc = config_get_string(cfg, sec, "RecEncoder"); if (!enc || !*enc) enc = config_get_string(cfg, sec, "StreamEncoder");
		if (enc) {
			QString eStr = QString::fromUtf8(enc).toLower();
			if (eStr.contains("nvenc") && (eStr.contains("hevc") || eStr.contains("h265"))) vcodec = "hevc_nvenc";
			else if (eStr.contains("nvenc") && eStr.contains("av1")) vcodec = "av1_nvenc";
			else if (eStr.contains("nvenc")) vcodec = "h264_nvenc";
			else if (eStr.contains("x265") || eStr.contains("hevc")) vcodec = "libx265";
			else if (eStr.contains("vvenc") || eStr.contains("vvc") || eStr.contains("h266")) { vcodec = "libvvenc"; recExt = "mkv"; }
			else if (eStr.contains("av1_vulkan")) vcodec = "av1_vulkan";
			else if (eStr.contains("hevc_vulkan")) vcodec = "hevc_vulkan";
			else if (eStr.contains("h264_vulkan")) vcodec = "h264_vulkan";
			else if (eStr.contains("prores")) { vcodec = "prores_ks"; recExt = "mov"; }
			else if (eStr.contains("av1")) vcodec = "libsvtav1";
			else if (eStr.contains("ffv1")) { vcodec = "ffv1"; recExt = "mkv"; }
		}
	}
	if (adv) {
		if (const char *rc = config_get_string(cfg, "AdvOut", "RecRateControl")) rateCtrl = QString::fromUtf8(rc);
		int br = (int)config_get_int(cfg, "AdvOut", "RecBitrate"); if (br > 0) recBitrate = br;
		int cq = (int)config_get_int(cfg, "AdvOut", "RecCQP"); if (cq > 0) recCqp = cq;
		int abr = (int)config_get_int(cfg, "AdvOut", "Track1Bitrate"); if (abr > 0) audBitrate = abr;
	} else {
		int abr = (int)config_get_int(cfg, "SimpleOutput", "ABitrate"); if (abr > 0) audBitrate = abr;
	}
}
if (vCodecCombo && vCodecCombo->currentData().toString() != "auto")
	vcodec = vCodecCombo->currentData().toString();
if (aCodecCombo && aCodecCombo->currentData().toString() != "auto")
	acodec = aCodecCombo->currentData().toString();
if (vcodec == "ffv1" || vcodec.startsWith("libvpx") || acodec == "flac" || acodec.startsWith("pcm_") || acodec == "libopus" || acodec == "libvorbis")
	recExt = "mkv";
else if (vcodec.startsWith("prores") || vcodec == "dnxhd")
	recExt = "mov";
QString filt = recExt == "mkv" ? "Matroska Video (*.mkv);;MP4 Video (*.mp4)" : "MP4 Video (*.mp4);;Matroska Video (*.mkv)";
lastExportPath = QFileDialog::getSaveFileName(this, "Export Multi-Track Video (Recording Settings)",
QString("%1/Encodetron_Studio_%2.%3").arg(defDir, QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss"), recExt), filt);
if (lastExportPath.isEmpty())
return;
if (!lastExportPath.endsWith(".mp4", Qt::CaseInsensitive) && !lastExportPath.endsWith(".mkv", Qt::CaseInsensitive)) lastExportPath += ".mp4";
obs_video_info ovi;
int outW = 1920, outH = 1080;
if (obs_get_video_info(&ovi) && ovi.output_width > 0 && ovi.output_height > 0) {
outW = ((int)ovi.output_width) & ~1;
outH = ((int)ovi.output_height) & ~1;
}
int brightMode = brightnessCombo ? brightnessCombo->currentIndex() : 0;
QString eqFilter = brightMode == 1 ? ",eq=gamma=1.25:brightness=0.06:contrast=1.04"
: (brightMode == 2 ? ",eq=gamma=1.45:brightness=0.11:contrast=1.08" : "");
QStringList args;
args << "-y" << "-hide_banner" << "-loglevel" << "error" << "-progress" << "pipe:1";
QVector<int> validMap(assets.size(), -1);
QVector<bool> inHasAudio;
int nextIn = 0;
for (int ai = 0; ai < assets.size(); ai++) {
	if (!QFileInfo::exists(assets[ai].path))
		continue;
	validMap[ai] = nextIn++;
	inHasAudio.append(!assets[ai].isImage && fileHasAudioStream(assets[ai].path));
	if (assets[ai].isImage)
		args << "-loop" << "1" << "-i" << assets[ai].path;
	else
		args << "-i" << assets[ai].path;
}
auto remapList = [&](QList<TimelineClip> &lst) {
	for (int i = (int)lst.size() - 1; i >= 0; i--) {
		int ai = lst[i].assetIndex;
		if (ai < 0 || ai >= validMap.size() || validMap[ai] < 0)
			lst.removeAt(i);
		else
			lst[i].assetIndex = validMap[ai];
	}
};
remapList(v1Clips);
remapList(v2Clips);
remapList(v3Clips);
remapList(audioClips);
if (v1Clips.isEmpty() || nextIn == 0) {
	statusLabel->setText("Export error: No valid V1 video clip found on disk.");
	return;
}
QStringList fc;
int expBd = bitDepthCombo ? bitDepthCombo->currentData().toInt() : 8;
int brMode = brightnessCombo ? brightnessCombo->currentIndex() : 0;
bool srcIsHdr = false;
bool srcIsBt2020Sdr = false;
QString srcTrc = "bt2020-12";
for (qsizetype i = 0; i < v1Clips.size(); i++) {
int v1Idx = -1; for (int k = 0; k < clips.size(); k++) if (clips[k].track == 0 && clips[k].timelinePosMs == v1Clips[i].timelinePosMs && clips[k].startMs == v1Clips[i].startMs) { v1Idx = k; break; }
const auto &c = v1Clips[i];

if (!v1Clips.isEmpty() && v1Clips[0].assetIndex >= 0 && v1Clips[0].assetIndex < assets.size()) {
	QProcess prb;
	prb.start("ffprobe", {"-v", "error", "-select_streams", "v:0", "-show_entries", "stream=color_space,color_transfer,color_primaries", "-of", "default=noprint_wrappers=1", assets[v1Clips[0].assetIndex].path});
	if (prb.waitForFinished(2000)) {
		QString outP = QString::fromUtf8(prb.readAllStandardOutput()).toLower();
		if (outP.contains("smpte2084") || outP.contains("arib-std-b67")) {
			srcIsHdr = true;
			srcTrc = outP.contains("arib-std-b67") ? "arib-std-b67" : "smpte2084";
		} else if (outP.contains("bt2020")) {
			srcIsBt2020Sdr = true;
			srcTrc = outP.contains("bt2020-10") ? "bt2020-10" : "bt2020-12";
		}
	}
}
QString pipeFmt = (expBd > 8) ? "yuv444p16le" : "yuv420p";
QString hdrToneVf;
if (srcIsHdr && (brMode > 0 || expBd == 8)) {
	hdrToneVf = ",colorspace=all=bt709:iall=bt2020:fast=1";
} else if (srcIsBt2020Sdr && (brMode > 0 || expBd == 8)) {
	hdrToneVf = ",colorspace=all=bt709:iall=bt2020:fast=1";
}
QString scaleMatrix = (srcIsBt2020Sdr && brMode == 0) ? ":in_color_matrix=bt2020:out_color_matrix=bt2020:in_range=auto:out_range=auto" : ":in_range=auto:out_range=auto";
fc << QString("[%1:v]trim=start=%2:end=%3,setpts=PTS-STARTPTS,scale=%4:%5:force_original_aspect_ratio=decrease" + scaleMatrix + ",pad=%4:%5:(ow-iw)/2:(oh-ih)/2,setsar=1,fps=60%8,format=%9%6[v1_%7]")
.arg(c.assetIndex)
.arg(c.startMs / 1000.0, 0, 'f', 3)
.arg(c.endMs / 1000.0, 0, 'f', 3)
.arg(outW)
.arg(outH)
.arg(eqFilter)
.arg(i)
.arg(hdrToneVf)
.arg(pipeFmt);
}
int fadeMs = fadeCombo->currentData().toInt();
QString transType = transTypeCombo ? transTypeCombo->currentData().toString() : "fade";
QString transDir = transDirCombo ? transDirCombo->currentData().toString() : "both";
bool hasCustomVfx = (vfxStartMs >= 0 && vfxEndMs > vfxStartMs);
bool expIn = (transDir == "both" || transDir == "in");
bool expOut = (transDir == "both" || transDir == "out");
double fadeSec = hasCustomVfx ? ((vfxEndMs - vfxStartMs) / 1000.0) : (fadeMs / 1000.0);
double totalV1Dur = std::max(0.1, (v1Clips[0].endMs - v1Clips[0].startMs) / 1000.0);
if (hasCustomVfx) {
QString curV = "[v1_0]";
if (v1Clips.size() > 1) {
for (qsizetype i = 1; i < v1Clips.size(); i++) {
QString outV = QString("[vcat_%1]").arg(i);
fc << QString("%1[v1_%2]concat=n=2:v=1:a=0%3").arg(curV).arg(i).arg(outV);
curV = outV;
totalV1Dur += std::max(0.1, (v1Clips[i].endMs - v1Clips[i].startMs) / 1000.0);
}
}
double stSec = vfxStartMs / 1000.0;
double durSec = std::max(0.05, (vfxEndMs - vfxStartMs) / 1000.0);
QString col = (transType == "fadewhite") ? "white" : "black";
QString vfCustom;
if (transType == "radial") {
vfCustom = QString("rotate='if(between(t,%1,%2),2*PI*(t-%1)/%3,0)':fillcolor=black").arg(stSec, 0, 'f', 3).arg(stSec + durSec, 0, 'f', 3).arg(durSec, 0, 'f', 3);
} else if (transType == "wipeleft" || transType == "wiperight") {
vfCustom = QString("fade=t=%1:st=%2:d=%3:color=%4").arg(transDir == "out" ? "out" : "in").arg(stSec, 0, 'f', 3).arg(durSec, 0, 'f', 3).arg(col);
} else if (transDir == "in") {
vfCustom = QString("fade=t=in:st=%1:d=%2:color=%3").arg(stSec, 0, 'f', 3).arg(durSec, 0, 'f', 3).arg(col);
} else if (transDir == "out") {
vfCustom = QString("fade=t=out:st=%1:d=%2:color=%3").arg(stSec, 0, 'f', 3).arg(durSec, 0, 'f', 3).arg(col);
} else {
double half = durSec * 0.5;
vfCustom = QString("fade=t=out:st=%1:d=%2:color=%3,fade=t=in:st=%4:d=%2:color=%3").arg(stSec, 0, 'f', 3).arg(half, 0, 'f', 3).arg(col).arg(stSec + half, 0, 'f', 3);
}
fc << QString("%1%2[vbase]").arg(curV).arg(vfCustom);
} else if (v1Clips.size() == 1) {
if (fadeSec > 0.0 && (expIn || expOut)) {
QString col = (transType == "fadewhite") ? "white" : "black";
double d = std::min(fadeSec, totalV1Dur * 0.45);
double outSt = std::max(0.0, totalV1Dur - d);
QStringList fparts;
if (expIn) fparts << QString("fade=t=in:st=0:d=%1:color=%2").arg(d, 0, 'f', 3).arg(col);
if (expOut) fparts << QString("fade=t=out:st=%1:d=%2:color=%3").arg(outSt, 0, 'f', 3).arg(d, 0, 'f', 3).arg(col);
fc << QString("[v1_0]%1[vbase]").arg(fparts.join(","));
} else {
fc << "[v1_0]null[vbase]";
}
} else if (fadeSec > 0.0) {
QString curV = "[v1_0]";
for (qsizetype i = 1; i < v1Clips.size(); i++) {
double nextDur = std::max(0.1, (v1Clips[i].endMs - v1Clips[i].startMs) / 1000.0);
double d = std::min({fadeSec, totalV1Dur * 0.45, nextDur * 0.45});
double offset = std::max(0.0, totalV1Dur - d);
bool isLast = (i + 1 == v1Clips.size());
QString outV = (isLast && !expIn && !expOut) ? "[vbase]" : QString("[vx_%1]").arg(i);
fc << QString("%1[v1_%2]xfade=transition=%3:duration=%4:offset=%5%6").arg(curV).arg(i).arg(transType).arg(d, 0, 'f', 3).arg(offset, 0, 'f', 3).arg(outV);
curV = outV;
totalV1Dur += nextDur - d;
}
if (expIn || expOut) {
QString col = (transType == "fadewhite") ? "white" : "black";
double d = std::min(fadeSec, totalV1Dur * 0.45);
double outSt = std::max(0.0, totalV1Dur - d);
QStringList fparts;
if (expIn) fparts << QString("fade=t=in:st=0:d=%1:color=%2").arg(d, 0, 'f', 3).arg(col);
if (expOut) fparts << QString("fade=t=out:st=%1:d=%2:color=%3").arg(outSt, 0, 'f', 3).arg(d, 0, 'f', 3).arg(col);
fc << QString("%1%2[vbase]").arg(curV).arg(fparts.join(","));
}
} else {
QStringList cat;
for (qsizetype i = 0; i < v1Clips.size(); i++) {
cat << QString("[v1_%1]").arg(i);
if (i > 0)
totalV1Dur += std::max(0.1, (v1Clips[i].endMs - v1Clips[i].startMs) / 1000.0);
}
fc << QString("%1concat=n=%2:v=1:a=0[vbase]").arg(cat.join("")).arg(v1Clips.size());
}
QString curVideoOut = "[vbase]";
int pipW = std::max(160, (outW * 30) / 100);
QString pipOvPos = "W-w-36:H-h-36";
if (privateScene) { if (obs_sceneitem_t *it = obs_scene_find_source(privateScene, deckSourceName(1))) { vec2 b, pos; obs_sceneitem_get_bounds(it, &b); obs_sceneitem_get_pos(it, &pos); if (b.x > 16.0f) pipW = std::max(32, (int)std::lround(b.x)); pipOvPos = QString("%1:%2").arg((int)std::lround(pos.x)).arg((int)std::lround(pos.y)); } }
for (qsizetype i = 0; i < v2Clips.size(); i++) {
int v2Idx = -1; for (int k = 0; k < clips.size(); k++) if (clips[k].track == 1 && clips[k].timelinePosMs == v2Clips[i].timelinePosMs && clips[k].startMs == v2Clips[i].startMs) { v2Idx = k; break; }
const auto &c = v2Clips[i];
double sSec = c.startMs / 1000.0, eSec = c.endMs / 1000.0, stTl = c.timelinePosMs / 1000.0;
double enTl = stTl + std::max(0.1, eSec - sSec);
fc << QString("[%1:v]format=rgba,trim=start=%2:end=%3,setpts=PTS-STARTPTS+%4/TB,scale=%5:-2:flags=lanczos,colorchannelmixer=aa=%7,fps=60%8[v2_%6]").arg(c.assetIndex).arg(sSec, 0, 'f', 3).arg(eSec, 0, 'f', 3).arg(stTl, 0, 'f', 3).arg(pipW).arg(i).arg(std::clamp(c.opacity, 0.0, 1.0), 0, 'f', 3).arg(buildFfmpegFiltersFromObsSource(getAssetFilterHolder(c.assetIndex), false) + buildFfmpegFiltersFromObsSource(getClipFilterHolder(v2Idx), false));
QString nx = QString("[vov_%1]").arg(i);
fc << QString("%1[v2_%2]overlay=%6:format=auto:enable='between(t,%3,%4)':eof_action=pass%5").arg(curVideoOut).arg(i).arg(stTl, 0, 'f', 3).arg(enTl, 0, 'f', 3).arg(nx).arg(pipOvPos);
curVideoOut = nx;
}
int imgW = std::max(160, (outW * 45) / 100);
QString imgOvPos = "(W-w)/2:(H-h)/2";
if (privateScene) { if (obs_sceneitem_t *it = obs_scene_find_source(privateScene, deckSourceName(5))) { vec2 b, pos; obs_sceneitem_get_bounds(it, &b); obs_sceneitem_get_pos(it, &pos); if (b.x > 16.0f) imgW = std::max(32, (int)std::lround(b.x)); imgOvPos = QString("%1:%2").arg((int)std::lround(pos.x)).arg((int)std::lround(pos.y)); } }
for (qsizetype i = 0; i < v3Clips.size(); i++) {
int v3Idx = -1; for (int k = 0; k < clips.size(); k++) if (clips[k].track == 5 && clips[k].timelinePosMs == v3Clips[i].timelinePosMs && clips[k].startMs == v3Clips[i].startMs) { v3Idx = k; break; }
const auto &c = v3Clips[i];
if (c.assetIndex < 0)
continue;
double stTl = c.timelinePosMs / 1000.0;
double enTl = stTl + std::max(0.1, (c.endMs - c.startMs) / 1000.0);
fc << QString("[%1:v]format=rgba,scale=%2:-2:flags=lanczos,colorchannelmixer=aa=%4%5[v3s_%3]").arg(c.assetIndex).arg(imgW).arg(i).arg(std::clamp(c.opacity, 0.0, 1.0), 0, 'f', 3).arg(buildFfmpegFiltersFromObsSource(getAssetFilterHolder(c.assetIndex), false) + buildFfmpegFiltersFromObsSource(getClipFilterHolder(v3Idx), false));
QString nx = QString("[v3o_%1]").arg(i);
fc << QString("%1[v3s_%2]overlay=%6:format=auto:enable='between(t,%3,%4)'%5").arg(curVideoOut).arg(i).arg(stTl, 0, 'f', 3).arg(enTl, 0, 'f', 3).arg(nx).arg(imgOvPos);
curVideoOut = nx;
}
for (qsizetype ti = 0; ti < txtClips.size(); ti++) {
const auto &tc = txtClips[ti];
if (tc.overlayText.trimmed().isEmpty()) continue;
QImage txtImg(outW, outH, QImage::Format_ARGB32_Premultiplied);
txtImg.fill(Qt::transparent);
{
QPainter tp(&txtImg);
tp.setRenderHint(QPainter::Antialiasing, true);
tp.setRenderHint(QPainter::TextAntialiasing, true);
QFont tf(tc.fontFamily, tc.fontSize, QFont::Bold);
tp.setFont(tf);
const double deg2rad = 3.14159265358979323846 / 180.0;
double sx = tc.scale * std::max(0.08, std::cos(tc.tiltY * deg2rad));
double sy = tc.scale * std::max(0.08, std::cos(tc.tiltX * deg2rad));
double px = (120.0 + tc.posX) * ((double)outW / 1920.0);
double py = (820.0 + tc.posY + tc.fontSize) * ((double)outH / 1080.0);
tp.translate(px, py);
tp.rotate(tc.rotation);
tp.scale(sx * ((double)outW / 1920.0), sy * ((double)outH / 1080.0));
uint32_t cBase = tc.textColor;
int r0 = cBase & 0xFF, g0 = (cBase >> 8) & 0xFF, b0 = (cBase >> 16) & 0xFF;
int alpha = (int)std::lround(std::clamp(tc.opacity, 0.0, 1.0) * 255.0);
int steps = std::max(0, tc.extrudeDepth * 2);
double dirX = 0.65 + std::sin(tc.tiltY * deg2rad) * 1.85;
double dirY = 0.72 + std::sin(tc.tiltX * deg2rad) * 1.85;
for (int s = steps; s >= 1; s--) {
double frac = (double)s / std::max(1, steps);
double shade = 0.15 + 0.48 * (1.0 - frac);
tp.setPen(QColor(std::clamp((int)(r0 * shade), 8, 255),
std::clamp((int)(g0 * shade), 8, 255),
std::clamp((int)(b0 * shade), 8, 255), alpha));
tp.drawText(QPointF(s * 0.5 * dirX, s * 0.5 * dirY), tc.overlayText);
}
QLinearGradient fg(0, -tc.fontSize, 0, 8);
fg.setColorAt(0.0, QColor(std::min(255, r0 + 52), std::min(255, g0 + 52), std::min(255, b0 + 52), alpha));
fg.setColorAt(1.0, QColor(r0, g0, b0, alpha));
tp.setPen(QPen(QBrush(fg), 1.0));
tp.drawText(QPointF(0, 0), tc.overlayText);
}
QString pngPath = QDir::temp().filePath(QString("encodetron_3dtxt%1_%2.png").arg(QCoreApplication::applicationPid()).arg(ti));
txtImg.save(pngPath, "PNG");
int inIdx = (int)args.count("-i");
args << "-loop" << "1" << "-i" << pngPath;
double stTl = tc.timelinePosMs / 1000.0;
double enTl = stTl + std::max(0.1, (tc.endMs - tc.startMs) / 1000.0);
QString nx = QString("[vtxt_%1]").arg(ti);
fc << QString("[%2:v]format=rgba[vtxtin_%6];%1[vtxtin_%6]overlay=0:0:format=auto:enable='between(t,%3,%4)':shortest=1%5")
.arg(curVideoOut).arg(inIdx).arg(stTl, 0, 'f', 3).arg(enTl, 0, 'f', 3).arg(nx).arg(ti);
curVideoOut = nx;
}
if (vCodecCombo && vCodecCombo->currentData().toString().endsWith("_vulkan")) {
	int bdTmp = bitDepthCombo ? bitDepthCombo->currentData().toInt() : 8;
	fc << QString("%1format=%2,hwupload[vout]").arg(curVideoOut).arg(bdTmp >= 10 ? "p010le" : "nv12");
} else {
	fc << QString("%1null[vout]").arg(curVideoOut);
}
QStringList allAudioStems;
for (qsizetype i = 0; i < audioClips.size(); i++) {
const auto &c = audioClips[i];
if (c.assetIndex < 0 || c.assetIndex >= inHasAudio.size() || !inHasAudio[c.assetIndex])
	continue;
fc << QString("[%1:a]atrim=start=%2:end=%3,asetpts=PTS-STARTPTS,volume=%4dB,adelay=%5|%5[astem_%6]")
.arg(c.assetIndex)
.arg(c.startMs / 1000.0, 0, 'f', 3)
.arg(c.endMs / 1000.0, 0, 'f', 3)
.arg(c.gainDb, 0, 'f', 1)
.arg(std::max<int64_t>(0, c.timelinePosMs))
.arg(i);
allAudioStems << QString("[astem_%1]").arg(i);
}
if (allAudioStems.isEmpty())
fc << QString("anullsrc=r=48000:cl=stereo:d=%1[aout]").arg(totalV1Dur, 0, 'f', 3);
else if (allAudioStems.size() == 1)
fc << QString("%1anull[aout]").arg(allAudioStems[0]);
else
fc << QString("%1amix=inputs=%2:duration=first:dropout_transition=0:normalize=0[aout]").arg(allAudioStems.join("")).arg(allAudioStems.size());
expectedExportUs = std::max<int64_t>(100000, (int64_t)(totalV1Dur * 1000000.0));
if (vCodecCombo && vCodecCombo->currentData().toString() == "auto")
	vcodec = pickWorkingVideoEncoder(vcodec == "libx264" ? "h264_nvenc" : vcodec);
if (vcodec == "libvvenc" && recExt == "mp4") recExt = "mkv";
if (vcodec.startsWith("prores") && recExt == "mp4") recExt = "mov";
QStringList vEncArgs;
vEncArgs << "-c:v" << vcodec;
int bitDepth = bitDepthCombo ? bitDepthCombo->currentData().toInt() : 8;
QString pixFmt = "yuv420p";
if (bitDepth == 10) pixFmt = vcodec.startsWith("prores") ? "yuv422p10le" : "yuv420p10le";
else if (bitDepth == 12) pixFmt = vcodec.startsWith("prores") ? "yuv444p12le" : "yuv420p12le";
else if (bitDepth == 14) pixFmt = "yuv420p14le";
else if (bitDepth == 16) pixFmt = (vcodec == "ffv1" || vcodec.contains("rgba")) ? "yuva444p16le" : "yuv420p16le";
else if (vcodec.startsWith("prores")) pixFmt = "yuv422p10le";
if (pixFmtCombo && pixFmtCombo->currentData().toString() != "auto")
	pixFmt = pixFmtCombo->currentData().toString();
if (vcodec == "libvvenc") {
	pixFmt = "yuv420p10le";
	if (lastExportPath.endsWith(".mp4", Qt::CaseInsensitive))
		lastExportPath = lastExportPath.left(lastExportPath.size() - 4) + ".mkv";
}
if (vcodec != "dnxhd" && !vcodec.endsWith("_vulkan"))
	vEncArgs << "-pix_fmt" << pixFmt;
if (srcIsHdr && !(brMode > 0 || expBd == 8)) {
        vEncArgs << "-color_primaries" << "bt2020" << "-color_trc" << srcTrc << "-colorspace" << "bt2020nc";
} else if (srcIsBt2020Sdr && brMode == 0 && expBd > 8) {
        vEncArgs << "-color_primaries" << "bt2020" << "-color_trc" << srcTrc << "-colorspace" << "bt2020nc";
}
bool srcIsFullRange = false;
if (!v1Clips.isEmpty() && v1Clips[0].assetIndex >= 0 && v1Clips[0].assetIndex < assets.size()) {
	QProcess prR;
	prR.start("ffprobe", {"-v", "error", "-select_streams", "v:0", "-show_entries", "stream=color_range,pix_fmt", "-of", "default=noprint_wrappers=1", assets[v1Clips[0].assetIndex].path});
	if (prR.waitForFinished(1500)) {
		QString rOut = QString::fromUtf8(prR.readAllStandardOutput()).toLower();
		if (rOut.contains("color_range=pc") || rOut.contains("yuvj"))
			srcIsFullRange = true;
	}
}
if (srcIsFullRange)
	vEncArgs << "-color_range" << "pc";
QString selRc = rateCtrlCombo ? rateCtrlCombo->currentData().toString() : "auto";
int selVal = rateValSpin ? rateValSpin->value() : 18;
if (selRc != "auto") {
	rateCtrl = selRc;
	if (selRc == "CBR" || selRc == "VBR") recBitrate = std::max(100, selVal);
	else if (selRc == "LOSSLESS") { recCqp = 0; }
	else { recCqp = std::clamp(selVal, 0, 51); }
}
QString selPreset = presetCombo ? presetCombo->currentData().toString() : "auto";
QString selTune = tuneCombo ? tuneCombo->currentData().toString() : "auto";
QString selProfile = profileCombo ? profileCombo->currentData().toString() : "auto";
if (vcodec.endsWith("_nvenc")) {
	vEncArgs << "-preset" << (selPreset != "auto" ? selPreset : "p5");
	vEncArgs << "-tune" << (selTune != "auto" ? selTune : "hq");
	if (selProfile != "auto") vEncArgs << "-profile:v" << selProfile;
	if (rateCtrl == "LOSSLESS") vEncArgs << "-tune" << "lossless" << "-rc" << "constqp" << "-qp" << "0";
	else if (rateCtrl == "CBR") vEncArgs << "-rc" << "cbr" << "-b:v" << QString("%1k").arg(recBitrate);
	else if (rateCtrl == "VBR") vEncArgs << "-rc" << "vbr" << "-b:v" << QString("%1k").arg(recBitrate);
	else vEncArgs << "-rc" << "vbr" << "-cq" << QString::number(recCqp) << "-b:v" << "0";
} else if (vcodec == "libx264" || vcodec == "libx265") {
	vEncArgs << "-preset" << (selPreset != "auto" ? selPreset : "fast");
	bool isLossless = (rateCtrl == "LOSSLESS" || selTune == "lossless");
	if (selTune != "auto" && selTune != "lossless") vEncArgs << "-tune" << selTune;
	if (selProfile != "auto") vEncArgs << "-profile:v" << selProfile;
	if (isLossless && vcodec == "libx265") vEncArgs << "-x265-params" << "lossless=1";
	else if (isLossless) vEncArgs << "-qp" << "0";
	else if (rateCtrl == "CBR" || rateCtrl == "VBR") vEncArgs << "-b:v" << QString("%1k").arg(recBitrate);
	else vEncArgs << "-crf" << QString::number(recCqp);
} else if (vcodec == "libsvtav1" || vcodec == "libaom-av1") {
	vEncArgs << "-preset" << (selPreset != "auto" ? selPreset : "6");
	bool isLossless = (rateCtrl == "LOSSLESS" || selTune == "lossless");
	if (selTune != "auto" && selTune != "lossless") vEncArgs << "-tune" << selTune;
	if (selProfile != "auto") vEncArgs << "-profile:v" << selProfile;
	if (isLossless && vcodec == "libaom-av1") vEncArgs << "-lossless" << "1";
	else if (isLossless) vEncArgs << "-crf" << "0";
	else if (rateCtrl == "CBR" || rateCtrl == "VBR") vEncArgs << "-b:v" << QString("%1k").arg(recBitrate);
	else vEncArgs << "-crf" << QString::number(recCqp);
} else if (vcodec == "libvvenc") {
	vEncArgs << "-preset" << (selPreset != "auto" ? selPreset : "faster") << "-tier" << "high" << "-period" << "2";
	if (rateCtrl == "CBR" || rateCtrl == "VBR") {
		vEncArgs << "-b:v" << QString("%1k").arg(recBitrate)
		         << "-maxrate" << QString("%1k").arg(recBitrate * 2)
		         << "-bufsize" << QString("%1k").arg(recBitrate * 2);
	} else {
		vEncArgs << "-qp" << QString::number(std::clamp(recCqp, 0, 63));
	}
} else if (vcodec.endsWith("_vulkan")) {
	QString vkSwFmt = (bitDepth >= 10) ? "p010le" : "nv12";
	args.prepend("vk"); args.prepend("-filter_hw_device"); args.prepend("vulkan=vk:0"); args.prepend("-init_hw_device");
	if (rateCtrl == "CBR" || rateCtrl == "VBR") vEncArgs << "-b:v" << QString("%1k").arg(recBitrate);
	else vEncArgs << "-qp" << QString::number(std::clamp(recCqp, 1, 51));
} else if (vcodec == "ffv1") {
	vEncArgs << "-level" << "3" << "-g" << "1" << "-slicecrc" << "1";
} else if (vcodec == "mpeg4") {
	if (rateCtrl == "CBR" || rateCtrl == "VBR") vEncArgs << "-b:v" << QString("%1k").arg(recBitrate);
	else vEncArgs << "-q:v" << "3";
} else {
	if (selPreset != "auto") vEncArgs << "-preset" << selPreset;
	if (selTune != "auto") vEncArgs << "-tune" << selTune;
	if (selProfile != "auto") vEncArgs << "-profile:v" << selProfile;
	if (rateCtrl == "LOSSLESS" || selTune == "lossless") { if (vcodec.startsWith("libvpx")) vEncArgs << "-lossless" << "1"; else vEncArgs << "-qp" << "0"; }
	else if (rateCtrl == "CBR" || rateCtrl == "VBR") vEncArgs << "-b:v" << QString("%1k").arg(recBitrate);
}
if (customFfmpegInput && !customFfmpegInput->text().trimmed().isEmpty()) {
	vEncArgs << QProcess::splitCommand(customFfmpegInput->text().trimmed());
}
args << "-filter_complex" << fc.join(";") << "-map" << "[vout]" << "-map" << "[aout]" << vEncArgs << "-c:a" << acodec << ((acodec == "flac" || acodec == "alac" || acodec.startsWith("pcm_")) ? QStringList() : QStringList{"-b:a", QString("%1k").arg(audBitrate)}) << "-strict" << "-2";
QString finalUsbTarget;
QString renderOutPath = lastExportPath;
if (lastExportPath.startsWith("/run/media/") || lastExportPath.startsWith("/media/")) {
        finalUsbTarget = lastExportPath;
        QString ext = QFileInfo(lastExportPath).suffix();
        renderOutPath = QString("%1/encodetron_stage_%2.%3").arg(QDir::tempPath(), QString::number(QDateTime::currentMSecsSinceEpoch()), ext.isEmpty() ? "mp4" : ext);
}
args << renderOutPath;
exportProc = new QProcess(this);
{ QProcessEnvironment env = QProcessEnvironment::systemEnvironment(); env.insert("LD_LIBRARY_PATH", QCoreApplication::applicationDirPath() + "/../lib:/opt/encodetron/lib:" + env.value("LD_LIBRARY_PATH")); env.remove("LD_PRELOAD"); exportProc->setProcessEnvironment(env); }
exportBtn->setEnabled(false);
stopBtn->setEnabled(true);
setRenderUiLocked(true);
progressBar->setValue(0);
connect(exportProc, &QProcess::readyReadStandardOutput, this, [this]() {
if (!exportProc)
return;
for (const QByteArray &line : exportProc->readAllStandardOutput().split('\n')) {
if (line.startsWith("out_time_us=")) {
int64_t us = line.mid(12).trimmed().toLongLong();
progressBar->setValue((int)std::clamp((us * 100) / expectedExportUs, (int64_t)0, (int64_t)99));
}
}
});
connect(exportProc, &QProcess::finished, this, [this, finalUsbTarget, renderOutPath, fc](int exitCode, QProcess::ExitStatus status) {
QString errText; { QFile lf("/tmp/encodetron_export.log"); if (lf.open(QIODevice::ReadOnly)) errText = QString::fromUtf8(lf.readAll()).trimmed(); } if (errText.isEmpty() && exportProc) errText = exportProc->errorString();
if (exportProc) {
exportProc->deleteLater();
exportProc = nullptr;
}
exportBtn->setEnabled(true);
stopBtn->setEnabled(false);
setRenderUiLocked(false);
if (!exportAborted && status == QProcess::NormalExit && exitCode == 0) {
progressBar->setValue(100);
if (!finalUsbTarget.isEmpty() && QFileInfo::exists(renderOutPath)) {
        qint64 sz = QFileInfo(renderOutPath).size();
        if (sz >= 4294967290LL) {
                statusLabel->setText(QString("⚠ File > 4GB (FAT32 limit), saved on SSD: %1").arg(renderOutPath));
        } else {
                QFile::remove(finalUsbTarget);
                if (QFile::copy(renderOutPath, finalUsbTarget)) {
                        QFile::remove(renderOutPath);
                        statusLabel->setText(QString("⚡ Exported to USB: %1").arg(finalUsbTarget));
                } else {
                        statusLabel->setText(QString("⚠ USB copy failed, saved on SSD: %1").arg(renderOutPath));
                }
        }
} else {
        statusLabel->setText(QString("⚡ Multi-Track Export complete! Saved: %1").arg(lastExportPath));
}
} else {
progressBar->setValue(0);
statusLabel->setText(exportAborted ? "Export aborted." : QString("Export error [FC=%1]: %2").arg(fc.join(";")).arg(errText));
}
exportAborted = false;
});
exportAborted = false;
exportProc->setProcessEnvironment(cleanToolEnv());
exportProc->setStandardErrorFile(QDir::tempPath() + "/encodetron_export.log");
connect(exportProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
		if (exportBtn) exportBtn->setEnabled(true);
		if (stopBtn) stopBtn->setEnabled(false);
		if (progressBar) progressBar->setValue(0);
		if (statusLabel) statusLabel->setText(QString("Export error: ffmpeg could not be started (%1)").arg(findEncodetronTool("ffmpeg")));
	});
	exportProc->start(findEncodetronTool("ffmpeg"), args);
}
void setRenderUiLocked(bool locked)
{
	/* Lock every interactive widget inside Video Studio except Stop */
	for (QWidget *w : findChildren<QWidget *>()) {
		if (!w || w == progressBar || w == statusLabel)
			continue;
		if (w == stopBtn) {
			w->setEnabled(locked);
			continue;
		}
		if (qobject_cast<QAbstractButton *>(w) ||
		    qobject_cast<QAbstractSpinBox *>(w) ||
		    qobject_cast<QComboBox *>(w) ||
		    qobject_cast<QLineEdit *>(w) ||
		    qobject_cast<QAbstractSlider *>(w) ||
		    qobject_cast<QAbstractItemView *>(w) ||
		    w == timelineBar) {
			w->setEnabled(!locked);
		}
	}
	/* Lock top bar buttons and main window menu bar except Back to Broadcast Studio Mode */
	if (QWidget *topWin = window()) {
		for (QAbstractButton *b : topWin->findChildren<QAbstractButton *>()) {
			if (!b) continue;
			if (b->text().contains("Back to Broadcast") || b->text().contains("Return to Video")) {
				b->setEnabled(true);
				if (b->text().contains("Back to Broadcast"))
					b->setText(locked ? "Stop & Go Back to Broadcast Studio Mode" : "← Back to Broadcast Studio Mode");
				continue;
			}
			if (b == stopBtn) continue;
			if (!isAncestorOf(b))
				b->setEnabled(!locked);
		}
		if (auto *mw = qobject_cast<QMainWindow *>(topWin)) {
			if (mw->menuBar()) {
				if (locked) {
					for (QAction *act : mw->menuBar()->actions())
						if (act) act->setEnabled(false);
				} else {
					for (QAction *act : mw->menuBar()->actions()) {
						if (!act || !act->menu()) continue;
						QString obj = act->menu()->objectName().toLower();
						QString ttl = act->text().remove(QChar('&')).trimmed().toLower();
						bool keep = (obj.contains("file") || obj.contains("profile") ||
							     obj.contains("tools") || obj.contains("help") ||
							     ttl == "file" || ttl == "datei" ||
							     ttl == "profile" || ttl == "profil" ||
							     ttl == "tools" || ttl == "werkzeuge" ||
							     ttl == "help" || ttl == "hilfe");
						act->setEnabled(keep);
					}
				}
			}
		}
	}
}

void abortFastOfflineExport()
{
if (exportProc) {
exportAborted = true;
exportProc->kill();
}
}
void onTick()
{
int64_t endMs = 0;
for (const auto &cl : clips)
endMs = std::max(endMs, cl.timelinePosMs + std::max<int64_t>(50, cl.endMs - cl.startMs));
if (timelinePlaying) {
timelinePlayMs += 30;
if (endMs > 0 && timelinePlayMs >= endMs) {
timelinePlayMs = endMs;
timelinePlaying = false;
}
}
if (!clips.isEmpty())
syncAllTracksAt(timelinePlayMs);
currentPlayheadMs = timelinePlayMs;
playPauseBtn->setText(timelinePlaying ? "⏸" : "▶");
timeLabel->setText(QString("%1 / %2").arg(fmtMs(timelinePlayMs), fmtMs(endMs)));
timelineBar->durationMs = endMs;
timelineBar->currentMs = timelinePlayMs;
timelineBar->update();
}
QComboBox *assetCombo = nullptr, *trackCombo = nullptr, *brightnessCombo = nullptr, *fadeCombo = nullptr, *transTypeCombo = nullptr, *transDirCombo = nullptr, *vCodecCombo = nullptr, *aCodecCombo = nullptr, *bitDepthCombo = nullptr, *pixFmtCombo = nullptr, *rateCtrlCombo = nullptr, *presetCombo = nullptr, *tuneCombo = nullptr, *profileCombo = nullptr;
bool canvasDraggingText = false;
	QPoint canvasDragStartGlobal;
	double canvasDragOrigX = 0.0;
	double canvasDragOrigY = 0.0;
	int canvasDragClipIdx = -1;
	QPushButton *recVoiceBtn = nullptr, *playPauseBtn = nullptr, *exportBtn = nullptr, *stopBtn = nullptr, *trackMuteBtn[6] = {};
QDoubleSpinBox *gainSpin = nullptr;
QLineEdit *textInput = nullptr, *customFfmpegInput = nullptr;
QFontComboBox *fontCombo = nullptr;
QSpinBox *fontSpin = nullptr, *rateValSpin = nullptr, *opacitySpin = nullptr;
QSlider *volSlider = nullptr;
QLabel *timeLabel = nullptr, *rangeLabel = nullptr, *vfxRangeLabel = nullptr, *statusLabel = nullptr, *volLabel = nullptr;
QListWidget *clipList = nullptr;
QProgressBar *progressBar = nullptr;
MultiTrackTimelineWidget *timelineBar = nullptr;
QTimer *pollTimer = nullptr;
QProcess *voiceRecProc = nullptr, *exportProc = nullptr;
	obs_scene_t *privateScene = nullptr;
	OBSSource privateDecks[6];
	QMap<QString, OBSSource> assetFilterHolders, clipFilterHolders;
	int lastMirroredClip[6] = {-1, -1, -1, -1, -1, -1};
	OBSSource privateTextSrc, privateText3dShadowSrc, privateText3dLayers[16];
QSpinBox *txtDepthSpin = nullptr;
	OBSQTDisplay *studioPreview = nullptr;
QString voiceRecPath, lastExportPath, activeProjectEtmPath;
int activeAssetIdx = -1, auxAssetIdx[6] = {-1, -1, -1, -1, -1, -1};
bool trackMuted[6] = {}, timelinePlaying = false, exportAborted = false;
int64_t inMs = 0, outMs = 0, vfxStartMs = -1, vfxEndMs = -1, timelinePlayMs = 0, currentPlayheadMs = 0, voiceRecAnchorMs = 0, voiceRecStartEpochMs = 0, expectedExportUs = 1;
QList<MediaAsset> assets;
QList<TimelineClip> clips;
	QList<QList<TimelineClip>> undoStack, redoStack;
	QStringList cachedVideoEncoders, cachedAudioEncoders, cachedPixFmts;
	QMap<QString, QStringList> encoderPixFmtCache;
	QPushButton *undoBtn = nullptr, *redoBtn = nullptr, *pasteBtn = nullptr;
	TimelineClip clipboardClip;
	bool hasClipboardClip = false, isAutoLoading = false, isSyncingClipUi = false;
};
} // namespace
OBSBasicControls::OBSBasicControls(OBSBasic *main) : QFrame(main), ui(new Ui::OBSBasicControls)
{
ui->setupUi(this);
ui->broadcastButton->hide();
ui->pauseRecordButton->hide();
ui->replayBufferButton->hide();
ui->saveReplayButton->hide();
connect(main, &OBSBasic::StreamingPreparing, this, &OBSBasicControls::StreamingPreparing);
connect(main, &OBSBasic::StreamingStarting, this, &OBSBasicControls::StreamingStarting);
connect(main, &OBSBasic::StreamingStarted, this, &OBSBasicControls::StreamingStarted);
connect(main, &OBSBasic::StreamingStopping, this, &OBSBasicControls::StreamingStopping);
connect(main, &OBSBasic::StreamingStopped, this, &OBSBasicControls::StreamingStopped);
connect(main, &OBSBasic::BroadcastStreamReady, this, &OBSBasicControls::BroadcastStreamReady);
connect(main, &OBSBasic::BroadcastStreamActive, this, &OBSBasicControls::BroadcastStreamActive);
connect(main, &OBSBasic::BroadcastStreamStarted, this, &OBSBasicControls::BroadcastStreamStarted);
connect(main, &OBSBasic::RecordingStarted, this, &OBSBasicControls::RecordingStarted);
connect(main, &OBSBasic::RecordingPaused, this, &OBSBasicControls::RecordingPaused);
connect(main, &OBSBasic::RecordingUnpaused, this, &OBSBasicControls::RecordingUnpaused);
connect(main, &OBSBasic::RecordingStopping, this, &OBSBasicControls::RecordingStopping);
connect(main, &OBSBasic::RecordingStopped, this, &OBSBasicControls::RecordingStopped);
connect(main, &OBSBasic::ReplayBufferStopping, this, &OBSBasicControls::ReplayBufferStopping);
connect(main, &OBSBasic::VirtualCamStarted, this, &OBSBasicControls::VirtualCamStarted);
connect(main, &OBSBasic::VirtualCamStopped, this, &OBSBasicControls::VirtualCamStopped);
connect(ui->streamButton, &QPushButton::clicked, this, &OBSBasicControls::StreamButtonClicked);
connect(ui->broadcastButton, &QPushButton::clicked, this, &OBSBasicControls::BroadcastButtonClicked);
connect(ui->recordButton, &QPushButton::clicked, this, &OBSBasicControls::RecordButtonClicked);
connect(ui->pauseRecordButton, &QPushButton::clicked, this, &OBSBasicControls::PauseRecordButtonClicked);
connect(ui->replayBufferButton, &QPushButton::clicked, this, &OBSBasicControls::ReplayBufferButtonClicked);
connect(ui->saveReplayButton, &QPushButton::clicked, this, &OBSBasicControls::SaveReplayBufferButtonClicked);
connect(ui->virtualCamButton, &QPushButton::clicked, this, &OBSBasicControls::VirtualCamButtonClicked);
connect(ui->virtualCamConfigButton, &QPushButton::clicked, this, &OBSBasicControls::VirtualCamConfigButtonClicked);
connect(ui->modeSwitch, &QPushButton::clicked, this, &OBSBasicControls::StudioModeButtonClicked);
connect(ui->settingsButton, &QPushButton::clicked, this, &OBSBasicControls::SettingsButtonClicked);
auto *studioBtn = new QPushButton("Video Studio", this);
auto streamOrRecBusy = std::make_shared<bool>(false);
auto applyStudioLock = [this, studioBtn, streamOrRecBusy]() {
	const bool busy = *streamOrRecBusy || obs_frontend_streaming_active() || obs_frontend_recording_active() || obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
	studioBtn->setEnabled(!busy);
	studioBtn->setToolTip(busy ? "Stop streaming/recording before opening Video Studio" : "");
};
connect(ui->streamButton, &QPushButton::pressed, this, [streamOrRecBusy, applyStudioLock]() { *streamOrRecBusy = true; applyStudioLock(); });
connect(ui->streamButton, &QPushButton::clicked, this, [streamOrRecBusy, applyStudioLock]() { *streamOrRecBusy = true; applyStudioLock(); });
connect(ui->recordButton, &QPushButton::pressed, this, [streamOrRecBusy, applyStudioLock]() { *streamOrRecBusy = true; applyStudioLock(); });
connect(ui->recordButton, &QPushButton::clicked, this, [streamOrRecBusy, applyStudioLock]() { *streamOrRecBusy = true; applyStudioLock(); });
studioBtn->setObjectName("videoStudioButton");
studioBtn->setCheckable(true);
studioBtn->setMinimumHeight(28);
if (auto *lay = ui->controlsFrame->layout())
	lay->addWidget(studioBtn);
{
	static bool cubeHooked = false;
	if (!cubeHooked) {
		cubeHooked = true;
		class Cube3dInputController : public QObject {
		public:
			bool dragging = false;
			QPoint lastPos;
			OBSSource findActiveCubeFilter()
			{
				struct Ctx { OBSSource found; } ctx{nullptr};
				auto enumFlt = [](obs_source_t *, obs_source_t *flt, void *p) {
					auto *c = static_cast<Ctx *>(p);
					if (!c->found && obs_source_enabled(flt) &&
					    strcmp(obs_source_get_id(flt), "encodetron_3d_cube_filter") == 0)
						c->found = flt;
				};
				if (OBSSourceAutoRelease curSc = obs_frontend_get_current_scene()) {
					obs_source_enum_filters(curSc, enumFlt, &ctx);
					if (ctx.found)
						return ctx.found;
				}
				obs_enum_scenes([](void *p, obs_source_t *s) -> bool {
					auto *c = static_cast<Ctx *>(p);
					if (!c->found && s)
						obs_source_enum_filters(s, [](obs_source_t *, obs_source_t *flt, void *pp) {
							auto *cc = static_cast<Ctx *>(pp);
							if (!cc->found && obs_source_enabled(flt) &&
							    strcmp(obs_source_get_id(flt), "encodetron_3d_cube_filter") == 0)
								cc->found = flt;
						}, c);
					return !c->found;
				}, &ctx);
				if (ctx.found)
					return ctx.found;
				obs_enum_sources([](void *p, obs_source_t *s) -> bool {
					auto *c = static_cast<Ctx *>(p);
					if (!c->found && s)
						obs_source_enum_filters(s, [](obs_source_t *, obs_source_t *flt, void *pp) {
							auto *cc = static_cast<Ctx *>(pp);
							if (!cc->found && obs_source_enabled(flt) &&
							    strcmp(obs_source_get_id(flt), "encodetron_3d_cube_filter") == 0)
								cc->found = flt;
						}, c);
					return !c->found;
				}, &ctx);
				return ctx.found;
			}
			bool eventFilter(QObject *obj, QEvent *ev) override
			{
				if (ev->type() == QEvent::ShortcutOverride || ev->type() == QEvent::KeyPress) {
					auto *ke = static_cast<QKeyEvent *>(ev);
					if (qobject_cast<QLineEdit *>(QApplication::focusWidget()) ||
					    qobject_cast<QTextEdit *>(QApplication::focusWidget()) ||
					    qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()) ||
				    qobject_cast<QAbstractSpinBox *>(QApplication::focusWidget()))
						return false;
					bool isKeypad = (ke->modifiers() & Qt::KeypadModifier) != 0;
					int k = ke->key();
#ifdef Q_OS_LINUX
					quint32 sc = ke->nativeScanCode();
					quint32 vk = ke->nativeVirtualKey();
#else
					quint32 sc = 0;
					quint32 vk = 0;
#endif
					int face = 0;
					double zoomDelta = 0.0;
					if (sc == 79 || vk == 0xff95 || vk == 0xffb7 || (isKeypad && (k == Qt::Key_7 || k == Qt::Key_Home))) face = 1;       // Front (Num 7)
					else if (sc == 85 || vk == 0xff98 || vk == 0xffb6 || (isKeypad && (k == Qt::Key_6 || k == Qt::Key_Right))) face = 2; // Rechts (Num 6)
					else if (sc == 87 || vk == 0xff9c || vk == 0xffb1 || (isKeypad && (k == Qt::Key_1 || k == Qt::Key_End))) face = 3;   // Hinten (Num 1)
					else if (sc == 83 || vk == 0xff96 || vk == 0xffb4 || (isKeypad && (k == Qt::Key_4 || k == Qt::Key_Left))) face = 4;  // Links (Num 4)
					else if (sc == 80 || vk == 0xff97 || vk == 0xffb8 || (isKeypad && (k == Qt::Key_8 || k == Qt::Key_Up))) face = 5;    // Oben (Num 8)
					else if (sc == 88 || vk == 0xff99 || vk == 0xffb2 || (isKeypad && (k == Qt::Key_2 || k == Qt::Key_Down))) face = 6;  // Unten (Num 2)
					else if (sc == 86 || vk == 0xffab || (isKeypad && k == Qt::Key_Plus)) zoomDelta = -0.15;
					else if (sc == 82 || vk == 0xffad || (isKeypad && k == Qt::Key_Minus)) zoomDelta = 0.15;

					if (face > 0 || std::abs(zoomDelta) > 0.001) {
						if (OBSSource flt = findActiveCubeFilter()) {
							if (ev->type() == QEvent::KeyPress) {
								if (face > 0) {
									static QTimer *npTimer = nullptr;
									static double tgtY = 0.0, tgtP = 0.0;
									if (face == 1) { tgtY = 0.0; tgtP = 0.0; }
									else if (face == 2) { tgtY = -90.0; tgtP = 0.0; }
									else if (face == 3) { tgtY = 180.0; tgtP = 0.0; }
									else if (face == 4) { tgtY = 90.0; tgtP = 0.0; }
									else if (face == 5) { tgtY = 0.0; tgtP = -90.0; }
									else if (face == 6) { tgtY = 0.0; tgtP = 90.0; }
									if (!npTimer) {
										npTimer = new QTimer(qApp);
										npTimer->setInterval(16);
										QObject::connect(npTimer, &QTimer::timeout, qApp, [this]() {
											OBSSource f2 = findActiveCubeFilter();
											if (!f2) { npTimer->stop(); return; }
											OBSDataAutoRelease st2 = obs_source_get_settings(f2);
											double cy = obs_data_get_double(st2, "yaw");
											double cp = obs_data_get_double(st2, "pitch");
											double dy = tgtY - cy;
											double dp = tgtP - cp;
											if (std::abs(dy) < 0.5 && std::abs(dp) < 0.5) {
												obs_data_set_double(st2, "yaw", tgtY);
												obs_data_set_double(st2, "pitch", tgtP);
												obs_source_update(f2, st2);
												npTimer->stop();
												return;
											}
											obs_data_set_double(st2, "yaw", cy + dy * 0.22);
											obs_data_set_double(st2, "pitch", cp + dp * 0.22);
											obs_source_update(f2, st2);
										});
									}
									npTimer->start();
								}
								if (std::abs(zoomDelta) > 0.001) {
									OBSDataAutoRelease st = obs_source_get_settings(flt);
									double cd = std::clamp(obs_data_get_double(st, "cam_dist") + zoomDelta, 1.4, 5.0);
									obs_data_set_double(st, "cam_dist", cd);
									obs_source_update(flt, st);
								}
							}
							ev->accept();
							return true;
						}
					}
				} else if (ev->type() == QEvent::MouseButtonPress) {
					auto *me = static_cast<QMouseEvent *>(ev);
					if (me->button() == Qt::MiddleButton ||
					    (me->button() == Qt::LeftButton && (me->modifiers() & Qt::AltModifier))) {
						if (findActiveCubeFilter()) {
							dragging = true;
							lastPos = me->globalPosition().toPoint();
							return true;
						}
					}
				} else if (ev->type() == QEvent::MouseMove && dragging) {
					auto *me = static_cast<QMouseEvent *>(ev);
					QPoint cur = me->globalPosition().toPoint();
					QPoint d = cur - lastPos;
					lastPos = cur;
					if (OBSSource flt = findActiveCubeFilter()) {
						OBSDataAutoRelease st = obs_source_get_settings(flt);
						double y = obs_data_get_double(st, "yaw") + d.x() * 0.45;
						double p = std::clamp(obs_data_get_double(st, "pitch") - d.y() * 0.45, -90.0, 90.0);
						while (y > 180.0) y -= 360.0;
						while (y < -180.0) y += 360.0;
						obs_data_set_double(st, "yaw", y);
						obs_data_set_double(st, "pitch", p);
						obs_source_update(flt, st);
						return true;
					}
				} else if (ev->type() == QEvent::MouseButtonRelease && dragging) {
					dragging = false;
					return true;
				} else if (ev->type() == QEvent::Wheel) {
					auto *we = static_cast<QWheelEvent *>(ev);
					if (we->modifiers() & Qt::AltModifier) {
						if (OBSSource flt = findActiveCubeFilter()) {
							OBSDataAutoRelease st = obs_source_get_settings(flt);
							double step = (we->angleDelta().y() > 0) ? -0.12 : 0.12;
							double cd = std::clamp(obs_data_get_double(st, "cam_dist") + step, 1.4, 5.0);
							obs_data_set_double(st, "cam_dist", cd);
							obs_source_update(flt, st);
							return true;
						}
					}
				}
				return QObject::eventFilter(obj, ev);
			}
		};
		qApp->installEventFilter(new Cube3dInputController());
	}
}
connect(studioBtn, &QPushButton::clicked, this, [this, main, studioBtn, streamOrRecBusy]() {
        static QScrollArea *studioScroll = nullptr;
        static QPointer<QWidget> studioBar;
        static EncodetronVideoStudioDialog *dlg = nullptr;
        static QList<QPointer<QDockWidget>> hiddenStudioDocks;
        static bool quitHooked = false;
        QMainWindow *mw = qobject_cast<QMainWindow *>(static_cast<QWidget *>(obs_frontend_get_main_window()));
        if (!mw)
                mw = qobject_cast<QMainWindow *>(window());
        if (!quitHooked && mw) {
                quitHooked = true;
                class StudioCloseRestorer : public QObject {
                public:
                        QList<QPointer<QDockWidget>> *docksPtr;
                        StudioCloseRestorer(QList<QPointer<QDockWidget>> *ptr, QObject *parent) : QObject(parent), docksPtr(ptr) {}
                        bool eventFilter(QObject *obj, QEvent *ev) override
                        {
                                if (ev->type() == QEvent::Close && docksPtr) {
                                        for (QDockWidget *d : *docksPtr) {
                                                if (d)
                                                        d->setVisible(true);
                                        }
                                        docksPtr->clear();
                                }
                                return QObject::eventFilter(obj, ev);
                        }
                };
                mw->installEventFilter(new StudioCloseRestorer(&hiddenStudioDocks, mw));
        }
        static QPointer<QDockWidget> studioDock;
        if (!studioScroll && mw) {
                auto *dock = new QDockWidget("Encodetron Video Studio", mw);
                dock->setObjectName("encodetronVideoStudioDock");
                dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
                dock->setAllowedAreas(Qt::BottomDockWidgetArea);
                auto *emptyTitle = new QWidget(dock);
                emptyTitle->setFixedHeight(0);
                dock->setTitleBarWidget(emptyTitle);
                studioDock = dock;
                auto *wrap = new QWidget(dock);
                auto *vbox = new QVBoxLayout(wrap);
                vbox->setContentsMargins(0, 0, 0, 0);
                vbox->setSpacing(2);

                studioBar = new QWidget(wrap);
                studioBar->setObjectName("encodetronStudioCompactBar");
                auto *barLay = new QHBoxLayout(studioBar);
                barLay->setContentsMargins(6, 2, 6, 2);
                barLay->setSpacing(8);
                auto *barSettingsBtn = new QPushButton("⚙ Settings", studioBar);
                barSettingsBtn->setMaximumHeight(24);
                connect(barSettingsBtn, &QPushButton::clicked, this, &OBSBasicControls::SettingsButtonClicked);

                auto *barBackBtn = new QPushButton("← Back to Broadcast Studio Mode", studioBar);
                barBackBtn->setMaximumHeight(24);
                barBackBtn->setStyleSheet("font-weight: bold;");
                connect(barBackBtn, &QPushButton::clicked, studioBtn, &QPushButton::click);

                auto *barRecBtn = new QPushButton("⏺ Record in Broadcast Studio Mode", studioBar);
                barRecBtn->setMaximumHeight(24);
                barRecBtn->setStyleSheet("font-weight: bold;");
                barRecBtn->setToolTip("Switch to Encodetron Recording view (Streaming locked) and auto-import clip when recording stops");

                connect(barRecBtn, &QPushButton::clicked, this, [this, studioBtn]() {
                        /* Ensure configured recording directory exists & is writable; fallback to ~/Videos */
                        if (config_t *cfg = obs_frontend_get_profile_config()) {
                                const char *mode = config_get_string(cfg, "Output", "Mode");
                                bool isAdv = (mode && strcmp(mode, "Advanced") == 0);
                                const char *sec = isAdv ? "AdvOut" : "SimpleOutput";
                                const char *key = isAdv ? "RecFilePath" : "FilePath";
                                const char *fp = config_get_string(cfg, sec, key);
                                QString recDir = (fp && *fp) ? QString::fromUtf8(fp) : QString();
                                if (recDir.isEmpty() || !QDir().mkpath(recDir) || !QFileInfo(recDir).isWritable()) {
                                        QString fallback = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
                                        if (fallback.isEmpty())
                                                fallback = QDir::homePath() + "/Videos";
                                        QDir().mkpath(fallback);
                                        config_set_string(cfg, sec, key, fallback.toUtf8().constData());
                                        config_save_safe(cfg, "tmp", nullptr);
                                }
                        }

                        /* Switch back to OBS Studio view via existing studioBtn toggle */
                        if (studioBtn->isChecked())
                                studioBtn->click();

                        /* Lock Streaming & VirtualCam while in Broadcaster Capture Mode */
                        ui->streamButton->setEnabled(false);
                        ui->broadcastButton->setEnabled(false);
                        ui->virtualCamButton->setEnabled(false);
                        studioBtn->setEnabled(true);
                        studioBtn->setText("🎬 Stop & Return to Video Studio");
                        setClasses(studioBtn, "state-active");
                });

                barLay->addWidget(barSettingsBtn);
                barLay->addWidget(barRecBtn);
                barLay->addStretch(1);
                barLay->addWidget(barBackBtn);
                class StudioResizeHandle : public QWidget {
                public:
                        QScrollArea *target = nullptr;
                        QWidget *winRef = nullptr;
                        bool dragging = false;
                        int startGlobalY = 0;
                        int startH = 380;
                        explicit StudioResizeHandle(QWidget *parent = nullptr) : QWidget(parent)
                        {
                                setFixedHeight(7);
                                setCursor(Qt::SizeVerCursor);
                                setToolTip("Drag up or down to resize Video Studio height");
                                setStyleSheet("background-color: #2f3542; border-top: 1px solid #57606f; border-bottom: 1px solid #1e272e;");
                        }
                protected:
                        void paintEvent(QPaintEvent *) override
                        {
                                QPainter p(this);
                                p.fillRect(rect(), QColor(45, 51, 63));
                                p.setPen(QColor(135, 148, 170));
                                int cx = width() / 2;
                                p.drawLine(cx - 24, 2, cx + 24, 2);
                                p.drawLine(cx - 24, 4, cx + 24, 4);
                        }
                        void mousePressEvent(QMouseEvent *e) override
                        {
                                if (e->button() == Qt::LeftButton && target) {
                                        dragging = true;
                                        startGlobalY = (int)e->globalPosition().y();
                                        startH = target->height();
                                        e->accept();
                                }
                        }
                        void mouseMoveEvent(QMouseEvent *e) override
                        {
                                if (dragging && target) {
                                        int dy = startGlobalY - (int)e->globalPosition().y();
                                        int maxH = winRef ? std::max(260, (winRef->height() * 82) / 100) : 900;
                                        int newH = std::clamp(startH + dy, 200, maxH);
                                        target->setFixedHeight(newH);
                                        e->accept();
                                }
                        }
                        void mouseReleaseEvent(QMouseEvent *e) override
                        {
                                if (dragging) {
                                        dragging = false;
                                        if (target) {
                                                if (config_t *cfg = obs_frontend_get_profile_config()) {
                                                        config_set_int(cfg, "EncodetronVideoStudio", "panelHeight", target->height());
                                                        config_save_safe(cfg, "tmp", nullptr);
                                                }
                                        }
                                        e->accept();
                                }
                        }
                };

                auto *resizeHandle = new StudioResizeHandle(wrap);
                resizeHandle->winRef = mw;
                resizeHandle->setVisible(false);
                vbox->addWidget(resizeHandle);

                studioBar->setVisible(false);
                vbox->addWidget(studioBar);

                studioScroll = new QScrollArea(wrap);
                studioScroll->setWidgetResizable(true);
                studioScroll->setFrameShape(QFrame::NoFrame);
                dlg = new EncodetronVideoStudioDialog(studioScroll);
                studioScroll->setWidget(dlg);
                int savedH = 380;
                if (config_t *cfg = obs_frontend_get_profile_config()) {
                        int h = (int)config_get_int(cfg, "EncodetronVideoStudio", "panelHeight");
                        if (h >= 200 && h <= 1400) savedH = h;
                }
                studioScroll->setMinimumHeight(180);
                studioScroll->setMaximumHeight(QWIDGETSIZE_MAX);
                studioScroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                resizeHandle->setVisible(false);
                studioScroll->setVisible(false);
                vbox->addWidget(studioScroll, 1);

                dock->setWidget(wrap);
                dock->setVisible(false);
                mw->addDockWidget(Qt::BottomDockWidgetArea, dock);
                mw->resizeDocks({dock}, {savedH}, Qt::Vertical);
        }
        if (studioScroll) {
                static bool wasBroadcastVis = false, wasReplayVis = false, wasSaveReplayVis = false, wasVcamVis = false, wasVcamCfgVis = false;
                bool nextVis = !studioScroll->isVisible();
                if (nextVis) {
                        if (studioBtn->text().contains("Stop & Return")) {
                                auto finishReturn = [this, studioBtn, streamOrRecBusy]() {
                                        *streamOrRecBusy = false;
                                        ui->recordButton->setChecked(false);
                                        ui->recordButton->setEnabled(true);
                                        ui->streamButton->setEnabled(true);
                                        ui->broadcastButton->setEnabled(true);
                                        ui->virtualCamButton->setEnabled(true);
                                        studioBtn->setEnabled(true);
                                        studioBtn->setChecked(false);
                                        studioBtn->setText("← Back to Broadcast Studio Mode");
                                        studioBtn->click();
                                        QTimer::singleShot(400, this, [this]() {
                                                char *lastRec = obs_frontend_get_last_recording();
                                                if (lastRec && *lastRec) {
                                                        QString recPath = QString::fromUtf8(lastRec);
                                                        bfree(lastRec);
                                                        if (QFileInfo::exists(recPath) && dlg && dlg->timelineBar && dlg->timelineBar->onFilesDropped) {
                                                                dlg->timelineBar->onFilesDropped(QStringList{recPath}, 0, dlg->currentTimelinePos());
                                                        }
                                                } else if (lastRec) {
                                                        bfree(lastRec);
                                                }
                                        });
                                };

                                if (obs_frontend_recording_active()) {
                                        obs_frontend_recording_stop();
                                        auto *stopWait = new QTimer(this);
                                        stopWait->setInterval(250);
                                        connect(stopWait, &QTimer::timeout, this, [stopWait, finishReturn]() {
                                                if (!obs_frontend_recording_active()) {
                                                        stopWait->stop();
                                                        stopWait->deleteLater();
                                                        finishReturn();
                                                }
                                        });
                                        stopWait->start();
                                } else {
                                        finishReturn();
                                }
                                return;
                        }
                        bool anyActive = obs_frontend_streaming_active() || obs_frontend_recording_active() || obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
                        if (!anyActive) {
                                *streamOrRecBusy = false;
                                ui->streamButton->setChecked(false);
                                ui->recordButton->setChecked(false);
                                studioBtn->setEnabled(true);
                        }
                        if (anyActive || ui->streamButton->isChecked() || ui->recordButton->isChecked()) {
                                studioBtn->setChecked(false);
                                QMessageBox::warning(this, "Video Studio", "Stop active streaming, recording, replay buffer, or virtual camera before opening Video Studio.");
                                return;
                        }
                        *streamOrRecBusy = false;
                        ui->streamButton->setEnabled(true);
                        ui->broadcastButton->setEnabled(true);
                        ui->virtualCamButton->setEnabled(true);
                        OBSBasic *basicMain = main ? main : (OBSBasic::Get() ? OBSBasic::Get() : qobject_cast<OBSBasic *>(mw));
                        if (basicMain) {
                                QMessageBox mixBox(mw ? static_cast<QWidget *>(mw) : static_cast<QWidget *>(this));
                                mixBox.setWindowTitle("Video Studio — Mix-Modus (BT.2020 P416)");
                                mixBox.setText("<b>Welchen Video-Mix möchtest du im Video Studio erstellen?</b>");
                                mixBox.setInformativeText("Alle Clips werden automatisch in den gewählten P416 BT.2020-Arbeitsraum konvertiert.");
                                QPushButton *sdrMixBtn = mixBox.addButton("🎬 SDR 10-Bit Mix (BT.2020 P416)", QMessageBox::AcceptRole);
                                QPushButton *hdrMixBtn = mixBox.addButton("☀ HDR 10-Bit Mix (Rec. 2100 PQ / BT.2020 P416)", QMessageBox::ActionRole);
                                QPushButton *expertBtn = mixBox.addButton("⚙ Expert Mode (No Conversion)", QMessageBox::ActionRole);
                                QPushButton *cancelMixBtn = mixBox.addButton(QMessageBox::Cancel);
                                (void)sdrMixBtn;
                                mixBox.setDefaultButton(hdrMixBtn);
                                mixBox.exec();
                                if (mixBox.clickedButton() == cancelMixBtn) {
                                        studioBtn->setChecked(false);
                                        return;
                                }
                                const bool isExpertMode = (mixBox.clickedButton() == expertBtn);
                                if (qApp)
                                        qApp->setProperty("encodetronStudioExpertNoConvert", isExpertMode);
                                if (!isExpertMode) {
                                        const bool wantHdrMix = (mixBox.clickedButton() == hdrMixBtn);
                                        config_set_string(basicMain->Config(), "Video", "ColorFormat", "P416");
                                        config_set_string(basicMain->Config(), "Video", "RenderPrecision", "16");
                                        config_set_string(basicMain->Config(), "Video", "ColorSpace", wantHdrMix ? "2100PQ" : "2020");
                                        config_set_string(basicMain->Config(), "Video", "DynamicRange", wantHdrMix ? "HDR" : "SDR");
                                        config_save_safe(basicMain->Config(), "tmp", nullptr);
                                        basicMain->ResetVideo();
                                        encodetronStudioLog(wantHdrMix ? "Selected HDR 10-Bit Mix (Rec. 2100 PQ / BT.2020 P416)" : "Selected SDR 10-Bit Mix (BT.2020 P416)");
                                } else {
                                        encodetronStudioLog("Selected Expert Mode (No Conversion)");
                                }
                        }
                        if (main)
                                main->EnableOutputs(true);
                        ui->recordButton->setEnabled(true);
                        hiddenStudioDocks.clear();
                        QList<QWidget *> roots;
                        if (mw)
                                roots.append(mw);
                        for (QWidget *tl : QApplication::topLevelWidgets()) {
                                if (tl && !roots.contains(tl))
                                        roots.append(tl);
                        }
                        for (QWidget *r : roots) {
                                for (QDockWidget *d : r->findChildren<QDockWidget *>()) {
                                        if (d && d != studioDock && d->isVisible() && !hiddenStudioDocks.contains(d)) {
                                                hiddenStudioDocks.append(d);
                                                d->hide();
                                        }
                                }
                        }
                        wasBroadcastVis = ui->broadcastButton->isVisible();
                        wasReplayVis = ui->replayBufferButton->isVisible();
                        wasSaveReplayVis = ui->saveReplayButton->isVisible();
                        wasVcamVis = ui->virtualCamButton->isVisible();
                        wasVcamCfgVis = ui->virtualCamConfigButton->isVisible();
                        if (studioDock) studioDock->setVisible(true);
                        if (studioBar)
                                studioBar->setVisible(true);
                        studioScroll->setVisible(true);
                        studioBtn->setChecked(true);
                        studioBtn->setText("← Back to Broadcast Studio Mode");
                        setClasses(studioBtn, "state-active");
                        ui->streamButton->setVisible(false);
                        ui->broadcastButton->setVisible(false);
                        ui->recordButton->setVisible(false);
                        ui->pauseRecordButton->setVisible(false);
                        ui->replayBufferButton->setVisible(false);
                        ui->saveReplayButton->setVisible(false);
                        ui->virtualCamButton->setVisible(false);
                        ui->virtualCamConfigButton->setVisible(false);
                        ui->modeSwitch->setVisible(false);
                        if (mw && mw->menuBar()) {
                                for (QAction *act : mw->menuBar()->actions()) {
                                        if (!act || !act->menu()) continue;
                                        QString obj = act->menu()->objectName().toLower();
                                        QString ttl = act->text().remove(QChar('&')).trimmed().toLower();
                                        bool keep = (obj.contains("file") || obj.contains("profile") ||
                                                     obj.contains("tools") || obj.contains("help") ||
                                                     ttl == "file" || ttl == "datei" ||
                                                     ttl == "profile" || ttl == "profil" ||
                                                     ttl == "tools" || ttl == "werkzeuge" ||
                                                     ttl == "help" || ttl == "hilfe");
                                        act->setEnabled(keep);
                                }
                        }
                        if (dlg) {
                                encodetronStudioLog("Video Studio opened");
                                dlg->isStudioOpen = true;
                                if (!dlg->hasInitialReloaded) {
                                        dlg->hasInitialReloaded = true;
                                        dlg->autoReloadLatestProject();
                                }
                                dlg->syncAllTracksAt(dlg->currentTimelinePos());
                                dlg->switchToStudioScene();
                        }
                } else {
                        if (dlg) {
                                if (dlg->stopBtn && dlg->stopBtn->isEnabled()) {
                                        encodetronStudioLog("Stopping active export before returning to Broadcast Mode");
                                        dlg->stopBtn->click();
                                        QApplication::processEvents();
                                }
                                encodetronStudioLog("Video Studio closed");
                                dlg->unloadPrivateStudio();
                        }
                        if (main)
                                main->EnableOutputs(true);
                        ui->streamButton->setEnabled(true);
                        ui->recordButton->setEnabled(true);
                        ui->replayBufferButton->setEnabled(true);
                        ui->virtualCamButton->setEnabled(true);
                        if (studioDock) studioDock->setVisible(false);
                        if (studioBar)
                                studioBar->setVisible(false);
                        studioScroll->setVisible(false);
                        studioBtn->setChecked(false);
                        studioBtn->setText("Video Studio");
                        setClasses(studioBtn, "");
                        for (QDockWidget *d : hiddenStudioDocks) {
                                if (d)
                                        d->setVisible(true);
                        }
                        hiddenStudioDocks.clear();
                        ui->streamButton->setVisible(true);
                        ui->broadcastButton->setVisible(wasBroadcastVis);
                        ui->recordButton->setVisible(true);
                        ui->replayBufferButton->setVisible(wasReplayVis);
                        ui->saveReplayButton->setVisible(wasSaveReplayVis);
                        ui->virtualCamButton->setVisible(wasVcamVis);
                        ui->virtualCamConfigButton->setVisible(wasVcamCfgVis);
                        ui->modeSwitch->setVisible(true);
                        if (mw && mw->menuBar()) {
                                for (QAction *act : mw->menuBar()->actions()) {
                                        if (act) act->setEnabled(true);
                                }
                        }
                }
        }
});
struct EncodetronStartupModeCtx {
	QPointer<OBSBasicControls> self;
	QPointer<QPushButton> studioBtn;
};
auto *startupCtx = new EncodetronStartupModeCtx{this, studioBtn};
obs_frontend_add_event_callback(
	[](enum obs_frontend_event event, void *param) {
		if (event != OBS_FRONTEND_EVENT_FINISHED_LOADING)
			return;
		auto *ctx = static_cast<EncodetronStartupModeCtx *>(param);
		if (!ctx)
			return;
		QPointer<OBSBasicControls> self = ctx->self;
		QPointer<QPushButton> studioBtn = ctx->studioBtn;
		delete ctx;
		if (!self)
			return;
		QTimer *waitVis = new QTimer(self);
		waitVis->setInterval(120);
		QObject::connect(waitVis, &QTimer::timeout, self, [waitVis, self, studioBtn]() {
			if (!self) {
				waitVis->stop();
				waitVis->deleteLater();
				return;
			}
			QMainWindow *mw = qobject_cast<QMainWindow *>(static_cast<QWidget *>(obs_frontend_get_main_window()));
			if (!mw)
				mw = qobject_cast<QMainWindow *>(self->window());
			if (!mw || !mw->isVisible())
				return;
			waitVis->stop();
			waitVis->deleteLater();
			QTimer::singleShot(180, self, [self, mw, studioBtn]() {
				if (!self)
					return;
				if (mw) {
					mw->raise();
					mw->activateWindow();
					for (QDockWidget *d : mw->findChildren<QDockWidget *>()) {
						if (d && !d->isFloating())
							d->setVisible(true);
					}
				}
				QMessageBox msg(mw ? static_cast<QWidget *>(mw) : static_cast<QWidget *>(self));
				msg.setWindowTitle("Encodetron — Startup Mode");
				msg.setText("<b>Choose startup mode:</b>");
				msg.setInformativeText("Start in Broadcast Mode (Encodetron) or Video Editor Mode (Video Studio)?");
				QPushButton *bcastBtn = msg.addButton("📡 Broadcast Mode", QMessageBox::AcceptRole);
				QPushButton *editBtn = msg.addButton("🎬 Video Editor Mode", QMessageBox::ActionRole);
				msg.setDefaultButton(bcastBtn);
				msg.exec();
				if (msg.clickedButton() == editBtn && studioBtn && !studioBtn->isChecked()) {
					QTimer::singleShot(0, self, [studioBtn]() {
						if (studioBtn && !studioBtn->isChecked())
							studioBtn->click();
					});
				}
			});
		});
		waitVis->start();
	},
	startupCtx);

auto onOutputBusy = [this, main, streamOrRecBusy, applyStudioLock]() {
	*streamOrRecBusy = true;
	applyStudioLock();
	if (!ui->streamButton->isVisible() || !ui->recordButton->isVisible()) {
		if (main) {
			main->StopStreaming();
			main->StopRecording();
		}
	}
};
auto onOutputStopped = [streamOrRecBusy, applyStudioLock]() {
	*streamOrRecBusy = obs_frontend_streaming_active() || obs_frontend_recording_active() || obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
	applyStudioLock();
};
connect(main, &OBSBasic::StreamingPreparing, this, onOutputBusy);
connect(main, &OBSBasic::StreamingStarting, this, onOutputBusy);
connect(main, &OBSBasic::StreamingStarted, this, onOutputBusy);
connect(main, &OBSBasic::StreamingStopped, this, onOutputStopped);
connect(main, &OBSBasic::RecordingStarted, this, onOutputBusy);
connect(main, &OBSBasic::RecordingStopped, this, onOutputStopped);
connect(main, &OBSBasic::ReplayBufferStopping, this, onOutputStopped);
connect(main, &OBSBasic::VirtualCamStarted, this, onOutputBusy);
connect(main, &OBSBasic::VirtualCamStopped, this, onOutputStopped);
QTimer::singleShot(0, this, [this]() {
	QMainWindow *mw = qobject_cast<QMainWindow *>(window());
	if (!mw)
		mw = qobject_cast<QMainWindow *>(static_cast<QWidget *>(obs_frontend_get_main_window()));
	if (!mw)
		return;
	if (QMenu *logMenu = mw->findChild<QMenu *>("menuLogFiles")) {
		bool exists = false;
		for (QAction *a : logMenu->actions()) {
			if (a->objectName() == "actionVideoStudioLogs")
				exists = true;
		}
		if (!exists) {
			logMenu->addSeparator();
			QAction *obsAct = logMenu->addAction("Encodetron Log Viewer");
			obsAct->setObjectName("actionObsLogViewer");
			connect(obsAct, &QAction::triggered, mw, [mw]() { openEncodetronObsLogViewerDialog(mw); });
			QAction *act = logMenu->addAction("Video Studio Logs");
			act->setObjectName("actionVideoStudioLogs");
			connect(act, &QAction::triggered, mw, [mw]() { openEncodetronVideoStudioLogsDialog(mw); });
		}
	}
	if (QMenu *toolsMenu = mw->findChild<QMenu *>("menuTools")) {
		QMenu *toolsLogsMenu = nullptr;
		for (QAction *a : toolsMenu->actions()) {
			if (a->menu() && (a->objectName() == "menuToolsLogs" || a->text().remove('&').contains("Log", Qt::CaseInsensitive) || a->text().remove('&').contains("Protokoll", Qt::CaseInsensitive))) {
				toolsLogsMenu = a->menu();
				break;
			}
		}
		if (!toolsLogsMenu) {
			toolsMenu->addSeparator();
			toolsLogsMenu = toolsMenu->addMenu("Logs");
			toolsLogsMenu->setObjectName("menuToolsLogs");
		}
		bool exists = false;
		for (QAction *a : toolsLogsMenu->actions()) {
			if (a->objectName() == "actionToolsVideoStudioLogs")
				exists = true;
		}
		if (!exists) {
			QAction *obsToolsAct = toolsLogsMenu->addAction("Encodetron Log Viewer");
			obsToolsAct->setObjectName("actionToolsObsLogViewer");
			connect(obsToolsAct, &QAction::triggered, mw, [mw]() { openEncodetronObsLogViewerDialog(mw); });
			QAction *act = toolsLogsMenu->addAction("Video Studio Logs");
			act->setObjectName("actionToolsVideoStudioLogs");
			connect(act, &QAction::triggered, mw, [mw]() { openEncodetronVideoStudioLogsDialog(mw); });
		}
	}
});
}
void OBSBasicControls::StreamingPreparing()
{
ui->streamButton->setEnabled(false);
ui->streamButton->setText(QTStr("Basic.Main.PreparingStream"));
}
void OBSBasicControls::StreamingStarting(bool broadcastAutoStart)
{
ui->streamButton->setText(QTStr("Basic.Main.Connecting"));
if (!broadcastAutoStart)
ui->broadcastButton->setEnabled(false);
}
void OBSBasicControls::StreamingStarted(bool withDelay)
{
setClasses(ui->streamButton, "state-active");
ui->streamButton->setText(withDelay ? QTStr("Basic.Main.StopStreaming") : QTStr("Basic.Main.StopStreaming"));
ui->streamButton->setEnabled(true);
}
void OBSBasicControls::StreamingStopping()
{
ui->streamButton->setText(QTStr("Basic.Main.StoppingStreaming"));
}
void OBSBasicControls::StreamingStopped(bool)
{
setClasses(ui->streamButton, "");
ui->streamButton->setText(QTStr("Basic.Main.StartStreaming"));
ui->streamButton->setEnabled(true);
}
void OBSBasicControls::BroadcastStreamReady(bool ready)
{
ui->broadcastButton->setEnabled(ready);
}
void OBSBasicControls::BroadcastStreamActive()
{
setClasses(ui->broadcastButton, "state-active");
}
void OBSBasicControls::BroadcastStreamStarted(bool autoStop)
{
if (autoStop)
ui->streamButton->setEnabled(false);
}
void OBSBasicControls::RecordingStarted(bool pausable)
{
setClasses(ui->recordButton, "state-active");
ui->recordButton->setText(QTStr("Basic.Main.StopRecording"));
if (pausable) {
ui->pauseRecordButton->setVisible(true);
RecordingUnpaused();
}
}
void OBSBasicControls::RecordingPaused()
{
QString text = QTStr("Basic.Main.UnpauseRecording");
setClasses(ui->pauseRecordButton, "icon-media-pause state-active");
ui->pauseRecordButton->setAccessibleName(text);
ui->pauseRecordButton->setToolTip(text);
ui->saveReplayButton->setEnabled(false);
}
void OBSBasicControls::RecordingUnpaused()
{
QString text = QTStr("Basic.Main.PauseRecording");
setClasses(ui->pauseRecordButton, "icon-media-pause");
ui->pauseRecordButton->setAccessibleName(text);
ui->pauseRecordButton->setToolTip(text);
ui->saveReplayButton->setEnabled(true);
}
void OBSBasicControls::RecordingStopping()
{
ui->recordButton->setText(QTStr("Basic.Main.StoppingRecording"));
}
void OBSBasicControls::RecordingStopped()
{
setClasses(ui->recordButton, "");
ui->recordButton->setText(QTStr("Basic.Main.StartRecording"));
ui->pauseRecordButton->setVisible(false);
}
void OBSBasicControls::ReplayBufferStarted()
{
setClasses(ui->replayBufferButton, "state-active");
ui->replayBufferButton->setText(QTStr("Basic.Main.StopReplayBuffer"));
ui->saveReplayButton->setVisible(true);
}
void OBSBasicControls::ReplayBufferStopping()
{
ui->replayBufferButton->setText(QTStr("Basic.Main.StoppingReplayBuffer"));
}
void OBSBasicControls::ReplayBufferStopped()
{
setClasses(ui->replayBufferButton, "");
ui->replayBufferButton->setText(QTStr("Basic.Main.StartReplayBuffer"));
ui->saveReplayButton->setVisible(false);
}
void OBSBasicControls::VirtualCamStarted()
{
setClasses(ui->virtualCamButton, "state-active");
ui->virtualCamButton->setText(QTStr("Basic.Main.StopVirtualCam"));
}
void OBSBasicControls::VirtualCamStopped()
{
setClasses(ui->virtualCamButton, "");
ui->virtualCamButton->setText(QTStr("Basic.Main.StartVirtualCam"));
}
void OBSBasicControls::UpdateStudioModeState(bool enabled)
{
setClasses(ui->modeSwitch, enabled ? "state-active" : "");
}
void OBSBasicControls::EnableBroadcastFlow(bool enabled)
{
ui->broadcastButton->setVisible(enabled);
ui->broadcastButton->setEnabled(enabled);
ui->broadcastButton->setText(QTStr("Basic.Main.SetupBroadcast"));
}
void OBSBasicControls::EnableReplayBufferButtons(bool enabled)
{
ui->replayBufferButton->setVisible(enabled);
}
void OBSBasicControls::EnableVirtualCamButtons()
{
ui->virtualCamButton->setVisible(true);
ui->virtualCamConfigButton->setVisible(true);
}
