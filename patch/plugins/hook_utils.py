"""Java reflection helpers: there is no Java on desktop."""
import _host


def find_class(name):
    _host.log(f"find_class({name!r}): no Java classes on desktop")
    return None


def get_private_field(obj, name):
    return getattr(obj, name, None)


def set_private_field(obj, name, value):
    try:
        setattr(obj, name, value)
        return True
    except Exception:
        return False


def get_static_private_field(clazz, name):
    return getattr(clazz, name, None)


def set_static_private_field(clazz, name, value):
    return set_private_field(clazz, name, value)
