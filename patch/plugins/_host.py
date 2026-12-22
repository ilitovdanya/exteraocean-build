"""Shared state of the ExteraOcean Desktop plugin host (not part of the SDK)."""
import json
import os
import sys
import threading
import time
import traceback

_out = None
_out_lock = threading.Lock()
_log_path = None
_states = {}       # plugin object id -> PluginState
_settings_dir = None


def setup(out_stream, data_dir):
    global _out, _log_path, _settings_dir
    _out = out_stream
    _log_path = os.path.join(data_dir, "plugins.log")
    _settings_dir = os.path.join(data_dir, "settings")
    os.makedirs(_settings_dir, exist_ok=True)
    try:  # keep the log small
        if os.path.getsize(_log_path) > 512 * 1024:
            os.replace(_log_path, _log_path + ".old")
    except OSError:
        pass


def send(obj):
    line = json.dumps(obj, ensure_ascii=False) + "\n"
    with _out_lock:
        _out.write(line.encode("utf-8"))
        _out.flush()


def event(name, **fields):
    fields["ev"] = name
    send(fields)


def log(text):
    stamp = time.strftime("%Y-%m-%d %H:%M:%S")
    try:
        with open(_log_path, "a", encoding="utf-8") as f:
            f.write(f"{stamp} {text}\n")
    except Exception:
        pass


def log_exception(where):
    log(f"{where}:\n{traceback.format_exc()}")


def guarded(fn):
    def run(*args, **kwargs):
        try:
            return fn(*args, **kwargs)
        except Exception:
            log_exception("plugin callback")
    return run


def unsupported(plugin, what):
    log(f"[{getattr(plugin, 'id', '?')}] {what}: not available on desktop, ignored")


class PluginState:
    def __init__(self, plugin_id):
        self.id = plugin_id
        self.send_hook = False
        self.send_priority = 0
        self.menu_items = {}   # item_id -> MenuItemData
        self._menu_counter = 0
        self.settings = {}
        self.load_settings()

    @property
    def _path(self):
        return os.path.join(_settings_dir, f"{self.id}.json")

    def load_settings(self):
        try:
            with open(self._path, encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict):
                self.settings = data
        except (OSError, ValueError):
            self.settings = {}

    def save_settings(self):
        tmp = self._path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(self.settings, f, ensure_ascii=False)
        os.replace(tmp, self._path)

    def add_menu_item(self, item):
        self._menu_counter += 1
        item_id = item.item_id or f"item{self._menu_counter}"
        item.item_id = item_id
        self.menu_items[item_id] = item
        return item_id

    def remove_menu_item(self, item_id):
        return self.menu_items.pop(item_id, None) is not None


def state(plugin):
    st = _states.get(id(plugin))
    if st is None:
        st = PluginState(getattr(plugin, "id", "") or type(plugin).__name__)
        _states[id(plugin)] = st
    return st


def drop_state(plugin):
    _states.pop(id(plugin), None)
