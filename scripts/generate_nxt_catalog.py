from pathlib import Path
import re,json
r=Path(__file__).resolve().parents[1];s=(r/'src/app/NXCCompiler.cpp').read_text();names=re.search(r'const QSet<QString> &functions\(\).*?wordSet\(QString\("([^"]+)',s,re.S)[1].split();headers='\n'.join((r/'runtime/nxt'/x).read_text() for x in ['nxc_runtime.h','nxc_extended.h'])
items={x['id']:x for x in json.loads((r/'resources/nxt/commands.json').read_text()) if x['id'] in names}
titles={}
for line in '''MotorRotationCount|Положение мотора после сброса
MotorBlockTachoCount|Счётчик текущего движения
FirstTick|Время запуска программы
StartTask|Запустить задачу
StopTask|Остановить задачу
Stop|Остановить программу по условию
Acquire|Захватить мьютекс
Release|Освободить мьютекс
PointOut|Нарисовать точку
LineOut|Нарисовать отрезок
RectOut|Нарисовать прямоугольник
CircleOut|Нарисовать окружность
EllipseOut|Нарисовать эллипс
PlayToneEx|Тон с громкостью и повтором
StopSound|Остановить звук
NumToStr|Число в строку
StrToNum|Строка в число
StrLen|Длина строки в байтах
SubStr|Получить подстроку
StrCat|Объединить строки
Random|Случайное число
abs|Модуль числа
sqrt|Квадратный корень
sin|Синус угла в радианах
cos|Косинус угла в радианах
tan|Тангенс угла в радианах
asin|Арксинус в радианах
acos|Арккосинус в радианах
atan|Арктангенс в радианах
log|Натуральный логарифм
log10|Десятичный логарифм
exp|Экспонента
floor|Округлить вниз
ceil|Округлить вверх
trunc|Отбросить дробную часть
pow|Возвести в степень
sign|Знак числа
ArrayLen|Длина массива
ArrayBuild|Собрать массив из значений
ArrayInit|Заполнить массив
ArraySubset|Скопировать диапазон массива
SetNXTServoPosition|Задать импульс сервопривода
SetNXTServoQuickPosition|Быстро задать позицию сервы
SetNXTServoSpeed|Задать скорость канала сервы
NXTServoPosition|Прочитать импульс сервопривода
NXTServoSpeed|Прочитать скорость канала сервы
PlayFile|Проиграть звуковой файл
PlayFileEx|Звуковой файл с громкостью и повтором
SoundState|Состояние воспроизведения
SoundFlags|Флаги воспроизведения
LogOpen|Открыть журнал измерений
LogText|Записать строку журнала
LogNumber|Записать число в журнал
LogValueAtTime|Записать время и значение
LogClose|Закрыть журнал
ButtonCount|Счётчик нажатий со сбросом
ButtonPressCount|Количество нажатий кнопки
ButtonReleaseCount|Количество отпусканий кнопки
ButtonState|Текущее состояние кнопки
ResetSleepTimer|Сбросить таймер сна
SetSleepTimeout|Задать время до выключения
SleepTimeout|Прочитать время до выключения
SetSleepTime|Задать интервал сна
SleepTime|Прочитать интервал сна
SleepTimer|Оставшееся время до сна
PowerDown|Выключить блок
SetVolume|Задать громкость
Volume|Прочитать громкость
SetSoundVolume|Задать громкость блока
SoundVolume|Прочитать громкость блока
MidStr|Подстрока с заданной позиции
LeftStr|Начало строки
RightStr|Конец строки
strlen|Длина строки
strcat|Дописать строку в переменную
strcpy|Скопировать строку в переменную
strcmp|Сравнить строки
toupper|Байт в верхний регистр
tolower|Байт в нижний регистр
isdigit|Проверить цифру
isalpha|Проверить букву
isalnum|Проверить букву или цифру
isspace|Проверить пробельный байт
isupper|Проверить верхний регистр
islower|Проверить нижний регистр
ArraySum|Сумма элементов массива
ArrayMean|Среднее элементов массива
ArraySumSqr|Сумма квадратов элементов
ArrayMin|Минимум массива
ArrayMax|Максимум массива
ArraySort|Отсортировать диапазон массива
I2CWrite|Записать запрос I²C
I2CRead|Прочитать ответ I²C
I2CCheckStatus|Проверить состояние I²C
I2CStatus|Состояние и число готовых байтов I²C
I2CBytesReady|Число готовых байтов I²C
LowspeedWrite|Записать запрос LowSpeed
LowspeedRead|Прочитать ответ LowSpeed
LowspeedCheckStatus|Проверить состояние LowSpeed
LowspeedStatus|Состояние и байты LowSpeed
LowspeedBytesReady|Готовые байты LowSpeed
ReadI2CRegister|Прочитать регистр I²C
WriteI2CRegister|Записать регистр I²C
UseRS485|Включить RS485 на порте 4
RS485Initialize|Инициализировать RS485
RS485Enable|Разрешить передачу RS485
RS485Disable|Отключить RS485
RS485DataAvailable|Проверить входящие данные RS485
RS485SendingData|Проверить передачу RS485
RS485Status|Состояние линии RS485
RS485Write|Передать байты RS485
RS485Read|Прочитать байты RS485
SendRS485String|Передать строку RS485
SendRS485Number|Передать число RS485
SendRS485Bool|Передать логическое значение RS485
ConnectRobot|Соединиться с другим NXT
DisconnectRobot|Закрыть исходящее соединение
RoundNumber|Округлить число к ближайшему целому
WriteBytes|Записать массив в файл
WriteBytesEx|Записать часть массива в файл
ReadBytes|Прочитать байты файла
Write|Записать двоичное число
Read|Прочитать двоичное число
SendMessage|Положить строку в локальный почтовый ящик
ReceiveMessage|Прочитать локальный почтовый ящик
SendRemoteString|Передать строку другому NXT
SendRemoteNumber|Передать число другому NXT
SendRemoteBool|Передать логическое значение NXT
RemoteMessageWrite|Записать удалённый почтовый ящик
ReceiveRemoteString|Прочитать входящую строку NXT
ReceiveRemoteNumber|Прочитать входящее число NXT
ReceiveRemoteBool|Прочитать входящее логическое значение NXT'''.splitlines():
 n,t=line.split('|');titles[n]=t
family={
'Моторы NXT': 'Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.',
'Датчики NXT':'Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.',
'Математика NXT':'Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.',
'Строки NXT':'Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.',
'Массивы NXT':'Индексы начинаются с нуля. out — выходной массив. Для статистики start=0, count=3; NA означает весь доступный диапазон. Выход за границы в 2D останавливает программу с сообщением.',
'Файлы NXT':'Возвращает код загрузчика: LDR_SUCCESS при успехе, LDR_* при ошибке. Имя — латиница, цифры, точка, дефис или подчёркивание, до 19 байтов. В 2D файлы сохраняются между запусками отдельно для каждого робота и проекта: 60000 байт, до 128 файлов и 16 открытых дескрипторов. Проверяй результат открытия; закрывай файл.',
'Bluetooth NXT':'Вначале ConnectRobot("имя",1): имя блока на реальном устройстве, имя робота общего поля в 2D. Исходящие соединения 1–3; 0 — существующее входящее соединение. Ящики 0–9, строка до 58 байтов. clear=false оставляет сообщение; пустой ящик возвращает 64. 2D передаёт сообщения в общем мире, без модели радиопомех и сопряжения.',
'RS485 NXT':'Физический блок использует высокоскоростной вход 4 и совместимый кабель. Enhanced 1.32. В 2D сначала ConnectRobot для выбора партнёра, затем UseRS485. Передача синхронная пакетная, без модели проводов, скорости битов и коллизий; RS485SendingData поэтому false после вызова. До 128 байтов в пакете.',
'I²C NXT':'Перед обменом вызови SetSensorLowspeed(IN_1). Адрес в запросе восьмибитный (семибитный адрес ×2); запрос и ответ до 16 байтов. В 2D работают регистры настроенного I²C-устройства, NXTServo и чтение эха ультразвукового датчика; неизвестное устройство возвращает ошибку, а не вымышленные данные.',
'Сервоприводы NXT':'Это команды внешнего Mindsensors NXTServo, не прямое подключение сервы к NXT. SetSensorLowspeed и адрес 0xB0 по умолчанию; каналы 0–7. Позиция 500–2500 мкс, быстрая позиция 50–250 (×10 мкс). В 2D выбери NXTServo на входе: моделируются регистры восьми каналов, без механики и нагрузки.',
'Кнопки NXT':'BTNEXIT, BTNRIGHT, BTNLEFT, BTNCENTER. Счётчики относятся к нажатиям и отпусканиям. В 2D ButtonState передаёт текущий бит 0x80; переходные флаги прошивки не воспроизводятся.',
'Питание NXT':'Время сна задаётся в минутах; 0 отключает автоматическое выключение в виртуальной модели. ResetSleepTimer сбрасывает отсчёт. PowerDown в 2D выключает моторы, звук и экран и завершает задачи; повторный запуск включает виртуальный блок.',
'Звук NXT':'Громкость NXC 0–4. loop=true повторяет до StopSound. На физический блок загрузи RSO-файл; добавь его к ресурсам проекта для 2D. Воспроизведение зависит от доступного аудиоустройства; коды SoundState описывают текущее воспроизведение.',
'Журнал NXT':'Функция RoboMostNXT.h, включаемого средой автоматически. LogOpen создаёт файл заданной ёмкости или открывает существующий на дозапись; LogClose закрывает. LogValueAtTime пишет миллисекунды;значение, CR LF. Проверяй коды LDR_*. Хранилище совпадает с обычными файлами NXT.',
'Задачи NXT':'NXC использует task, StartTask/StopTask и mutex Acquire/Release. В 2D задачи кооперативно отменяются, имеют независимые потоки; точный планировщик, приоритеты и квант времени VM не воспроизводятся. Циклы и Wait поддерживают остановку.',
'Экран NXT':'LCD 100×64: начало координат слева снизу. options использует DRAW_OPT_*. Размеры и радиусы в пикселях. Очистка и инверсия поддерживаются в 2D; шрифт и служебная строка могут отличаться от прошивки.',
'Время NXT':'Миллисекунды с начала работы: в 2D время идёт по часам симуляции. FirstTick возвращает начальную отметку программы.',
}
math=set('Random abs sqrt sin cos tan asin acos atan atan2 sind cosd tand asind acosd atand atan2d sinh cosh tanh log log10 exp floor ceil trunc pow sign RoundNumber'.split())
def category(n):
 if 'Servo' in n:return 'Сервоприводы NXT'
 if 'RS485' in n:return 'RS485 NXT'
 if n.startswith(('I2C','Lowspeed')) or 'I2CRegister' in n:return 'I²C NXT'
 if n.startswith('Log'):return 'Журнал NXT'
 if n in math:return 'Математика NXT'
 if n.startswith('Array'):return 'Массивы NXT'
 if 'File' in n and not n.startswith('Play') or n in ['FreeMemory','WriteBytes','WriteBytesEx','ReadBytes','Write','Read','WriteString','WriteLnString','ReadLnString']:return 'Файлы NXT'
 if 'Message' in n or 'Remote' in n or n in ['ConnectRobot','DisconnectRobot']:return 'Bluetooth NXT'
 if 'Sleep' in n or n in ['PowerDown','BatteryLevel']:return 'Питание NXT'
 if 'Button' in n:return 'Кнопки NXT'
 if 'Sound' in n or n.startswith(('Play','SetVolume')) or n=='Volume':return 'Звук NXT'
 if n in ['StartTask','StopTask','StopAllTasks','Stop','Acquire','Release','Yield']:return 'Задачи NXT'
 if 'Tick' in n or n=='Wait':return 'Время NXT'
 if 'Sensor' in n:return 'Датчики NXT'
 if n.startswith(('On','Off','Coast','Float','Motor','Rotate','Reset')):return 'Моторы NXT'
 if n.endswith('Out') or n=='ClearScreen':return 'Экран NXT'
 return 'Строки NXT'
override={
'StartTask':('taskName','worker','task worker(){ Wait(1); }'), 'StopTask':('taskName','worker','task worker(){ Wait(1); }'),
'atoi':('text','text',''),'atol':('text','text',''),
'StrCat':('first, second','"N", "XT"',''),'ArrayBuild':('out, values...','sorted, 3, 1, 2',''),
'ArraySum':('values, start, count','values, 0, 3',''),'ArrayMean':('values, start, count','values, 0, 3',''),'ArraySumSqr':('values, start, count','values, 0, 3',''),'ArrayMin':('values, start, count','values, 0, 3',''),'ArrayMax':('values, start, count','values, 0, 3',''),'ArraySort':('out, values, start, count','sorted, values, 0, 3',''),
'ConnectRobot':('peer, slot','"NXT2", 1',''), 'SetSensor':('input, config','IN_1, SENSOR_TOUCH',''), 'SetSensorType':('input, type','IN_1, SENSOR_TYPE_TOUCH',''), 'SetSensorMode':('input, mode','IN_1, SENSOR_MODE_BOOL',''),
'I2CWrite':('port, responseLength, request','IN_1, 1, request',''), 'LowspeedWrite':('port, responseLength, request','IN_1, 1, request',''),
'CreateFile':('filename, capacity, handle','"test.txt", 64, handle',''),'OpenFileRead':('filename, size, handle','"test.txt", count, handle',''),'OpenFileAppend':('filename, size, handle','"test.txt", count, handle',''),
'ByteArrayToStrEx':('bytes, text','bytes, text',''), 'StrToByteArray':('text, bytes','"NXT", bytes',''),
'ReadI2CRegister':('port, address, register, value','IN_1, 2, 0x42, valueByte',''), 'WriteI2CRegister':('port, address, register, value','IN_1, 0xB0, 0x52, 10',''),
'Write':('handle, value','handle, number',''),'Read':('handle, value','handle, number',''),
'ReceiveRemoteNumber':('queue, clear, value','0, true, number',''),'ReceiveRemoteBool':('queue, clear, value','0, true, flag',''),'ReceiveRemoteString':('queue, clear, value','0, true, text',''),
'StrReplace':('text, index, replacement','"NXT", 1, "ew"',''),'StrIndex':('text, index','"NXT", 1',''),
'SetNXTServoPosition':('port, address, servo, position','IN_1, 0xB0, 0, 1500',''),'SetNXTServoQuickPosition':('port, address, servo, position','IN_1, 0xB0, 0, 150',''),
}
decls={'handle':'byte handle;', 'count':'unsigned int count=1;', 'text':'string text="NXT";', 'bytes':'byte bytes[]={1,2};','request':'byte request[]={2,0x42};','values':'int values[]={3,1,2};','sorted':'int sorted[];','number':'long number=42;','flag':'bool flag=false;','sending':'bool sending=false;','available':'bool available=false;','lock':'mutex lock;','valueByte':'byte valueByte=0;'}
def args_for(n,params):
 args=[]
 for param in params.split(',') if params else []:
  var=re.search(r'([A-Za-z_]\w*)\s*(?:=.*)?$',param)
  if not var:raise Exception((n,param))
  v=var[1]; typ=param[:var.start(1)]
  if '=' in param:
   default=param.split('=',1)[1];args.append(default if default!='-1' else '3');continue
  if 'Array<' in typ:args.append('sorted' if v=='out' else 'request' if v=='request' else 'values' if 'T' in typ else 'bytes');continue
  if 'mutex' in typ:args.append('lock');continue
  if 'string' in typ:args.append('text' if '&' in typ and 'const' not in typ else '"test.rso"' if v=='filename' and n.startswith('Play') else '"test.txt"' if v in ['name','filename','oldName'] else '"saved.txt"' if v=='newName' else '"NXT"');continue
  if 'bool' in typ:args.append(v if '&' in typ else 'false');continue
  if '&' in typ:args.append('valueByte' if 'byte' in typ else 'count');continue
  args.append({'outputs':'OUT_BC','output':'OUT_B','power':'30','flags':'RESET_NONE','mode':'OUT_REGMODE_SPEED','turn':'0','angle':'90','input':'IN_1','port':'IN_1','address':'0xB0','servo':'0','speed':'10','button':'BTNCENTER','volume':'4','frequency':'440','duration':'200','minutes':'5','slot':'1','conn':'1','queue':'0','handle':'handle','count':'1','length':'1','start':'0','i':'0','n':'1','index':'0','capacity':'4096','c':"'A'",'x':'1','y':'1','x1':'0','y1':'0','x2':'20','y2':'20','width':'20','height':'10','rx':'10','ry':'5','radius':'10','position':'1500','value':'1','reg':'0x42','maximum':'100'}.get(v,'1'))
 return ', '.join(args)
for n in names:
 group=category(n)
 m=re.search(r'\b'+n+r'\(([^)\n]*)\)\s*\{',headers)
 if n in override:params,call,globals_=override[n]
 elif n in items and not m:params=items[n]['signature'].split('(',1)[1].rstrip(')');call=items[n]['snippet'].split('(',1)[1].rsplit(')',1)[0];globals_=''
 else:
  assert m,n
  params=m[1];call=args_for(n,params);globals_=''
 snippet=f'{n}({call});'
 declarations=[d for v,d in decls.items() if re.search(r'\b'+v+r'\b',call)]
 before=''
 if group=='Файлы NXT' and n not in ['CreateFile','FreeMemory']:
  before='CreateFile("test.txt", 64, handle);\n    '
  if n in ['OpenFileRead','OpenFileAppend','Read','ReadBytes','ReadLnString']:
   before+='WriteLnString(handle,"hello",count);\n    CloseFile(handle);\n    '
   if n not in ['OpenFileRead','OpenFileAppend']:before+='OpenFileRead("test.txt",count,handle);\n    '
  if n in ['DeleteFile','RenameFile']:before+='CloseFile(handle);\n    '
  if 'count' in before and not any('count' in x for x in declarations):declarations.append(decls['count'])
 if group in ['I²C NXT','Сервоприводы NXT']:before='SetSensorLowspeed(IN_1);\n    '
 if group=='Журнал NXT' and n!='LogOpen':before='LogOpen("log.txt",4096);\n    '
 if group=='RS485 NXT' and n not in ['UseRS485','RS485Initialize','RS485Enable']:before='UseRS485();\n    '
 if n=='Release':before='Acquire(lock);\n    '
 if n=='Acquire':snippet+='\n    Release(lock);'
 if n=='StopTask':before='StartTask(worker);\n    Wait(1);\n    '
 if n.startswith(('SendRemote','RemoteMessageWrite')):before='ConnectRobot("NXT2",1);\n    '
 if n in ['I2CRead','LowspeedRead']:
  declarations.append(decls['request']);before+='I2CWrite(IN_1,1,request);\n    Wait(20);\n    '
 if n in ['atoi','atol','StrToNum']:declarations=[x.replace('text="NXT"','text="123"') for x in declarations]
 if before and 'handle' in before and not any('handle' in x for x in declarations):declarations.insert(0,decls['handle'])
 if 'mutex lock;' in declarations:declarations.remove('mutex lock;');globals_+='\nmutex lock;'
 example='#include "RoboMostNXT.h"\n'+(globals_+'\n' if globals_ else '')+'task main()\n{\n'+''.join('    '+x+'\n' for x in declarations)+'    '+before+snippet+'\n}\n'
 old=items.get(n,{})
 title=old.get('title') or titles.get(n)
 if not title:
  if n.startswith(('OnFwd','OnRev','Off','Coast')):title=('Вперёд' if 'Fwd' in n else 'Назад' if 'Rev' in n else 'Торможение' if n.startswith('Off') else 'Свободное вращение')+(' с регулированием' if 'Reg' in n else ' с синхронизацией' if 'Sync' in n else '')+(' и флагами сброса' if n.endswith('Ex') else '')
  elif n.startswith('Reset'):title='Сбросить '+{'ResetRotationCount':'положение мотора','ResetBlockTachoCount':'счётчик движения','ResetAllTachoCounts':'все счётчики мотора','ResetSensor':'счётчик датчика'}.get(n,'счётчик')
  elif n.startswith('SetSensor'):title={'SetSensor':'Настроить датчик','SetSensorType':'Задать тип датчика','SetSensorMode':'Задать режим датчика','SetSensorUltrasonic':'Настроить ультразвуковой датчик','SetSensorColorNone':'Режим датчика цвета без подсветки'}.get(n,n)
  elif n.startswith('Sensor'):title={'SensorScaled':'Масштабированное показание','SensorType':'Тип подключённого датчика','SensorMode':'Режим подключённого датчика'}.get(n,n)
  elif n=='RotateMotorEx':title='Поворот с синхронизацией и остановкой'
  else:raise Exception('title '+n)
 # Preserve old Blockly argument schemas; text API expansion does not fabricate blocks.
 display=[]
 for param in params.split(',') if params else []:
  field=param.split('=',1)[0].strip();v=re.search(r'([A-Za-z_]\w*)(\.\.\.)?$',field);display.append(v[0] if v else field)
 display_params=', '.join(display)
 out=dict(old,id=n,name=n,function=n,title=title,category=group,group=group,signature=n+'('+display_params+')',sourceSignature=n+'('+display_params+')',snippet=snippet,example=example,description=(old.get('description','').split(family[group])[0]+' '+family[group]).strip(),desktopSupport='implemented',firmware='Enhanced NXC 1.32 recommended')
 if not old:out['textOnly']=True
 items[n]=out
for f in ['commands.json','catalog.json']:(r/'resources/nxt'/f).write_text(json.dumps(list(items.values()),ensure_ascii=False,indent=2)+'\n')
(r/'docs/validation/nxt-complete').mkdir(parents=True,exist_ok=True)
print(len(items),'command cards')
