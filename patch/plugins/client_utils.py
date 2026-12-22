"""Client helpers: sending messages and background work."""
import threading

import _host

PLUGINS_QUEUE = "pluginsQueue"
STAGE_QUEUE = "stageQueue"
GLOBAL_QUEUE = "globalQueue"
CACHE_CLEAR_QUEUE = "cacheClearQueue"
SEARCH_QUEUE = "searchQueue"
PHONE_BOOK_QUEUE = "phoneBookQueue"
THEME_QUEUE = "themeQueue"
EXTERNAL_NETWORK_QUEUE = "externalNetworkQueue"


def _value(params, key, default=None):
    if isinstance(params, dict):
        return params.get(key, default)
    return getattr(params, key, default)


def send_message(params, account: int = 0):
    """params: {"peer": dialog_id, "message": text, "replyToMsg": id (optional)}"""
    peer = _value(params, "peer")
    text = _value(params, "message")
    if peer is None or not text:
        return
    reply = _value(params, "replyToMsg") or _value(params, "reply_to")
    reply_id = reply if isinstance(reply, int) else getattr(reply, "id", None) if reply else None
    _host.event("send", peer=int(peer), text=str(text), reply_to=reply_id)


def send_text(peer_id, text, reply_to_msg_id=None):
    send_message({"peer": peer_id, "message": text, "replyToMsg": reply_to_msg_id})


def run_on_queue(fn, queue_name: str = PLUGINS_QUEUE, delay: int = 0):
    target = _host.guarded(fn)
    if delay and delay > 0:
        threading.Timer(delay / 1000.0, target).start()
    else:
        threading.Thread(target=target, daemon=True).start()


def get_last_fragment():
    return None


def get_account_instance(account: int = 0):
    return None


def get_messages_controller(account: int = 0):
    return None


def get_user_config(account: int = 0):
    return None


def get_connections_manager(account: int = 0):
    return None


def send_request(request, callback=None, account: int = 0):
    _host.log("send_request is not available on desktop")
    return None
