/*
ExteraOcean Desktop: keeps messages that other people delete, like the
ExteraOcean Android app. updateDeleteMessages / updateDeleteChannelMessages
no longer destroy the message: it stays in the chat, drawn at 65% opacity
with a small grey trash-can icon before its time. Messages deleted from this app are destroyed
locally before the update arrives, so they disappear as usual.
Kept messages live until the app is closed (Telegram Desktop has no local
message cache to put them in).
*/
#pragma once

class HistoryItem;
class QPainter;

namespace Oceangram::Deleted {

inline constexpr auto kOpacity = 0.65;

// Settings > Chats > «Сохранять удалённые сообщения», on by default.
[[nodiscard]] bool Enabled();
void SetEnabled(bool enabled);

// Called instead of destroying a message the server deleted.
// Returns true when the message is kept (do not destroy it).
[[nodiscard]] bool Keep(not_null<HistoryItem*> item);

[[nodiscard]] bool Is(not_null<const HistoryItem*> item);

// The trash-can icon next to a kept message's time: drawn with the pen's
// colour (the time's own grey), so it fits every bubble and theme.
[[nodiscard]] int MarkWidth();
void PaintMark(QPainter &p, int left, int textTop, int textAscent);

} // namespace Oceangram::Deleted
