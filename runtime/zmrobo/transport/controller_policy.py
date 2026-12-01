"""Controller availability checks shared by desktop discovery transports."""
import re


_REMOVED_NAME = re.compile(r'(?<![a-z0-9])(?:h[-_ ]?rcu|rcu[-_ ]?h)(?![a-z0-9])', re.I)


def unsupported_h_device(*values):
    for value in values:
        if isinstance(value, dict):
            if any(str(value.get(key, '')).strip().upper() in ('H', 'H-RCU')
                   for key in ('controller', 'model')):
                return True
            if unsupported_h_device(*value.values()):
                return True
        elif isinstance(value, (list, tuple)):
            if unsupported_h_device(*value):
                return True
        elif isinstance(value, str) and _REMOVED_NAME.search(value):
            return True
    return False


def reject_unsupported_h_device(*values):
    if unsupported_h_device(*values):
        raise ValueError('Контроллер H-RCU больше не поддерживается в RoboMost.')
