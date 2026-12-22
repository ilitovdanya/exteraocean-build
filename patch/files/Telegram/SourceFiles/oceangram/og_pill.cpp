/*
ExteraOcean Desktop: the balance pill's look. See og_pill.h.
*/
#include "oceangram/og_pill.h"

#include "ui/color_contrast.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "styles/style_basic.h"

#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtSvg/QSvgRenderer>

#include <algorithm>

namespace Oceangram::Pill {
namespace {

// The Gram mark: a diamond with a four-point star (owner's SVG).
constexpr auto kGramSvg = R"(<svg width="100" height="100" viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg"><path d="M66.523 11.333H33.477c-4.401 0-6.601 0-8.592.616a13.792 13.792 0 0 0-4.808 2.625c-1.594 1.341-2.784 3.192-5.164 6.894L4.408 37.81c-1.572 2.446-2.358 3.67-2.572 4.956a6.322 6.322 0 0 0 .362 3.37c.482 1.212 1.51 2.24 3.567 4.296l39.033 39.034c1.821 1.82 2.731 2.731 3.781 3.072.924.3 1.918.3 2.842 0 1.05-.34 1.96-1.251 3.78-3.072l39.035-39.034c2.056-2.056 3.084-3.084 3.566-4.296a6.32 6.32 0 0 0 .362-3.37c-.214-1.287-1-2.51-2.572-4.956L85.087 21.47c-2.38-3.703-3.57-5.554-5.164-6.895a13.792 13.792 0 0 0-4.808-2.625c-1.99-.616-4.191-.616-8.592-.616z" fill="%1"/><path d="M60.268 24.224c.537-1.45 2.59-1.45 3.126 0l3.71 10.027a2.2 2.2 0 0 0 1.3 1.3l10.027 3.71c1.451.537 1.451 2.59 0 3.126l-10.027 3.71a2.2 2.2 0 0 0-1.3 1.3l-3.71 10.027c-.537 1.451-2.59 1.451-3.126 0l-3.71-10.027a2.2 2.2 0 0 0-1.3-1.3l-10.027-3.71c-1.451-.537-1.451-2.589 0-3.126l10.027-3.71a2.2 2.2 0 0 0 1.3-1.3l3.71-10.027z" fill="%2"/></svg>)";

const auto kGramBlue = QColor(0x30, 0xA1, 0xF5);

[[nodiscard]] bool LightTheme() {
	return Ui::IsLightBackground(st::windowBg->c);
}

// The backdrop colour, light enough to stand out on the glass.
[[nodiscard]] QColor MarkColor(const QColor &backdrop) {
	auto h = 0.f, s = 0.f, l = 0.f, a = 0.f;
	backdrop.getHslF(&h, &s, &l, &a);
	return QColor::fromHslF(
		std::max(float(h), 0.f),
		std::min(float(s * 1.1f), 1.f),
		std::max(float(l), 0.72f));
}

[[nodiscard]] QColor StarColor(const QColor &backdrop) {
	auto h = 0.f, s = 0.f, l = 0.f, a = 0.f;
	backdrop.getHslF(&h, &s, &l, &a);
	// A grey / black backdrop gives a silver mark: a dark star reads better.
	return (s < 0.12f) ? QColor(0x1e, 0x1e, 0x22) : QColor(Qt::white);
}

} // namespace

bool LightPill(std::optional<QColor> backdrop) {
	return !backdrop && LightTheme();
}

QImage GramMark(int size, std::optional<QColor> backdrop) {
	const auto diamond = backdrop ? MarkColor(*backdrop) : kGramBlue;
	const auto star = backdrop ? StarColor(*backdrop) : QColor(Qt::white);
	const auto svg = QString::fromUtf8(kGramSvg).arg(
		diamond.name(QColor::HexRgb),
		star.name(QColor::HexRgb)).toUtf8();
	const auto ratio = style::DevicePixelRatio();
	auto image = QImage(
		QSize(size, size) * ratio,
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(ratio);
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		auto renderer = QSvgRenderer(svg);
		renderer.render(&p, QRectF(0, 0, size, size));
	}
	return image;
}

void PaintBackground(
		QPainter &p,
		const QRectF &rect,
		std::optional<QColor> backdrop) {
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = rect.height() / 2.;
	auto shape = QPainterPath();
	shape.addRoundedRect(rect, radius, radius);
	p.setPen(Qt::NoPen);

	if (backdrop) {
		// Liquid glass: the backdrop shows through, lighter at the top.
		auto body = QLinearGradient(rect.topLeft(), rect.bottomLeft());
		body.setColorAt(0., QColor(255, 255, 255, 66));
		body.setColorAt(0.6, QColor(255, 255, 255, 26));
		body.setColorAt(1., QColor(255, 255, 255, 41));
		p.fillPath(shape, body);
	} else if (LightTheme()) {
		// White, with a soft shadow so it doesn't melt into a white header.
		auto shadow = QPainterPath();
		shadow.addRoundedRect(rect.translated(0, 1.), radius, radius);
		p.fillPath(shadow, QColor(20, 40, 70, 28));
		p.fillPath(shape, QColor(255, 255, 255));
	} else {
		// The theme's own colour, a little lighter than the window.
		const auto base = st::windowBg->c;
		const auto lighter = Ui::BlendColors(base, st::windowFg->c, 0.09);
		auto body = QLinearGradient(rect.topLeft(), rect.bottomLeft());
		body.setColorAt(0., Ui::BlendColors(lighter, st::windowFg->c, 0.03));
		body.setColorAt(1., lighter);
		p.fillPath(shape, body);
	}

	// A faint gloss along the top, no outline.
	p.save();
	p.setClipPath(shape);
	const auto gloss = QRectF(
		rect.x() + radius * 0.6,
		rect.y() + rect.height() * 0.06,
		rect.width() - radius * 1.2,
		rect.height() * 0.45);
	auto shine = QLinearGradient(gloss.topLeft(), gloss.bottomLeft());
	const auto top = backdrop ? 40 : LightTheme() ? 0 : 14;
	shine.setColorAt(0., QColor(255, 255, 255, top));
	shine.setColorAt(1., QColor(255, 255, 255, 0));
	p.setBrush(shine);
	p.drawRoundedRect(gloss, gloss.height() / 2., gloss.height() / 2.);
	p.restore();
}

} // namespace Oceangram::Pill
