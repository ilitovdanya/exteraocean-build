/*
ExteraOcean Desktop: keeps messages that other people delete.
*/
#include "oceangram/og_deleted.h"

#include "history/history.h"
#include "history/history_item.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "oceangram/og_config.h"
#include "ui/painter.h"

#include <QtGui/QPainterPath>

#include <set>

namespace Oceangram::Deleted {
namespace {

using Key = std::pair<uint64, FullMsgId>;

std::set<Key> &Kept() {
	static auto result = std::set<Key>();
	return result;
}

[[nodiscard]] Key KeyOf(not_null<const HistoryItem*> item) {
	return { item->history()->session().uniqueId(), item->fullId() };
}

bool &EnabledValue() {
	static auto result = Config::Bool(u"deleted/keep"_q, true);
	return result;
}

} // namespace

bool Enabled() {
	return EnabledValue();
}

void SetEnabled(bool enabled) {
	EnabledValue() = enabled;
	Config::SetBool(u"deleted/keep"_q, enabled);
}

bool Keep(not_null<HistoryItem*> item) {
	if (!Enabled() || item->isService() || !item->isRegular()) {
		return false;
	}
	if (Kept().emplace(KeyOf(item)).second) {
		item->history()->owner().notifyItemDataChange(item);
	}
	return true;
}

bool Is(not_null<const HistoryItem*> item) {
	return !Kept().empty() && Kept().contains(KeyOf(item));
}

int MarkWidth() {
	return style::ConvertScale(15);
}

void PaintMark(QPainter &p, int left, int textTop, int textAscent) {
	// Designed on a 12x12 grid; the can's middle sits on the digits' middle.
	const auto s = style::ConvertScaleExact(1.);
	const auto x0 = left + style::ConvertScaleExact(1.);
	const auto y0 = textTop + textAscent - 11.6 * s;
	const auto pt = [&](float64 x, float64 y) {
		return QPointF(x0 + x * s, y0 + y * s);
	};
	auto hq = PainterHighQualityEnabler(p);
	p.save();
	auto pen = QPen(p.pen().color(), 1.2 * s);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	// Lid and handle.
	p.drawLine(pt(1., 2.6), pt(11., 2.6));
	auto handle = QPainterPath();
	handle.moveTo(pt(4.4, 2.6));
	handle.lineTo(pt(4.4, 1.5));
	handle.quadTo(pt(4.4, 0.7), pt(5.2, 0.7));
	handle.lineTo(pt(6.8, 0.7));
	handle.quadTo(pt(7.6, 0.7), pt(7.6, 1.5));
	handle.lineTo(pt(7.6, 2.6));
	p.drawPath(handle);

	// The can, narrowing a little towards its rounded bottom.
	auto body = QPainterPath();
	body.moveTo(pt(2.3, 4.2));
	body.lineTo(pt(2.9, 10.3));
	body.quadTo(pt(3.05, 11.4), pt(4.1, 11.4));
	body.lineTo(pt(7.9, 11.4));
	body.quadTo(pt(8.95, 11.4), pt(9.1, 10.3));
	body.lineTo(pt(9.7, 4.2));
	p.drawPath(body);

	// Two ribs.
	pen.setWidthF(1.05 * s);
	p.setPen(pen);
	p.drawLine(pt(5., 5.7), pt(5., 9.6));
	p.drawLine(pt(7., 5.7), pt(7., 9.6));
	p.restore();
}

} // namespace Oceangram::Deleted
