/*
ExteraOcean Desktop: plugins. See og_plugins.h.

The plugin host (python\exteraocean\host.py) talks JSON lines over stdin /
stdout: each request carries "rid" and gets one answer with the same "rid";
lines with "ev" are events (bulletin, clipboard, message to send), handled
on the main thread after the current call returns.
*/
#include "oceangram/og_plugins.h"

#include "oceangram/og_config.h"
#include "oceangram/og_strings.h"
#include "api/api_common.h"
#include "base/algorithm.h"
#include "apiwrap.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "settings.h"
#include "ui/abstract_button.h"
#include "ui/boxes/confirm_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/text.h"
#include "ui/qt_object_factory.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainterPath>

#include <array>
#include <map>
#include <memory>

namespace Oceangram::Plugins {
namespace {

constexpr auto kStartTimeout = 15000; // ms: Python start and plugins load
constexpr auto kSendTimeout = 3000;
constexpr auto kMenuTimeout = 1500;
constexpr auto kCallTimeout = 5000;
constexpr auto kMaxStarts = 5;
constexpr auto kChannelShift = 1000000000000LL;

bool SendingFromPlugin = false;

[[nodiscard]] QString PluginsDir() {
	return cWorkingDir() + u"tdata/plugins/"_q;
}

[[nodiscard]] QString RuntimeDir() {
	return QCoreApplication::applicationDirPath() + u"/python/"_q;
}

[[nodiscard]] bool HasPlugins() {
	return !QDir(PluginsDir()).entryList(
		{ u"*.plugin"_q },
		QDir::Files).isEmpty();
}

[[nodiscard]] int64 DialogId(not_null<PeerData*> peer) {
	const auto id = peer->id;
	if (peerIsUser(id)) {
		return int64(peerToUser(id).bare);
	} else if (peerIsChat(id)) {
		return -int64(peerToChat(id).bare);
	} else if (peerIsChannel(id)) {
		return -kChannelShift - int64(peerToChannel(id).bare);
	}
	return 0;
}

[[nodiscard]] PeerId PeerFromDialogId(int64 id) {
	if (id > 0) {
		return peerFromUser(UserId(BareId(id)));
	} else if (id < -kChannelShift) {
		return peerFromChannel(ChannelId(BareId(-(id + kChannelShift))));
	} else if (id < 0) {
		return peerFromChat(ChatId(BareId(-id)));
	}
	return PeerId();
}

[[nodiscard]] Window::Controller *ActiveWindow() {
	return Core::App().activeWindow();
}

void ShowToast(const QString &text) {
	if (const auto window = ActiveWindow(); window && !text.isEmpty()) {
		window->uiShow()->showToast(text);
	}
}

void SendFromPlugin(int64 dialogId, const QString &text, int64 replyTo) {
	const auto window = ActiveWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	const auto peerId = PeerFromDialogId(dialogId);
	if (!controller || !peerId || text.isEmpty()) {
		return;
	}
	const auto session = &controller->session();
	const auto history = session->data().history(peerId);
	auto action = Api::SendAction(history);
	if (replyTo > 0) {
		action.replyTo.messageId = FullMsgId(peerId, MsgId(replyTo));
	}
	auto message = Api::MessageToSend(action);
	message.textWithTags = TextWithTags{ text, {} };
	SendingFromPlugin = true;
	session->api().sendMessage(std::move(message));
	SendingFromPlugin = false;
}

class Host final : public QObject {
public:
	static Host &Instance() {
		static const auto instance = new Host();
		return *instance;
	}

	// Answer to the request, or nothing if the host is missing, broken or slow.
	std::optional<QJsonObject> call(QJsonObject request, int timeout) {
		const auto started = ensure();
		if (!started) {
			return std::nullopt;
		} else if (*started) {
			timeout = std::max(timeout, kStartTimeout);
		}
		const auto rid = ++_lastRid;
		request.insert(u"rid"_q, rid);
		_process->write(
			QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
		_process->waitForBytesWritten(1000);

		auto timer = QElapsedTimer();
		timer.start();
		while (!_answers.contains(rid)) {
			const auto left = timeout - int(timer.elapsed());
			if (left <= 0
				|| !_process
				|| _process->state() != QProcess::Running) {
				break;
			}
			_process->waitForReadyRead(left);
			readAvailable();
		}
		const auto i = _answers.find(rid);
		if (i == end(_answers)) {
			_answers.clear(); // a late answer would only stay here forever
			return std::nullopt;
		}
		auto result = std::move(i->second);
		_answers.erase(i);
		return result;
	}

	void stop() {
		if (!_process) {
			return;
		}
		if (_process->state() == QProcess::Running) {
			_process->write(R"({"cmd":"shutdown"})" "\n");
			_process->waitForBytesWritten(500);
			if (!_process->waitForFinished(1500)) {
				_process->kill();
				_process->waitForFinished(500);
			}
		}
		_process = nullptr;
	}

	[[nodiscard]] QString runtimeError() const {
		return _runtimeError;
	}

private:
	Host() {
		connect(qApp, &QCoreApplication::aboutToQuit, this, [=] {
			stop();
		});
	}

	// nullopt: can't run; true: just started; false: was running.
	std::optional<bool> ensure() {
		if (_process && _process->state() == QProcess::Running) {
			return false;
		}
		_process = nullptr;
		_buffer.clear();
		_answers.clear();
		const auto runtime = RuntimeDir();
#ifdef Q_OS_WIN
		const auto python = runtime + u"python.exe"_q;
#else // Q_OS_WIN
		const auto python = QFile::exists(runtime + u"bin/python3"_q)
			? (runtime + u"bin/python3"_q)
			: u"python3"_q;
#endif // Q_OS_WIN
		const auto script = runtime + u"exteraocean/host.py"_q;
		if (!QFile::exists(script)) {
			_runtimeError = u"Python для плагинов не найден"_q;
			return std::nullopt;
		} else if (_starts >= kMaxStarts) {
			_runtimeError = u"Среда плагинов падает, перезапустите приложение"_q;
			return std::nullopt;
		}
		++_starts;
		QDir().mkpath(PluginsDir());

		_process = std::make_unique<QProcess>();
		_process->setProgram(python);
		_process->setArguments({
			u"-B"_q,
			u"-X"_q,
			u"utf8"_q,
			u"-u"_q,
			script,
			QDir::toNativeSeparators(PluginsDir()),
		});
		_process->setWorkingDirectory(PluginsDir());
		_process->setStandardErrorFile(PluginsDir() + u"host-errors.log"_q);
#ifdef Q_OS_WIN
		_process->setCreateProcessArgumentsModifier([](
				QProcess::CreateProcessArguments *args) {
			args->flags |= 0x08000000; // CREATE_NO_WINDOW
		});
#endif // Q_OS_WIN
		connect(
			_process.get(),
			&QProcess::readyReadStandardOutput,
			this,
			[=] { readAvailable(); });
		_process->start();
		if (!_process->waitForStarted(5000)) {
			_runtimeError = _process->errorString();
			_process = nullptr;
			return std::nullopt;
		}
		_runtimeError = QString();
		return true;
	}

	void readAvailable() {
		if (!_process) {
			return;
		}
		_buffer += _process->readAllStandardOutput();
		auto from = 0;
		while (true) {
			const auto end = _buffer.indexOf('\n', from);
			if (end < 0) {
				break;
			}
			handleLine(_buffer.mid(from, end - from));
			from = end + 1;
		}
		_buffer.remove(0, from);
	}

	void handleLine(const QByteArray &line) {
		const auto document = QJsonDocument::fromJson(line);
		if (!document.isObject()) {
			return;
		}
		const auto object = document.object();
		if (object.contains(u"rid"_q)) {
			_answers[object.value(u"rid"_q).toInt()] = object;
		} else if (object.contains(u"ev"_q)) {
			// Not inside a call: an event may send a message, which calls us.
			crl::on_main([=] { HandleEvent(object); });
		}
	}

	static void HandleEvent(const QJsonObject &event) {
		const auto name = event.value(u"ev"_q).toString();
		if (name == u"toast"_q) {
			ShowToast(event.value(u"text"_q).toString());
		} else if (name == u"clipboard"_q) {
			QGuiApplication::clipboard()->setText(
				event.value(u"text"_q).toString());
		} else if (name == u"send"_q) {
			SendFromPlugin(
				int64(event.value(u"peer"_q).toDouble()),
				event.value(u"text"_q).toString(),
				int64(event.value(u"reply_to"_q).toDouble()));
		}
	}

	std::unique_ptr<QProcess> _process;
	QByteArray _buffer;
	std::map<int, QJsonObject> _answers;
	int _lastRid = 0;
	int _starts = 0;
	QString _runtimeError;

};

std::optional<QJsonObject> Call(QJsonObject request, int timeout = kCallTimeout) {
	auto result = Host::Instance().call(std::move(request), timeout);
	if (result && result->contains(u"fail"_q)) {
		ShowToast(Tr(u"Плагины: "_q, u"Plugins: "_q)
			+ result->value(u"fail"_q).toString());
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] QString RuntimeErrorText() {
	const auto error = Host::Instance().runtimeError();
	return error.isEmpty()
		? Tr(u"Плагины не отвечают"_q, u"Plugins don't respond"_q)
		: error;
}

[[nodiscard]] QJsonObject MessageJson(not_null<HistoryItem*> item) {
	return QJsonObject{
		{ u"id"_q, double(item->id.bare) },
		{ u"peer"_q, double(DialogId(item->history()->peer)) },
		{ u"from"_q, double(DialogId(item->from())) },
		{ u"text"_q, item->originalText().text },
		{ u"date"_q, double(item->date()) },
		{ u"out"_q, item->out() },
	};
}

rpl::event_stream<> &ListChanges() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] int S(float64 value) {
	return int(base::SafeRound(style::ConvertScaleExact(value)));
}

struct PluginInfo {
	QString id;
	QString name;
	QString version;
	QString author;
	QString description;
	QString error;
	bool enabled = false;
	bool hasSettings = false;
};

[[nodiscard]] PluginInfo ParsePlugin(const QJsonObject &plugin) {
	return {
		.id = plugin.value(u"id"_q).toString(),
		.name = plugin.value(u"name"_q).toString(),
		.version = plugin.value(u"version"_q).toString(),
		.author = plugin.value(u"author"_q).toString(),
		.description = plugin.value(u"description"_q).toString(),
		.error = plugin.value(u"error"_q).toString(),
		.enabled = plugin.value(u"enabled"_q).toBool(),
		.hasSettings = plugin.value(u"has_settings"_q).toBool(),
	};
}

[[nodiscard]] QString Initials(const QString &name) {
	static const auto split = QRegularExpression(u"[\\s_\\-.]+"_q);
	auto result = QString();
	for (const auto &word : name.split(split, Qt::SkipEmptyParts)) {
		const auto first = word.at(0);
		if (first.isLetterOrNumber()) {
			result += first.toUpper();
		}
		if (result.size() == 2) {
			break;
		}
	}
	return result.isEmpty() ? u"P"_q : result;
}

// The plugin's tile: a gradient picked by its id, as Telegram picks
// userpic colours, with the name's initials.
void PaintAvatar(
		QPainter &p,
		QRect rect,
		const QString &id,
		const QString &name) {
	constexpr auto kColors = std::array<std::array<uint32, 2>, 7>{ {
		{ 0xFF885E, 0xFF516A },
		{ 0xFFCD6A, 0xFFA85C },
		{ 0xE0A2F3, 0xD669ED },
		{ 0xA0DE7E, 0x54CB68 },
		{ 0x53EDD6, 0x28C9B7 },
		{ 0x72D5FD, 0x2A9EF1 },
		{ 0x82B1FF, 0x665FFF },
	} };
	const auto &pair = kColors[qHash(id) % kColors.size()];
	auto gradient = QLinearGradient(rect.topLeft(), rect.bottomRight());
	gradient.setColorAt(0., QColor::fromRgb(pair[0]));
	gradient.setColorAt(1., QColor::fromRgb(pair[1]));
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(gradient);
	const auto radius = rect.width() * 0.3;
	p.drawRoundedRect(rect, radius, radius);

	// A soft gloss on the top half.
	auto gloss = QLinearGradient(rect.topLeft(), rect.bottomLeft());
	gloss.setColorAt(0., QColor(255, 255, 255, 56));
	gloss.setColorAt(0.55, QColor(255, 255, 255, 0));
	p.setBrush(gloss);
	p.drawRoundedRect(rect, radius, radius);

	auto font = st::semiboldFont->f;
	font.setPixelSize(std::max(rect.height() * 2 / 5, 1));
	p.setFont(font);
	p.setPen(QColor(255, 255, 255));
	p.drawText(rect, Qt::AlignCenter, Initials(name));
}

// A white puzzle piece on a blue gradient tile: the plugins window's top.
void PaintPluginsLogo(QPainter &p, QRect rect) {
	auto hq = PainterHighQualityEnabler(p);
	auto gradient = QLinearGradient(rect.topLeft(), rect.bottomRight());
	gradient.setColorAt(0., QColor(0x72, 0xD5, 0xFD));
	gradient.setColorAt(1., QColor(0x66, 0x5F, 0xFF));
	p.setPen(Qt::NoPen);
	p.setBrush(gradient);
	const auto radius = rect.width() * 0.3;
	p.drawRoundedRect(rect, radius, radius);

	const auto u = rect.width() / 24.;
	const auto pt = [&](float64 x, float64 y) {
		return QPointF(rect.x() + x * u, rect.y() + y * u);
	};
	auto piece = QPainterPath();
	piece.moveTo(pt(6., 8.));
	piece.lineTo(pt(9.7, 8.));
	piece.cubicTo(pt(9.1, 4.9), pt(14.9, 4.9), pt(14.3, 8.));
	piece.lineTo(pt(18., 8.));
	piece.lineTo(pt(18., 11.7));
	piece.cubicTo(pt(21.1, 11.1), pt(21.1, 16.9), pt(18., 16.3));
	piece.lineTo(pt(18., 19.));
	piece.lineTo(pt(6., 19.));
	piece.closeSubpath();
	auto pen = QPen(QColor(255, 255, 255), 1.6 * u);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(QColor(255, 255, 255));
	p.drawPath(piece);
}

// A small rounded button: icon + text, tinted with the accent or red.
class Chip final : public Ui::AbstractButton {
public:
	Chip(
		QWidget *parent,
		const QString &text,
		const style::icon &icon,
		bool attention)
	: AbstractButton(parent)
	, _text(text)
	, _icon(icon)
	, _attention(attention) {
		const auto &font = st::semiboldFont;
		resize(
			S(6) + _icon.width() + S(2) + font->width(_text) + S(14),
			S(32));
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		const auto color = _attention
			? st::attentionButtonFg->c
			: st::windowActiveTextFg->c;
		auto bg = color;
		bg.setAlphaF((isOver() || isDown()) ? 0.17 : 0.1);
		p.setPen(Qt::NoPen);
		p.setBrush(bg);
		const auto radius = height() / 2.;
		p.drawRoundedRect(rect(), radius, radius);
		_icon.paint(
			p,
			S(6),
			(height() - _icon.height()) / 2,
			width(),
			color);
		const auto &font = st::semiboldFont;
		p.setFont(font);
		p.setPen(color);
		p.drawText(
			S(6) + _icon.width() + S(2),
			(height() - font->height) / 2 + font->ascent,
			_text);
	}
	void onStateChanged(State was, StateChangeSource source) override {
		update();
	}

private:
	const QString _text;
	const style::icon &_icon;
	const bool _attention = false;

};

// Telegram's settings switch as a stand-alone button.
class Switch final : public Ui::AbstractButton {
public:
	Switch(QWidget *parent, bool checked)
	: AbstractButton(parent)
	, _view(st::defaultToggle, checked, [=] { update(); }) {
		const auto padding = st::defaultToggle.rippleAreaPadding;
		resize(_view.getSize() + QSize(padding, padding) * 2);
		setClickedCallback([=] {
			_view.setChecked(!_view.checked(), anim::type::normal);
		});
	}

	[[nodiscard]] rpl::producer<bool> checkedChanges() const {
		return _view.checkedChanges();
	}
	void setChecked(bool checked) {
		_view.setChecked(checked, anim::type::normal);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		const auto padding = st::defaultToggle.rippleAreaPadding;
		_view.paint(p, padding, padding, width());
	}

private:
	Ui::ToggleView _view;

};

// One installed plugin, as a rounded card.
class PluginCard final : public Ui::RpWidget {
public:
	PluginCard(
		QWidget *parent,
		PluginInfo info,
		Fn<void(PluginCard*, bool)> toggled,
		Fn<void(PluginInfo)> settings,
		Fn<void(PluginCard*)> remove)
	: RpWidget(parent)
	, _switch(Ui::CreateChild<Switch>(this, info.enabled))
	, _settings(Ui::CreateChild<Chip>(
		this,
		Tr(u"Настройки"_q, u"Settings"_q),
		st::menuIconSettings,
		false))
	, _remove(Ui::CreateChild<Chip>(
		this,
		Tr(u"Удалить"_q, u"Delete"_q),
		st::menuIconDelete,
		true)) {
		_switch->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			if (!_ignoreSwitch) {
				toggled(this, checked);
			}
		}, lifetime());
		_settings->setClickedCallback([=] { settings(_info); });
		_remove->setClickedCallback([=] { remove(this); });
		setInfo(std::move(info));
	}

	void setInfo(PluginInfo info) {
		_info = std::move(info);
		_description.setText(st::defaultTextStyle, _info.description);
		_error.setText(
			st::defaultTextStyle,
			_info.error.isEmpty()
				? QString()
				: (Tr(u"Ошибка: "_q, u"Error: "_q) + _info.error));
		_settingsShown = _info.enabled && _info.hasSettings;
		_settings->setVisible(_settingsShown);
		if (width() > 0) {
			resizeToWidth(width());
		}
		update();
	}
	// Moves the switch back without asking the host again.
	void setSwitch(bool checked) {
		_ignoreSwitch = true;
		_switch->setChecked(checked);
		_ignoreSwitch = false;
	}
	[[nodiscard]] const PluginInfo &info() const {
		return _info;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto padding = S(16);
		const auto ripple = st::defaultToggle.rippleAreaPadding;
		_switch->moveToLeft(
			newWidth - padding - _switch->width() + ripple,
			padding + S(4) - ripple,
			newWidth);
		auto top = padding + S(48);
		const auto inner = newWidth - 2 * padding;
		_descriptionTop = top + S(12);
		if (!_description.isEmpty()) {
			top = _descriptionTop + _description.countHeight(inner);
		}
		_errorTop = top + S(10);
		if (!_error.isEmpty()) {
			top = _errorTop + _error.countHeight(inner - 2 * S(12)) + 2 * S(8);
		}
		top += S(14);
		auto left = padding;
		if (_settingsShown) {
			_settings->moveToLeft(left, top, newWidth);
			left += _settings->width() + S(8);
		}
		_remove->moveToLeft(left, top, newWidth);
		return top + _remove->height() + padding;
	}

	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(rect(), S(16), S(16));
		}
		const auto padding = S(16);
		const auto faded = _info.enabled ? 1. : 0.5;

		p.setOpacity(faded);
		PaintAvatar(
			p,
			QRect(padding, padding, S(48), S(48)),
			_info.id,
			_info.name);
		p.setOpacity(1.);

		const auto left = padding + S(48) + S(14);
		const auto right = width() - padding - _switch->width()
			+ st::defaultToggle.rippleAreaPadding - S(10);
		const auto &nameFont = st::boxTitleFont;
		p.setFont(nameFont);
		p.setPen(st::windowBoldFg);
		p.drawText(
			left,
			padding + S(4) + nameFont->ascent,
			nameFont->elided(_info.name, right - left));

		auto sub = QStringList();
		if (!_info.version.isEmpty()) {
			sub.push_back(u"v"_q + _info.version);
		}
		if (!_info.author.isEmpty()) {
			sub.push_back(_info.author);
		}
		if (!_info.enabled) {
			sub.push_back(Tr(u"выключен"_q, u"off"_q));
		}
		const auto &subFont = st::normalFont;
		p.setFont(subFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(
			left,
			padding + S(4) + nameFont->height + S(3) + subFont->ascent,
			subFont->elided(sub.join(u" · "_q), right - left));

		const auto inner = width() - 2 * padding;
		if (!_description.isEmpty()) {
			p.setOpacity(_info.enabled ? 1. : 0.7);
			p.setPen(st::windowFg);
			_description.draw(p, {
				.position = QPoint(padding, _descriptionTop),
				.outerWidth = width(),
				.availableWidth = inner,
			});
			p.setOpacity(1.);
		}
		if (!_error.isEmpty()) {
			const auto height = _error.countHeight(inner - 2 * S(12))
				+ 2 * S(8);
			auto bg = st::attentionButtonFg->c;
			bg.setAlphaF(0.1);
			{
				auto hq = PainterHighQualityEnabler(p);
				p.setPen(Qt::NoPen);
				p.setBrush(bg);
				p.drawRoundedRect(
					QRect(padding, _errorTop, inner, height),
					S(10),
					S(10));
			}
			p.setPen(st::attentionButtonFg);
			_error.draw(p, {
				.position = QPoint(padding + S(12), _errorTop + S(8)),
				.outerWidth = width(),
				.availableWidth = inner - 2 * S(12),
			});
		}
	}

private:
	PluginInfo _info;
	const not_null<Switch*> _switch;
	const not_null<Chip*> _settings;
	const not_null<Chip*> _remove;
	Ui::Text::String _description;
	Ui::Text::String _error;
	int _descriptionTop = 0;
	int _errorTop = 0;
	bool _settingsShown = false;
	bool _ignoreSwitch = false;

};

// The top of the plugins window: logo and a count.
class PluginsHero final : public Ui::RpWidget {
public:
	PluginsHero(QWidget *parent, rpl::producer<QString> status)
	: RpWidget(parent) {
		std::move(status) | rpl::on_next([=](QString text) {
			_status = std::move(text);
			update();
		}, lifetime());
		resize(width(), S(124));
	}

protected:
	int resizeGetHeight(int newWidth) override {
		return S(124);
	}
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		const auto size = S(64);
		PaintPluginsLogo(
			p,
			QRect((width() - size) / 2, S(8), size, size));
		const auto &font = st::boxTitleFont;
		p.setFont(font);
		p.setPen(st::windowBoldFg);
		p.drawText(
			QRect(0, S(8) + size + S(10), width(), font->height),
			Qt::AlignHCenter | Qt::AlignTop,
			Tr(u"Плагины ExteraOcean"_q, u"ExteraOcean plugins"_q));
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(
			QRect(
				0,
				S(8) + size + S(10) + font->height + S(3),
				width(),
				st::normalFont->height),
			Qt::AlignHCenter | Qt::AlignTop,
			_status);
	}

private:
	QString _status;

};

[[nodiscard]] QString CountText(int installed, int enabled) {
	if (!installed) {
		return Tr(u"Плагины на Python, как на Android"_q,
			u"Python plugins, as on Android"_q);
	}
	const auto plural = [](int n, QString one, QString few, QString many) {
		const auto mod10 = n % 10;
		const auto mod100 = n % 100;
		return QString::number(n) + ' ' + ((mod10 == 1 && mod100 != 11)
			? one
			: (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14))
			? few
			: many);
	};
	return Tr(
		plural(installed, u"плагин"_q, u"плагина"_q, u"плагинов"_q)
			+ u" · включено: "_q
			+ QString::number(enabled),
		QString::number(installed)
			+ (installed == 1 ? u" plugin · "_q : u" plugins · "_q)
			+ QString::number(enabled)
			+ u" on"_q);
}

[[nodiscard]] QString DocsPath() {
	return QCoreApplication::applicationDirPath()
		+ u"/docs/plugins.html"_q;
}

void OpenDocs(std::shared_ptr<Ui::Show> show) {
	const auto path = DocsPath();
	if (!QFile::exists(path)) {
		show->showToast(Tr(
			u"Документация не найдена: переустановите ExteraOcean"_q,
			u"Docs not found: reinstall ExteraOcean"_q));
		return;
	}
	QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void PickAndInstall(QWidget *parent) {
	FileDialog::GetOpenPath(
		parent,
		Tr(u"Выберите плагин"_q, u"Choose a plugin"_q),
		u"Plugins (*.plugin);;All files (*.*)"_q,
		[=](FileDialog::OpenResult &&result) {
			if (!result.paths.isEmpty()) {
				(void)TryOpenFile(result.paths.front());
			}
		});
}

void ShowPluginsBox(std::shared_ptr<Ui::Show> show);

void ShowPluginSettingsBox(
		std::shared_ptr<Ui::Show> show,
		const QString &id,
		const QString &name) {
	const auto answer = Host::Instance().call({
		{ u"cmd"_q, u"settings"_q },
		{ u"plugin"_q, id },
	}, kCallTimeout);
	if (!answer) {
		show->showToast(RuntimeErrorText());
		return;
	} else if (answer->contains(u"fail"_q)) {
		show->showToast(answer->value(u"fail"_q).toString());
		return;
	}
	const auto items = answer->value(u"items"_q).toArray();
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(name);
		box->setWidth(st::boxWideWidth);
		const auto content = box->verticalLayout();
		const auto set = [=](const QString &key, const QJsonValue &value) {
			Call({
				{ u"cmd"_q, u"set_setting"_q },
				{ u"plugin"_q, id },
				{ u"key"_q, key },
				{ u"value"_q, value },
			});
		};
		auto saves = std::make_shared<std::vector<Fn<void()>>>();
		auto first = true;
		for (const auto &value : items) {
			const auto item = value.toObject();
			const auto type = item.value(u"type"_q).toString();
			const auto key = item.value(u"key"_q).toString();
			const auto text = item.value(u"text"_q).toString();
			const auto subtext = item.value(u"subtext"_q).toString();
			const auto addSubtext = [&] {
				if (!subtext.isEmpty()) {
					content->add(
						object_ptr<Ui::FlatLabel>(
							content,
							subtext,
							st::boxDividerLabel),
						st::boxRowPadding);
					Ui::AddSkip(content, st::boxPadding.bottom());
				}
			};
			if (type == u"Header"_q) {
				if (!first) {
					Ui::AddSkip(content);
				}
				Ui::AddSubsectionTitle(content, rpl::single(text));
			} else if (type == u"Divider"_q) {
				Ui::AddSkip(content);
				if (!text.isEmpty()) {
					Ui::AddDividerText(content, rpl::single(text));
				} else {
					Ui::AddDivider(content);
				}
				Ui::AddSkip(content);
			} else if (type == u"Switch"_q) {
				const auto button = content->add(
					object_ptr<Ui::SettingsButton>(
						content,
						rpl::single(text),
						st::settingsButtonNoIcon));
				button->toggleOn(
					rpl::single(item.value(u"value"_q).toBool()));
				button->toggledChanges(
				) | rpl::on_next([=](bool checked) {
					set(key, checked);
				}, button->lifetime());
				addSubtext();
			} else if (type == u"Input"_q || type == u"EditText"_q) {
				const auto placeholder = text.isEmpty()
					? item.value(u"hint"_q).toString()
					: text;
				const auto current = item.value(u"value"_q);
				const auto field = content->add(
					object_ptr<Ui::InputField>(
						content,
						st::defaultInputField,
						rpl::single(placeholder),
						current.isString()
							? current.toString()
							: current.isDouble()
							? QString::number(current.toDouble())
							: QString()),
					st::boxRowPadding);
				Ui::AddSkip(content, st::boxPadding.bottom());
				saves->push_back([=] {
					set(key, field->getLastText());
				});
				addSubtext();
			} else if (type == u"Selector"_q) {
				Ui::AddSubsectionTitle(content, rpl::single(text));
				const auto group = std::make_shared<Ui::RadiobuttonGroup>(
					item.value(u"value"_q).toInt());
				const auto options = item.value(u"items"_q).toArray();
				for (auto i = 0; i != options.size(); ++i) {
					content->add(
						object_ptr<Ui::Radiobutton>(
							content,
							group,
							i,
							options[i].toString(),
							st::defaultBoxCheckbox),
						st::boxRowPadding);
					Ui::AddSkip(content, st::boxPadding.bottom());
				}
				group->setChangedCallback([=](int index) {
					set(key, index);
				});
			} else if (type == u"Text"_q) {
				const auto red = item.value(u"red"_q).toBool();
				const auto accent = item.value(u"accent"_q).toBool();
				if (item.value(u"clickable"_q).toBool()) {
					const auto index = item.value(u"index"_q).toInt();
					const auto button = content->add(
						object_ptr<Ui::SettingsButton>(
							content,
							rpl::single(text),
							red
								? st::settingsAttentionButton
								: st::settingsButtonNoIcon));
					if (accent) {
						button->setColorOverride(st::windowActiveTextFg->c);
					}
					button->setClickedCallback([=] {
						Call({
							{ u"cmd"_q, u"settings_click"_q },
							{ u"plugin"_q, id },
							{ u"index"_q, index },
						});
					});
				} else {
					const auto label = content->add(
						object_ptr<Ui::FlatLabel>(content, text, st::boxLabel),
						st::boxRowPadding);
					if (red) {
						label->setTextColorOverride(st::attentionButtonFg->c);
					} else if (accent) {
						label->setTextColorOverride(
							st::windowActiveTextFg->c);
					}
					Ui::AddSkip(content, st::boxPadding.bottom());
				}
			}
			first = false;
		}
		if (items.isEmpty()) {
			box->addRow(
				object_ptr<Ui::FlatLabel>(
					box,
					Tr(u"У плагина нет настроек."_q,
						u"This plugin has no settings."_q),
					st::boxLabel),
				st::boxPadding);
		}
		Ui::AddSkip(content);
		box->addButton(rpl::single(Tr(u"Готово"_q, u"Done"_q)), [=] {
			for (const auto &save : *saves) {
				save();
			}
			box->closeBox();
		});
	}));
}

void ShowPluginsBox(std::shared_ptr<Ui::Show> show) {
	auto plugins = std::vector<PluginInfo>();
	auto runtimeMissing = false;
	if (Enabled()) {
		if (const auto answer = Call({ { u"cmd"_q, u"list"_q } })) {
			for (const auto &value : answer->value(u"plugins"_q).toArray()) {
				plugins.push_back(ParsePlugin(value.toObject()));
			}
		} else {
			runtimeMissing = true;
		}
	}
	ranges::sort(plugins, [](const PluginInfo &a, const PluginInfo &b) {
		return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
	});
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Tr(u"Плагины"_q, u"Plugins"_q));
		box->setWidth(st::boxWideWidth + 2 * S(24));
		const auto content = box->verticalLayout();
		const auto reopen = [=] {
			box->closeBox();
			ShowPluginsBox(show);
		};
		ListChanges().events(
		) | rpl::on_next([=] {
			crl::on_main(box.get(), reopen);
		}, box->lifetime());

		struct State {
			rpl::variable<int> installed;
			rpl::variable<int> enabled;
		};
		const auto state = box->lifetime().make_state<State>();
		state->installed = int(plugins.size());
		state->enabled = int(ranges::count_if(
			plugins,
			&PluginInfo::enabled));

		content->add(object_ptr<PluginsHero>(
			content,
			rpl::combine(
				state->installed.value(),
				state->enabled.value()
			) | rpl::map([=](int installed, int enabled) {
				return Enabled()
					? CountText(installed, enabled)
					: Tr(u"Плагины выключены"_q, u"Plugins are off"_q);
			})));

		const auto master = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(Tr(u"Включить плагины"_q, u"Enable plugins"_q)),
			st::settingsButtonNoIcon));
		master->toggleOn(rpl::single(Enabled()));
		master->toggledChanges(
		) | rpl::on_next([=](bool checked) {
			SetEnabled(checked);
			crl::on_main(box.get(), reopen);
		}, master->lifetime());

		auto aboutText = TextWithEntities{ Tr(
					u"Плагины — файлы .plugin на Python, те же, что в "
					u"ExteraOcean для Android. Нажмите на файл .plugin в "
					u"чате или кнопку «Установить». Плагин работает с "
					u"правами приложения: ставьте только те, которым "
					u"доверяете. "_q,
					u"Plugins are .plugin files in Python, the same as in "
					u"ExteraOcean for Android. Click a .plugin file in a "
					u"chat or the «Install» button. A plugin runs with the "
					u"app's permissions: install only the ones you "
					u"trust. "_q) };
		aboutText.append(Ui::Text::Link(
			Tr(u"Как написать плагин →"_q, u"How to write a plugin →"_q),
			u"internal:plugins_docs"_q));
		const auto about = Ui::AddDividerText(
			content,
			rpl::single(std::move(aboutText)));
		about->setClickHandlerFilter([=](
				const ClickHandlerPtr&,
				Qt::MouseButton) {
			OpenDocs(show);
			return false;
		});

		if (runtimeMissing) {
			Ui::AddSkip(content);
			const auto label = content->add(
				object_ptr<Ui::FlatLabel>(
					content,
					RuntimeErrorText(),
					st::boxLabel),
				st::boxRowPadding);
			label->setTextColorOverride(st::attentionButtonFg->c);
		} else if (Enabled() && plugins.empty()) {
			Ui::AddSkip(content, S(28));
			content->add(
				object_ptr<Ui::FlatLabel>(
					content,
					Tr(u"Плагинов пока нет"_q, u"No plugins yet"_q),
					st::boxTitle),
				style::al_top);
			Ui::AddSkip(content, S(6));
			content->add(
				object_ptr<Ui::FlatLabel>(
					content,
					Tr(u"Найдите плагин в канале или у друзей, "
						u"\nнажмите на файл .plugin — и готово."_q,
						u"Find a plugin in a channel or get one from "
						u"\na friend, click the .plugin file — done."_q),
					st::boxDividerLabel),
				style::al_top);
			Ui::AddSkip(content, S(28));
		} else if (!plugins.empty()) {
			Ui::AddSkip(content, S(12));
		}

		const auto toggled = [=](PluginCard *card, bool checked) {
			const auto id = card->info().id;
			const auto result = Call({
				{ u"cmd"_q, u"set_enabled"_q },
				{ u"plugin"_q, id },
				{ u"enabled"_q, checked },
			});
			if (!result) {
				card->setSwitch(!checked);
				return;
			}
			const auto info = ParsePlugin(*result);
			state->enabled = state->enabled.current()
				+ (info.enabled ? 1 : 0)
				- (card->info().enabled ? 1 : 0);
			card->setInfo(info);
			if (checked && !info.error.isEmpty()) {
				show->showToast(Tr(
					u"Плагин не запустился: "_q,
					u"The plugin failed to start: "_q) + info.error);
			}
		};
		const auto settings = [=](PluginInfo info) {
			ShowPluginSettingsBox(show, info.id, info.name);
		};
		const auto removeCard = [=](PluginCard *card) {
			const auto info = card->info();
			const auto wrap = static_cast<Ui::SlideWrap<PluginCard>*>(
				card->parentWidget());
			const auto weak = QPointer<Ui::SlideWrap<PluginCard>>(wrap);
			show->showBox(Ui::MakeConfirmBox({
				.text = Tr(
					u"Удалить плагин «"_q,
					u"Delete the plugin «"_q) + info.name + u"»?"_q,
				.confirmed = [=](Fn<void()> close) {
					close();
					if (!Call({
						{ u"cmd"_q, u"remove"_q },
						{ u"plugin"_q, info.id },
					})) {
						return;
					}
					state->installed = state->installed.current() - 1;
					if (info.enabled) {
						state->enabled = state->enabled.current() - 1;
					}
					if (const auto strong = weak.data()) {
						strong->hide(anim::type::normal);
					}
					show->showToast(Tr(
						u"Плагин «"_q,
						u"Plugin «"_q) + info.name + Tr(
						u"» удалён"_q,
						u"» deleted"_q));
				},
				.confirmText = Tr(u"Удалить"_q, u"Delete"_q),
				.confirmStyle = &st::attentionBoxButton,
				.title = Tr(u"Удаление плагина"_q, u"Delete plugin"_q),
			}));
		};
		for (const auto &plugin : plugins) {
			content->add(
				object_ptr<Ui::SlideWrap<PluginCard>>(
					content,
					object_ptr<PluginCard>(
						content,
						plugin,
						toggled,
						settings,
						removeCard),
					style::margins(S(16), 0, S(16), S(10))));
		}
		Ui::AddSkip(content, S(6));

		box->addButton(
			rpl::single(Tr(u"Установить"_q, u"Install"_q)),
			[=] { PickAndInstall(box.get()); });
		box->addButton(rpl::single(Tr(u"Закрыть"_q, u"Close"_q)), [=] {
			box->closeBox();
		});
		box->addLeftButton(
			rpl::single(Tr(u"Папка"_q, u"Folder"_q)),
			[=] {
				QDir().mkpath(PluginsDir());
				QDesktopServices::openUrl(
					QUrl::fromLocalFile(PluginsDir()));
			});
	}));
}

} // namespace

bool Enabled() {
	return Config::Bool(u"plugins/enabled"_q, true);
}

void SetEnabled(bool enabled) {
	Config::SetBool(u"plugins/enabled"_q, enabled);
	if (!enabled) {
		Host::Instance().stop();
	}
}

bool OnSendMessage(Api::MessageToSend &message) {
	const auto &text = message.textWithTags.text;
	if (SendingFromPlugin || text.isEmpty() || !Enabled() || !HasPlugins()) {
		return false;
	}
	const auto answer = Host::Instance().call({
		{ u"cmd"_q, u"send_hook"_q },
		{ u"account"_q, 0 },
		{ u"peer"_q, double(DialogId(message.action.history->peer)) },
		{ u"text"_q, text },
		{ u"reply_to"_q, double(message.action.replyTo.messageId.msg.bare) },
	}, kSendTimeout);
	if (!answer) {
		return false;
	}
	const auto action = answer->value(u"action"_q).toString();
	if (action == u"cancel"_q) {
		return true;
	} else if (action == u"modify"_q) {
		const auto changed = answer->value(u"text"_q).toString();
		if (changed.isEmpty()) {
			return true;
		} else if (changed != text) {
			message.textWithTags = TextWithTags{ changed, {} };
		}
	}
	return false;
}

void FillMessageMenu(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	if (!Enabled() || !HasPlugins() || !item->isRegular()) {
		return;
	}
	const auto answer = Host::Instance().call({
		{ u"cmd"_q, u"menu"_q },
		{ u"type"_q, u"message"_q },
	}, kMenuTimeout);
	if (!answer) {
		return;
	}
	const auto items = answer->value(u"items"_q).toArray();
	if (items.isEmpty()) {
		return;
	}
	const auto message = MessageJson(item);
	menu->addSeparator();
	for (const auto &value : items) {
		const auto entry = value.toObject();
		const auto plugin = entry.value(u"plugin"_q).toString();
		const auto id = entry.value(u"item"_q).toString();
		menu->addAction(entry.value(u"text"_q).toString(), [=] {
			Call({
				{ u"cmd"_q, u"menu_click"_q },
				{ u"plugin"_q, plugin },
				{ u"item"_q, id },
				{ u"message"_q, message },
			});
		});
	}
}

bool TryOpenFile(const QString &path) {
	if (!path.endsWith(u".plugin"_q, Qt::CaseInsensitive)) {
		return false;
	}
	const auto window = ActiveWindow();
	if (!window) {
		return false;
	}
	const auto show = window->uiShow();
	const auto info = Host::Instance().call({
		{ u"cmd"_q, u"inspect"_q },
		{ u"path"_q, QDir::toNativeSeparators(path) },
	}, kCallTimeout);
	if (!info) {
		show->showToast(RuntimeErrorText());
		return true;
	} else if (info->contains(u"fail"_q)) {
		show->showToast(Tr(
			u"Это не плагин ExteraOcean: "_q,
			u"Not an ExteraOcean plugin: "_q)
			+ info->value(u"fail"_q).toString());
		return true;
	}
	const auto name = info->value(u"name"_q).toString();
	auto about = QStringList();
	if (const auto version = info->value(u"version"_q).toString()
		; !version.isEmpty()) {
		about.push_back(Tr(u"Версия: "_q, u"Version: "_q) + version);
	}
	if (const auto author = info->value(u"author"_q).toString()
		; !author.isEmpty()) {
		about.push_back(Tr(u"Автор: "_q, u"Author: "_q) + author);
	}
	if (const auto description = info->value(u"description"_q).toString()
		; !description.isEmpty()) {
		about.push_back(description);
	}
	if (info->value(u"installed"_q).toBool()) {
		about.push_back(Tr(
			u"Уже установлен (версия "_q,
			u"Already installed (version "_q)
			+ info->value(u"installed_version"_q).toString()
			+ Tr(u"): будет обновлён."_q, u"): it will be updated."_q));
	}
	about.push_back(Tr(
		u"Плагин работает с правами приложения: видит ваши чаты и может "
		u"отправлять сообщения от вашего имени. Устанавливайте только "
		u"плагины, которым доверяете."_q,
		u"A plugin runs with the app's permissions: it sees your chats and "
		u"can send messages as you. Install only plugins you trust."_q));
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(name);
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				about.join(u"\n\n"_q),
				st::boxLabel),
			st::boxPadding);
		box->addButton(rpl::single(Tr(u"Установить"_q, u"Install"_q)), [=] {
			if (!Enabled()) {
				SetEnabled(true);
			}
			const auto result = Call({
				{ u"cmd"_q, u"install"_q },
				{ u"path"_q, QDir::toNativeSeparators(path) },
			});
			box->closeBox();
			if (!result) {
				return;
			}
			ListChanges().fire({});
			const auto error = result->value(u"error"_q).toString();
			show->showToast(error.isEmpty()
				? Tr(u"Плагин «"_q, u"Plugin «"_q)
					+ name
					+ Tr(u"» установлен"_q, u"» installed"_q)
				: (Tr(u"Плагин установлен, но не запустился: "_q,
					u"The plugin is installed but failed to start: "_q)
					+ error));
		});
		box->addButton(rpl::single(Tr(u"Отмена"_q, u"Cancel"_q)), [=] {
			box->closeBox();
		});
	}));
	return true;
}

void ShowBox(not_null<Window::SessionController*> controller) {
	ShowPluginsBox(controller->uiShow());
}

} // namespace Oceangram::Plugins
