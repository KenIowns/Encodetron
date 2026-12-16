#include "EncodetronRoiEditor.hpp"
#include <obs.h>
#include <obs-frontend-api.h>
#include <graphics/graphics.h>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QPainter>
#include <QMouseEvent>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <cstring>

static QString GetRoiConfigPath()
{
	QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
	QDir().mkpath(dir);
	return dir + "/encodetron_roi_regions.json";
}

static QVector<EncodetronRoiRegion> LoadStoredRegions()
{
	QVector<EncodetronRoiRegion> out;
	QFile f(GetRoiConfigPath());
	if (!f.open(QIODevice::ReadOnly))
		return out;
	QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isArray())
		return out;
	QJsonArray arr = doc.array();
	for (const QJsonValue &v : arr) {
		QJsonObject o = v.toObject();
		EncodetronRoiRegion r;
		r.name = o.value("name").toString("Region");
		r.normRect = QRectF(o.value("x").toDouble(), o.value("y").toDouble(),
		                    o.value("w").toDouble(), o.value("h").toDouble()).normalized();
		r.bitratePct = std::clamp(o.value("pct").toInt(100), 0, 200);
		if (r.normRect.width() > 0.01 && r.normRect.height() > 0.01)
			out.push_back(r);
	}
	return out;
}

static void SaveStoredRegions(const QVector<EncodetronRoiRegion> &regions)
{
	QJsonArray arr;
	for (const auto &r : regions) {
		QJsonObject o;
		o["name"] = r.name;
		o["x"] = r.normRect.x();
		o["y"] = r.normRect.y();
		o["w"] = r.normRect.width();
		o["h"] = r.normRect.height();
		o["pct"] = r.bitratePct;
		arr.append(o);
	}
	QFile f(GetRoiConfigPath());
	if (f.open(QIODevice::WriteOnly))
		f.write(QJsonDocument(arr).toJson());
}

void EncodetronRoiDialog::ApplySavedRegionsToEncoders()
{
	struct obs_video_info ovi;
	if (!obs_get_video_info(&ovi) || ovi.base_width < 16 || ovi.base_height < 16)
		return;
	QVector<EncodetronRoiRegion> regs = LoadStoredRegions();
	std::sort(regs.begin(), regs.end(), [](const EncodetronRoiRegion &a, const EncodetronRoiRegion &b) {
		return a.bitratePct > b.bitratePct;
	});
	struct Ctx { QVector<obs_encoder_roi> rois; } ctx;
	for (const auto &r : regs) {
		obs_encoder_roi roi = {};
		roi.left = (uint32_t)std::clamp(r.normRect.left() * ovi.base_width, 0.0, (double)ovi.base_width);
		roi.top = (uint32_t)std::clamp(r.normRect.top() * ovi.base_height, 0.0, (double)ovi.base_height);
		roi.right = (uint32_t)std::clamp(r.normRect.right() * ovi.base_width, 0.0, (double)ovi.base_width);
		roi.bottom = (uint32_t)std::clamp(r.normRect.bottom() * ovi.base_height, 0.0, (double)ovi.base_height);
		roi.priority = std::clamp(((float)r.bitratePct - 100.0f) / 100.0f, -1.0f, 1.0f);
		if (roi.right - roi.left >= 16 && roi.bottom - roi.top >= 16)
			ctx.rois.push_back(roi);
	}
	obs_enum_encoders([](void *param, obs_encoder_t *encoder) -> bool {
		Ctx *c = static_cast<Ctx *>(param);
		if (!encoder || obs_encoder_get_type(encoder) != OBS_ENCODER_VIDEO)
			return true;
		if (!(obs_encoder_get_caps(encoder) & OBS_ENCODER_CAP_ROI))
			return true;
		obs_encoder_clear_roi(encoder);
		for (const auto &roi : c->rois)
			obs_encoder_add_roi(encoder, &roi);
		return true;
	}, &ctx);
}

EncodetronRoiCanvas::EncodetronRoiCanvas(QWidget *parent) : QWidget(parent)
{
	setMinimumSize(640, 360);
	setMouseTracking(true);
	refreshScreenshot();
}

void EncodetronRoiCanvas::setRegions(QVector<EncodetronRoiRegion> *regions, int *selectedIdx)
{
	m_regions = regions;
	m_selected = selectedIdx;
}

void EncodetronRoiCanvas::refreshScreenshot()
{
	struct obs_video_info ovi;
	uint32_t cw = 1920, ch = 1080;
	if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
		cw = ovi.base_width;
		ch = ovi.base_height;
	}
	m_aspect = (double)cw / (double)ch;
	uint32_t iw = 640;
	uint32_t ih = (uint32_t)std::max(180.0, std::round((double)iw / m_aspect));

	bool captured = false;
	obs_source_t *sceneSrc = obs_get_output_source(0);
	if (sceneSrc) {
		obs_enter_graphics();
		gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		gs_stagesurf_t *ss = gs_stagesurface_create(iw, ih, GS_RGBA);
		if (tr && ss && gs_texrender_begin(tr, iw, ih)) {
			struct vec4 cc;
			vec4_zero(&cc);
			gs_clear(GS_CLEAR_COLOR, &cc, 0.0f, 0);
			gs_ortho(0.0f, (float)cw, 0.0f, (float)ch, -100.0f, 100.0f);
			obs_source_video_render(sceneSrc);
			gs_texrender_end(tr);
			gs_stage_texture(ss, gs_texrender_get_texture(tr));
			uint8_t *data = nullptr;
			uint32_t ls = 0;
			if (gs_stagesurface_map(ss, &data, &ls)) {
				QImage img((int)iw, (int)ih, QImage::Format_RGBA8888);
				for (uint32_t y = 0; y < ih; ++y)
					std::memcpy(img.scanLine((int)y), data + y * ls, iw * 4);
				gs_stagesurface_unmap(ss);
				m_bgImage = img;
				captured = true;
			}
		}
		if (ss) gs_stagesurface_destroy(ss);
		if (tr) gs_texrender_destroy(tr);
		obs_leave_graphics();
		obs_source_release(sceneSrc);
	}
	if (!captured) {
		QImage img((int)iw, (int)ih, QImage::Format_RGB32);
		img.fill(QColor(26, 29, 36));
		m_bgImage = img;
	}
	update();
}

QRectF EncodetronRoiCanvas::canvasDrawRect() const
{
	double a = (m_aspect > 0.1) ? m_aspect : (16.0 / 9.0);
	double w = width(), h = height();
	if (w / h > a) {
		double nw = h * a;
		return QRectF((w - nw) / 2.0, 0, nw, h);
	}
	double nh = w / a;
	return QRectF(0, (h - nh) / 2.0, w, nh);
}

QPointF EncodetronRoiCanvas::toNorm(const QPointF &p) const
{
	QRectF cr = canvasDrawRect();
	return QPointF(std::clamp((p.x() - cr.left()) / cr.width(), 0.0, 1.0),
	               std::clamp((p.y() - cr.top()) / cr.height(), 0.0, 1.0));
}

void EncodetronRoiCanvas::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.fillRect(rect(), QColor(18, 20, 24));
	QRectF cr = canvasDrawRect();
	p.drawImage(cr, m_bgImage);
	p.setPen(QPen(QColor(90, 100, 120), 1));
	p.setBrush(Qt::NoBrush);
	p.drawRect(cr);

	if (m_regions) {
		for (int i = 0; i < m_regions->size(); ++i) {
			const auto &r = (*m_regions)[i];
			QRectF px(cr.left() + r.normRect.left() * cr.width(), cr.top() + r.normRect.top() * cr.height(),
			          r.normRect.width() * cr.width(), r.normRect.height() * cr.height());
			QColor col = (r.bitratePct > 60) ? QColor(40, 210, 90)
			           : (r.bitratePct < 40) ? QColor(235, 70, 70) : QColor(235, 200, 40);
			bool isSel = (m_selected && *m_selected == i);
			col.setAlpha(isSel ? 80 : 45);
			p.setBrush(col);
			col.setAlpha(240);
			p.setPen(QPen(col, isSel ? 3 : 2));
			p.drawRect(px);
			QString lbl = QString("%1 (%2% Bitrate)").arg(r.name).arg(r.bitratePct);
			QRectF badge(px.left() + 4, px.bottom() - 24, std::min(px.width() - 8, 210.0), 20);
			if (badge.width() > 30 && badge.height() > 10) {
				p.fillRect(badge, QColor(0, 0, 0, 165));
				p.setPen(Qt::white);
				p.drawText(badge.adjusted(4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, lbl);
			}
		}
	}
	if (m_dragging) {
		QRectF dn = QRectF(m_dragStart, m_dragCurrent).normalized();
		QRectF px(cr.left() + dn.left() * cr.width(), cr.top() + dn.top() * cr.height(),
		          dn.width() * cr.width(), dn.height() * cr.height());
		p.setBrush(QColor(80, 180, 255, 65));
		p.setPen(QPen(QColor(80, 180, 255), 2, Qt::DashLine));
		p.drawRect(px);
	}
}

void EncodetronRoiCanvas::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !m_regions || !m_selected)
		return;
	QPointF np = toNorm(event->position());
	for (int i = m_regions->size() - 1; i >= 0; --i) {
		if ((*m_regions)[i].normRect.contains(np)) {
			*m_selected = i;
			if (onRegionsChanged) onRegionsChanged();
			update();
			break;
		}
	}
	m_dragging = true;
	m_dragStart = np;
	m_dragCurrent = np;
	update();
}

void EncodetronRoiCanvas::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_dragging) return;
	m_dragCurrent = toNorm(event->position());
	update();
}

void EncodetronRoiCanvas::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !m_dragging) return;
	m_dragging = false;
	m_dragCurrent = toNorm(event->position());
	QRectF nr = QRectF(m_dragStart, m_dragCurrent).normalized();
	if (nr.width() >= 0.02 && nr.height() >= 0.02 && m_regions && m_selected) {
		EncodetronRoiRegion reg{QString("ROI %1").arg(m_regions->size() + 1), nr, 100};
		m_regions->push_back(reg);
		*m_selected = m_regions->size() - 1;
		if (onRegionsChanged) onRegionsChanged();
	}
	update();
}

EncodetronRoiDialog::EncodetronRoiDialog(QWidget *parent) : QDialog(parent)
{
	setWindowTitle("Encodetron — Region of Interest (ROI) Bitrate Allocation");
	resize(960, 560);
	m_regions = LoadStoredRegions();
	if (!m_regions.isEmpty()) m_selected = 0;

	QHBoxLayout *mainLay = new QHBoxLayout(this);
	QVBoxLayout *leftLay = new QVBoxLayout();
	leftLay->addWidget(new QLabel("Click & drag on the live canvas to draw rectangular bitrate regions:"));
	m_canvas = new EncodetronRoiCanvas(this);
	m_canvas->setRegions(&m_regions, &m_selected);
	leftLay->addWidget(m_canvas, 1);

	QHBoxLayout *qBtns = new QHBoxLayout();
	QPushButton *btnFull10 = new QPushButton("Add Full-Screen 10% Layout Base");
	QPushButton *btnRefresh = new QPushButton("Refresh Live Canvas");
	qBtns->addWidget(btnFull10);
	qBtns->addWidget(btnRefresh);
	leftLay->addLayout(qBtns);
	mainLay->addLayout(leftLay, 3);

	QVBoxLayout *rightLay = new QVBoxLayout();
	rightLay->addWidget(new QLabel("Defined Bitrate Regions:"));
	m_list = new QListWidget(this);
	rightLay->addWidget(m_list, 1);
	m_infoLabel = new QLabel("Select or draw a rectangle");
	rightLay->addWidget(m_infoLabel);

	QHBoxLayout *sLay = new QHBoxLayout();
	sLay->addWidget(new QLabel("Bitrate %:"));
	m_pctSlider = new QSlider(Qt::Horizontal, this);
	m_pctSlider->setRange(0, 200);
	m_pctSpin = new QSpinBox(this);
	m_pctSpin->setRange(0, 200);
	m_pctSpin->setSuffix("%");
	sLay->addWidget(m_pctSlider, 1);
	sLay->addWidget(m_pctSpin);
	rightLay->addLayout(sLay);

	QHBoxLayout *pLay = new QHBoxLayout();
	QPushButton *p100 = new QPushButton("200% (Boost)");
	QPushButton *p50 = new QPushButton("100% (Normal)");
	QPushButton *p10 = new QPushButton("10% (Layout)");
	pLay->addWidget(p100); pLay->addWidget(p50); pLay->addWidget(p10);
	rightLay->addLayout(pLay);

	QHBoxLayout *eLay = new QHBoxLayout();
	QPushButton *btnDel = new QPushButton("Delete Selected");
	QPushButton *btnClear = new QPushButton("Clear All");
	eLay->addWidget(btnDel); eLay->addWidget(btnClear);
	rightLay->addLayout(eLay);

	QPushButton *btnApply = new QPushButton("Save & Apply to Encoders");
	rightLay->addWidget(btnApply);
	mainLay->addLayout(rightLay, 2);

	m_canvas->onRegionsChanged = [this]() { rebuildList(); syncControlsFromSelection(); saveAndApply(); };
	connect(m_list, &QListWidget::currentRowChanged, this, [this](int r) { m_selected = r; syncControlsFromSelection(); m_canvas->update(); });
	auto setPct = [this](int v) {
		if (m_selected >= 0 && m_selected < m_regions.size()) {
			m_regions[m_selected].bitratePct = v;
			rebuildList(); syncControlsFromSelection(); m_canvas->update(); saveAndApply();
		}
	};
	connect(m_pctSlider, &QSlider::valueChanged, this, [this, setPct](int v) { m_pctSpin->blockSignals(true); m_pctSpin->setValue(v); m_pctSpin->blockSignals(false); setPct(v); });
	connect(m_pctSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, setPct](int v) { m_pctSlider->blockSignals(true); m_pctSlider->setValue(v); m_pctSlider->blockSignals(false); setPct(v); });
	connect(p100, &QPushButton::clicked, this, [setPct]() { setPct(200); });
	connect(p50, &QPushButton::clicked, this, [setPct]() { setPct(100); });
	connect(p10, &QPushButton::clicked, this, [setPct]() { setPct(10); });
	connect(btnFull10, &QPushButton::clicked, this, [this]() {
		m_regions.prepend({"Layout Background", QRectF(0, 0, 1, 1), 10});
		m_selected = 0; rebuildList(); syncControlsFromSelection(); m_canvas->update(); saveAndApply();
	});
	connect(btnRefresh, &QPushButton::clicked, this, [this]() { m_canvas->refreshScreenshot(); });
	connect(btnDel, &QPushButton::clicked, this, [this]() {
		if (m_selected >= 0 && m_selected < m_regions.size()) {
			m_regions.removeAt(m_selected);
			m_selected = m_regions.isEmpty() ? -1 : 0;
			rebuildList(); syncControlsFromSelection(); m_canvas->update(); saveAndApply();
		}
	});
	connect(btnClear, &QPushButton::clicked, this, [this]() { m_regions.clear(); m_selected = -1; rebuildList(); syncControlsFromSelection(); m_canvas->update(); saveAndApply(); });
	connect(btnApply, &QPushButton::clicked, this, [this]() { saveAndApply(); accept(); });

	m_liveTimer = new QTimer(this);
	connect(m_liveTimer, &QTimer::timeout, this, [this]() { if (isVisible()) m_canvas->refreshScreenshot(); });
	m_liveTimer->start(150);
	rebuildList();
	syncControlsFromSelection();
}

void EncodetronRoiDialog::rebuildList()
{
	m_list->blockSignals(true);
	m_list->clear();
	for (const auto &r : m_regions)
		m_list->addItem(QString("%1 — %2% Bitrate").arg(r.name).arg(r.bitratePct));
	if (m_selected >= 0 && m_selected < m_list->count()) m_list->setCurrentRow(m_selected);
	m_list->blockSignals(false);
}

void EncodetronRoiDialog::syncControlsFromSelection()
{
	bool ok = (m_selected >= 0 && m_selected < m_regions.size());
	m_pctSlider->setEnabled(ok);
	m_pctSpin->setEnabled(ok);
	if (ok) {
		const auto &r = m_regions[m_selected];
		m_pctSlider->blockSignals(true); m_pctSpin->blockSignals(true);
		m_pctSlider->setValue(r.bitratePct); m_pctSpin->setValue(r.bitratePct);
		m_pctSlider->blockSignals(false); m_pctSpin->blockSignals(false);
		m_infoLabel->setText(QString("Selected: %1 (%2% Bitrate)").arg(r.name).arg(r.bitratePct));
	} else {
		m_infoLabel->setText("Drag on the canvas to draw a rectangle");
	}
}

void EncodetronRoiDialog::saveAndApply()
{
	SaveStoredRegions(m_regions);
	ApplySavedRegionsToEncoders();
}
