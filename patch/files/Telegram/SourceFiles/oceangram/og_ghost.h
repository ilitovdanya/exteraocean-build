/*
ExteraOcean Desktop: ghost mode, as in the ExteraOcean Android app.
While it is on, the app doesn't tell others what you do: chats are read
only on this device (no read receipts, also for voice / round messages and
comments), no «typing...», you stay offline, stories are viewed unseen.
Each part can be switched off on its own in the ExteraOcean settings.
*/
#pragma once

#include <rpl/producer.h>

namespace Oceangram::Ghost {

enum class Part {
	ReadReceipts,
	Typing,
	Online,
	Stories,
};

[[nodiscard]] bool Enabled();
void SetEnabled(bool enabled);

[[nodiscard]] bool PartEnabled(Part part); // the part's own switch
void SetPartEnabled(Part part, bool enabled);

// Ghost mode is on and this part of it too.
[[nodiscard]] bool Hides(Part part);

[[nodiscard]] rpl::producer<bool> EnabledValue();

} // namespace Oceangram::Ghost
