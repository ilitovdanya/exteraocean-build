/*
ExteraOcean Desktop: plugins, as in the ExteraOcean Android app.

A plugin is a .plugin file with Python code written for the Android SDK
(base_plugin, ui.settings, ui.bulletin, client_utils...). The app runs them
in its own Python (python\ next to ExteraOcean.exe) as a separate process,
so a broken plugin cannot take the app down. On desktop plugins can:
change or cancel outgoing messages, add items to the message menu, have a
settings page, show bulletins, copy to the clipboard and send messages.

Plugins live in tdata/plugins. Settings > ExteraOcean > «Плагины» lists them;
clicking a .plugin file in a chat offers to install it.
*/
#pragma once

class HistoryItem;

namespace Api {
struct MessageToSend;
} // namespace Api

namespace Ui {
class PopupMenu;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Oceangram::Plugins {

[[nodiscard]] bool Enabled();
void SetEnabled(bool enabled);

// Runs the plugins' send hooks: may change the text. True: don't send.
[[nodiscard]] bool OnSendMessage(Api::MessageToSend &message);

// Adds the plugins' items to a message's context menu.
void FillMessageMenu(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item);

// A .plugin file was opened from a chat: offer to install it. True if handled.
[[nodiscard]] bool TryOpenFile(const QString &path);

// The plugins window: list, install, settings.
void ShowBox(not_null<Window::SessionController*> controller);

} // namespace Oceangram::Plugins
