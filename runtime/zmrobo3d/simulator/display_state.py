"""Normalize documented controller LCD calls without depending on a GUI library.

E6 pixel coordinates and font cells follow the bundled vendor C SDK
(LCD320240.h, font.h and JMLib.c). M6 uses the landscape compatibility canvas;
its native firmware pixel count is not asserted by this simulator.
"""
import base64
import math
from pathlib import Path

FONT_CELLS = ((8, 16), (16, 32), (32, 64), (64, 128), (128, 256))


def integer(value, minimum, maximum, name):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f'{name}: нужно целое число от {minimum} до {maximum}.')
    return value


def color565(value):
    return integer(value, 0, 65535, 'Цвет RGB565')


def dimensions(controller):
    return (320, 240) if controller == 'M6' else (240, 320)


class DisplayState:
    def __init__(self, send, filename, controller='E6'):
        self.send = send
        self.directory = Path(filename).resolve().parent
        self.controller = controller
        self.width, self.height = dimensions(controller)
        self.font = 0

    def emit(self, command, row='', text=''):
        # Retain row/text while old clients migrate to structured LCD commands.
        self.send('display', command=command, row=str(row), text=str(text)[:500])

    def clear(self, color=0):
        self.emit(dict(op='clear', color=color565(color), width=self.width, height=self.height))

    def font_size(self, size):
        self.font = integer(size, 0, 4, 'Размер шрифта')
        self.emit(dict(op='font', size=self.font))

    def colors(self, foreground=65535, background=0):
        return color565(foreground), color565(background)

    def row_y(self, row):
        return (integer(row, 1, 65535, 'Номер строки') - 1) * FONT_CELLS[self.font][1]

    def text(self, row, value, foreground=65535, background=0):
        fg, bg = self.colors(foreground, background)
        text = str(value)[:500]
        self.emit(dict(op='text', x=0, y=self.row_y(row), row=row, text=text,
                       fg=fg, bg=bg, font=self.font, transparent=False), row, text)

    def number(self, row, value, foreground=65535, background=0, unsigned=False):
        if type(value) not in (int, float) or not math.isfinite(value):
            raise ValueError('Для вывода числа нужно конечное число.')
        if unsigned:
            integer(value, 0, 4294967295, 'Беззнаковое число')
        columns = ((10 if unsigned else 8), (10 if unsigned else 8), 7, 3, 1)[self.font]
        cell_w, cell_h = FONT_CELLS[self.font]
        row = min(integer(row, 1, 65535, 'Номер строки'), max(1, self.height // cell_h))
        text = str(value)[:500]
        fg, bg = self.colors(foreground, background)
        self.emit(dict(op='text', x=self.width - (cell_w * columns - 1),
                       y=(row - 1) * cell_h, row=row, text=text.rjust(columns),
                       fg=fg, bg=bg, font=self.font, transparent=False), row, text)

    def text_xy(self, x, y, value, foreground=65535, background=0, transparent=0):
        fg, bg = self.colors(foreground, background)
        if type(transparent) is bool:
            transparent = int(transparent)
        transparent = integer(transparent, 0, 1, 'Прозрачность текста')
        text = str(value)[:500]
        self.emit(dict(op='text', x=self.coordinate(x), y=self.coordinate(y), text=text,
                       fg=fg, bg=bg, font=self.font, transparent=bool(transparent)), '', text)

    def number_xy(self, x, y, value, foreground=65535, background=0):
        if type(value) not in (int, float) or not math.isfinite(value):
            raise ValueError('Для вывода числа нужно конечное число.')
        self.text_xy(x, y, value, foreground, background)

    @staticmethod
    def coordinate(value):
        return integer(value, -32768, 65535, 'Координата экрана')

    def dot(self, x, y, color):
        self.emit(dict(op='dot', x=self.coordinate(x), y=self.coordinate(y), color=color565(color)))

    def circle(self, x, y, radius, color):
        self.emit(dict(op='circle', x=self.coordinate(x), y=self.coordinate(y),
                       radius=integer(radius, 0, 65535, 'Радиус'), color=color565(color), fill=True))

    def line(self, x, y, angle, length, color):
        x, y = self.coordinate(x), self.coordinate(y)
        if type(angle) not in (int, float) or not math.isfinite(angle):
            raise ValueError('Угол линии должен быть конечным числом.')
        length = integer(length, 0, 65535, 'Длина линии')
        angle = math.radians(angle)
        self.emit(dict(op='line', x1=x, y1=y, x2=x + math.cos(angle) * length,
                       y2=y + math.sin(angle) * length, color=color565(color), width=1))

    def rectangle(self, x, y, width, height, color, line_width=1, fill=False):
        self.emit(dict(op='rect', x=self.coordinate(x), y=self.coordinate(y),
                       width=integer(width, 0, 65535, 'Ширина прямоугольника'),
                       height=integer(height, 0, 65535, 'Высота прямоугольника'),
                       lineWidth=integer(line_width, 0, 65535, 'Толщина линии'),
                       color=color565(color), fill=bool(fill)))

    def picture(self, x, y, filename, scale=0):
        x, y, scale = self.coordinate(x), self.coordinate(y), integer(scale, 0, 3, 'Масштаб картинки')
        if not isinstance(filename, str) or not filename or len(filename) > 256:
            raise ValueError('Укажи имя картинки в папке программы.')
        image_path = (self.directory / filename).resolve()
        if not image_path.is_relative_to(self.directory):
            raise ValueError('Картинка должна находиться в папке программы или её подпапке.')
        try:
            if image_path.stat().st_size > 256000:
                raise ValueError('Картинка для экрана должна быть не больше 250 КБ.')
            data = image_path.read_bytes()
        except OSError as exc:
            raise ValueError('Не удалось открыть картинку: ' + filename) from exc
        mime = ('image/png' if data.startswith(b'\x89PNG\r\n\x1a\n') else
                'image/jpeg' if data.startswith(b'\xff\xd8') else
                'image/bmp' if data.startswith(b'BM') else
                'image/webp' if data.startswith(b'RIFF') and data[8:12] == b'WEBP' else None)
        if mime is None:
            raise ValueError('Для экрана нужна картинка PNG, JPEG, BMP или WebP.')
        self.emit(dict(op='picture', x=x, y=y, scale=scale,
                       data='data:' + mime + ';base64,' + base64.b64encode(data).decode('ascii')))
        return 0
