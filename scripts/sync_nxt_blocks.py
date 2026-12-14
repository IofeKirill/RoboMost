"""Rebuild block cards from the subset of NXC commands with typed visual arguments."""
from pathlib import Path
import json

root = Path(__file__).resolve().parents[1] / 'resources'
path = root / 'blocks/nxt-catalog.js'
head, tail = path.read_text(encoding='utf-8').split('const data=', 1)
data, tail = tail.split(';data.byId=', 1)
profile = json.loads(data)
categories = {'Моторы NXT':'motors', 'Датчики NXT':'sensors', 'Звук NXT':'screen',
              'Экран NXT':'screen', 'Время NXT':'control', 'Задачи NXT':'control',
              'Кнопки NXT':'buttons', 'Питание NXT':'buttons', 'Математика NXT':'math',
              'Строки NXT':'strings', 'Файлы NXT':'files'}
for key, label, colour in [('strings','Строки NXT','#349897'),('files','Файлы NXT','#927452')]:
    if not any(row['id'] == key for row in profile['categories']):
        profile['categories'].append(dict(id=key, name=label, colour=colour))

def block_type(name):
    return 'String' if name == 'Text' else name

cards = []
for command in json.loads((root / 'nxt/commands.json').read_text(encoding='utf-8')):
    if command.get('textOnly'):
        continue
    card = {k:command[k] for k in ('id','name','function','type','title','category','group','returnType','args','description','sourceSignature')}
    card['category'] = 'sensors' if card['id'] == 'SetSensorSound' else categories[command['group']]
    card['returnType'] = block_type(card['returnType'])
    for arg in card['args']:
        arg['type'] = block_type(arg['type'])
        if arg['type'] == 'Number' and isinstance(arg['default'], str):
            # In text examples 'handle' names a variable. A block needs a numeric shadow.
            arg['default'] = 0 if arg['default'] == 'handle' else json.loads(arg['default'])
    cards.append(card)
profile['commands'] = cards
path.write_text(head+'const data='+json.dumps(profile, indent=2, ensure_ascii=False)+';data.byId='+tail, encoding='utf-8')
