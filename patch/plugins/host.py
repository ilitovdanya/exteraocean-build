"""ExteraOcean Desktop plugin host.

Started by the app as: python host.py <plugins dir>. Reads one JSON request
per line on stdin and answers one JSON line with the same "rid" on stdout;
lines with "ev" instead of "rid" are events for the app (bulletins, clipboard,
messages to send). Plugin code never writes to stdout: print() goes to the log.
"""
import ast
import io
import json
import os
import shutil
import sys
import types

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import _host  # noqa: E402

APP_VERSION = "13.2.1"  # matches the Android app, for __app_version__ / __min_version__ checks
META_KEYS = ("__id__", "__name__", "__description__", "__author__", "__version__",
             "__icon__", "__min_version__", "__app_version__", "__sdk_version__")


class _LogStream(io.TextIOBase):
    def write(self, s):
        s = s.rstrip("\n")
        if s:
            _host.log(s)
        return len(s)


def read_meta(source):
    """The plugin's __id__, __name__ ... without running its code."""
    tree = ast.parse(source)
    meta = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 \
                and isinstance(node.targets[0], ast.Name) and node.targets[0].id in META_KEYS:
            try:
                meta[node.targets[0].id] = ast.literal_eval(node.value)
            except ValueError:
                pass
    if not isinstance(meta.get("__id__"), str) or not meta["__id__"]:
        raise ValueError("в плагине нет __id__")
    pid = meta["__id__"]
    if not all(c.isalnum() or c in "_-." for c in pid) or len(pid) > 64:
        raise ValueError("недопустимый __id__")
    return {
        "id": pid,
        "name": str(meta.get("__name__") or pid),
        "description": str(meta.get("__description__") or ""),
        "author": str(meta.get("__author__") or ""),
        "version": str(meta.get("__version__") or ""),
    }


class Plugin:
    def __init__(self, path, meta):
        self.path = path
        self.meta = meta
        self.id = meta["id"]
        self.obj = None
        self.error = ""
        self.settings_items = []   # last create_settings() result


class Host:
    def __init__(self, data_dir):
        self.dir = data_dir
        self.state_path = os.path.join(data_dir, "plugins.json")
        self.plugins = {}          # id -> Plugin, in load order
        self.enabled = {}
        try:
            with open(self.state_path, encoding="utf-8") as f:
                self.enabled = json.load(f).get("enabled", {})
        except (OSError, ValueError):
            pass

    # --- state ---
    def save_state(self):
        tmp = self.state_path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({"enabled": self.enabled}, f, ensure_ascii=False)
        os.replace(tmp, self.state_path)

    def scan(self):
        for name in sorted(os.listdir(self.dir)):
            if not name.endswith(".plugin"):
                continue
            path = os.path.join(self.dir, name)
            try:
                with open(path, encoding="utf-8") as f:
                    meta = read_meta(f.read())
            except Exception as e:
                _host.log(f"skip {name}: {e}")
                continue
            if meta["id"] in self.plugins:
                continue
            plugin = Plugin(path, meta)
            self.plugins[plugin.id] = plugin
            if self.enabled.get(plugin.id, True):
                self.load(plugin)

    # --- load / unload ---
    def load(self, plugin):
        self.unload(plugin)
        plugin.error = ""
        try:
            with open(plugin.path, encoding="utf-8") as f:
                source = f.read()
            module = types.ModuleType(f"plugin_{plugin.id}")
            module.__file__ = plugin.path
            code = compile(source, plugin.path, "exec")
            exec(code, module.__dict__)
            import base_plugin
            classes = [v for v in module.__dict__.values()
                       if isinstance(v, type) and issubclass(v, base_plugin.BasePlugin)
                       and v is not base_plugin.BasePlugin and v.__module__ == module.__name__]
            if not classes:
                raise RuntimeError("в плагине нет класса BasePlugin")
            obj = classes[0]()
            obj.id = plugin.id
            obj.name = plugin.meta["name"]
            _host.state(obj)
            plugin.obj = obj
            obj.on_plugin_load()
            _host.log(f"loaded {plugin.id}")
        except Exception as e:
            _host.log_exception(f"load {plugin.id}")
            plugin.error = f"{type(e).__name__}: {e}"
            if plugin.obj is not None:
                _host.drop_state(plugin.obj)
            plugin.obj = None

    def unload(self, plugin):
        if plugin.obj is None:
            return
        try:
            plugin.obj.on_plugin_unload()
        except Exception:
            _host.log_exception(f"unload {plugin.id}")
        _host.drop_state(plugin.obj)
        plugin.obj = None
        plugin.settings_items = []

    def info(self, plugin):
        import base_plugin
        has_settings = plugin.obj is not None and (
            type(plugin.obj).create_settings is not base_plugin.BasePlugin.create_settings)
        return dict(plugin.meta,
                    enabled=bool(self.enabled.get(plugin.id, True)),
                    loaded=plugin.obj is not None,
                    error=plugin.error,
                    has_settings=has_settings)

    def find(self, pid):
        plugin = self.plugins.get(pid)
        if plugin is None:
            raise KeyError("плагин не найден")
        return plugin

    # --- commands ---
    def cmd_list(self, req):
        return {"plugins": [self.info(p) for p in self.plugins.values()]}

    def cmd_inspect(self, req):
        with open(req["path"], encoding="utf-8") as f:
            meta = read_meta(f.read())
        meta["installed"] = meta["id"] in self.plugins
        if meta["installed"]:
            meta["installed_version"] = self.plugins[meta["id"]].meta["version"]
        return meta

    def cmd_install(self, req):
        with open(req["path"], encoding="utf-8") as f:
            source = f.read()
        meta = read_meta(source)
        old = self.plugins.pop(meta["id"], None)
        if old is not None:
            self.unload(old)
            if os.path.abspath(old.path) != os.path.abspath(os.path.join(self.dir, meta["id"] + ".plugin")):
                try:
                    os.remove(old.path)
                except OSError:
                    pass
        target = os.path.join(self.dir, meta["id"] + ".plugin")
        with open(target + ".tmp", "w", encoding="utf-8") as f:
            f.write(source)
        os.replace(target + ".tmp", target)
        plugin = Plugin(target, meta)
        self.plugins[plugin.id] = plugin
        self.enabled[plugin.id] = True
        self.save_state()
        self.load(plugin)
        return self.info(plugin)

    def cmd_remove(self, req):
        plugin = self.find(req["plugin"])
        self.unload(plugin)
        del self.plugins[plugin.id]
        self.enabled.pop(plugin.id, None)
        self.save_state()
        try:
            os.remove(plugin.path)
        except OSError:
            pass
        return {}

    def cmd_set_enabled(self, req):
        plugin = self.find(req["plugin"])
        on = bool(req["enabled"])
        self.enabled[plugin.id] = on
        self.save_state()
        if on:
            self.load(plugin)
        else:
            self.unload(plugin)
            plugin.error = ""
        return self.info(plugin)

    def cmd_settings(self, req):
        plugin = self.find(req["plugin"])
        if plugin.obj is None:
            return {"items": []}
        items = plugin.obj.create_settings() or []
        plugin.settings_items = list(items)
        values = _host.state(plugin.obj).settings
        out = []
        for index, item in enumerate(items):
            kind = type(item).__name__
            row = {"index": index, "type": kind}
            for key in ("key", "text", "subtext", "hint", "accent", "red", "multiline"):
                value = getattr(item, key, None)
                if value is not None:
                    row[key] = value
            if kind in ("Switch", "Input", "Selector", "EditText"):
                default = getattr(item, "default", None)
                row["value"] = values.get(item.key, default)
            if kind == "Selector":
                row["items"] = [str(x) for x in (item.items or [])]
            if kind == "Text":
                row["clickable"] = item.on_click is not None
            out.append(row)
        return {"items": out}

    def cmd_set_setting(self, req):
        plugin = self.find(req["plugin"])
        if plugin.obj is None:
            return {}
        key, value = req["key"], req.get("value")
        st = _host.state(plugin.obj)
        st.settings[key] = value
        st.save_settings()
        for item in plugin.settings_items:
            if getattr(item, "key", None) == key and getattr(item, "on_change", None):
                _host.guarded(item.on_change)(value)
        return {}

    def cmd_settings_click(self, req):
        plugin = self.find(req["plugin"])
        index = int(req["index"])
        if 0 <= index < len(plugin.settings_items):
            item = plugin.settings_items[index]
            if getattr(item, "on_click", None):
                _host.guarded(item.on_click)(None)
        return {}

    def loaded(self):
        return [p for p in self.plugins.values() if p.obj is not None]

    def cmd_send_hook(self, req):
        from base_plugin import HookStrategy
        params = SendMessageParams(req.get("peer", 0), req.get("text", ""), req.get("reply_to"))
        original = params.message
        hooked = [p for p in self.loaded() if _host.state(p.obj).send_hook]
        hooked.sort(key=lambda p: -_host.state(p.obj).send_priority)
        for plugin in hooked:
            try:
                result = plugin.obj.on_send_message_hook(req.get("account", 0), params)
            except Exception:
                _host.log_exception(f"[{plugin.id}] on_send_message_hook")
                continue
            if result is None:
                continue
            strategy = getattr(result, "strategy", HookStrategy.DEFAULT)
            if strategy == HookStrategy.CANCEL:
                return {"action": "cancel"}
            if strategy in (HookStrategy.MODIFY, HookStrategy.MODIFY_FINAL):
                if getattr(result, "params", None) is not None:
                    params = result.params
                if strategy == HookStrategy.MODIFY_FINAL:
                    break
        text = params.message if isinstance(params.message, str) else original
        if text == original:
            return {"action": "none"}
        return {"action": "modify", "text": text}

    def cmd_menu(self, req):
        from base_plugin import MenuItemType
        wanted = {"message": MenuItemType.MESSAGE_CONTEXT_MENU}.get(req.get("type"))
        items = []
        for plugin in self.loaded():
            for item in _host.state(plugin.obj).menu_items.values():
                if item.menu_type == wanted:
                    items.append({"plugin": plugin.id, "item": item.item_id,
                                  "text": str(item.text), "priority": item.priority or 0})
        items.sort(key=lambda x: -x["priority"])
        return {"items": items}

    def cmd_menu_click(self, req):
        plugin = self.find(req["plugin"])
        if plugin.obj is None:
            return {}
        item = _host.state(plugin.obj).menu_items.get(req["item"])
        if item is not None and item.on_click:
            message = req.get("message") or {}
            context = {
                "account": 0,
                "dialog_id": message.get("peer", 0),
                "message": MessageObject(message) if message else None,
            }
            _host.guarded(item.on_click)(context)
        return {}


class SendMessageParams:
    """What on_send_message_hook gets as params (Android: SendMessagesHelper.SendMessageParams)."""

    def __init__(self, peer, message, reply_to=None):
        self.peer = peer
        self.message = message
        self.caption = None
        self.entities = None
        self.replyToMsg = MessageObject({"id": reply_to, "peer": peer}) if reply_to else None
        self.replyToTopMsg = None
        self.replyMarkup = None
        self.params = None
        self.scheduleDate = 0
        self.silent = False


class MessageObject:
    """A message as menu callbacks see it, with the Android getters plugins use."""

    def __init__(self, data):
        self.id = int(data.get("id") or 0)
        self.dialog_id = int(data.get("peer") or 0)
        self.messageText = data.get("text", "")
        self.date = int(data.get("date") or 0)
        self.out = bool(data.get("out"))
        self.from_id = int(data.get("from") or 0)
        self.messageOwner = types.SimpleNamespace(
            id=self.id, message=self.messageText, date=self.date, out=self.out,
            dialog_id=self.dialog_id)

    def getId(self):
        return self.id

    def getDialogId(self):
        return self.dialog_id

    def getFromChatId(self):
        return self.from_id

    def isOut(self):
        return self.out

    def isOutOwner(self):
        return self.out

    def __repr__(self):
        return f"MessageObject(id={self.id}, dialog_id={self.dialog_id})"


def main():
    data_dir = os.path.abspath(sys.argv[1])
    os.makedirs(data_dir, exist_ok=True)
    out = sys.stdout.buffer if sys.stdout is not None else open(1, "wb", closefd=False)
    inp = sys.stdin.buffer if sys.stdin is not None else open(0, "rb", closefd=False)
    _host.setup(out, data_dir)
    sys.stdout = _LogStream()
    sys.stderr = _LogStream()
    host = Host(data_dir)
    host.scan()
    _host.event("ready")
    for raw in inp:
        try:
            req = json.loads(raw.decode("utf-8"))
        except ValueError:
            continue
        cmd = req.get("cmd")
        if cmd == "shutdown":
            for plugin in host.loaded():
                host.unload(plugin)
            break
        handler = getattr(host, f"cmd_{cmd}", None)
        try:
            if handler is None:
                raise KeyError(f"unknown command {cmd}")
            result = handler(req) or {}
        except Exception as e:
            _host.log_exception(f"command {cmd}")
            result = {"fail": f"{e}"}
        result["rid"] = req.get("rid")
        _host.send(result)


if __name__ == "__main__":
    main()
