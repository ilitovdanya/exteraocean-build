"""AlertDialogBuilder stand-in: the title and message are shown as a bulletin."""
import _host


class AlertDialogBuilder:
    ALERT_TYPE_MESSAGE = 0
    ALERT_TYPE_LOADING = 3
    ALERT_TYPE_SPINNER = 1
    BUTTON_POSITIVE = -1
    BUTTON_NEGATIVE = -2
    BUTTON_NEUTRAL = -3

    def __init__(self, context=None, progress_style=0, resources_provider=None):
        self._title = ""
        self._message = ""

    def set_title(self, title):
        self._title = str(title or "")
        return self

    def set_message(self, message):
        self._message = str(message or "")
        return self

    def __getattr__(self, name):
        if name.startswith("set_") or name.startswith("make_"):
            return lambda *a, **k: self
        raise AttributeError(name)

    def show(self):
        text = "\n".join(x for x in (self._title, self._message) if x)
        if text:
            _host.event("toast", kind="info", text=text)
        return self

    def dismiss(self):
        pass
