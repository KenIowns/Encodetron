#include "EncodetronRoiEditor.hpp"
#include <obs.h>
#include <obs-frontend-api.h>
#include <graphics/graphics.h>
#include <graphics/matrix4.h>
#include <graphics/matrix4.h>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QPainter>
#include <QPainterPath>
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

static QVector<EncodetronCanvasSourceHit> CaptureSceneSourcesWithShape(uint32_t baseW, uint32_t baseH)
{
	QVector<EncodetronCanvasSourceHit> out;
	obs_source_t *sceneSrc = obs_frontend_get_current_scene();
	if (!sceneSrc)
		return out;
	obs_scene_t *scene = obs_scene_from_source(sceneSrc);
	if (!scene) {
		obs_source_release(sceneSrc);
		return out;
	}

	struct ItemSnap {
		obs_sceneitem_t *item;
		QString name;
		QRectF normBounds;
	};
	struct EnumCtx {
		QVector<ItemSnap> items;
		uint32_t bw;
		uint32_t bh;
	} ectx{{}, baseW, baseH};

	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) -> bool {
			if (!obs_sceneitem_visible(item))
				return true;
			obs_source_t *src = obs_sceneitem_get_source(item);
			if (!src)
				return true;
			auto *c = static_cast<EnumCtx *>(param);
			struct vec2 pos = {}, scale = {};
			obs_sceneitem_get_pos(item, &pos);
			obs_sceneitem_get_scale(item, &scale);
			struct obs_sceneitem_crop crop = {};
			obs_sceneitem_get_crop(item, &crop);
			uint32_t sw = obs_source_get_width(src);
			uint32_t sh = obs_source_get_height(src);
			if (sw == 0 || sh == 0)
				return true;
			double cw = std::max(1.0, (double)sw - crop.left - crop.right) * std::abs(scale.x);
			double ch = std::max(1.0, (double)sh - crop.top - crop.bottom) * std::abs(scale.y);
			QRectF nb(pos.x / (double)c->bw, pos.y / (double)c->bh, cw / (double)c->bw, ch / (double)c->bh);
			nb = nb.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
			if (nb.width() >= 0.01 && nb.height() >= 0.01) {
				obs_sceneitem_addref(item);
				c->items.push_back({item, QString::fromUtf8(obs_source_get_name(src)), nb});
			}
			return true;
		},
		&ectx);

	const uint32_t gridW = std::max<uint32_t>(16, baseW / 16);
	const uint32_t gridH = std::max<uint32_t>(9, baseH / 16);

	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_stagesurf_t *ss = gs_stagesurface_create(gridW, gridH, GS_RGBA);

	for (auto &it : ectx.items) {
		EncodetronCanvasSourceHit hit;
		hit.sourceName = it.name;
		hit.normRect = it.normBounds;

		bool gotMask = false;
		if (tr && ss) {
			gs_texrender_reset(tr);
			if (gs_texrender_begin(tr, gridW, gridH)) {
				struct vec4 clearCol = {0.0f, 0.0f, 0.0f, 0.0f};
				gs_clear(GS_CLEAR_COLOR, &clearCol, 0.0f, 0);
				gs_ortho(0.0f, (float)baseW, 0.0f, (float)baseH, -100.0f, 100.0f);

				struct matrix4 drawTransform;
				obs_sceneitem_get_draw_transform(it.item, &drawTransform);
				gs_matrix_push();
				gs_matrix_mul(&drawTransform);
				obs_source_t *src = obs_sceneitem_get_source(it.item);
				if (src)
					obs_source_video_render(src);
				gs_matrix_pop();
				gs_texrender_end(tr);

				gs_texture_t *tex = gs_texrender_get_texture(tr);
				if (tex) {
					gs_stage_texture(ss, tex);
					uint8_t *data = nullptr;
					uint32_t ls = 0;
					if (gs_stagesurface_map(ss, &data, &ls)) {
						QImage mask((int)gridW, (int)gridH, QImage::Format_Alpha8);
						mask.fill(0);
						for (uint32_t y = 0; y < gridH; ++y) {
							const uint8_t *row = data + y * ls;
							uint8_t *mrow = mask.scanLine((int)y);
							int runStart = -1;
							for (uint32_t x = 0; x < gridW; ++x) {
								uint8_t a = row[x * 4 + 3];
								mrow[x] = a;
								bool active = (a > 24);
								if (active && runStart < 0) {
									runStart = (int)x;
								} else if (!active && runStart >= 0) {
									hit.shapeCells.push_back(QRectF(
										(double)runStart / gridW, (double)y / gridH,
										(double)((int)x - runStart) / gridW, 1.0 / gridH));
									runStart = -1;
								}
							}
							if (runStart >= 0) {
								hit.shapeCells.push_back(QRectF(
									(double)runStart / gridW, (double)y / gridH,
									(double)((int)gridW - runStart) / gridW, 1.0 / gridH));
							}
						}
						gs_stagesurface_unmap(ss);
						hit.alphaMask = mask;
						gotMask = !hit.shapeCells.isEmpty();
					}
				}
			}
		}

		if (!gotMask)
			hit.shapeCells.push_back(hit.normRect);

		out.push_back(hit);
		obs_sceneitem_release(it.item);
	}

	if (ss)
		gs_stagesurface_destroy(ss);
	if (tr)
		gs_texrender_destroy(tr);
	obs_leave_graphics();
	obs_source_release(sceneSrc);
	return out;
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
	for (const auto v : arr) {
		QJsonObject o = v.toObject();
		EncodetronRoiRegion r;
		r.name = o.value("name").toString("Region");
		r.sourceName = o.value("source").toString();
		r.normRect = QRectF(o.value("x").toDouble(), o.value("y").toDouble(),
				    o.value("w").toDouble(), o.value("h").toDouble())
				     .normalized();
		r.bitratePct = std::clamp(o.value("pct").toInt(100), 0, 200);
		QJsonArray cells = o.value("cells").toArray();
		for (const auto cv : cells) {
			QJsonObject co = cv.toObject();
			r.shapeCells.push_back(QRectF(co.value("x").toDouble(), co.value("y").toDouble(),
						      co.value("w").toDouble(), co.value("h").toDouble()));
		}
		if (r.shapeCells.isEmpty() && r.normRect.width() > 0.01 && r.normRect.height() > 0.01)
			r.shapeCells.push_back(r.normRect);
		if (!r.shapeCells.isEmpty())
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
		if (!r.sourceName.isEmpty())
			o["source"] = r.sourceName;
		o["x"] = r.normRect.x();
		o["y"] = r.normRect.y();
		o["w"] = r.normRect.width();
		o["h"] = r.normRect.height();
		o["pct"] = r.bitratePct;
		QJsonArray cells;
		for (const auto &c : r.shapeCells) {
			QJsonObject co;
			co["x"] = c.x();
			co["y"] = c.y();
			co["w"] = c.width();
			co["h"] = c.height();
			cells.append(co);
		}
		o["cells"] = cells;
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

	bool hasSourceRegions = false;
	for (const auto &r : regs) {
		if (!r.sourceName.isEmpty()) {
			hasSourceRegions = true;
			break;
		}
	}
	if (hasSourceRegions) {
		QVector<EncodetronCanvasSourceHit> live = CaptureSceneSourcesWithShape(ovi.base_width, ovi.base_height);
		for (auto &r : regs) {
			if (r.sourceName.isEmpty())
				continue;
			for (const auto &hit : live) {
				if (hit.sourceName == r.sourceName) {
					r.normRect = hit.normRect;
					r.shapeCells = hit.shapeCells;
					break;
				}
			}
		}
	}

	std::sort(regs.begin(), regs.end(), [](const EncodetronRoiRegion &a, const EncodetronRoiRegion &b) {
		return a.bitratePct > b.bitratePct;
	});

	struct Ctx {
		QVector<obs_encoder_roi> rois;
	} ctx;
	for (const auto &r : regs) {
		float prio = std::clamp(((float)r.bitratePct - 100.0f) / 100.0f, -1.0f, 1.0f);
		const QVector<QRectF> &cells = r.shapeCells.isEmpty() ? QVector<QRectF>{r.normRect} : r.shapeCells;
		for (const auto &cell : cells) {
			obs_encoder_roi roi = {};
			roi.left = (uint32_t)std::clamp(cell.left() * ovi.base_width, 0.0, (double)ovi.base_width);
			roi.top = (uint32_t)std::clamp(cell.top() * ovi.base_height, 0.0, (double)ovi.base_height);
			roi.right = (uint32_t)std::clamp(cell.right() * ovi.base_width, 0.0, (double)ovi.base_width);
			roi.bottom = (uint32_t)std::clamp(cell.bottom() * ovi.base_height, 0.0, (double)ovi.base_height);
			roi.priority = prio;
			if (roi.right - roi.left >= 16 && roi.bottom - roi.top >= 16)
				ctx.rois.push_back(roi);
		}
	}

	obs_enum_encoders(
		[](void *param, obs_encoder_t *encoder) -> bool {
			Ctx *c = static_cast<Ctx *>(param);
			if (!encoder || obs_encoder_get_type(encoder) != OBS_ENCODER_VIDEO)
				return true;
			if (!(obs_encoder_get_caps(encoder) & OBS_ENCODER_CAP_ROI))
				return true;
			obs_encoder_clear_roi(encoder);
			for (const auto &roi : c->rois)
				obs_encoder_add_roi(encoder, &roi);
			return true;
		},
		&ctx);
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
	uint32_t iw = 1280, ih = 720;
	if (obs_get_video_info(&ovi) && ovi.base_width > 0 && ovi.base_height > 0) {
		m_aspect = (double)ovi.base_width / (double)ovi.base_height;
		iw = std::min<uint32_t>(ovi.base_width, 1280);
		ih = std::max<uint32_t>(1, (uint32_t)std::round(iw / m_aspect));
		m_liveSources = CaptureSceneSourcesWithShape(ovi.base_width, ovi.base_height);
		if (m_regions) {
			for (auto &r : *m_regions) {
				if (r.sourceName.isEmpty())
					continue;
				for (const auto &hit : m_liveSources) {
					if (hit.sourceName == r.sourceName) {
						r.normRect = hit.normRect;
						r.shapeCells = hit.shapeCells;
						break;
					}
				}
			}
		}
	}

	bool captured = false;
	obs_source_t *sceneSrc = obs_frontend_get_current_scene();
	if (sceneSrc) {
		obs_enter_graphics();
		gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		gs_stagesurf_t *ss = gs_stagesurface_create(iw, ih, GS_RGBA);
		if (tr && ss) {
			gs_texrender_reset(tr);
			if (gs_texrender_begin(tr, iw, ih)) {
				struct vec4 clearCol = {0.08f, 0.09f, 0.11f, 1.0f};
				gs_clear(GS_CLEAR_COLOR, &clearCol, 0.0f, 0);
				gs_ortho(0.0f, (float)ovi.base_width, 0.0f, (float)ovi.base_height, -100.0f, 100.0f);
				obs_source_video_render(sceneSrc);
				gs_texrender_end(tr);

				gs_texture_t *tex = gs_texrender_get_texture(tr);
				if (tex) {
					gs_stage_texture(ss, tex);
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
			}
		}
		if (ss)
			gs_stagesurface_destroy(ss);
		if (tr)
			gs_texrender_destroy(tr);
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
	p.setRenderHint(QPainter::Antialiasing, true);
	p.fillRect(rect(), QColor(18, 20, 24));
	QRectF cr = canvasDrawRect();
	p.drawImage(cr, m_bgImage);
	p.setPen(QPen(QColor(90, 100, 120), 1));
	p.setBrush(Qt::NoBrush);
	p.drawRect(cr);

	for (const auto &src : m_liveSources) {
		bool hovered = (src.sourceName == m_hoverSource);
		QPainterPath path;
		for (const auto &c : src.shapeCells) {
			path.addRect(QRectF(cr.left() + c.left() * cr.width(), cr.top() + c.top() * cr.height(),
					    c.width() * cr.width(), c.height() * cr.height()));
		}
		path = path.simplified();
		p.setPen(QPen(hovered ? QColor(0, 210, 255, 220) : QColor(180, 210, 255, 90), hovered ? 2 : 1,
			      Qt::DotLine));
		p.setBrush(hovered ? QColor(0, 210, 255, 35) : Qt::NoBrush);
		p.drawPath(path);
	}

	if (m_regions) {
		for (int i = 0; i < m_regions->size(); ++i) {
			const auto &r = (*m_regions)[i];
			QColor col = (r.bitratePct > 100) ? QColor(40, 210, 90)
				   : (r.bitratePct < 100) ? QColor(235, 70, 70)
							  : QColor(235, 200, 40);
			bool isSel = (m_selected && *m_selected == i);

			QPainterPath shapePath;
			const QVector<QRectF> &cells =
				r.shapeCells.isEmpty() ? QVector<QRectF>{r.normRect} : r.shapeCells;
			for (const auto &c : cells) {
				shapePath.addRect(QRectF(cr.left() + c.left() * cr.width(),
							 cr.top() + c.top() * cr.height(), c.width() * cr.width(),
							 c.height() * cr.height()));
			}
			shapePath = shapePath.simplified();

			col.setAlpha(isSel ? 85 : 48);
			p.setBrush(col);
			col.setAlpha(245);
			p.setPen(QPen(col, isSel ? 3 : 2));
			p.drawPath(shapePath);

			QRectF px(cr.left() + r.normRect.left() * cr.width(), cr.top() + r.normRect.top() * cr.height(),
				  r.normRect.width() * cr.width(), r.normRect.height() * cr.height());
			QString lbl = QString("%1 (%2%)").arg(r.name).arg(r.bitratePct);
			QRectF badge(px.left() + 4, px.top() + 4, std::min(std::max(px.width() - 8, 120.0), 240.0), 20);
			p.fillRect(badge, QColor(0, 0, 0, 180));
			p.setPen(Qt::white);
			p.drawText(badge.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft, lbl);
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
		const auto &r = (*m_regions)[i];
		bool hitCell = false;
		for (const auto &c : r.shapeCells) {
			if (c.contains(np)) {
				hitCell = true;
				break;
			}
		}
		if (hitCell || (r.shapeCells.isEmpty() && r.normRect.contains(np))) {
			*m_selected = i;
			if (onRegionsChanged)
				onRegionsChanged();
			update();
			return;
		}
	}

	if (!(event->modifiers() & Qt::ShiftModifier)) {
		for (int i = m_liveSources.size() - 1; i >= 0; --i) {
			const auto &src = m_liveSources[i];
			bool hitShape = false;
			for (const auto &c : src.shapeCells) {
				if (c.contains(np)) {
					hitShape = true;
					break;
				}
			}
			if (hitShape) {
				EncodetronRoiRegion reg;
				reg.name = QString("Source: %1").arg(src.sourceName);
				reg.sourceName = src.sourceName;
				reg.normRect = src.normRect;
				reg.shapeCells = src.shapeCells;
				reg.bitratePct = 150;
				m_regions->push_back(reg);
				*m_selected = m_regions->size() - 1;
				if (onRegionsChanged)
					onRegionsChanged();
				update();
				return;
			}
		}
	}

	m_dragging = true;
	m_dragStart = np;
	m_dragCurrent = np;
	update();
}

void EncodetronRoiCanvas::mouseMoveEvent(QMouseEvent *event)
{
	QPointF np = toNorm(event->position());
	if (!m_dragging) {
		QString hov;
		for (int i = m_liveSources.size() - 1; i >= 0; --i) {
			for (const auto &c : m_liveSources[i].shapeCells) {
				if (c.contains(np)) {
					hov = m_liveSources[i].sourceName;
					break;
				}
			}
			if (!hov.isEmpty())
				break;
		}
		if (hov != m_hoverSource) {
			m_hoverSource = hov;
			setCursor(hov.isEmpty() ? Qt::CrossCursor : Qt::PointingHandCursor);
			update();
		}
		return;
	}
	m_dragCurrent = np;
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
		EncodetronRoiRegion reg{QString("Zone %1").arg(m_regions->size() + 1), QString(), nr, {nr}, 150};
		m_regions->push_back(reg);
		*m_selected = m_regions->size() - 1;
		if (onRegionsChanged)
			onRegionsChanged();
	}
	update();
}

EncodetronRoiDialog::EncodetronRoiDialog(QWidget *parent) : QDialog(parent)
{
	setWindowTitle("Encodetron — Source & Shape-Aware ROI Bitrate Allocation (%)");
	resize(980, 580);
	m_regions = LoadStoredRegions();
	if (!m_regions.isEmpty())
		m_selected = 0;

	QHBoxLayout *mainLay = new QHBoxLayout(this);
	QVBoxLayout *leftLay = new QVBoxLayout();
	leftLay->addWidget(new QLabel(
		"Click any Source on the canvas to track its exact shape (non-rectangular alpha supported), or drag to draw a custom zone:"));
	m_canvas = new EncodetronRoiCanvas(this);
	m_canvas->setRegions(&m_regions, &m_selected);
	leftLay->addWidget(m_canvas, 1);

	QHBoxLayout *qBtns = new QHBoxLayout();
	QPushButton *btnFull10 = new QPushButton("Add Full-Screen 10% Background Base");
	QPushButton *btnRefresh = new QPushButton("Refresh Live Canvas");
	qBtns->addWidget(btnFull10);
	qBtns->addWidget(btnRefresh);
	leftLay->addLayout(qBtns);
	mainLay->addLayout(leftLay, 3);

	QVBoxLayout *rightLay = new QVBoxLayout();
	rightLay->addWidget(new QLabel("Active Source & Zone Bitrate Priorities:"));
	m_list = new QListWidget(this);
	rightLay->addWidget(m_list, 1);
	m_infoLabel = new QLabel("Click a Source on the canvas or drag a zone");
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
	QPushButton *p200 = new QPushButton("200% (Max Boost)");
	QPushButton *p100 = new QPushButton("100% (Normal)");
	QPushButton *p10 = new QPushButton("10% (Background)");
	pLay->addWidget(p200);
	pLay->addWidget(p100);
	pLay->addWidget(p10);
	rightLay->addLayout(pLay);

	QHBoxLayout *eLay = new QHBoxLayout();
	QPushButton *btnDel = new QPushButton("Delete Selected");
	QPushButton *btnClear = new QPushButton("Clear All");
	eLay->addWidget(btnDel);
	eLay->addWidget(btnClear);
	rightLay->addLayout(eLay);

	QPushButton *btnApply = new QPushButton("Save & Apply to Encoders");
	rightLay->addWidget(btnApply);
	mainLay->addLayout(rightLay, 2);

	m_canvas->onRegionsChanged = [this]() {
		rebuildList();
		syncControlsFromSelection();
		saveAndApply();
	};
	connect(m_list, &QListWidget::currentRowChanged, this, [this](int r) {
		m_selected = r;
		syncControlsFromSelection();
		m_canvas->update();
	});
	auto setPct = [this](int v) {
		if (m_selected >= 0 && m_selected < m_regions.size()) {
			m_regions[m_selected].bitratePct = v;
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
	connect(p200, &QPushButton::clicked, this, [setPct]() { setPct(200); });
	connect(p100, &QPushButton::clicked, this, [setPct]() { setPct(100); });
	connect(p10, &QPushButton::clicked, this, [setPct]() { setPct(10); });
	connect(btnFull10, &QPushButton::clicked, this, [this]() {
		m_regions.prepend({"Layout Background", QString(), QRectF(0, 0, 1, 1), {QRectF(0, 0, 1, 1)}, 10});
		m_selected = 0;
		rebuildList();
		syncControlsFromSelection();
		m_canvas->update();
		saveAndApply();
	});
	connect(btnRefresh, &QPushButton::clicked, this, [this]() { m_canvas->refreshScreenshot(); });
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

	m_liveTimer = new QTimer(this);
	connect(m_liveTimer, &QTimer::timeout, this, [this]() {
		if (isVisible()) {
			m_canvas->refreshScreenshot();
			syncControlsFromSelection();
		}
	});
	m_liveTimer->start(200);
	rebuildList();
	syncControlsFromSelection();
}

void EncodetronRoiDialog::rebuildList()
{
	m_list->blockSignals(true);
	m_list->clear();
	for (const auto &r : m_regions)
		m_list->addItem(QString("%1 — %2% Bitrate").arg(r.name).arg(r.bitratePct));
	if (m_selected >= 0 && m_selected < m_list->count())
		m_list->setCurrentRow(m_selected);
	m_list->blockSignals(false);
}

void EncodetronRoiDialog::syncControlsFromSelection()
{
	bool ok = (m_selected >= 0 && m_selected < m_regions.size());
	m_pctSlider->setEnabled(ok);
	m_pctSpin->setEnabled(ok);
	if (ok) {
		const auto &r = m_regions[m_selected];
		m_pctSlider->blockSignals(true);
		m_pctSpin->blockSignals(true);
		m_pctSlider->setValue(r.bitratePct);
		m_pctSpin->setValue(r.bitratePct);
		m_pctSlider->blockSignals(false);
		m_pctSpin->blockSignals(false);
		QString kind = r.sourceName.isEmpty() ? "Zone" : "Shape-Tracked Source";
		m_infoLabel->setText(QString("%1: %2 (%3% Bitrate)").arg(kind).arg(r.name).arg(r.bitratePct));
	} else {
		m_infoLabel->setText("Click any Source on the canvas or drag a zone");
	}
}

void EncodetronRoiDialog::saveAndApply()
{
	SaveStoredRegions(m_regions);
	ApplySavedRegionsToEncoders();
}
