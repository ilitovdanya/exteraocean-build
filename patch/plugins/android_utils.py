"""Android helpers, as far as they make sense on desktop."""
import threading
import traceback

import _host


def log(data):
    _host.log(str(data))


def copy_to_clipboard(text) -> bool:
    _host.event("clipboard", text=str(text))
    return True


def run_on_ui_thread(func, delay: int = 0):
    # The host has no UI thread: plugin code runs on the host's own loop.
    if delay and delay > 0:
        threading.Timer(delay / 1000.0, _host.guarded(func)).start()
    else:
        _host.guarded(func)()


class OnClickListener:
    def __init__(self, fn):
        self.fn = fn

    def onClick(self, view=None):
        self.fn(view)


class OnLongClickListener:
    def __init__(self, fn):
        self.fn = fn

    def onLongClick(self, view=None):
        return self.fn(view)


def print_stack():
    _host.log("".join(traceback.format_stack()))
