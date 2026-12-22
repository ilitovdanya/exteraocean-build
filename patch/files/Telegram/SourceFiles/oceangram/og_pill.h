/*
ExteraOcean Desktop: the look of the profile «Баланс» pill (Telegram's
Info::Profile::BalancePill, restyled). Liquid glass without an outline and
the Gram mark instead of the diamond:
- on a gift backdrop: glass over the backdrop, the mark in the backdrop's
  colour (lightened enough to be seen on dark backdrops);
- no backdrop, light theme: a white pill, blue mark;
- no backdrop, dark theme: a pill in the theme's colour, blue mark.
*/
#pragma once

#include <QtGui/QColor>
#include <QtGui/QImage>

#include <optional>

class QPainter;
class QRectF;

namespace Oceangram::Pill {

[[nodiscard]] QImage GramMark(int size, std::optional<QColor> backdrop);

void PaintBackground(
	QPainter &p,
	const QRectF &rect,
	std::optional<QColor> backdrop);

// Text colour on a pill without a backdrop (the white one needs dark text).
[[nodiscard]] bool LightPill(std::optional<QColor> backdrop);

} // namespace Oceangram::Pill
