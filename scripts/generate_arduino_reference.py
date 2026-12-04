#!/usr/bin/env python3
"""Build the offline public-header reference for the pinned Arduino libraries.

Developer-only dependency: tree-sitter and tree-sitter-cpp. No parser is used by
the application. Public declarations, overloads and source locations come from
the unmodified SDK headers; implementation bodies are never command records.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import sys

PURPOSES = {
 'AccelStepper':'Управляет шаговым двигателем: положение, скорость, ускорение и обслуживание шагов без обязательной блокировки программы.',
 'Adafruit_NeoPixel':'Управляет адресными светодиодами NeoPixel: цвет пикселей, яркость и отправка буфера на ленту.',
 'BitPack':'Хранит логические значения компактно, по одному биту, и позволяет обращаться к ним по индексу.',
 'EncButton':'Обрабатывает кнопки и энкодеры: дребезг контактов, нажатия, удержания, серии кликов и повороты.',
 'FastAccelStepper':'Формирует STEP/DIR аппаратными таймерами. Допустимые выводы и возможности зависят от выбранной платы.',
 'FastLED':'Управляет адресными светодиодами, цветами, палитрами и эффектами. Аппаратные контроллеры зависят от архитектуры.',
 'GyverIO':'Предоставляет операции с выводами, программные шины и вспомогательные классы ввода-вывода.',
 'GyverKey':'Обрабатывает матричную клавиатуру и события её кнопок.',
 'GyverLCD':'Управляет символьным LCD, включая печать текста, позицию курсора, пользовательские символы и расширенные возможности.',
 'GyverMotor2':'Управляет двигателем постоянного тока через драйвер: направление, режим и мощность.',
 'GyverPing':'Запускает ультразвуковое измерение и получает время эха или расстояние.',
 'GyverSegment':'Управляет семисегментными индикаторами и драйверами: числа, символы, яркость и обновление изображения.',
 'GyverShift':'Читает и записывает данные через сдвиговые регистры.',
 'GyverStepper':'Управляет шаговыми двигателями через четыре фазных вывода или STEP/DIR; содержит несколько планировщиков движения.',
 'IRremote':'Принимает и передаёт инфракрасные команды. Протоколы, таймеры и назначение выводов зависят от конфигурации.',
 'Keypad':'Сканирует матричную клавиатуру и сообщает о нажатии, удержании и отпускании клавиш.',
 'LiquidCrystal':'Управляет символьным LCD с интерфейсом HD44780 через параллельные линии.',
 'LiquidCrystal_I2C':'Управляет символьным LCD через I²C-переходник. Адрес и разводка переходника должны соответствовать экрану.',
 'NecDecoder':'Декодирует ИК-команды NEC и состояние приёма.',
 'PCF8574':'Управляет восьмиразрядным расширителем выводов PCF8574 по I²C.',
 'Servo':'Формирует управляющие импульсы для сервоприводов. Использует аппаратный таймер выбранной Arduino.',
 'ServoSmooth':'Плавно изменяет положение сервопривода с заданными ограничениями скорости и ускорения.',
 'SevSeg':'Обновляет семисегментный индикатор и выводит числа или символы; обслуживание дисплея требуется вызывать из программы.',
 'Stepper':'Коммутирует шаговый двигатель заданным числом шагов. Операция step() блокирует программу до завершения перемещения.',
 'microLED':'Управляет адресными светодиодами и преобразует цвета; поддержка конкретных лент зависит от параметров шаблона.',
 'uButton':'Обрабатывает состояние кнопки: фильтрацию контакта, клики, удержание и события.',
}

METHODS = {
 'begin':'Инициализирует объект и подготавливает выбранное устройство к работе.',
 'init':'Инициализирует объект; аргументы задают используемое устройство и его параметры.',
 'attach':'Связывает объект с выводами, устройством или обработчиком, указанными в аргументах.',
 'detach':'Отключает ранее назначенное устройство, вывод или обработчик.',
 'write':'Передаёт значение или буфер устройству. Формат и единицы заданы сигнатурой и описанием библиотеки.',
 'read':'Возвращает считанное значение или текущее состояние объекта.',
 'available':'Проверяет наличие новых данных или события, которое можно прочитать.',
 'tick':'Обслуживает состояние объекта; при опросном режиме этот вызов повторяют в loop().',
 'tickManual':'Обслуживает объект с состояниями входов, переданными в аргументах.',
 'run':'Выполняет необходимое обслуживание двигателя или устройства без самостоятельного бесконечного цикла.',
 'runSpeed':'Выполняет шаги с заданной скоростью; вызывается регулярно из программы.',
 'runToPosition':'Обслуживает движение до текущей целевой позиции; вызов может блокировать выполнение.',
 'runToNewPosition':'Устанавливает новую цель и выполняет движение к ней с обслуживанием шагов.',
 'moveTo':'Задаёт абсолютную целевую позицию двигателя.',
 'move':'Задаёт относительное перемещение двигателя.',
 'setTarget':'Задаёт целевую позицию или целевое значение; режим аргумента определяет абсолютное либо относительное задание.',
 'setCurrentPosition':'Изменяет программную текущую позицию двигателя; само по себе это не механическое перемещение.',
 'currentPosition':'Возвращает текущую программную позицию двигателя.',
 'targetPosition':'Возвращает заданную целевую позицию двигателя.',
 'distanceToGo':'Возвращает разницу между целевой и текущей позицией.',
 'setSpeed':'Задаёт скорость движения в единицах, принятых этой библиотекой.',
 'setMaxSpeed':'Задаёт предельную скорость движения.',
 'setAcceleration':'Задаёт ускорение движения.',
 'setAccelerationRoot':'Задаёт предварительно вычисленный квадратный корень ускорения для планировщика.',
 'setSpeedInHz':'Задаёт частоту шаговых импульсов в герцах.',
 'setSpeedInUs':'Задаёт период шаговых импульсов в микросекундах.',
 'setAccelerationInUs':'Задаёт параметр разгона в микросекундах по API этой библиотеки.',
 'speed':'Возвращает текущую заданную или рассчитанную скорость.',
 'maxSpeed':'Возвращает установленный предел скорости.',
 'acceleration':'Возвращает установленное ускорение.',
 'stop':'Останавливает работу устройства либо задаёт торможение согласно режиму библиотеки.',
 'brake':'Включает торможение двигателя.',
 'enable':'Разрешает работу выходов или устройства.',
 'disable':'Запрещает работу выходов или устройства.',
 'enableOutputs':'Разрешает силовые выходы двигателя.',
 'disableOutputs':'Отключает силовые выходы; двигатель может потерять удерживающий момент.',
 'autoPower':'Включает или отключает автоматическое управление питанием двигателя.',
 'setRunMode':'Выбирает режим работы планировщика движения.',
 'setMode':'Выбирает режим работы объекта.',
 'reverse':'Изменяет логическое направление движения.',
 'reset':'Сбрасывает состояние объекта или его счётчики.',
 'clear':'Очищает экран, буфер или накопленное состояние объекта.',
 'show':'Передаёт подготовленное изображение или буфер светодиодам.',
 'setPixelColor':'Записывает цвет в буфер указанного светодиода; для передачи на ленту требуется show().',
 'getPixelColor':'Возвращает цвет указанного пикселя из буфера.',
 'setBrightness':'Задаёт яркость устройства в диапазоне, принятом библиотекой.',
 'getBrightness':'Возвращает установленную яркость.',
 'fill':'Заполняет диапазон пикселей, индикаторов или буфер заданным значением.',
 'numPixels':'Возвращает число пикселей, заданное для объекта ленты.',
 'getPixels':'Возвращает указатель на внутренний буфер пикселей.',
 'print':'Выводит значение в текстовом представлении.',
 'println':'Выводит значение и завершает строку.',
 'setCursor':'Устанавливает позицию курсора для последующей печати.',
 'home':'Возвращает курсор в начальную позицию дисплея.',
 'createChar':'Записывает пользовательский символ LCD в указанную ячейку памяти знакогенератора.',
 'backlight':'Включает подсветку дисплея.',
 'noBacklight':'Отключает подсветку дисплея.',
 'display':'Разрешает отображение содержимого дисплея.',
 'noDisplay':'Отключает отображение содержимого без обязательной очистки памяти.',
 'cursor':'Включает видимый курсор дисплея.',
 'noCursor':'Выключает видимый курсор дисплея.',
 'blink':'Включает мигание курсора дисплея.',
 'noBlink':'Отключает мигание курсора дисплея.',
 'getKey':'Возвращает новую нажатую клавишу либо признак отсутствия нажатия.',
 'getKeys':'Сканирует клавиатуру и обновляет набор состояний клавиш.',
 'isPressed':'Проверяет состояние нажатия указанной клавиши или кнопки.',
 'pressed':'Сообщает о событии нажатия или текущем нажатии согласно API класса.',
 'press':'Проверяет или формирует событие нажатия согласно API класса.',
 'click':'Сообщает о завершённом клике кнопки.',
 'hold':'Сообщает об удержании кнопки.',
 'release':'Сообщает об отпускании кнопки.',
 'decode':'Пытается декодировать принятый пакет и сообщает результат.',
 'resume':'Возобновляет приём следующего ИК-пакета после обработки предыдущего.',
 'start':'Запускает работу устройства или операцию.',
 'end':'Завершает работу объекта и освобождает используемые им ресурсы, если это предусмотрено API.',
 'sendNEC':'Передаёт ИК-команду протокола NEC.',
 'sendNECRaw':'Передаёт NEC-пакет из готового двоичного значения.',
 'isComplete':'Проверяет завершение операции или приёма.',
 'refreshDisplay':'Обслуживает динамическую индикацию; для стабильного изображения вызывается регулярно.',
 'setNumber':'Подготавливает число для отображения на индикаторе.',
 'setChars':'Подготавливает строку символов для семисегментного индикатора.',
 'step':'Выполняет шаг или заданное число шагов двигателя.',
 'setDebounceTime':'Задаёт время фильтрации дребезга контактов.',
 'setHoldTime':'Задаёт время до распознавания удержания.',
 'setTimeout':'Задаёт предельное время ожидания операции.',
 'setAddress':'Задаёт адрес подключённого устройства.',
 'isConnected':'Проверяет доступность подключённого устройства.',
 'digitalWrite':'Записывает логическое состояние на вывод устройства.',
 'digitalRead':'Читает логическое состояние вывода устройства.',
 'toggle':'Меняет логическое состояние на противоположное.',
}

OBJECTS={'AccelStepper':'stepper','MultiStepper':'steppers','Adafruit_NeoPixel':'strip','CFastLED':'FastLED','CRGB':'color','CHSV':'color','GStepper':'stepper','GStepper2':'stepper','Stepper':'stepper','GPlanner':'planner','GPlanner2':'planner','Servo':'servo','ServoSmooth':'servo','ServoSmoothBase':'servo','LiquidCrystal':'lcd','LiquidCrystal_I2C':'lcd','Keypad':'keypad','SevSeg':'display','IRrecv':'IrReceiver','IRsend':'IrSender','PCF8574':'pcf','GMotor2':'motor','NecDecoder':'decoder','FastAccelStepperEngine':'engine','FastAccelStepper':'stepper'}

SPECIFIC={
 ('Servo','attach'):'Подключает управление сервоприводом к выводу pin. В варианте с min и max задаются границы управляющего импульса в микросекундах. Возвращает номер канала либо INVALID_SERVO.',
 ('Servo','write'):'Задаёт положение сервопривода в градусах при значении до180. Значения от544 интерпретируются библиотекой как длительность импульса в микросекундах; для явного задания импульса удобнее writeMicroseconds().',
 ('Servo','writeMicroseconds'):'Задаёт длительность управляющего импульса в микросекундах; значение ограничивается границами, установленными attach().',
 ('Servo','read'):'Возвращает последнее заданное положение в градусах. Сервопривод не передаёт по этому проводу фактическое положение вала.',
 ('Servo','readMicroseconds'):'Возвращает последнюю заданную длительность импульса в микросекундах.',
 ('Servo','attached'):'Проверяет, назначен ли объекту канал управления сервоприводом.',
 ('Stepper','setSpeed'):'Задаёт скорость двигателя в оборотах в минуту. Число шагов на оборот передаётся конструктору Stepper.',
 ('Stepper','step'):'Выполняет указанное число шагов. Знак числа задаёт направление; вызов блокирует выполнение до окончания движения.',
 ('AccelStepper','setMaxSpeed'):'Задаёт положительный предел скорости в шагах в секунду. В режиме DRIVER шагом считается входной импульс драйвера; микрошаг выбирается на драйвере.',
 ('AccelStepper','setSpeed'):'Задаёт скорость для runSpeed() в шагах в секунду. Знак скорости определяет направление.',
 ('AccelStepper','setAcceleration'):'Задаёт положительное ускорение в шагах в секунду за секунду.',
 ('AccelStepper','run'):'Проверяет, пора ли выполнить шаг, и обслуживает движение к цели с разгоном и торможением. Вызывай run() часто из loop(); один вызов выполняет не больше одного шага.',
 ('AccelStepper','moveTo'):'Задаёт абсолютную цель в шагах относительно программного нуля. Движение происходит при последующих вызовах run().',
 ('AccelStepper','move'):'Задаёт смещение цели относительно текущего положения, в шагах. Сам вызов не выполняет всё перемещение.',
 ('AccelStepper','runToPosition'):'Двигает двигатель к текущей цели с обслуживанием разгона и торможения. Блокирует программу до достижения цели.',
 ('AccelStepper','stop'):'Пересчитывает цель так, чтобы остановить двигатель с установленным ускорением. Для торможения продолжай вызывать run().',
 ('Adafruit_NeoPixel','setPixelColor'):'Записывает цвет пикселя с индексом от0 в буфер. Перегрузки принимают отдельные компоненты цвета либо упакованное значение; для обновления ленты вызови show().',
 ('Adafruit_NeoPixel','setBrightness'):'Задаёт общую яркость от0 до255. Изменение масштабирует хранящиеся значения; многократные пересчёты могут терять точность.',
 ('Adafruit_NeoPixel','show'):'Передаёт буфер цветов на подключённую ленту. На AVR передача временно ограничивает обработку прерываний.',
 ('Adafruit_NeoPixel','Color'):'Упаковывает компоненты цвета в32-битное значение для методов библиотеки; вариант RGBW принимает также белый канал.',
 ('FastAccelStepper','setSpeedInHz'):'Задаёт частоту STEP в герцах. Предельная достижимая частота зависит от микроконтроллера и используемого аппаратного вывода.',
 ('FastAccelStepper','setSpeedInUs'):'Задаёт период STEP в микросекундах; меньший период соответствует большей скорости.',
 ('FastAccelStepper','moveTo'):'Задаёт абсолютную цель в шагах. Движение обслуживается аппаратной частью библиотеки; результат вызова сообщает о принятии команды.',
 ('FastAccelStepper','move'):'Задаёт относительное перемещение в шагах; знак определяет направление.',
 ('Keypad','getKey'):'Сканирует матричную клавиатуру и возвращает символ новой нажатой клавиши. Если новой клавиши нет, возвращает NO_KEY.',
 ('Keypad','getKeys'):'Обновляет список одновременно активных клавиш и их состояний; позволяет обрабатывать несколько нажатий.',
 ('IRremote','decode'):'Проверяет завершённый принятый ИК-пакет. При успехе результат находится в decodedIRData; после обработки вызови resume() для следующего пакета.',
 ('IRremote','resume'):'Разрешает приём следующего ИК-пакета после обработки данных, полученных decode().',
 ('IRremote','sendNEC'):'Передаёт NEC-команду: адрес, код команды и число повторов. Назначение выходного вывода зависит от конфигурации IRremote.',
 ('PCF8574','write8'):'Записывает состояния всех8 выводов PCF8574 одним байтом. Для чтения входа соответствующий бит сначала устанавливают в1.',
 ('PCF8574','read8'):'Читает состояния всех8 выводов расширителя одним байтом.',
 ('PCF8574','write'):'Задаёт уровень отдельного вывода PCF8574. Выводы квазидвунаправленные: высокий уровень также освобождает вывод для чтения входа.',
 ('SevSeg','refreshDisplay'):'Обслуживает динамическое обновление разрядов. Вызывай метод часто; длительные задержки между вызовами вызывают мерцание.',
 ('SevSeg','setNumber'):'Подготавливает число к показу с заданной позицией десятичной точки и режимом нулей. Фактическое сканирование выполняет refreshDisplay().',
 ('GyverStepper','setMaxSpeed'):'Задаёт предельную скорость в шагах в секунду. Для управления в градусах используй вариант метода с суффиксом Deg.',
 ('GyverStepper','setTarget'):'Задаёт целевую позицию в шагах; ABSOLUTE означает абсолютную позицию, RELATIVE — смещение. Обслуживание движения выполняется вызовами tick().',
 ('GyverStepper','setCurrent'):'Изменяет программную текущую позицию в шагах без команды на физическое перемещение.',
 ('GyverStepper','tick'):'Обслуживает планировщик и выполняет необходимые шаги. Вызывай метод как можно чаще из loop(); длительные блокирующие операции могут мешать равномерному движению.',
}

def cleaned_comment(value):
 value=re.sub(r'/\*+|\*/|^\s*\*|^\s*//+','',value,flags=re.M)
 value=re.sub(r'<[^>]*>','',value)
 rows=[]
 for row in value.splitlines():
  row=row.strip()
  if not row or re.search(r'[=*_\-]{4,}',row) or re.match(r'[@\\](ingroup|defgroup|addtogroup|file|author|copyright|name|endcode|code|\{|\})\b',row):continue
  row=re.sub(r'[@\\](brief|details|note|warning|return|returns)\s*', '',row)
  rows.append(row)
 return '\n'.join(rows).strip()[:1500]

def split_types(value):
 result=[];depth=0;start=0
 for index,char in enumerate(value):
  if char=='<':depth+=1
  elif char=='>':depth-=1
  elif char==',' and depth==0:result.append(value[start:index].strip());start=index+1
 result.append(value[start:].strip())
 return [x for x in result if x]

PARSER_ANNOTATIONS=(b'FL_NO_EXCEPT',b'FL_NOEXCEPT',b'FL_LINK_WEAK',b'FL_FORCE_INLINE',b'FASTLED_FORCE_INLINE',b'FL_ALWAYS_INLINE',b'FASTLED_NAMESPACE_BEGIN',b'FASTLED_NAMESPACE_END',b'LIB8STATIC',b'LIB8STATIC_ALWAYS_INLINE',b'IRAM_ATTR',b'ICACHE_RAM_ATTR',b'IRAM_CODE',b'VIRTUAL_IF_NOT_AVR')
def parse_buffer(raw):
 # Offsets and line numbers always retain the original header coordinates.
 # Compiler annotation macros are not function names. Tree-sitter sees spaces
 # at those positions; help and hashes still reference the original bytes.
 result=raw
 for token in PARSER_ANNOTATIONS:result=re.sub(rb'\b'+token+rb'\b',lambda m:b' '*len(m[0]),result)
 result=re.sub(rb'(?m)^\s*FL_DISABLE_WARNING[A-Z_]*(?:\([^\n]*\))?\s*$',lambda m:re.sub(rb'[^\r\n]',b' ',m[0]),result)
 result=re.sub(rb'\bFL_DEPRECATED\("[^"\n]*"\)',lambda m:b' '*len(m[0]),result)
 return result

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--sdk',required=True);ap.add_argument('--output',required=True);ap.add_argument('--parser-path')
 args=ap.parse_args()
 if args.parser_path:sys.path.insert(0,args.parser_path)
 from tree_sitter import Language, Parser
 import tree_sitter_cpp
 parser=Parser(Language(tree_sitter_cpp.language()))
 sdk=Path(args.sdk);target=Path(args.output);target.mkdir(parents=True,exist_ok=True)
 if not (target/'standard.json').is_file():raise SystemExit('Сначала создай standard.json в целевом каталоге: он содержит базовый интерфейс Print для наследников.')
 records=[];coverage=[];seen=set()
 def emit(record):
  if record.get('description'):
   record['description']=re.sub(r'([А-Яа-яЁё])([0-9])',r'\1 \2',record['description'])
   record['description']=re.sub(r'([0-9])([А-Яа-яЁё])',r'\1 \2',record['description'])
  key=(record['library'],record['name'],record['signature'])
  if key in seen:return
  seen.add(key);record['id']='library:'+record['libraryFolder']+':'+hashlib.sha256((record['name']+'|'+record['signature']).encode()).hexdigest()[:16]
  records.append(record)
 for folder in sorted((sdk/'user/libraries').iterdir()):
  if not folder.is_dir():continue
  props=dict(line.split('=',1) for line in (folder/'library.properties').read_text(errors='replace').splitlines() if '=' in line)
  package=props.get('name',folder.name);version=props.get('version','');url=props.get('url','')
  roots=folder/'src' if (folder/'src').exists() else folder
  headers=sorted(set(roots.rglob('*.h'))|set(roots.rglob('*.hpp')))
  candidates=[]
  for header in headers:
   rel=header.relative_to(roots)
   if any(p in {'platforms','third_party','thirdparty','private','detail','details','tests','test','examples','extras','attic','internal','vendor'} or p.startswith('pd_') for p in rel.parts[:-1]):continue
   if folder.name=='Servo' and len(rel.parts)>1:continue
   if folder.name=='FastAccelStepper' and len(rel.parts)>1:continue
   if folder.name=='FastLED' and len(rel.parts)>1 and not str(rel).startswith(('lib8tion/','fl/math/')):continue
   if header.name.endswith(('_test.h','_test_helpers.h','_internals.h')):continue
   candidates.append(header)
  public_headers=props.get('includes','').split(',') if props.get('includes') else [p.name for p in roots.glob('*.h') if p.stem.lower()==folder.name.lower()]
  if not public_headers:public_headers=[p.name for p in roots.glob('*.h')][:1]
  if not public_headers:public_headers=[p.name for p in candidates[:1]]
  default_include=public_headers[0].strip() if public_headers else folder.name+'.h'
  start=len(records);header_reports=[];classes={}
  overview={'name':package,'title':package+' — библиотека','signature':'#include <'+default_include+'>','description':PURPOSES.get(folder.name,props.get('sentence','')),'category':'Библиотеки / '+package,'library':package,'libraryFolder':folder.name,'version':version,'include':default_include,'headers':public_headers,'snippet':'#include <'+default_include+'>\n','example':'#include <'+default_include+'>','kind':'library','sourceUrl':url,'boardSupport':'Архитектуры пакета: '+props.get('architectures','*')+'. Доступность отдельных объявлений зависит от условий сборки.'}
  emit(overview)
  for path in candidates:
   raw=path.read_bytes();tree=parser.parse(parse_buffer(raw));file=str(path.relative_to(folder));header_reports.append({'file':file,'sha256':hashlib.sha256(raw).hexdigest(),'parseHasErrors':tree.root_node.has_error})
   def text(node):return raw[node.start_byte:node.end_byte].decode(errors='replace') if node else ''
   def clean(value):return re.sub(r'\s+',' ',value).strip()
   # The pinned FastLED header contains conditional partial declarations of
   # nested helper structs. A non-preprocessing parser may close CFastLED at
   # an alternate helper branch; its explicit final marker restores the real
   # lexical owner without guessing an API name or changing header bytes.
   recovered_region=None
   if folder.name=='FastLED' and path.name=='FastLED.h':
    begin=raw.find(b'class CFastLED {');end=raw.find(b'\n};\n\n/// Alias of the FastLED instance',begin)
    if begin>=0 and end>begin:recovered_region=(begin,end)
   def recovered_owner(node,owner):
    if not owner and recovered_region and recovered_region[0]<node.start_byte<recovered_region[1]:return 'CFastLED'
    return owner
   def recovered_public(node,owner,allowed):
    if owner or not recovered_region or not(recovered_region[0]<node.start_byte<recovered_region[1]):return allowed
    access=list(re.finditer(rb'(?m)^\s*(public|private|protected)\s*:',raw[recovered_region[0]:node.start_byte]))
    return not access or access[-1][1]==b'public'
   def comment(node):
    following=node.next_named_sibling
    if following is not None and following.type=='comment' and following.start_point.row==node.end_point.row:
     return cleaned_comment(text(following))
    before=node.prev_named_sibling
    chunks=[]
    while before is not None and before.type=='comment' and node.start_point.row-before.end_point.row<3:
     line_start=raw.rfind(b'\n',0,before.start_byte)+1
     if raw[line_start:before.start_byte].strip():break
     chunks.insert(0,text(before));node=before;before=node.prev_named_sibling
    return cleaned_comment('\n'.join(chunks))
   def base(node,owner,conditions):
    return {'library':package,'libraryFolder':folder.name,'version':version,'include':default_include,'headers':public_headers,'sourceUrl':url,'sourceFile':file,'sourceLine':node.start_point.row+1,'boardSupport':'Доступность определяется выбранной платой и параметрами сборки.','conditions':conditions,'sourceComment':comment(node),'ownerClass':owner}
   def extract_function(node,owner,conditions,namespace=''):
    declarator=node.child_by_field_name('declarator')
    if not declarator:return
    while declarator and declarator.type not in ('function_declarator','abstract_function_declarator'):
     declarator=declarator.child_by_field_name('declarator') or (declarator.named_children[0] if declarator.named_children and declarator.type in ('reference_declarator','pointer_declarator','attributed_declarator','parenthesized_declarator') else None)
    if not declarator:return
    name_node=declarator.child_by_field_name('declarator');member=clean(text(name_node))
    if not member or member.startswith('~') or 'operator' in member or (not owner and '::' in member):return
    if not re.fullmatch(r'[A-Za-z_]\w*',member):return
    body=node.child_by_field_name('body');end=body.start_byte if body else node.end_byte
    for child in node.named_children:
     if child.type=='field_initializer_list':end=min(end,child.start_byte)
    signature=clean(raw[node.start_byte:end].decode(errors='replace').rstrip(';'))
    if len(signature)>1200 or signature.startswith(('typedef ','using ')):return
    signature=re.sub(r'\b(override|final)\b','',signature).strip()
    params_node=declarator.child_by_field_name('parameters');params=[]
    if params_node:
     for p in params_node.named_children:
      if p.type in ('comment','preproc_if','preproc_ifdef'):continue
      decl=p.child_by_field_name('declarator');name=clean(text(decl))
      while decl and decl.child_by_field_name('declarator'):decl=decl.child_by_field_name('declarator');name=clean(text(decl))
      default=clean(text(p.child_by_field_name('default_value')))
      kind=clean(text(p.child_by_field_name('type')))
      if not name and kind=='void':continue
      if not re.fullmatch(r'[A-Za-z_]\w*',name):name='value'+str(len(params)+1)
      param_text=clean(text(p));param_text=param_text.split('=',1)[0].strip()
      if re.search(r'\b'+re.escape(name)+r'\b',param_text):kind=re.sub(r'\b'+re.escape(name)+r'\b','',param_text).strip()
      params.append({'name':name,'type':kind,'default':default,'description':''})
    constructor=owner.split('::')[-1]==member if owner else False
    qualified=owner+'.'+member if owner and not constructor else owner or ((namespace+'::') if namespace else '')+member
    obj=OBJECTS.get(owner.split('::')[-1],re.sub(r'[^A-Za-z0-9_]','',owner.split('::')[-1][:1].lower()+owner.split('::')[-1][1:]) or 'device')
    static=bool(re.search(r'\bstatic\b',signature))
    arguments=', '.join(p['name'] for p in params if not p['default'])
    call=(owner+' '+obj if constructor else owner+'::'+member if static and owner else obj+('->' if owner.split('::')[-1]=='FastAccelStepper' else '.')+member if owner else qualified)
    snippet=call+'('+arguments+');'
    record=base(node,owner,conditions);record.update(name=qualified,title=qualified,memberName=member,namespace=namespace,signature=signature,parameters=params,kind='constructor' if constructor else 'method' if owner else 'function',isStatic=static,snippet=snippet,example=snippet)
    if not constructor:
     result_type=clean(raw[node.start_byte:declarator.start_byte].decode(errors='replace'))
     result_type=re.sub(r'\b(static|inline|virtual|constexpr|explicit)\b','',result_type).strip()
     if result_type:record['returnType']=result_type
    semantic=SPECIFIC.get((folder.name,member),METHODS.get(member,''))
    source=record['sourceComment']
    russian=source and re.search('[А-Яа-яЁё]',source)
    if constructor:description='Создаёт объект класса '+owner+'. Аргументы конструктора задают выводы, размеры и начальные параметры согласно сигнатуре.'
    elif (folder.name,member) in SPECIFIC:description=semantic
    elif russian:description=re.sub(r'[@\\](brief|param|return|returns)\b','',source).strip()[:700]
    elif semantic:description=semantic
    else:description=('Метод класса '+owner+'. ' if owner else 'Функция библиотеки. ')+PURPOSES.get(folder.name,'')
    record.update(description=description,category='Библиотеки / '+package+' / '+(owner or 'Функции'),objectName=obj,completionAliases=list(dict.fromkeys([qualified,member]+([obj+'.'+member] if owner and not constructor else []))),notes=(['Для вызова нужен объект класса '+owner+'; имя '+obj+' в примере можно заменить именем своего объекта.'] if owner and not constructor and not static else []))
    emit(record)
   def extract_data(node,owner,conditions):
    if not owner and not re.search(r'\b(extern|const|constexpr)\b',text(node)):return
    for decl in node.children_by_field_name('declarator'):
     name_node=decl
     while name_node and name_node.child_by_field_name('declarator'):name_node=name_node.child_by_field_name('declarator')
     name=clean(text(name_node))
     if not re.fullmatch(r'[A-Za-z_]\w*',name) or name.startswith('_'):continue
     if any(x.type=='function_declarator' for x in decl.named_children) or decl.type=='function_declarator':continue
     signature=clean(text(node).rstrip(';'))
     if len(signature)>500:continue
     constant=bool(re.search(r'\b(const|constexpr)\b',signature))
     rec=base(node,owner,conditions);rec.update(name=(owner+'.' if owner else '')+name,title=name,memberName=name,signature=signature,description=('Открытое поле класса '+owner+'. ' if owner else 'Объявленное значение библиотеки. ')+PURPOSES.get(folder.name,''),category='Библиотеки / '+package+' / '+(owner or 'Значения'),kind='constant' if constant else 'field',snippet=(OBJECTS.get(owner.split('::')[-1],owner.split('::')[-1][:1].lower()+owner.split('::')[-1][1:])+'.' if owner else '')+name,example=signature+';')
     emit(rec)
   def visit(node,owner='',allowed=True,conditions=None,namespace=''):
    conditions=list(conditions or [])
    if node.type=='namespace_definition':
     ns=text(node.child_by_field_name('name'))
     if ns in ('detail','details','internal','impl'):return
     for child in node.named_children:
      if child.type=='declaration_list':visit(child,owner,allowed,conditions,(namespace+'::' if namespace else '')+ns)
     return
    if node.type in ('class_specifier','struct_specifier'):
     if not allowed:return
     owner=recovered_owner(node,owner)
     name=text(node.child_by_field_name('name'))
     if not name:
      body=node.child_by_field_name('body')
      for child in body.named_children if body else []:visit(child,owner,allowed,conditions,namespace)
      return
     nested=(owner+'::' if owner else namespace+'::' if namespace else '')+name
     body=node.child_by_field_name('body')
     base_clause=next((x for x in node.named_children if x.type=='base_class_clause'),None)
     bases=[]
     for b in split_types(text(base_clause).lstrip(':')):
      if 'public ' in b or (node.type=='struct_specifier' and not re.search(r'\b(private|protected)\b',b)):
       bases.append(re.sub(r'\b(public|virtual)\s+','',b).strip())
     template=node.parent if node.parent and node.parent.type=='template_declaration' else None
     template_args=[]
     if template:
      tp=template.child_by_field_name('parameters')
      for arg in tp.named_children if tp else []:
       declared=arg.child_by_field_name('declarator')
       if declared:template_args.append(clean(text(declared)))
       else:
        declared=arg.child_by_field_name('name')
        if not declared and arg.named_children:declared=arg.named_children[-1]
        if declared:template_args.append(clean(text(declared)))
     using_members=[]
     for x in body.named_children if body else []:
      if x.type=='using_declaration':using_members.append(clean(text(x)).removeprefix('using ').rstrip(';').split('::')[-1])
     classes[nested]={'bases':bases,'templateParameters':template_args,'usingMembers':using_members}
     rec=base(node,nested,conditions);rec.update(name=nested,title=nested+' — класс',signature=(('template '+clean(text(template.child_by_field_name('parameters')))+' ' if template else '')+('struct ' if node.type=='struct_specifier' else 'class ')+nested),description='Класс библиотеки. '+PURPOSES.get(folder.name,''),category='Библиотеки / '+package+' / Классы',kind='class',snippet=nested,example='#include <'+default_include+'>',completionAliases=[nested],bases=bases,templateParameters=template_args)
     emit(rec)
     public=node.type=='struct_specifier'
     if body:
      for child in body.named_children:
       if child.type=='access_specifier':public=text(child)=='public'
       else:visit(child,nested,public,conditions,namespace)
     return
    if node.type in ('preproc_if','preproc_ifdef','preproc_ifndef'):
     condition=text(node.child_by_field_name('condition')) or text(node.child_by_field_name('name'))
     if condition and not re.search(r'(_h_|_hpp_|_h$|_hpp$)',condition,re.I):
      if text(node).lstrip().startswith('#ifndef'):condition='!defined('+condition+')'
      elif text(node).lstrip().startswith('#ifdef'):condition='defined('+condition+')'
      conditions.append(clean(condition)[:240])
    if node.type in ('function_definition','field_declaration','declaration'):
     if recovered_public(node,owner,allowed):
      resolved_owner=recovered_owner(node,owner)
      extract_function(node,resolved_owner,conditions,namespace)
      if node.type!='function_definition':extract_data(node,resolved_owner,conditions)
     if node.type=='function_definition':return
     # Nested type definitions in typedef/declaration wrappers still matter.
     for child in node.named_children:
      if child.type in ('class_specifier','struct_specifier','enum_specifier'):visit(child,owner,allowed,conditions,namespace)
     return
    if node.type in ('preproc_def','preproc_function_def') and allowed:
     name=text(node.child_by_field_name('name'));value=clean(text(node.child_by_field_name('value')))
     if re.fullmatch(r'[A-Za-z_]\w*',name) and not name.startswith('_') and value and len(value)<300 and not re.search(r'(_H_|_HPP_|_H$|_HPP$)',name):
      params=text(node.child_by_field_name('parameters'))
      rec=base(node,owner,conditions);rec.update(name=name,title=name,signature='#define '+name+params+' '+value,description=('Макрос с аргументами. ' if params else 'Именованное значение или настройка. ')+PURPOSES.get(folder.name,''),category='Библиотеки / '+package+' / Константы и настройки',kind='macro',snippet=name+params,example=name+params)
      emit(rec)
     return
    if node.type=='enum_specifier' and allowed:
     enum_name=text(node.child_by_field_name('name'));body=node.child_by_field_name('body')
     if body:
      for child in body.named_children:
       if child.type!='enumerator':continue
       name=text(child.child_by_field_name('name'));value=text(child.child_by_field_name('value'))
       rec=base(child,owner,conditions);rec.update(name=(owner+'::' if owner else '')+name,title=name,signature=name+(' = '+value if value else ''),description='Именованное значение перечисления'+(' '+enum_name if enum_name else '')+' библиотеки '+package+'.',category='Библиотеки / '+package+' / Константы',kind='constant',snippet=name,example=name)
       emit(rec)
     return
    for child in node.named_children:visit(child,owner,allowed,conditions,namespace)
   visit(tree.root_node)
  # Resolve public inheritance, including template bases used by GyverLCD.
  # Hiding by a derived declaration is respected unless a using-declaration
  # explicitly re-exposes the base overloads.
  own_records=list(records[start:])
  owner_records={owner:[r for r in own_records if r.get('ownerClass')==owner and r['kind'] in ('method','field','constant')] for owner in classes}
  standard_path=target/'standard.json'
  if standard_path.exists():
   print_methods=[]
   for standard in json.loads(standard_path.read_text())['commands']:
    if standard.get('ownerClass')!='Print' or not standard.get('memberName'):continue
    record=dict(standard);record.update(library=package,libraryFolder=folder.name,version=version,kind='method',include=default_include,declaringLibrary='Arduino AVR core / Print',declaringVersion='1.8.8')
    print_methods.append(record)
   if print_methods:
    classes['Print']={'bases':[],'templateParameters':[],'usingMembers':[]};owner_records['Print']=print_methods
  def inherited(type_name, trail=()):
   base_name=type_name.split('<',1)[0].strip()
   if base_name not in classes or base_name in trail:return []
   info=classes[base_name];arguments=[]
   if '<' in type_name and type_name.endswith('>'):arguments=split_types(type_name.split('<',1)[1][:-1])
   bindings=dict(zip(info['templateParameters'],arguments))
   result=list(owner_records.get(base_name,[]));own_names={r.get('memberName') for r in result}
   for base_type in info['bases']:
    for key,val in bindings.items():base_type=re.sub(r'\b'+re.escape(key)+r'\b',val,base_type)
    for record in inherited(base_type,trail+(base_name,)):
     if record.get('memberName') not in own_names or record.get('memberName') in info['usingMembers']:result.append(record)
   return result
  for owner,info in classes.items():
   if owner=='Print':continue
   direct=owner_records.get(owner,[]);direct_names={r.get('memberName') for r in direct}
   for original in inherited(owner):
    if original.get('ownerClass')==owner:continue
    if original.get('memberName') in direct_names and original.get('memberName') not in info['usingMembers']:continue
    normalized=lambda value:re.sub(r'\b(virtual|override|final|inline)\b','',value).strip()
    if any(normalized(r['signature'])==normalized(original['signature']) for r in direct):continue
    record=dict(original);member=record.get('memberName')
    if not member:continue
    record['inheritedFrom']=record['ownerClass'];record['ownerClass']=owner;record['name']=owner+'.'+member;record['title']=record['name'];record['category']='Библиотеки / '+package+' / '+owner
    obj=OBJECTS.get(owner.split('::')[-1], 'lcd' if owner.startswith('GyverLCD') else 'servo' if owner in ('ServoSmooth','ServoDriverSmooth') else owner[:1].lower()+owner[1:])
    record['objectName']=obj;record['snippet']=obj+'.'+member+'('+', '.join(p['name'] for p in record.get('parameters',[]) if not p.get('default'))+');' if record['kind']=='method' else obj+'.'+member
    if record.get('declaringLibrary')=='Arduino AVR core / Print':record['snippet']=record.get('snippet','').replace('output.',obj+'.') if record.get('parameters') else original.get('snippet',record['snippet']).replace('output.',obj+'.')
    record['example']=record['snippet'];record['completionAliases']=[record['name'],obj+'.'+member];record['notes']=['Открытый интерфейс, унаследованный от класса '+record['inheritedFrom']+'. Для вызова используй имя своего объекта '+owner+'.']
    emit(record)
  coverage.append({'folder':folder.name,'name':package,'version':version,'sourceUrl':url,'include':default_include,'commands':len(records)-start,'headersExamined':len(candidates),'headers':header_reports,'excludedHeaderCount':len(headers)-len(candidates),'scope':'Открытые функции, методы, конструкторы, классы и перечисления пользовательских заголовков. Аппаратные бэкенды, сторонние зависимости и private/protected исключены; условные объявления сохранены с условиями.'})
 manifest=sdk/'ROBOMOST_BUNDLED_SDK.json'
 bundle_id=json.loads(manifest.read_text()).get('bundleId') if manifest.is_file() else None
 output={'schemaVersion':1,'generator':'tree-sitter-cpp public declarations; pinned SDK source signatures','sourceBundleId':bundle_id,'commands':records,'libraries':coverage}
 (target/'libraries.json').write_text(json.dumps(output,ensure_ascii=False,indent=2)+'\n')
 (target/'coverage.json').write_text(json.dumps({'schemaVersion':1,'libraryCount':len(coverage),'libraryCommandCount':len(records),'sourceBundleId':bundle_id,'parserVersions':{'tree-sitter':'0.26.1','tree-sitter-cpp':'0.23.4'},'libraries':coverage},ensure_ascii=False,indent=2)+'\n')
 print(json.dumps({'libraries':len(coverage),'commands':len(records),'byLibrary':{x['name']:x['commands'] for x in coverage}},ensure_ascii=False))

if __name__=='__main__':main()
