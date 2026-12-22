/*
ExteraOcean Desktop: «Профиль v2» gift bubbles. See og_drops.h.
*/
#include "oceangram/og_drops.h"

#include "oceangram/og_config.h"
#include "base/event_filter.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/style/style_core_scale.h"

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Oceangram {
namespace {

constexpr auto kPi = 3.14159265358979;
constexpr auto kBaseRadius = 23.;   // bubble radius in front, px before scaling
constexpr auto kGiftSize = 30.;     // gift inside a bubble in front
constexpr auto kHeldScale = 1.7;
constexpr auto kHoverScale = 1.12;
constexpr auto kBackScale = 0.74;   // a bubble behind the photo
constexpr auto kBackOpacity = 0.5;
constexpr auto kRingPeriod = 14.;   // s for one turn around the photo
constexpr auto kRingX = 3.0;        // ring half-width, in photo radii
constexpr auto kRingY = 0.95;       // ring half-height, in photo radii
constexpr auto kIdleSmoke = 0.4;
constexpr auto kHomeSpring = 7.;    // 1/s^2
constexpr auto kDamping = 3.2;      // 1/s
constexpr auto kMaxStep = 0.05;     // s
constexpr auto kDragThreshold = 4.; // px

bool Dragged = false;

bool &EnabledValue() {
	static auto result = Config::Bool(u"profile/v2"_q, false);
	return result;
}

[[nodiscard]] float64 Length(QPointF p) {
	return std::sqrt(p.x() * p.x() + p.y() * p.y());
}

[[nodiscard]] QColor WithAlpha(QColor color, float64 alpha) {
	color.setAlphaF(std::clamp(alpha, 0., 1.));
	return color;
}

[[nodiscard]] QColor BackdropColor(const QImage &bg) {
	auto result = QColor(120, 180, 255);
	if (!bg.isNull()) {
		const auto sampled = bg.pixelColor(bg.width() / 2, bg.height() / 2);
		if (sampled.alpha() > 60) {
			result = sampled;
		}
	}
	auto h = 0, s = 0, v = 0;
	result.getHsv(&h, &s, &v);
	return QColor::fromHsv(
		std::max(h, 0),
		std::min(255, int(s * 1.1)),
		std::max(v, 170));
}

// Tiny deterministic random, so a bubble's smoke keeps its shape.
class Random final {
public:
	explicit Random(int seed) : _state(uint32(seed) * 9301u + 49297u) {
	}
	[[nodiscard]] float64 next() {
		_state = _state * 1664525u + 1013904223u;
		return (_state >> 8) / float64(1u << 24);
	}

private:
	uint32 _state = 0;

};

} // namespace

GiftDrops::GiftDrops(
	Fn<void()> changed,
	Fn<QRect()> userpic,
	Fn<QSize()> area)
: _changed(std::move(changed))
, _userpic(std::move(userpic))
, _area(std::move(area))
, _animation([=](crl::time now) { step(now); })
, _ringSpeed(2. * kPi / kRingPeriod) {
}

GiftDrops::~GiftDrops() = default;

void GiftDrops::attach(not_null<QWidget*> topBar) {
	_topBar = topBar.get();
}

QWidget *GiftDrops::panel() const {
	auto result = _topBar.data();
	if (!result) {
		return nullptr;
	}
	// Up while the parents are as wide as the top bar: the scroll, the
	// section, the box. A wider one is the window around them.
	const auto width = result->width() + style::ConvertScale(4);
	for (auto w = result->parentWidget()
		; w && !w->isWindow()
		; w = w->parentWidget()) {
		if (w->width() > width) {
			break;
		}
		result = w;
	}
	return result;
}

QRectF GiftDrops::freeBounds() const {
	const auto host = panel();
	if (!host || host == _topBar.data()) {
		return QRectF(QPointF(), QSizeF(_area()));
	}
	return QRectF(
		QPointF(_topBar->mapFrom(host, QPoint())),
		QSizeF(host->size()));
}

bool GiftDrops::anyFree() const {
	for (const auto &drop : _drops) {
		if (drop.free) {
			return true;
		}
	}
	return false;
}

void GiftDrops::showOverlay() {
	const auto host = panel();
	if (!host || host == _topBar.data()) {
		return;
	}
	if (!_overlay || _overlay->parentWidget() != host) {
		_overlay = base::make_unique_q<Ui::RpWidget>(host);
		const auto raw = _overlay.get();
		raw->setAttribute(Qt::WA_TransparentForMouseEvents);
		raw->setAttribute(Qt::WA_NoSystemBackground);
		raw->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(raw);
			paintOverlay(p);
		}, raw->lifetime());
	}
	_overlay->setGeometry(host->rect());
	_overlay->show();
	_overlay->raise();
}

void GiftDrops::paintOverlay(QPainter &p) const {
	if (!_overlay || !_topBar) {
		return;
	}
	const auto host = _overlay->parentWidget();
	const auto offset = QPointF(_topBar->mapTo(host, QPoint()));
	for (auto i = 0; i != int(_drops.size()); ++i) {
		if (_drops[i].free && i < int(_frames.size())) {
			paintDrop(p, i, _drops[i].pos + offset, _frames[i], _bgs[i]);
		}
	}
}

bool GiftDrops::Enabled() {
	return EnabledValue();
}

void GiftDrops::SetEnabled(bool enabled) {
	EnabledValue() = enabled;
	Config::SetBool(u"profile/v2"_q, enabled);
}

int GiftDrops::RenderSize() {
	return style::ConvertScale(int(std::ceil(kGiftSize * kHeldScale)));
}

bool GiftDrops::TakeDragged() {
	return std::exchange(Dragged, false);
}

void GiftDrops::add(QPointF home) {
	Q_UNUSED(home);
	auto drop = Drop();
	drop.pos = QRectF(_userpic()).center();
	_drops.push_back(drop);
	for (auto i = 0; i != int(_drops.size()); ++i) {
		if (!_drops[i].free) {
			_drops[i].pos = slot(i);
		}
	}
	if (!_animation.animating()) {
		_last = crl::now();
		_animation.start();
	}
}

float64 GiftDrops::depth(int index) const {
	if (_drops[index].free) {
		return 1.;
	}
	const auto count = std::max(int(_drops.size()), 1);
	return std::sin(_ring + index * 2. * kPi / count);
}

QPointF GiftDrops::slot(int index) const {
	const auto userpic = QRectF(_userpic());
	const auto center = userpic.center();
	const auto photo = userpic.width() / 2.;
	const auto bubble = style::ConvertScale(kBaseRadius);
	const auto area = _area();
	const auto rx = std::max(
		std::min(photo * kRingX, area.width() / 2. - bubble * 1.25),
		photo + bubble);
	const auto ry = photo * kRingY;
	const auto count = std::max(int(_drops.size()), 1);
	const auto angle = _ring + index * 2. * kPi / count;
	return center + QPointF(rx * std::cos(angle), ry * std::sin(angle));
}

float64 GiftDrops::visualScale(int index) const {
	const auto &drop = _drops[index];
	if (drop.free) {
		return drop.scale;
	}
	const auto front = (depth(index) + 1.) / 2.;
	return drop.scale * (kBackScale + (1. - kBackScale) * front);
}

float64 GiftDrops::radius(int index) const {
	return style::ConvertScale(kBaseRadius)
		* std::max(visualScale(index), 0.01);
}

int GiftDrops::buttonRadius(int index) const {
	if (index < 0 || index >= int(_drops.size())) {
		return 0;
	} else if (!_drops[index].free && depth(index) < -0.3) {
		return 0; // behind the photo
	}
	return int(std::ceil(radius(index)));
}

bool GiftDrops::front(int index) const {
	if (index < 0 || index >= int(_drops.size())) {
		return false;
	}
	return depth(index) >= 0.;
}

QPointF GiftDrops::position(
		int index,
		float64 progress,
		const QRect &userpic) const {
	if (index < 0 || index >= int(_drops.size())) {
		return QRectF(userpic).center();
	}
	// While the top bar collapses the bubbles slide into the photo.
	const auto center = QRectF(userpic).center();
	return center + (_drops[index].pos - center) * progress;
}

void GiftDrops::track(int index, not_null<QWidget*> button) {
	button->setMouseTracking(true);
	base::install_event_filter(button, [=](not_null<QEvent*> e) {
		if (index >= int(_drops.size())) {
			return base::EventFilterResult::Continue;
		}
		const auto parentPos = [&](not_null<QEvent*> event) {
			const auto m = static_cast<QMouseEvent*>(event.get());
			return QPointF(button->mapToParent(m->position().toPoint()));
		};
		switch (e->type()) {
		case QEvent::Enter: _drops[index].hovered = true; break;
		case QEvent::Leave: _drops[index].hovered = false; break;
		case QEvent::MouseButtonPress: {
			const auto m = static_cast<QMouseEvent*>(e.get());
			if (m->button() == Qt::LeftButton) {
				const auto pos = parentPos(e);
				_held = index;
				_drops[index].free = true;
				_grabOffset = pos - _drops[index].pos;
				_dragTarget = _drops[index].pos;
				_dragStart = pos;
				_dragVelocity = QPointF();
				_dragLast = crl::now();
				_dragMoved = false;
				Dragged = false;
				showOverlay();
			}
		} break;
		case QEvent::MouseMove: if (_held == index) {
			const auto pos = parentPos(e);
			const auto now = crl::now();
			const auto bounds = freeBounds();
			const auto rr = radius(index);
			const auto target = QPointF(
				std::clamp(
					(pos - _grabOffset).x(),
					bounds.left() + rr,
					std::max(bounds.left() + rr, bounds.right() - rr)),
				std::clamp(
					(pos - _grabOffset).y(),
					bounds.top() + rr,
					std::max(bounds.top() + rr, bounds.bottom() - rr)));
			const auto dt = std::max(now - _dragLast, crl::time(1)) / 1000.;
			const auto velocity = (target - _dragTarget) / dt;
			_dragVelocity = _dragVelocity * 0.6 + velocity * 0.4;
			_dragTarget = target;
			_dragLast = now;
			if (Length(pos - _dragStart) > style::ConvertScale(kDragThreshold)) {
				_dragMoved = true;
			}
		} break;
		case QEvent::MouseButtonRelease: if (_held == index) {
			auto &drop = _drops[index];
			if (_dragMoved) {
				// A throw: keep the hand's speed, capped.
				const auto speed = Length(_dragVelocity);
				const auto max = style::ConvertScale(2400.);
				drop.vel = (speed > max)
					? (_dragVelocity * (max / speed))
					: _dragVelocity;
				if (crl::now() - _dragLast > 80) {
					drop.vel = QPointF(); // the mouse stopped before release
				}
				Dragged = true;
			}
			_held = -1;
		} break;
		default: break;
		}
		return base::EventFilterResult::Continue;
	});
}

void GiftDrops::step(crl::time now) {
	const auto dt = std::clamp((now - _last) / 1000., 0., kMaxStep);
	_last = now;
	if (_drops.empty() || dt <= 0.) {
		return;
	}
	// The ring stops while the mouse is over one of its bubbles.
	auto hovering = false;
	for (auto i = 0; i != int(_drops.size()); ++i) {
		const auto &drop = _drops[i];
		if (drop.hovered && !drop.free && i != _held && depth(i) >= -0.3) {
			hovering = true;
		}
	}
	const auto targetSpeed = hovering ? 0. : (2. * kPi / kRingPeriod);
	_ringSpeed += (targetSpeed - _ringSpeed) * (1. - std::exp(-dt * 5.));
	_ring = std::fmod(_ring + _ringSpeed * dt, 2. * kPi);

	const auto bounds = freeBounds();
	for (auto i = 0; i != int(_drops.size()); ++i) {
		auto &drop = _drops[i];
		const auto held = (i == _held);
		const auto targetScale = held
			? kHeldScale
			: (drop.hovered && !drop.free)
			? kHoverScale
			: 1.;
		// Appear by growing from nothing, then follow hover / hold softly.
		drop.scale += (targetScale - drop.scale) * (1. - std::exp(-dt * 12.));
		const auto targetSmoke = held ? 1. : kIdleSmoke;
		drop.smoke += (targetSmoke - drop.smoke)
			* (1. - std::exp(-dt * (held ? 6. : 3.)));

		const auto home = slot(i);
		if (!drop.free) {
			drop.pos = home;
			drop.vel = QPointF();
			continue;
		} else if (held) {
			const auto delta = _dragTarget - drop.pos;
			drop.vel = delta / std::max(dt, 0.001) * 0.5;
			drop.pos += delta * (1. - std::exp(-dt * 30.));
			continue;
		}
		// Thrown: fly, bounce off the edges, come back to the ring.
		drop.vel += (home - drop.pos) * kHomeSpring * dt;
		drop.vel *= std::exp(-kDamping * dt);
		drop.pos += drop.vel * dt;

		const auto r = radius(i);
		const auto bounce = [&](float64 &p, float64 &v, float64 lo, float64 hi) {
			if (p < lo) {
				p = lo;
				v = std::abs(v) * 0.6;
			} else if (p > hi) {
				p = hi;
				v = -std::abs(v) * 0.6;
			}
		};
		auto x = drop.pos.x(), y = drop.pos.y();
		auto vx = drop.vel.x(), vy = drop.vel.y();
		bounce(
			x,
			vx,
			bounds.left() + r,
			std::max(bounds.left() + r, bounds.right() - r));
		bounce(
			y,
			vy,
			bounds.top() + r,
			std::max(bounds.top() + r, bounds.bottom() - r));
		drop.pos = QPointF(x, y);
		drop.vel = QPointF(vx, vy);

		if (Length(home - drop.pos) < style::ConvertScale(2.)
			&& Length(drop.vel) < style::ConvertScale(60.)) {
			drop.free = false;
		}
	}
	_changed();
	if (_overlay && !_overlay->isHidden()) {
		if (anyFree()) {
			_overlay->update();
		} else {
			_overlay->hide();
		}
	}
}

void GiftDrops::paintSmoke(
		QPainter &p,
		float64 r,
		QColor color,
		float64 amount,
		int seed) const {
	const auto ratio = style::DevicePixelRatio();
	const auto size = int(std::ceil(r * 2.)) + 2;
	auto image = QImage(
		QSize(size, size) * ratio,
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(ratio);
	image.fill(Qt::transparent);
	{
		auto q = QPainter(&image);
		auto hq = PainterHighQualityEnabler(q);
		q.translate(size / 2., size / 2.);
		auto clip = QPainterPath();
		clip.addEllipse(QPointF(), r, r);
		q.setClipPath(clip);
		q.setPen(Qt::NoPen);

		// An uneven band of smoke all along the edge...
		auto band = QRadialGradient(QPointF(), r);
		band.setColorAt(0., WithAlpha(color, 0.));
		band.setColorAt(std::clamp(0.9 - 0.3 * amount, 0., 0.89), WithAlpha(color, 0.));
		band.setColorAt(0.93, WithAlpha(color, 0.35 * amount));
		band.setColorAt(1., WithAlpha(color, 0.2 * amount));
		q.setBrush(band);
		q.drawEllipse(QPointF(), r, r);

		// ...and soft puffs drifting slowly around it.
		const auto t = crl::now() / 1000.;
		auto random = Random(seed);
		constexpr auto kPuffs = 12;
		for (auto k = 0; k != kPuffs; ++k) {
			const auto a0 = (k + (random.next() - 0.5) * 0.9) / kPuffs * 2. * kPi;
			const auto speed = (random.next() - 0.5) * 0.3;
			const auto phase = random.next() * 6.;
			const auto puffSize = (0.14 + random.next() * 0.18) * (0.8 + 0.7 * amount);
			const auto alpha = 0.55 + random.next() * 0.4;
			const auto sx = 1.4 + random.next() * 0.9;
			const auto sy = 0.6 + random.next() * 0.4;
			const auto tilt = (random.next() - 0.5) * 0.7;

			const auto angle = a0 + t * speed + std::sin(t * 0.5 + phase) * 0.3;
			const auto distance = r * (0.92 - 0.1 * amount
				+ 0.08 * std::sin(t * 0.7 + phase * 1.7));
			const auto puff = r * puffSize * (0.85 + 0.2 * std::sin(t * 0.9 + phase)) * 1.6;
			q.save();
			q.translate(
				std::cos(angle) * distance,
				std::sin(angle) * distance);
			q.rotate((angle + kPi / 2. + tilt) * 180. / kPi);
			q.scale(sx, sy);
			auto gradient = QRadialGradient(QPointF(), puff);
			gradient.setColorAt(0., WithAlpha(color, alpha));
			gradient.setColorAt(0.5, WithAlpha(color, alpha * 0.6));
			gradient.setColorAt(1., WithAlpha(color, 0.));
			q.setBrush(gradient);
			q.drawEllipse(QPointF(), puff, puff);
			q.restore();
		}

		// Keep the middle clear: the gift must stay visible.
		q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
		auto mask = QRadialGradient(QPointF(), r);
		mask.setColorAt(0., QColor(0, 0, 0, 255));
		mask.setColorAt(0.62 - 0.3 * amount, QColor(0, 0, 0, 255));
		mask.setColorAt(0.86 - 0.12 * amount, QColor(0, 0, 0, 102));
		mask.setColorAt(1., QColor(0, 0, 0, 0));
		q.setBrush(mask);
		q.drawEllipse(QPointF(), r, r);
	}
	p.save();
	p.setOpacity(p.opacity() * std::min(1., amount * 1.1));
	p.drawImage(QRectF(-size / 2., -size / 2., size, size), image);
	p.restore();
}

void GiftDrops::paint(
		QPainter &p,
		int index,
		QPointF center,
		const QImage &frame,
		const QImage &bg) const {
	if (index < 0 || index >= int(_drops.size())) {
		return;
	}
	if (int(_frames.size()) != int(_drops.size())) {
		_frames.resize(_drops.size());
		_bgs.resize(_drops.size());
	}
	// The top bar keeps the gift animation going; the layer draws a free one.
	_frames[index] = frame;
	_bgs[index] = bg;
	if (_drops[index].free && _overlay && !_overlay->isHidden()) {
		return;
	}
	paintDrop(p, index, center, frame, bg);
}

void GiftDrops::paintDrop(
		QPainter &p,
		int index,
		QPointF center,
		const QImage &frame,
		const QImage &bg) const {
	const auto &drop = _drops[index];
	const auto r = radius(index);
	if (r < 1.) {
		return;
	}
	if (int(_colors.size()) != int(_drops.size())) {
		_colors.assign(_drops.size(), QColor());
	}
	if (!_colors[index].isValid()) {
		_colors[index] = BackdropColor(bg);
	}
	const auto color = _colors[index];
	const auto front = (depth(index) + 1.) / 2.;
	const auto alpha = drop.free
		? 1.
		: (kBackOpacity + (1. - kBackOpacity) * front);

	auto hq = PainterHighQualityEnabler(p);
	p.save();
	p.translate(center);
	p.setOpacity(p.opacity() * alpha);

	// Jelly: a thrown bubble stretches along its way (a held one barely).
	const auto speed = Length(drop.vel);
	const auto stretch = std::min(speed / style::ConvertScale(1600.), 0.22)
		* ((index == _held) ? 0.25 : 1.);
	if (stretch > 0.01) {
		const auto angle = std::atan2(drop.vel.y(), drop.vel.x()) * 180. / kPi;
		p.rotate(angle);
		p.scale(1. + stretch, 1. - stretch * 0.6);
		p.rotate(-angle);
	}
	const auto circle = QRectF(-r, -r, 2 * r, 2 * r);
	p.setPen(Qt::NoPen);

	// Clear glass, barely tinted.
	auto body = QRadialGradient(QPointF(), r);
	body.setColorAt(0.0, WithAlpha(color, 0.10));
	body.setColorAt(0.6, WithAlpha(color, 0.06));
	body.setColorAt(1.0, WithAlpha(color, 0.0));
	p.setBrush(body);
	p.drawEllipse(circle);

	// Coloured smoke inside the edge: a little at rest, a lot when held.
	paintSmoke(p, r, color, drop.smoke, index + 3);

	// The gift.
	if (!frame.isNull()) {
		const auto size = style::ConvertScale(kGiftSize) * visualScale(index);
		p.drawImage(QRectF(-size / 2, -size / 2, size, size), frame);
	}

	// Soft glow along the inner edge, in the backdrop colour.
	auto glow = QRadialGradient(QPointF(), r);
	glow.setColorAt(0.0, WithAlpha(color, 0.));
	glow.setColorAt(0.62, WithAlpha(color, 0.));
	glow.setColorAt(0.86, WithAlpha(color, 0.28 * (1. - 0.7 * drop.smoke)));
	glow.setColorAt(0.97, WithAlpha(color, 0.62 * (1. - 0.5 * drop.smoke)));
	glow.setColorAt(1.0, WithAlpha(color, 0.75));
	p.setBrush(glow);
	p.drawEllipse(circle);

	// Thin rim: the colour, and a hair of white at the top left.
	p.setBrush(Qt::NoBrush);
	const auto rim = circle.marginsRemoved(QMarginsF(0.5, 0.5, 0.5, 0.5));
	p.setPen(QPen(WithAlpha(color, 0.85), std::max(1., r / 24.)));
	p.drawEllipse(rim);
	p.setPen(QPen(QColor(255, 255, 255, 90), std::max(1., r / 24.)));
	p.drawArc(rim, 81 * 16, 90 * 16);

	// A small glare top-left and a spark bottom-right.
	p.setPen(Qt::NoPen);
	p.save();
	p.translate(-r * 0.4, -r * 0.5);
	p.rotate(-35.);
	p.scale(1., 0.5);
	auto glare = QRadialGradient(QPointF(), r * 0.3);
	glare.setColorAt(0.0, QColor(255, 255, 255, 153));
	glare.setColorAt(1.0, QColor(255, 255, 255, 0));
	p.setBrush(glare);
	p.drawEllipse(QPointF(), r * 0.3, r * 0.3);
	p.restore();

	auto spark = QRadialGradient(QPointF(r * 0.5, r * 0.52), r * 0.12);
	spark.setColorAt(0.0, QColor(255, 255, 255, 115));
	spark.setColorAt(1.0, QColor(255, 255, 255, 0));
	p.setBrush(spark);
	p.drawEllipse(QPointF(r * 0.5, r * 0.52), r * 0.12, r * 0.12);

	p.restore();
}

} // namespace Oceangram
