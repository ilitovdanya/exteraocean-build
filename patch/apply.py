#!/usr/bin/env python3
"""Turns Telegram Desktop into ExteraOcean Desktop (a fork of OceanGram Desktop).

Usage: apply.py <path to tdesktop checkout>

Every edit checks that its anchor exists, so a changed upstream fails the
build here instead of producing an EXE that talks to the wrong server.
"""
import pathlib
import os
import re
import sys

# workflow_dispatch may override the production server address.
SERVER_IP = os.environ.get("OG_SERVER_IP") or "2.26.197.86"
SERVER_PORT = 2398
APP_NAME = "ExteraOcean"
# Shown in file properties and the installer.
PRODUCT_NAME = "ExteraOcean Desktop"
# Installer AppId; also read by the app to tell installed from portable.
APP_ID = "{E47F6C69-786B-4925-A8E3-2245B70CBD76}"
TOAST_ACTIVATOR_CLSID = "B1DA1F66-8CA7-4F55-B149-FDC56E333B85"
APP_USER_MODEL_ID = "ExteraOcean.ExteraOceanDesktop"

# The server's current key (the published test key) and the OceanGram key
# (public half of /root/rsa_keys/oceangram-2026/server_rsa.pem on the server).
SERVER_KEYS = [
    [
        "MIIBCgKCAQEAxF//0M0+/5PzgdNagTX+J+dJgr75ZCTuiG8i4x7YwmJF+jiOGCjm",
        "7X7BLCaMc1+hOZYDL3+Gvle/AKykW1qouaCJMVx/H+2l8LFXLelZ2PLawTb8A7Bl",
        "TqWzL3db5BugMNWziL9TuhR8In1bwKY07QVpR9in5zjAsAGLBk+mGt0DnVyMf1Xo",
        "p2lLCFNmm0F4ykcAeaLCCIPbGWddliLY8xEEhI4GO2l1U3kZMwIOdOnAGJFtgUAo",
        "Te+FHR6F1s9adCVZB1teL/hf9R+WmekJwygVz0MYEH7y6U49T45+/W7OF6X6g0W0",
        "j1uSSrsY4qN7twxbTad9zdGZ7ys+9v+PuQIDAQAB",
    ],
    [
        "MIIBCgKCAQEAwSyt1s52Ad/NRNIEJyQX4n2sYgDMaDx8t9KsmnB7lFy51X6mYCEY",
        "VB6gah9qUzt5m/r4klQFLtvt5ws4ON7jkXBNClAVI7ZD9UoCTxA43FUlzIY90cpf",
        "y3uiFPdJlQxUiCV/9oTBS8oesTRXXZ73LTfBEM8+itcPwhsE0GCEKTaqAENX3kLp",
        "lQL0tvE2lYUs5Y+ZHWj1kpKBRDRN0g4QYYZ31e1im9r0yL95qQ/PSxrZ8x33nue1",
        "MBXwxHFmD+q7C7gVeOqSWmsU05mOIax2RDYj+p0p9KX8QvL7BSaPt6L0/50dCvEm",
        "g6AEOFGfJ6Ct9gOuhQJEbepK4Vf+tHJ9rwIDAQAB",
    ],
]

root = pathlib.Path(sys.argv[1]).resolve()
log = []


def read(path):
    # newline="" keeps each file's own line endings.
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def edit(rel, fn):
    # Windows checkouts have CRLF line endings: patch on LF text, write back with the file's own ending.
    path = root / rel
    raw = read(path)
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    new = fn(text)
    if new == text:
        sys.exit(f"patch: nothing changed in {rel}")
    if crlf:
        new = new.replace("\r\n", "\n").replace("\n", "\r\n")
    write(path, new)


def replace(rel, old, new, count=None):
    def fn(text):
        n = text.count(old)
        if n == 0 or (count is not None and n != count):
            sys.exit(f"patch: {rel}: expected {count or 'some'} of {old!r}, found {n}")
        log.append(f"{rel}: {n}x {old!r}")
        return text.replace(old, new)
    edit(rel, fn)


def resub(rel, pattern, repl, count=1, flags=0):
    def fn(text):
        new, n = re.subn(pattern, lambda m: repl, text, flags=flags)
        if n != count:
            sys.exit(f"patch: {rel}: expected {count} match(es) of {pattern!r}, found {n}")
        log.append(f"{rel}: {n}x /{pattern}/")
        return new
    edit(rel, fn)


# 1. Server: one built-in DC (DC 2), no IPv6 addresses, and the server's RSA keys.
DC = "Telegram/SourceFiles/mtproto/mtproto_dc_options.cpp"
resub(DC, r"const BuiltInDc kBuiltInDcs\[\] = \{.*?\n\};",
      f'const BuiltInDc kBuiltInDcs[] = {{\n\t{{ 2, "{SERVER_IP}", {SERVER_PORT} }},\n}};', flags=re.S)
replace(DC, "gsl::make_span(kBuiltInDcsIPv6).subspan(0)", "gsl::make_span(kBuiltInDcsIPv6).subspan(0, 0)", 1)


def pem(lines):
    body = "".join(f"{line}\\n\\\n" for line in lines)
    return f'"\\\n-----BEGIN RSA PUBLIC KEY-----\\n\\\n{body}-----END RSA PUBLIC KEY-----"'


resub(DC, r'const char \*kPublicRSAKeys\[\] = \{ ".*?" \};',
      "const char *kPublicRSAKeys[] = { " + ", ".join(pem(k) for k in SERVER_KEYS) + " };", flags=re.S)
# Two production keys vs one test key: give the production span a dynamic extent,
# as upstream already does for kBuiltInDcs, so both branches of the ternary agree.
replace(DC, "\t\t: gsl::make_span(kPublicRSAKeys);", "\t\t: gsl::make_span(kPublicRSAKeys).subspan(0);", 1)
replace(DC, "\t\tstream.readRawData(ip.data(), ipSize);",
        "\t\tstream.readRawData(ip.data(), ipSize);\n"
        '\t\tif (id == 2 && (ip == "159.194.214.209" || ip == "31.77.251.231")) {\n'
        f'\t\t\tip = "{SERVER_IP}";\n'
        f'\t\t\tport = {SERVER_PORT};\n'
        "\t\t}\n", 1)

# 2. Name. AppName is also the data folder (%APPDATA%\ExteraOcean), so the app
#    never touches a Telegram Desktop or OceanGram Desktop profile on the same PC.
V = "Telegram/SourceFiles/core/version.h"
resub(V, r'constexpr auto AppId = "\{[0-9A-F-]+\}"_cs;', f'constexpr auto AppId = "{APP_ID}"_cs;')
replace(V, 'constexpr auto AppNameOld = "Telegram Win (Unofficial)"_cs;',
        f'constexpr auto AppNameOld = "{APP_NAME} (Old)"_cs;', 1)
replace(V, 'constexpr auto AppName = "Telegram Desktop"_cs;', f'constexpr auto AppName = "{APP_NAME}"_cs;', 1)
replace(V, 'constexpr auto AppFile = "Telegram"_cs;', f'constexpr auto AppFile = "{APP_NAME}"_cs;', 1)

replace("Telegram/SourceFiles/window/main_window.cpp", 'u"Telegram"_q', f'u"{APP_NAME}"_q')
replace("Telegram/SourceFiles/window/window_restore_shell.cpp", 'u"Telegram"_q', f'u"{APP_NAME}"_q')

RC = "Telegram/Resources/winrc/Telegram.rc"
replace(RC, 'VALUE "CompanyName", "Telegram FZ-LLC"', f'VALUE "CompanyName", "{APP_NAME}"', 1)
replace(RC, 'VALUE "FileDescription", "Telegram Desktop"', f'VALUE "FileDescription", "{PRODUCT_NAME}"', 1)
replace(RC, 'VALUE "ProductName", "Telegram Desktop"', f'VALUE "ProductName", "{PRODUCT_NAME}"', 1)

# 3. Windows identity: own notification id, shortcuts and toast activator,
#    so notifications and pinned icons don't mix with Telegram Desktop or OceanGram Desktop.
AUM = "Telegram/SourceFiles/platform/win/windows_app_user_model_id.cpp"
replace(AUM, 'L"Telegram.TelegramDesktop', f'L"{APP_USER_MODEL_ID}', 2)
replace(AUM, 'u"Telegram Desktop/Telegram.lnk"_q', f'u"{APP_NAME}/{APP_NAME}.lnk"_q', 1)
replace(AUM, 'u"Telegram.lnk"_q', f'u"{APP_NAME}.lnk"_q', 2)
replace("Telegram/SourceFiles/platform/win/windows_toast_activator.h",
        "F11932D3-6110-4BBC-9B02-B2EC07A1BD19", TOAST_ACTIVATOR_CLSID, 2)


# 3b. ExteraOcean icons (patch/art) over Telegram's: window, taskbar, tray, .exe and installer.
art = pathlib.Path(__file__).resolve().parent / "art"
ART_DIR = root / "Telegram/Resources/art"
for src in sorted(art.iterdir()):
    dst = ART_DIR / src.name
    if not dst.exists():
        sys.exit(f"patch: no Telegram icon {src.name} to replace")
    dst.write_bytes(src.read_bytes())
log.append("icons: " + ", ".join(p.name for p in sorted(art.iterdir())))

def insert_after(rel, pattern, make, count=1, flags=0):
    """After each match of pattern add make(match, newline); newline is the file's own line ending."""
    def fn(text):
        nl = "\r\n" if "\r\n" in text else "\n"
        new, n = re.subn(pattern, lambda m: m.group(0) + make(m, nl), text, flags=flags)
        if n != count:
            sys.exit(f"patch: {rel}: expected {count} match(es) of {pattern!r}, found {n}")
        log.append(f"{rel}: {n}x +after /{pattern}/")
        return new
    edit(rel, fn)


# 4. OceanGram's own sources (patch/files, same layout as the tdesktop tree) and their CMake entries.
files = pathlib.Path(__file__).resolve().parent / "files"
added = []
for src in sorted(files.rglob("*")):
    if src.is_file():
        rel = src.relative_to(files)
        dst = root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(src.read_bytes())
        added.append(rel.as_posix())
log.append("added " + ", ".join(added))
OG_SOURCES = sorted(p[len("Telegram/SourceFiles/"):] for p in added
                    if p.startswith("Telegram/SourceFiles/oceangram/") and p.endswith((".cpp", ".h")))
insert_after("Telegram/CMakeLists.txt", r"\n    wallet/wallet_panel\.h\r?\n",
             lambda m, nl: "".join(f"    {s}{nl}" for s in OG_SOURCES))

# 5. «Деньги»: sending GRAM to another account goes through the server's ledger (Oceangram::ShowSendGram,
#    "OGT1" intent in wallet.sendTransfer) instead of the wallet's local signing, which needs a seed phrase
#    this server never hands out. Balance, history and the chat messages stay the wallet's own.
WC = "Telegram/SourceFiles/wallet/wallet_content.cpp"
insert_after(WC, r'#include "wallet/wallet_content\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_money.h"{nl}')
insert_after(WC, r"void ShowSendToUser\([^{;]*?\) \{\r?\n",
             lambda m, nl: (f"\tif (!user->isSelf()) {{{nl}"
                            f"\t\tOceangram::ShowSendGram(show, user, std::move(sent), amountNano);{nl}"
                            f"\t\treturn;{nl}"
                            f"\t}}{nl}"), flags=re.S)

# 6. (Our own balance pill is gone: Telegram's BalancePill in the profile top bar shows the
#    server's wallet card now; step 16 restyles it.)

# 7. Deleted messages (Oceangram::Deleted): messages the server deletes stay in the chat.
DS = "Telegram/SourceFiles/data/data_session.cpp"
insert_after(DS, r'#include "data/data_session\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_deleted.h"{nl}')
replace(DS, "\t\t\ttoDestroy.push_back(i->second);",
        "\t\t\tif (!Oceangram::Deleted::Keep(i->second)) {\n"
        "\t\t\t\ttoDestroy.push_back(i->second);\n"
        "\t\t\t}", 1)
replace(DS, "\t\t\ttoDestroy.push_back(item);",
        "\t\t\tif (!Oceangram::Deleted::Keep(item)) {\n"
        "\t\t\t\ttoDestroy.push_back(item);\n"
        "\t\t\t}", 1)

# 8. A kept message is drawn at 65% opacity...
HM = "Telegram/SourceFiles/history/view/history_view_message.cpp"
insert_after(HM, r'#include "history/view/history_view_message\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_deleted.h"{nl}')
insert_after(HM, r"void Message::draw\(Painter &p, const PaintContext &context\) const \{\r?\n",
             lambda m, nl: (f"\tconst auto ogDeletedOpacity = Oceangram::Deleted::Is(data()) ? p.opacity() : -1.;{nl}"
                            f"\tif (ogDeletedOpacity >= 0.) {{{nl}"
                            f"\t\tp.setOpacity(ogDeletedOpacity * Oceangram::Deleted::kOpacity);{nl}"
                            f"\t}}{nl}"
                            f"\tconst auto ogDeletedRestore = gsl::finally([&] {{{nl}"
                            f"\t\tif (ogDeletedOpacity >= 0.) {{{nl}"
                            f"\t\t\tp.setOpacity(ogDeletedOpacity);{nl}"
                            f"\t\t}}{nl}"
                            f"\t}});{nl}"))

# 9. ...with a grey trash-can icon (Oceangram::Deleted::PaintMark) before its time.
BIH = "Telegram/SourceFiles/history/view/history_view_bottom_info.h"
insert_after(BIH, r"\t\t\tFullDate       = 0x4000,\r?\n", lambda m, nl: f"\t\t\tOgDeleted      = 0x8000,{nl}")
BI = "Telegram/SourceFiles/history/view/history_view_bottom_info.cpp"
insert_after(BI, r'#include "history/view/history_view_bottom_info\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_deleted.h"{nl}')
replace(BI, "\t\t\t- ((_data.flags & Data::Flag::Pinned) ? st::historyPinWidth : 0)\n",
        "\t\t\t- ((_data.flags & Data::Flag::Pinned) ? st::historyPinWidth : 0)\n"
        "\t\t\t- ((_data.flags & Data::Flag::OgDeleted)\n"
        "\t\t\t\t? Oceangram::Deleted::MarkWidth()\n"
        "\t\t\t\t: 0)\n", 1)
replace(BI, "\t\tauthorEditedWidth,\n\t\touterWidth);\n",
        "\t\tauthorEditedWidth,\n\t\touterWidth);\n"
        "\tif (_data.flags & Data::Flag::OgDeleted) {\n"
        "\t\tright -= Oceangram::Deleted::MarkWidth();\n"
        "\t\tOceangram::Deleted::PaintMark(\n"
        "\t\t\tp,\n"
        "\t\t\tright,\n"
        "\t\t\tposition.y(),\n"
        "\t\t\tst::msgDateFont->ascent);\n"
        "\t}\n", 1)
replace(BI, "\t\twidth += st::historySilentWidth;\n\t}\n",
        "\t\twidth += st::historySilentWidth;\n\t}\n"
        "\tif (_data.flags & Data::Flag::OgDeleted) {\n"
        "\t\twidth += Oceangram::Deleted::MarkWidth();\n"
        "\t}\n", 1)
insert_after(BI, r"\tresult\.effectId = item->effectId\(\);\r?\n",
             lambda m, nl: (f"\tif (Oceangram::Deleted::Is(item)) {{{nl}"
                            f"\t\tresult.flags |= Flag::OgDeleted;{nl}"
                            f"\t}}{nl}"))

# 10. «Профиль v2» (Oceangram::GiftDrops): pinned gifts around the profile photo float in glass drops.
TBH = "Telegram/SourceFiles/info/profile/info_profile_top_bar.h"
insert_after(TBH, r'#include "ui/userpic_view\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_drops.h"{nl}')
# Declared before the gift entries, so the drops outlive the buttons they watch.
replace(TBH, "\tbool _pinnedToTopGiftsFirstTimeShowed = false;\n",
        "\tstd::unique_ptr<Oceangram::GiftDrops> _ogDrops;\n"
        "\tbool _ogPaintFront = false;\n"
        "\tbool _pinnedToTopGiftsFirstTimeShowed = false;\n", 1)
TB = "Telegram/SourceFiles/info/profile/info_profile_top_bar.cpp"
replace(TB, "\t_giftsAppearing = std::make_unique<Ui::Animations::Simple>();\n\n\tconstexpr auto kMaxPinnedToTopGifts = 6;\n",
        "\t_giftsAppearing = std::make_unique<Ui::Animations::Simple>();\n"
        "\n"
        "\t_ogDrops = (Oceangram::GiftDrops::Enabled() && !filteredGifts.empty())\n"
        "\t\t? std::make_unique<Oceangram::GiftDrops>([=] {\n"
        "\t\t\tupdateGiftButtonsGeometry(_progress.current(), userpicGeometry());\n"
        "\t\t\tupdate();\n"
        "\t\t}, [=] {\n"
        "\t\t\treturn userpicGeometry();\n"
        "\t\t}, [=] {\n"
        "\t\t\treturn size();\n"
        "\t\t})\n"
        "\t\t: nullptr;\n"
        "\tif (_ogDrops) {\n"
        "\t\t_ogDrops->attach(this);\n"
        "\t}\n"
        "\n\tconstexpr auto kMaxPinnedToTopGifts = 6;\n", 1)
replace(TB, "\t\tentry.button->setClickedCallback([=, giftData = gift, peer = _peer] {\n"
            "\t\t\t::Settings::ShowSavedStarGiftBox(controller, peer, giftData);\n",
        "\t\tif (_ogDrops) {\n"
        "\t\t\t_ogDrops->add(calculateGiftPosition(\n"
        "\t\t\t\tentry.position,\n"
        "\t\t\t\t1.,\n"
        "\t\t\t\tuserpicGeometry()));\n"
        "\t\t\t_ogDrops->track(int(_pinnedToTopGifts.size()), entry.button.get());\n"
        "\t\t}\n"
        "\t\tentry.button->setClickedCallback([=, giftData = gift, peer = _peer] {\n"
        "\t\t\tif (Oceangram::GiftDrops::TakeDragged()) {\n"
        "\t\t\t\treturn;\n"
        "\t\t\t}\n"
        "\t\t\t::Settings::ShowSavedStarGiftBox(controller, peer, giftData);\n", 1)
replace(TB, "\t\t\t\t\tSize(st::infoProfileTopBarGiftSize)\n",
        "\t\t\t\t\tSize(_ogDrops\n"
        "\t\t\t\t\t\t? Oceangram::GiftDrops::RenderSize()\n"
        "\t\t\t\t\t\t: st::infoProfileTopBarGiftSize)\n", 1)
replace(TB, "\tconst auto sz = st::infoProfileTopBarGiftSize;\n\tconst auto halfSz = sz / 2.;\n\tfor (const auto &gift : _pinnedToTopGifts) {\n",
        "\tif (_ogDrops) {\n"
        "\t\tfor (auto i = 0; i != int(_pinnedToTopGifts.size()); ++i) {\n"
        "\t\t\tif (const auto &button = _pinnedToTopGifts[i].button) {\n"
        "\t\t\t\tconst auto center = _ogDrops->position(\n"
        "\t\t\t\t\ti,\n"
        "\t\t\t\t\tprogressCurrent,\n"
        "\t\t\t\t\tuserpicRect).toPoint();\n"
        "\t\t\t\tconst auto r = std::max(_ogDrops->buttonRadius(i), 1);\n"
        "\t\t\t\tbutton->setGeometry(\n"
        "\t\t\t\t\tcenter.x() - r,\n"
        "\t\t\t\t\tcenter.y() - r,\n"
        "\t\t\t\t\t2 * r,\n"
        "\t\t\t\t\t2 * r);\n"
        "\t\t\t}\n"
        "\t\t}\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tconst auto sz = st::infoProfileTopBarGiftSize;\n\tconst auto halfSz = sz / 2.;\n\tfor (const auto &gift : _pinnedToTopGifts) {\n", 1)
replace(TB, "\t\tconst auto giftPos = calculateGiftPosition(\n\t\t\tgift.position,\n\t\t\tprogress,\n\t\t\tuserpicRect);\n",
        "\t\tconst auto ogIndex = int(&gift - _pinnedToTopGifts.data());\n"
        "\t\tconst auto giftPos = _ogDrops\n"
        "\t\t\t? _ogDrops->position(ogIndex, progress, userpicRect)\n"
        "\t\t\t: calculateGiftPosition(gift.position, progress, userpicRect);\n"
        "\t\tif (_ogDrops && _ogDrops->front(ogIndex) != _ogPaintFront) {\n"
        "\t\t\tcontinue; // painted in the other pass: behind / in front of the photo\n"
        "\t\t}\n", 1)
# Bubbles behind the photo are painted before it, the ones in front after it.
replace(TB, "\t\tpaintUserpic(p, geometry);\n\t\tpaintStoryOutline(p, geometry);\n\t}\n",
        "\t\tpaintUserpic(p, geometry);\n\t\tpaintStoryOutline(p, geometry);\n\t}\n"
        "\tif (_ogDrops) {\n"
        "\t\t_ogPaintFront = true;\n"
        "\t\tpaintPinnedToTopGifts(p, clipBounds, geometry);\n"
        "\t\t_ogPaintFront = false;\n"
        "\t}\n", 1)
replace(TB, "\t\tif (!frameToRender.isNull()) {\n\t\t\tconst auto frameSize = frameToRender.width()\n",
        "\t\tif (!frameToRender.isNull() && _ogDrops) {\n"
        "\t\t\t_ogDrops->paint(p, ogIndex, giftPos, frameToRender, gift.bg);\n"
        "\t\t} else if (!frameToRender.isNull()) {\n"
        "\t\t\tconst auto frameSize = frameToRender.width()\n", 1)

# 11. Plugins (Oceangram::Plugins, runtime in patch/plugins).
# Outgoing text messages go through the plugins' send hooks first.
API = "Telegram/SourceFiles/apiwrap.cpp"
insert_after(API, r'#include "apiwrap\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_plugins.h"{nl}')
replace(API, "\tconst auto history = message.action.history;\n"
             "\tconst auto peer = history->peer;\n"
             "\tconst auto &textWithTags = message.textWithTags;\n",
        "\tconst auto history = message.action.history;\n"
        "\tconst auto peer = history->peer;\n"
        "\tif (Oceangram::Plugins::OnSendMessage(message)) {\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tconst auto &textWithTags = message.textWithTags;\n", 1)

# 12. The plugins' items in the message context menu (chat history and the other lists).
HI = "Telegram/SourceFiles/history/history_inner_widget.cpp"
insert_after(HI, r'#include "history/history_inner_widget\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_plugins.h"{nl}')
replace(HI, "\tif (!_menu->empty() && rateTranscriptionItem) {\n",
        "\tif (leaderOrSelf && !_menu->empty()) {\n"
        "\t\tOceangram::Plugins::FillMessageMenu(_menu.get(), leaderOrSelf);\n"
        "\t}\n"
        "\n"
        "\tif (!_menu->empty() && rateTranscriptionItem) {\n", 1)
CM = "Telegram/SourceFiles/history/view/history_view_context_menu.cpp"
insert_after(CM, r'#include "history/view/history_view_context_menu\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_plugins.h"{nl}')
replace(CM, "\tif (hasPollOption) {\n\t\tconst auto raw = result.get();\n",
        "\tif (item && !result->empty()) {\n"
        "\t\tOceangram::Plugins::FillMessageMenu(result.get(), item);\n"
        "\t}\n"
        "\n"
        "\tif (hasPollOption) {\n\t\tconst auto raw = result.get();\n", 1)

# 13. Opening a .plugin file from a chat offers to install it.
DR = "Telegram/SourceFiles/data/data_document_resolver.cpp"
insert_after(DR, r'#include "data/data_document_resolver\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_plugins.h"{nl}')
replace(DR, "\tconst auto nameType = Core::DetectNameType(name);\n",
        "\tif (Oceangram::Plugins::TryOpenFile(name)) {\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tconst auto nameType = Core::DetectNameType(name);\n", 1)

# 14. Settings > «ExteraOcean» (after «Chat Settings»): ghost mode, deleted messages, Profile v2, plugins.
SM = "Telegram/SourceFiles/settings/sections/settings_main.cpp"
insert_after(SM, r'#include "settings/sections/settings_main\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_exteraocean.h"{nl}')
replace(SM, "\t\t.targetSection = ChatId(),\n"
            "\t\t.icon = { &st::menuIconChatBubble },\n"
            "\t\t.keywords = { u\"themes\"_q, u\"appearance\"_q, u\"stickers\"_q },\n"
            "\t});\n",
        "\t\t.targetSection = ChatId(),\n"
        "\t\t.icon = { &st::menuIconChatBubble },\n"
        "\t\t.keywords = { u\"themes\"_q, u\"appearance\"_q, u\"stickers\"_q },\n"
        "\t});\n"
        "\n"
        "\tbuilder.addButton({\n"
        "\t\t.id = u\"main/exteraocean\"_q,\n"
        "\t\t.title = rpl::single(u\"ExteraOcean\"_q),\n"
        "\t\t.icon = { &st::menuIconCustomize },\n"
        "\t\t.onClick = [=] { Oceangram::ShowExteraOceanSettings(controller); },\n"
        "\t\t.keywords = { u\"exteraocean\"_q, u\"ghost\"_q, u\"plugins\"_q },\n"
        "\t});\n", 1)

# 15. Ghost mode (Oceangram::Ghost): what the app doesn't tell the server while it is on.
# Chats are read here only: local unread state changes, no read request.
HS = "Telegram/SourceFiles/data/data_histories.cpp"
insert_after(HS, r'#include "data/data_histories\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
replace(HS, "\tauto &state = maybeState ? *maybeState : _states[history];\n"
            "\tstate.willReadTill = tillId;\n",
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::ReadReceipts)) {\n"
        "\t\thistory->setInboxReadTill(tillId);\n"
        "\t\tif (stillUnread) {\n"
        "\t\t\thistory->setUnreadCount(*stillUnread);\n"
        "\t\t}\n"
        "\t\thistory->updateChatListEntry();\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tauto &state = maybeState ? *maybeState : _states[history];\n"
        "\tstate.willReadTill = tillId;\n", 1)
# Comments and forum topics.
RL = "Telegram/SourceFiles/data/data_replies_list.cpp"
insert_after(RL, r'#include "data/data_replies_list\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
replace(RL, "void RepliesList::sendReadTillRequest() {\n"
            "\tif (_readRequestTimer.isActive()) {\n"
            "\t\t_readRequestTimer.cancel();\n"
            "\t}\n",
        "void RepliesList::sendReadTillRequest() {\n"
        "\tif (_readRequestTimer.isActive()) {\n"
        "\t\t_readRequestTimer.cancel();\n"
        "\t}\n"
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::ReadReceipts)) {\n"
        "\t\treturn;\n"
        "\t}\n", 1)
# Voice / round messages listened.
replace(API, "\tif (!markedIds.isEmpty()) {\n"
             "\t\trequest(MTPmessages_ReadMessageContents(\n",
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::ReadReceipts)) {\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tif (!markedIds.isEmpty()) {\n"
        "\t\trequest(MTPmessages_ReadMessageContents(\n", 1)
replace(API, "\tconst auto ids = MTP_vector<MTPint>(1, MTP_int(item->id));\n",
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::ReadReceipts)) {\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tconst auto ids = MTP_vector<MTPint>(1, MTP_int(item->id));\n", 1)
insert_after(API, r'#include "oceangram/og_plugins\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
# «typing...» and the other chat actions.
SP = "Telegram/SourceFiles/api/api_send_progress.cpp"
insert_after(SP, r'#include "api/api_send_progress\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
replace(SP, "void SendProgressManager::send(const Key &key, int progress) {\n",
        "void SendProgressManager::send(const Key &key, int progress) {\n"
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::Typing)) {\n"
        "\t\treturn;\n"
        "\t}\n", 1)
# Online: always tell the server we are offline.
UP = "Telegram/SourceFiles/api/api_updates.cpp"
insert_after(UP, r'#include "api/api_updates\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
replace(UP, "\tbool isOnline = Core::App().hasActiveWindow(&session());\n",
        "\tbool isOnline = Core::App().hasActiveWindow(&session())\n"
        "\t\t&& !Oceangram::Ghost::Hides(Oceangram::Ghost::Part::Online);\n", 1)
# Stories: neither marked read nor counted as viewed.
ST = "Telegram/SourceFiles/data/data_stories.cpp"
insert_after(ST, r'#include "data/data_stories\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_ghost.h"{nl}')
replace(ST, "\tconst auto api = &_owner->session().api();\n"
            "\tapi->request(MTPstories_ReadStories(\n"
            "\t\tpeer->input(),\n"
            "\t\tMTP_int(tillId)\n"
            "\t)).done(finish).fail(finish).send();\n",
        "\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::Stories)) {\n"
        "\t\tcrl::on_main(&_owner->session(), finish);\n"
        "\t\treturn;\n"
        "\t}\n"
        "\tconst auto api = &_owner->session().api();\n"
        "\tapi->request(MTPstories_ReadStories(\n"
        "\t\tpeer->input(),\n"
        "\t\tMTP_int(tillId)\n"
        "\t)).done(finish).fail(finish).send();\n", 1)
replace(ST, "\t\tapi->request(MTPstories_IncrementStoryViews(\n"
            "\t\t\t_owner->peer(peer)->input(),\n"
            "\t\t\tMTP_vector<MTPint>(std::move(ids))\n"
            "\t\t)).done(finish).fail(finish).send();\n",
        "\t\tif (Oceangram::Ghost::Hides(Oceangram::Ghost::Part::Stories)) {\n"
        "\t\t\tcrl::on_main(&_owner->session(), finish);\n"
        "\t\t} else {\n"
        "\t\t\tapi->request(MTPstories_IncrementStoryViews(\n"
        "\t\t\t\t_owner->peer(peer)->input(),\n"
        "\t\t\t\tMTP_vector<MTPint>(std::move(ids))\n"
        "\t\t\t)).done(finish).fail(finish).send();\n"
        "\t\t}\n", 1)

# 16. The profile «Баланс» pill (Telegram's BalancePill): liquid glass, no outline, the Gram mark
#     in the gift backdrop's colour; white / theme-coloured without a backdrop (Oceangram::Pill).
BP = "Telegram/SourceFiles/info/profile/info_profile_balance_pill.cpp"
insert_after(BP, r'#include "info/profile/info_profile_balance_pill\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_pill.h"{nl}')
resub(BP, r"\tconst auto tint = _edgeColor\r?\n.*?\t_icon = Ui::Earn::IconCurrencyTwoTone\(\r?\n\t\tst::infoProfileBalancePillIconSize,\r?\n\t\ttint\);\r?\n",
      "\t_icon = Oceangram::Pill::GramMark(\n"
      "\t\tst::infoProfileBalancePillIconSize,\n"
      "\t\t_edgeColor);\n", flags=re.S)
resub(BP, r"void BalancePill::paintBackground\(QPainter &p\) const \{\r?\n.*?\r?\n\}\r?\n",
      "void BalancePill::paintBackground(QPainter &p) const {\n"
      "\tOceangram::Pill::PaintBackground(p, QRectF(rect()), _edgeColor);\n"
      "}\n", flags=re.S)

# 17. Profiles without a server wallet card get a plain one from oceangram/balance, so the
#     balance pill and its card screen show for every wallet (Oceangram::FillWalletCardFallback).
DU = "Telegram/SourceFiles/data/data_user.cpp"
insert_after(DU, r'#include "data/data_user\.h"\r?\n', lambda m, nl: f'#include "oceangram/og_balance.h"{nl}')
replace(DU, "\t\tuser->setWalletCard(std::move(parsed));\n"
            "\t}\n",
        "\t\tuser->setWalletCard(std::move(parsed));\n"
        "\t}\n"
        "\tif (!card) {\n"
        "\t\tOceangram::FillWalletCardFallback(user);\n"
        "\t}\n", 1)

print("\n".join(log))
print("patch: OK")
