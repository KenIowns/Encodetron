#include "EncodetronRoiEditor.hpp"
#include <obs.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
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
	for (const QJsonValue &v : doc.array()) {
		QJsonObject o = v.toObject();
		EncodetronRoiRegion r;
		r.name = o.value("name").toString("Region");
		r.normRect = QRectF(o.value("x").toDouble(), o.value("y").toDouble(),
		                    o.value("w").toDouble(), o.value("h").toDouble()).normalized();
		r.bitratePct = std::clamp(o.value("pct").toInt(100), 0, 100);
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

	struct Ctx {
		QVector<obs_encoder_roi> rois;
	} ctx;

	for (const auto &r : regs) {
		obs_encoder_roi roi = {};
		roi.left = (uint32_t)std::clamp(r.normRect.left() * ovi.base_width, 0.0, (double)ovi.base_width);
		roi.top = (uint32_t)std::clamp(r.normRect.top() * ovi.base_height, 0.0, (double)ovi.base_height);
		roi.right = (uint32_t)std::clamp(r.normRect.right() * ovi.base_width, 0.0, (double)ovi.base_width);
		roi.bottom = (uint32_t)std::clamp(r.normRect.bottom() * ovi.base_height, 0.0, (double)ovi.base_height);
		roi.priority = std::clamp(((float)r.bitratePct - 50.0f) / 50.0f, -1.0f, 1.0f);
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
	int w = 1920, h = 1080;
	if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
		w = (int)ovi.base_width;
		h = (int)ovi.base_height;
	}
	QImage img(640, 360, QImage::Format_RGB32);
	img.fill(QColor(26, 29, 36));
	QPainter p(&img);
	p.setPen(QPen(QColor(55, 62, 75), 1, Qt::DashLine));
	for (int gx = 1; gx < 4; ++gx)
		p.drawLine(img.width() * gx / 4, 0, img.width() * gx / 4, img.height());
	for (int gy = 1; gy < 4; ++gy)
		p.drawLine(0, img.height() * gy / 4, img.width(), img.height() * gy / 4);

	obs_source_t *sceneSrc = obs_get_output_source(0);
	if (sceneSrc) {
		obs_scene_t *scene = obs_scene_from_source(sceneSrc);
		if (scene) {
			struct DrawCtx {
				QPainter *painter;
				int cw;
				int ch;
				int iw;
				int ih;
			} dctx = {&p, w, h, img.width(), img.height()};
			obs_scene_enum_items(scene, [](obs_scene_t *, obs_sceneitem_t *item, void *param) -> bool {
				if (!obs_sceneitem_visible(item))
					return true;
				DrawCtx *dc = static_cast<DrawCtx *>(param);
				obs_source_t *s = obs_sceneitem_get_source(item);
				struct vec2 pos = {0}, scale = {1.0f, 1.0f};
				obs_sceneitem_get_pos(item, &pos);
				obs_sceneitem_get_scale(item, &scale);
				float sw = (float)obs_source_get_width(s) * std::fabs(scale.x);
				float sh = (float)obs_source_get_height(s) * std::fabs(scale.y);
				if (obs_sceneitem_get_bounds_type(item) != OBS_BOUNDS_NONE) {
					struct vec2 b = {0};
					obs_sceneitem_get_bounds(item, &b);
					if (b.x > 0) sw = b.x;
					if (b.y > 0) sh = b.y;
				}
				QRectF r((pos.x / dc->cw) * dc->iw, (pos.y / dc->ch) * dc->ih,
				         (sw / dc->cw) * dc->iw, (sh / dc->ch) * dc->ih);
				dc->painter->setPen(QPen(QColor(110, 130, 165), 1));
				dc->painter->setBrush(QColor(70, 85, 115, 70));
				dc->painter->drawRect(r);
				dc->painter->setPen(QColor(200, 210, 230));
				dc->painter->drawText(r.adjusted(6, 4, -4, -4), Qt::AlignTop | Qt::AlignLeft,
				                      QString::fromUtf8(obs_source_get_name(s)));
				return true;
			}, &dctx);
		}
		obs_source_release(sceneSrc);
	}
	m_bgImage = img;
	update();
}

QRectF EncodetronRoiCanvas::canvasDrawRect() const
{
	double aspect = 16.0 / 9.0;
	double w = width();
	double h = height();
	if (w / h > aspect) {
		double nw = h * aspect;
		return QRectF((w - nw) / 2.0, 0, nw, h);
	} else {
		double nh = w / aspect;
		return QRectF(0, (h - nh) / 2.0, w, nh);
	}
}

QPointF EncodetronRoiCanvas::toNorm(const QPointF &p) const
{
	QRectF cr = canvasDrawRect();
	double nx = std::clamp((p.x() - cr.left()) / cr.width(), 0.0, 1.0);
	double ny = std::clamp((p.y() - cr.top()) / cr.height(), 0.0, 1.0);
	return QPointF(nx, ny);
}

void EncodetronRoiCanvas::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.fillRect(rect(), QColor(18, 20, 24));
	QRectF cr = canvasDrawRect();
	p.drawImage(cr, m_bgImage);

	if (m_regions) {
		for (int i = 0; i < m_regions->size(); ++i) {
			const auto &r = (*m_regions)[i];
			QRectF pxRect(cr.left() + r.normRect.left() * cr.width(),
			              cr.top() + r.normRect.top() * cr.height(),
			              r.normRect.width() * cr.width(),
			              r.normRect.height() * cr.height());
			QColor col = (r.bitratePct > 60) ? QColor(40, 210, 90)
			           : (r.bitratePct < 40) ? QColor(235, 70, 70)
			                                 : QColor(235, 200, 40);
			bool isSel = (m_selected && *m_selected == i);
			col.setAlpha(isSel ? 85 : 50);
			p.setBrush(col);
			col.setAlpha(240);
			p.setPen(QPen(col, isSel ? 3 : 2));
			p.drawRect(pxRect);

			QString label = QString("%1 (%2% Bitrate)").arg(r.name).arg(r.bitratePct);
			p.setPen(Qt::white);
			p.drawText(pxRect.adjusted(6, 6, -6, -6), Qt::AlignBottom | Qt::AlignLeft, label);
		}
	}

	if (m_dragging) {
		QRectF dragNorm = QRectF(m_dragStart, m_dragCurrent).normalized();
		QRectF pxRect(cr.left() + dragNorm.left() * cr.width(),
		              cr.top() + dragNorm.top() * cr.height(),
		              dragNorm.width() * cr.width(),
		              dragNorm.height() * cr.height());
		p.setBrush(QColor(80, 180, 255, 65));
		p.setPen(QPen(QColor(80, 180, 255), 2, Qt::DashLine));
		p.drawRect(pxRect);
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
			if (onRegionsChanged)
				onRegionsChanged();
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
	if (!m_dragging)
		return;
	m_dragCurrent = toNorm(event->position());
	update();
}

void EncodetronRoiCanvas::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !m_dragging)
		return;
	m_dragging = false;
	m_dragCurrent = toNorm(event->position());
	QRectF nr = QRectF(m_dragStart, m_dragCurrent).normalized();
	if (nr.width() >= 0.02 && nr.height() >= 0.02 && m_regions && m_selected) {
		EncodetronRoiRegion reg;
		reg.name = QString("ROI %1").arg(m_regions->size() + 1);
		reg.normRect = nr;
		reg.bitratePct = 100;
		m_regions->push_back(reg);
		*m_selected = m_regions->size() - 1;
		if (onRegionsChanged)
			onRegionsChanged();
	}
	update();
}

EncodetronRoiDialog::EncodetronRoiDialog(QWidget *parent) : QDialog(parent)
{
	setWindowTitle("Encodetron — Region of Interest (ROI) Bitrate Allocation");
	resize(960, 560);

	m_regions = LoadStoredRegions();
	if (!m_regions.isEmpty())
		m_selected = 0;

	QHBoxLayout *mainLay = new QHBoxLayout(this);

	QVBoxLayout *leftLay = new QVBoxLayout();
	QLabel *hint = new QLabel("Click & drag with the mouse on the canvas below to draw rectangular bitrate regions:");
	leftLay->addWidget(hint);

	m_canvas = new EncodetronRoiCanvas(this);
	m_canvas->setRegions(&m_regions, &m_selected);
	leftLay->addWidget(m_canvas, 1);

	QHBoxLayout *quickBtns = new QHBoxLayout();
	QPushButton *btnFull10 = new QPushButton("Add Full-Screen 10% Layout Base");
	QPushButton *btnRefresh = new QPushButton("Refresh Scene Layout");
	quickBtns->addWidget(btnFull10);
	quickBtns->addWidget(btnRefresh);
	leftLay->addLayout(quickBtns);
mainLay->addLayout(leftLay, 3);
QVBoxLayout *rightLay = new QVBoxLayout();
rightLay->addWidget(new QLabel("Defined Bitrate Regions:"));
m_list = new QListWidget(this);
rightLay->addWidget(m_list, 1);
m_infoLabel = new QLabel("Select or draw a rectangle");
rightLay->addWidget(m_infoLabel);
QHBoxLayout *sliderLay = new QHBoxLayout();
sliderLay->addWidget(new QLabel("Bitrate %:"));
m_pctSlider = new QSlider(Qt::Horizontal, this);
m_pctSlider->setRange(0, 100);
m_pctSpin = new QSpinBox(this);
m_pctSpin->setRange(0, 100);
m_pctSpin->setSuffix("%");
sliderLay->addWidget(m_pctSlider, 1);
sliderLay->addWidget(m_pctSpin);
rightLay->addLayout(sliderLay);
QHBoxLayout *presetLay = new QHBoxLayout();
QPushButton *p100 = new QPushButton("100% (Gameplay)");
QPushButton *p50 = new QPushButton("50% (Normal)");
QPushButton *p10 = new QPushButton("10% (Layout)");
presetLay->addWidget(p100);
presetLay->addWidget(p50);
presetLay->addWidget(p10);
rightLay->addLayout(presetLay);
QHBoxLayout *editLay = new QHBoxLayout();
QPushButton *btnDel = new QPushButton("Delete Selected");
QPushButton *btnClear = new QPushButton("Clear All");
editLay->addWidget(btnDel);
editLay->addWidget(btnClear);
rightLay->addLayout(editLay);
QPushButton *btnApply = new QPushButton("Save & Apply to Encoders");
rightLay->addWidget(btnApply);
mainLay->addLayout(rightLay, 2);
m_canvas->onRegionsChanged = [this]() {
rebuildList();
syncControlsFromSelection();
saveAndApply();
};
connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
m_selected = row;
syncControlsFromSelection();
m_canvas->update();
});
auto setPct = [this](int val) {
if (m_selected >= 0 && m_selected < m_regions.size()) {
m_regions[m_selected].bitratePct = val;
rebuildList();
syncControlsFromSelection();
m_canvas->update();
saveAndApply();
}
};
connect(m_pctSlider, &QSlider::valueChanged, this, [this, setPct](int v) {
m_pctSpin->blockSignals(true);
m_pctSpin->setValue(v);
m_pctSpin->blockSignals(false);
setPct(v);
});
connect(m_pctSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, setPct](int v) {
m_pctSlider->blockSignals(true);
m_pctSlider->setValue(v);
m_pctSlider->blockSignals(false);
setPct(v);
});
connect(p100, &QPushButton::clicked, this, [setPct]() { setPct(100); });
connect(p50, &QPushButton::clicked, this, [setPct]() { setPct(50); });
connect(p10, &QPushButton::clicked, this, [setPct]() { setPct(10); });
connect(btnFull10, &QPushButton::clicked, this, [this]() {
EncodetronRoiRegion base;
base.name = "Layout Background";
base.normRect = QRectF(0.0, 0.0, 1.0, 1.0);
base.bitratePct = 10;
m_regions.prepend(base);
m_selected = 0;
rebuildList();
syncControlsFromSelection();
m_canvas->update();
saveAndApply();
});
connect(btnRefresh, &QPushButton::clicked, this, [this]() {
m_canvas->refreshScreenshot();
});
connect(btnDel, &QPushButton::clicked, this, [this]() {
if (m_selected >= 0 && m_selected < m_regions.size()) {
m_regions.removeAt(m_selected);
m_selected = m_regions.isEmpty() ? -1 : 0;
rebuildList();
syncControlsFromSelection();
m_canvas->update();
saveAndApply();
}
});
connect(btnClear, &QPushButton::clicked, this, [this]() {
m_regions.clear();
m_selected = -1;
rebuildList();
syncControlsFromSelection();
m_canvas->update();
saveAndApply();
});
connect(btnApply, &QPushButton::clicked, this, [this]() {
saveAndApply();
accept();
});
rebuildList();
syncControlsFromSelection();
}
void EncodetronRoiDialog::rebuildList()
{
m_list->blockSignals(true);
m_list->clear();
for (int i = 0; i < m_regions.size(); ++i) {
const auto &r = m_regions[i];
m_list->addItem(QString("%1 — %2% Bitrate").arg(r.name).arg(r.bitratePct));
}
if (m_selected >= 0 && m_selected < m_list->count())
m_list->setCurrentRow(m_selected);
m_list->blockSignals(false);
}
void EncodetronRoiDialog::syncControlsFromSelection()
{
bool valid = (m_selected >= 0 && m_selected < m_regions.size());
m_pctSlider->setEnabled(valid);
m_pctSpin->setEnabled(valid);
if (valid) {
const auto &r = m_regions[m_selected];
m_pctSlider->blockSignals(true);
m_pctSpin->blockSignals(true);
m_pctSlider->setValue(r.bitratePct);
m_pctSpin->setValue(r.bitratePct);
m_pctSlider->blockSignals(false);
m_pctSpin->blockSignals(false);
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
