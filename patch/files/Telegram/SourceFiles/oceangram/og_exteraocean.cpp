/*
ExteraOcean Desktop: the «ExteraOcean» settings window. See og_exteraocean.h.
*/
#include "oceangram/og_exteraocean.h"

#include "oceangram/og_deleted.h"
#include "oceangram/og_drops.h"
#include "oceangram/og_ghost.h"
#include "oceangram/og_plugins.h"
#include "oceangram/og_strings.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

namespace Oceangram {
namespace {

void AddHeader(not_null<Ui::GenericBox*> box, const QString &text) {
	box->addRow(
		object_ptr<Ui::FlatLabel>(
			box,
			rpl::single(Ui::Text::Bold(text)),
			st::boxLabel),
		st::boxPadding);
}

void AddAbout(not_null<Ui::VerticalLayout*> container, const QString &text) {
	container->add(
		object_ptr<Ui::FlatLabel>(container, text, st::boxDividerLabel),
		st::boxRowPadding);
}

not_null<Ui::Checkbox*> AddCheckbox(
		not_null<Ui::VerticalLayout*> container,
		const QString &text,
		bool checked,
		Fn<void(bool)> changed,
		int indent = 0) {
	const auto result = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			text,
			checked,
			st::defaultBoxCheckbox),
		style::margins(
			st::boxRowPadding.left() + indent,
			st::boxPadding.bottom(),
			st::boxRowPadding.right(),
			st::boxPadding.bottom()));
	result->checkedChanges(
	) | rpl::on_next(std::move(changed), result->lifetime());
	return result;
}

void ShowBox(not_null<Window::SessionController*> controller) {
	controller->uiShow()->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(u"ExteraOcean"_q);
		box->setWidth(st::boxWideWidth);
		const auto content = box->verticalLayout();

		// Ghost mode.
		AddHeader(box, Tr(u"Режим призрака"_q, u"Ghost mode"_q));
		AddCheckbox(
			content,
			Tr(u"Режим призрака"_q, u"Ghost mode"_q),
			Ghost::Enabled(),
			[](bool checked) { Ghost::SetEnabled(checked); });
		const auto parts = content->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				content,
				object_ptr<Ui::VerticalLayout>(content)));
		const auto inner = parts->entity();
		const auto indent = st::defaultBoxCheckbox.checkPosition.x()
			+ st::defaultCheck.diameter
			+ st::defaultBoxCheckbox.textPosition.x();
		const auto part = [&](Ghost::Part which, const QString &text) {
			AddCheckbox(
				inner,
				text,
				Ghost::PartEnabled(which),
				[=](bool checked) { Ghost::SetPartEnabled(which, checked); },
				indent);
		};
		part(
			Ghost::Part::ReadReceipts,
			Tr(u"Не отправлять «прочитано»"_q, u"Don't send read receipts"_q));
		part(
			Ghost::Part::Typing,
			Tr(u"Не отправлять «печатает»"_q, u"Don't send «typing»"_q));
		part(
			Ghost::Part::Online,
			Tr(u"Не показывать «в сети»"_q, u"Don't show «online»"_q));
		part(
			Ghost::Part::Stories,
			Tr(u"Смотреть истории незаметно"_q, u"View stories unseen"_q));
		parts->toggleOn(Ghost::EnabledValue());
		parts->finishAnimating();
		AddAbout(content, Tr(
			u"Собеседники не видят, что вы прочитали сообщение, печатаете "
			u"или в сети. Когда вы сами отправляете сообщение в чат, "
			u"Telegram считает чат прочитанным и показывает вас в сети."_q,
			u"Others don't see that you read their messages, type or are "
			u"online. When you send a message to a chat yourself, Telegram "
			u"marks that chat read and shows you online."_q));

		// Messages.
		AddHeader(box, Tr(u"Сообщения"_q, u"Messages"_q));
		AddCheckbox(
			content,
			Tr(u"Сохранять удалённые сообщения"_q, u"Keep deleted messages"_q),
			Deleted::Enabled(),
			[](bool checked) { Deleted::SetEnabled(checked); });
		AddAbout(content, Tr(
			u"Удалённые собеседником сообщения остаются в чате "
			u"полупрозрачными, с серым значком корзины у времени, до "
			u"закрытия приложения."_q,
			u"Messages deleted by others stay in the chat, faded, with a "
			u"grey trash icon next to the time, until the app is closed."_q));

		// Profile.
		AddHeader(box, Tr(u"Профиль"_q, u"Profile"_q));
		AddCheckbox(
			content,
			Tr(u"Профиль v2"_q, u"Profile v2"_q),
			GiftDrops::Enabled(),
			[](bool checked) { GiftDrops::SetEnabled(checked); });
		AddAbout(content, Tr(
			u"Подарки в профиле кружат вокруг аватарки в стеклянных "
			u"пузырях; их можно схватить мышкой и бросить."_q,
			u"Gifts in profiles circle the photo in glass bubbles; you can "
			u"grab them with the mouse and throw them."_q));

		// Plugins.
		AddHeader(box, Tr(u"Плагины"_q, u"Plugins"_q));
		const auto plugins = box->addRow(
			object_ptr<Ui::LinkButton>(
				box,
				Tr(u"Открыть плагины"_q, u"Open plugins"_q)),
			st::boxPadding);
		plugins->setClickedCallback([=] {
			Plugins::ShowBox(controller);
		});

		box->addButton(rpl::single(Tr(u"Закрыть"_q, u"Close"_q)), [=] {
			box->closeBox();
		});
	}));
}

} // namespace

void ShowExteraOceanSettings(not_null<Window::SessionController*> controller) {
	ShowBox(controller);
}

} // namespace Oceangram
