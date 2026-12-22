"""ExteraOcean Desktop plugin SDK: the same names as on Android (exteraGram SDK).

Desktop runs plugins in a separate Python process. Message hooks, settings,
message menu items, bulletins and the clipboard work as on Android; Java
method hooks and MTProto request hooks have nothing to hook into on desktop
and are accepted but do nothing.
"""
import enum
from dataclasses import dataclass, field
from typing import Any, Callable, Optional

import _host


class HookStrategy(enum.Enum):
    DEFAULT = 0
    CANCEL = 1
    MODIFY = 2
    MODIFY_FINAL = 3


class HookResult:
    def __init__(self, strategy=HookStrategy.DEFAULT, params=None, request=None,
                 response=None, update=None, updates=None):
        self.strategy = strategy
        self.params = params
        self.request = request
        self.response = response
        self.update = update
        self.updates = updates


class MenuItemType(enum.Enum):
    MESSAGE_CONTEXT_MENU = "message_context_menu"
    DRAWER_MENU = "drawer_menu"
    CHAT_ACTION_MENU = "chat_action_menu"
    PROFILE_ACTION_MENU = "profile_action_menu"


@dataclass
class MenuItemData:
    menu_type: MenuItemType
    text: str
    on_click: Optional[Callable[[dict], None]] = None
    item_id: Optional[str] = None
    icon: Optional[str] = None
    subtext: Optional[str] = None
    condition: Optional[str] = None
    priority: int = 0


class AppEvent(enum.Enum):
    START = "start"
    STOP = "stop"
    PAUSE = "pause"
    RESUME = "resume"


class MethodHook:
    def before_hooked_method(self, param):
        pass

    def after_hooked_method(self, param):
        pass


class MethodReplacement:
    def replace_hooked_method(self, param):
        return None


class BasePlugin:
    id: str = ""
    name: str = ""

    # --- lifecycle (override) ---
    def on_plugin_load(self):
        pass

    def on_plugin_unload(self):
        pass

    def on_app_event(self, event_type):
        pass

    def create_settings(self):
        return []

    # --- hooks (override) ---
    def on_send_message_hook(self, account, params):
        return HookResult()

    def pre_request_hook(self, request_name, account, request):
        return HookResult()

    def post_request_hook(self, request_name, account, response, error):
        return HookResult()

    def on_update_hook(self, update_name, account, update):
        return HookResult()

    def on_updates_hook(self, container_name, account, updates):
        return HookResult()

    # --- registration ---
    def add_on_send_message_hook(self, priority: int = 0):
        _host.state(self).send_hook = True
        _host.state(self).send_priority = priority

    def remove_on_send_message_hook(self):
        _host.state(self).send_hook = False

    def add_hook(self, name, match_substring=False, priority=0):
        _host.unsupported(self, f"add_hook({name!r})")

    def remove_hook(self, name):
        pass

    def hook_method(self, method, hook, priority=0):
        _host.unsupported(self, "hook_method")
        return None

    def hook_all_methods(self, clazz, method_name, hook, priority=0):
        _host.unsupported(self, "hook_all_methods")
        return []

    def hook_all_constructors(self, clazz, hook, priority=0):
        _host.unsupported(self, "hook_all_constructors")
        return []

    def unhook_method(self, unhook):
        pass

    def add_menu_item(self, item: MenuItemData) -> str:
        return _host.state(self).add_menu_item(item)

    def remove_menu_item(self, item_id: str) -> bool:
        return _host.state(self).remove_menu_item(item_id)

    # --- settings ---
    def get_setting(self, key: str, default: Any = None) -> Any:
        return _host.state(self).settings.get(key, default)

    def set_setting(self, key: str, value: Any, reload_settings: bool = False):
        st = _host.state(self)
        st.settings[key] = value
        st.save_settings()

    def get_all_settings(self) -> dict:
        return dict(_host.state(self).settings)

    def export_settings(self) -> dict:
        return dict(_host.state(self).settings)

    def import_settings(self, settings: dict, reload_settings: bool = True):
        st = _host.state(self)
        st.settings.update(settings or {})
        st.save_settings()

    # --- misc ---
    def log(self, message):
        _host.log(f"[{self.id}] {message}")
