/*
ExteraOcean Desktop: «Профиль v2». The pinned unique gifts sit in glass
bubbles that circle the profile photo on a tilted ring, passing behind it
(smaller and dimmer, under the photo) and in front of it. Each bubble has a
soft inner glow and a little drifting smoke in the colour of the gift's
backdrop. Hovering a bubble slows the ring down; a bubble can be dragged
(it grows and fills with smoke) and thrown: it flies, bounces off the edges
and comes back to its place in the ring. Bubbles never push each other.
A click opens the gift as before. A held or thrown bubble is drawn on a
see-through layer over the whole profile panel: it passes over the «Chat /
Sound / Gift» buttons and can be thrown below the top bar, down to the
bottom of the panel, without being cut at the top bar's edge.
Settings > Chats > Messages > «Профиль v2», off by default.
*/
#pragma once

#include "base/unique_qptr.h"
#include "ui/effects/animations.h"

#include <QtCore/QPointF>
#include <QtCore/QPointer>
#include <QtCore/QRect>
#include <QtCore/QSize>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include <vector>

class QPainter;
class QWidget;

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Oceangram {

class GiftDrops final {
public:
	GiftDrops(Fn<void()> changed, Fn<QRect()> userpic, Fn<QSize()> area);
	~GiftDrops();

	// The profile top bar: a free bubble flies over the panel it is in.
	void attach(not_null<QWidget*> topBar);

	[[nodiscard]] static bool Enabled();
	static void SetEnabled(bool enabled);

	// Size (in px) the gift animation is rendered at: big enough for a held drop.
	[[nodiscard]] static int RenderSize();
	// True once after a drag ended on a gift: the click that follows is not a tap.
	[[nodiscard]] static bool TakeDragged();

	// One more gift; its place on the ring follows from the gift count.
	void add(QPointF home);
	void track(int index, not_null<QWidget*> button);

	[[nodiscard]] QPointF position(
		int index,
		float64 progress,
		const QRect &userpic) const;
	// 0 for a drop behind the photo: it can't be clicked there.
	[[nodiscard]] int buttonRadius(int index) const;
	// In front of the photo (painted after it) or behind it.
	[[nodiscard]] bool front(int index) const;
	void paint(
		QPainter &p,
		int index,
		QPointF center,
		const QImage &frame,
		const QImage &bg) const;

private:
	struct Drop {
		QPointF pos;
		QPointF vel;
		float64 scale = 0.;
		float64 smoke = 0.4;
		bool hovered = false;
		bool free = false; // held or thrown: off the ring
	};

	void step(crl::time now);
	[[nodiscard]] float64 depth(int index) const;
	[[nodiscard]] QPointF slot(int index) const;
	[[nodiscard]] float64 visualScale(int index) const;
	[[nodiscard]] float64 radius(int index) const;
	void paintDrop(
		QPainter &p,
		int index,
		QPointF center,
		const QImage &frame,
		const QImage &bg) const;
	// The profile panel around the top bar (the box or the column).
	[[nodiscard]] QWidget *panel() const;
	// The panel's rect in the top bar's coordinates.
	[[nodiscard]] QRectF freeBounds() const;
	[[nodiscard]] bool anyFree() const;
	void showOverlay();
	void paintOverlay(QPainter &p) const;
	void paintSmoke(
		QPainter &p,
		float64 r,
		QColor color,
		float64 amount,
		int seed) const;

	const Fn<void()> _changed;
	const Fn<QRect()> _userpic;
	const Fn<QSize()> _area;
	std::vector<Drop> _drops;
	mutable std::vector<QColor> _colors;
	mutable std::vector<QImage> _frames;
	mutable std::vector<QImage> _bgs;
	QPointer<QWidget> _topBar;
	base::unique_qptr<Ui::RpWidget> _overlay;
	Ui::Animations::Basic _animation;
	crl::time _last = 0;
	float64 _ring = 0.;
	float64 _ringSpeed = 0.;

	int _held = -1;
	QPointF _grabOffset;
	QPointF _dragTarget;
	QPointF _dragStart;
	QPointF _dragVelocity;
	crl::time _dragLast = 0;
	bool _dragMoved = false;

};

} // namespace Oceangram
