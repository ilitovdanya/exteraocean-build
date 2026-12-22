"""Bulletins (small notifications at the bottom of the screen)."""
import _host


class BulletinHelper:
    DURATION_SHORT = 1500
    DURATION_LONG = 2750
    DURATION_PROLONG = 5000

    @staticmethod
    def _show(kind, text):
        if text:
            _host.event("toast", kind=kind, text=str(text))

    @staticmethod
    def show_info(message, fragment=None):
        BulletinHelper._show("info", message)

    @staticmethod
    def show_error(message, fragment=None):
        BulletinHelper._show("error", message)

    @staticmethod
    def show_success(message, fragment=None):
        BulletinHelper._show("success", message)

    @staticmethod
    def show_simple(text, icon_res_id=0, fragment=None):
        BulletinHelper._show("info", text)

    @staticmethod
    def show_two_line(title, subtitle, icon_res_id=0, fragment=None):
        BulletinHelper._show("info", f"{title}\n{subtitle}")

    @staticmethod
    def show_with_button(text, icon_res_id, button_text, on_click=None, fragment=None, duration=None):
        BulletinHelper._show("info", text)

    @staticmethod
    def show_undo(text, on_undo=None, on_action=None, subtitle=None, fragment=None):
        BulletinHelper._show("info", text)

    @staticmethod
    def show_copied_to_clipboard(message=None, fragment=None):
        BulletinHelper._show("info", message or "Скопировано")

    @staticmethod
    def show_link_copied(is_private_link_info=False, fragment=None):
        BulletinHelper._show("info", "Ссылка скопирована")

    @staticmethod
    def show_file_saved_to_gallery(is_video=False, amount=1, fragment=None):
        BulletinHelper._show("info", "Сохранено")

    @staticmethod
    def show_file_saved_to_downloads(file_type=None, amount=1, fragment=None):
        BulletinHelper._show("info", "Сохранено в загрузки")
