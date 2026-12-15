#pragma once
#include <QDialog>
#include <QVector>
#include <QRectF>
#include <QImage>
#include <QWidget>
#include <QListWidget>
#include <QSlider>
#include <QSpinBox>
#include <QLabel>
#include <QTimer>
#include <functional>

struct EncodetronRoiRegion {
	QString name;
	QRectF normRect;
	int bitratePct = 100;
};

class EncodetronRoiCanvas : public QWidget {
public:
	explicit EncodetronRoiCanvas(QWidget *parent = nullptr);
	void setRegions(QVector<EncodetronRoiRegion> *regions, int *selectedIdx);
	void refreshScreenshot();
	std::function<void()> onRegionsChanged;

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;

private:
	QVector<EncodetronRoiRegion> *m_regions = nullptr;
	int *m_selected = nullptr;
	QImage m_bgImage;
	double m_aspect = 16.0 / 9.0;
	bool m_dragging = false;
	QPointF m_dragStart;
	QPointF m_dragCurrent;
	QRectF canvasDrawRect() const;
	QPointF toNorm(const QPointF &p) const;
};

class EncodetronRoiDialog : public QDialog {
public:
	explicit EncodetronRoiDialog(QWidget *parent = nullptr);
	static void ApplySavedRegionsToEncoders();

private:
	QVector<EncodetronRoiRegion> m_regions;
	int m_selected = -1;
	EncodetronRoiCanvas *m_canvas = nullptr;
	QListWidget *m_list = nullptr;
	QSlider *m_pctSlider = nullptr;
	QSpinBox *m_pctSpin = nullptr;
	QLabel *m_infoLabel = nullptr;
	QTimer *m_liveTimer = nullptr;

	void saveAndApply();
	void rebuildList();
	void syncControlsFromSelection();
};
