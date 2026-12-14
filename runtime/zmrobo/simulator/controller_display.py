"""Translate the planar simulator's controller LCD calls into drawing commands."""

import math


def integer(value, minimum, maximum, name):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f'{name}: нужно целое число от {minimum} до {maximum}.')
    return value


class ControllerDisplay:
    def __init__(self, send, controller):
        self.send = send
        self.width = 320 if controller == 'M6' else 240
        self.font = 0

    def clear(self, color=0):
        self.send('display', command={'op': 'clear', 'color': integer(color, 0, 65535, 'Цвет RGB565')})

    @staticmethod
    def coordinate(value):
        return integer(value, -32768, 65535, 'Координата экрана')

    def dot(self, x, y, color):
        self.send('display', command=dict(op='dot', x=self.coordinate(x), y=self.coordinate(y),
                                          color=integer(color, 0, 65535, 'Цвет RGB565')))

    def line(self, x, y, angle, length, color):
        x, y = self.coordinate(x), self.coordinate(y)
        if type(angle) not in (int, float) or not math.isfinite(angle):
            raise ValueError('Угол линии должен быть конечным числом.')
        length = integer(length, 0, 65535, 'Длина линии')
        angle = math.radians(angle)
        self.send('display', command=dict(op='line', x1=x, y1=y, x2=x + math.cos(angle) * length,
                                          y2=y + math.sin(angle) * length,
                                          color=integer(color, 0, 65535, 'Цвет RGB565'), width=1))

    def set_font_size(self, size):
        self.font = integer(size, 0, 4, 'Размер шрифта')

    def _text(self, x, y, value, foreground, background, transparent=False, row=None):
        command = {'op': 'text', 'x': x, 'y': y, 'text': str(value)[:500], 'font': self.font,
                   'fg': integer(foreground, 0, 65535, 'Цвет RGB565'),
                   'bg': integer(background, 0, 65535, 'Цвет RGB565'), 'transparent': transparent}
        if row is not None:
            command['row'] = row
        self.send('display', command=command)

    def _line(self, row, x, value, foreground, background):
        # Older 2D programs also used 0 for the first line.
        row = max(1, integer(row, 0, 65535, 'Номер строки'))
        self._text(x, (row - 1) * (16 << self.font), value, foreground, background, row=row)

    def text(self, row, value, foreground=65535, background=0):
        self._line(row, 0, value, foreground, background)

    def number(self, row, value, foreground=65535, background=0, *, unsigned=False):
        if type(value) not in (int, float) or (type(value) is float and not math.isfinite(value)):
            raise ValueError('Для вывода числа нужно конечное число.')
        if unsigned:
            integer(value, 0, 4294967295, 'Беззнаковое число')
        columns = ((10 if unsigned else 8), (10 if unsigned else 8), 7, 3, 1)[self.font]
        x = self.width - (8 << self.font) * columns + 1
        self._line(row, x, str(value).rjust(columns), foreground, background)

    def text_xy(self, x, y, value, foreground=65535, background=0, lucency=0):
        x, y = self.coordinate(x), self.coordinate(y)
        if isinstance(lucency, bool):
            lucency = int(lucency)
        transparent = bool(integer(lucency, 0, 1, 'Прозрачность текста'))
        self._text(x, y, value, foreground, background, transparent)

    def number_xy(self, x, y, value, foreground=65535, background=0):
        if type(value) not in (int, float) or (type(value) is float and not math.isfinite(value)):
            raise ValueError('Для вывода числа нужно конечное число.')
        self.text_xy(x, y, value, foreground, background)
