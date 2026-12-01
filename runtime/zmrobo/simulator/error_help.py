"""Russian explanations derived from Python exception metadata, never from guesses."""
import traceback

def explain(exc,filename=None):
    name=type(exc).__name__;raw=str(exc);message='Ошибка '+name+': '+raw;hint='Посмотри указанную строку и исходное сообщение Python выше.'
    if isinstance(exc,UnicodeError):message='Не удалось обработать текст программы из-за кодировки.';hint='Проверь, что файл сохранён в UTF-8. Если ошибка появилась при запуске в симуляторе, обнови файлы расширения и перезапусти окно отладки.'
    elif isinstance(exc,TabError):message='В отступах смешаны табуляция и пробелы.';hint='Замени табуляцию пробелами и выровняй отступы блока.'
    elif isinstance(exc,IndentationError):message='Нарушены отступы в программе.';hint='Проверь отступы этой и предыдущих строк. Строки одного блока должны иметь одинаковый отступ.'
    elif isinstance(exc,SyntaxError):
        known={"expected ':'":'В конце строки пропущено двоеточие.',"'(' was never closed":'Не закрыта круглая скобка.',"'[' was never closed":'Не закрыта квадратная скобка.',"'{' was never closed":'Не закрыта фигурная скобка.',"invalid syntax":'Python не смог разобрать запись в этой строке.'}
        message=known.get(exc.msg,'Синтаксическая ошибка: '+exc.msg);hint='Проверь указанную и предыдущую строку: скобки, кавычки, двоеточия и написание команд.'
    elif isinstance(exc,UnboundLocalError):message='Локальная переменная используется до присваивания значения.';hint='Задай переменную до её использования во всех ветках функции. Проверь имя переменной и сообщение Python выше.'
    elif isinstance(exc,NameError):
        var=getattr(exc,'name',None);message=('Имя «'+var+'» не определено.') if var else 'Использовано неопределённое имя.';hint='Проверь написание имени, присваивание переменной, определение функции или импорт модуля перед этой строкой.'
    elif isinstance(exc,ModuleNotFoundError):
        if exc.name in ('servo','actuator','rf','iot','ai','aicam'):
            message='Модуль «'+str(exc.name)+'» пока не моделируется в 2D.'
            hint='Команды этого модуля доступны при загрузке программы на реальный контроллер ZMROBO. Устанавливать библиотеку Python для 2D не требуется.'
        else:
            message='Не найден модуль «'+str(exc.name)+'».';hint='Проверь имя в import и наличие файла или установленной библиотеки в используемом Python.'
    elif isinstance(exc,ZeroDivisionError):message='Выполнено деление на ноль.';hint='Проверь значение делителя перед этой строкой; для переменных учитывай, что они могут стать равны нулю.'
    elif isinstance(exc,IndexError):message='Индекс находится за границами списка, строки или другого набора.';hint='Проверь длину набора и индекс. Нумерация элементов начинается с нуля.'
    elif isinstance(exc,KeyError):message='В словаре отсутствует ключ '+repr(exc.args[0] if exc.args else '')+'.';hint='Проверь ключ или наличие этого ключа перед обращением.'
    elif isinstance(exc,TypeError):message='Для этой операции переданы несовместимые типы или неверные аргументы.';hint='Сверь типы значений и аргументы вызова с исходным сообщением Python выше.'
    elif isinstance(exc,AttributeError):message='У объекта нет запрошенного свойства или команды.';hint='Проверь имя после точки и тип объекта; для команд робота — имя модуля и команды.'
    elif isinstance(exc,ValueError):
        if any(s in raw.lower() for s in ('порт','датчик','мотор','устройств','регистр')):message='Некорректные параметры устройства: '+raw;hint='Сверь порт, вид датчика и подключение в настройках робота с командой программы.'
        elif any('\u0400'<=c<='\u04ff' for c in raw):message=raw;hint='Проверь параметр, указанный в сообщении.'
        else:message='Передано значение, которое эта команда не принимает.';hint='Проверь значение аргумента и допустимый диапазон; подробности указаны в сообщении Python выше.'
    frames=traceback.extract_tb(exc.__traceback__);matches=[f for f in frames if filename and f.filename==filename];frame=matches[-1] if matches else None
    file=frame.filename if frame else None;line=frame.lineno if frame else None;function=frame.name if frame and frame.name!='<module>' else None
    if isinstance(exc,SyntaxError) and (not filename or exc.filename==filename):file=exc.filename;line=exc.lineno;function=None
    return dict(type=name,message=message,hint=hint,file=file,line=line,function=function,column=getattr(exc,'offset',None))
