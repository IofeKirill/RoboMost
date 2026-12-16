(() => {
    'use strict';

    const common = typeof module === 'object' && module.exports;
    const catalog = common ? require('./ev3-catalog.js') : globalThis.RoboMostCatalog;
    const zmCatalog = common ? require('./zmrobo-diagram-catalog.js') : globalThis.RoboMostZmDiagramCatalog;
    const resultLabels={
        Void:'Без результата',Number:'Число',Boolean:'Истина или ложь',String:'Строка',
        RGB:'Каналы красного, зелёного и синего',HSV:'Тон, насыщенность и яркость',
        MotorPort:'Порт мотора',SensorPort:'Порт датчика',IntList:'Массив целых чисел',
        Task:'Идентификатор задачи',Function:'Имя подпрограммы или задачи',Any:'Значение',
        ScreenSize:'Размер экрана',ScreenFont:'Шрифт',ScreenIcon:'Значок',
        RawReflection:'Сырое отражение',GyroReading:'Угол и угловая скорость',IRBeacon:'Показания ИК-маяка',
        BrickButton:'Кнопка контроллера',LEDColor:'Цвет и режим индикатора',ColorSensorMode:'Режим датчика цвета',
        Identifier:'Имя',NumberList:'Массив чисел',
        'Array:Number':'Массив чисел','Array:Boolean':'Массив логических значений','Array:String':'Массив строк'
    };
    const controlHelp = {
        start: ['Начало','Начинает выполнение схемы.','Соедини выход блока с первым действием. У каждой схемы должно быть одно «Начало».'],
        end: ['Конец','Завершает текущую схему.','Завершение главной схемы заканчивает программу. Подпрограмма без результата возвращает управление к месту вызова.'],
        if: ['Условие','Выбирает одну из двух веток по результату проверки.','При истинном условии выполняется ветка «Истина», при ложном — «Ложь».', 'sensor1 < 40'],
        while: ['Цикл с условием','Повторяет действия, пока условие истинно.','Условие проверяется перед каждым проходом. При ложном условии программа идёт по стрелке выхода из цикла.', 'sensor1 < 40'],
        repeat: ['Цикл со счётчиком','Повторяет действия заданное число раз.','Укажи количество повторений и соедини тело цикла со входом блока.'],
        for: ['Цикл со счётчиком','Повторяет действия, изменяя счётчик на заданный шаг.','Укажи имя счётчика, начальное значение, конечную границу и шаг. Конечная граница исключается.','i: от 0 до 3, шаг 1 — проходы 0, 1, 2'],
        switch: ['Выбор','Выбирает ветку по значению выражения.','Укажи варианты значений. Стрелка «Иначе» используется, если ни один вариант не подошёл.'],
        endIf: ['Конец условия','Объединяет ветки условия.','Подведи к этому блоку ветки, после которых должны выполняться общие команды.'],
        parallel: ['Параллельные задачи','Запускает действия на нескольких ветках параллельно.','Укажи число веток. Чтобы продолжить по общей стрелке после их окончания, добавь блок «Слияние задач».'],
        joinTasks: ['Слияние задач','Ждёт завершения всех параллельных веток.','Соедини с блоком окончания всех веток, запущенных одним блоком «Параллельные задачи».'],
        waitUntil: ['Подождать','Приостанавливает текущую ветку до заданного события.','В свойствах блока выбери ожидание по времени, условию, датчику или одному из доступных событий.'],
        timerReset: ['Сбросить таймер','Начинает отсчёт времени заново.','Следующее чтение таймера вернёт время с момента сброса.', 'time(0)'],
        timerRead: ['Прочитать таймер','Записывает прошедшее время в переменную.','Время измеряется в миллисекундах с запуска программы или последнего сброса таймера.', 'elapsed = time()'],
        comment: ['Комментарий','Добавляет заметку к схеме.','Используй текст блока, чтобы пояснить своё решение. При выполнении программы комментарий пропускается.'],
        return: ['Вернуть значение','Завершает подпрограмму и возвращает её результат.','Выражение должно соответствовать типу результата, выбранному в настройках подпрограммы.', 'speed + correction']
    };
    controlHelp.merge = controlHelp.endIf;
    function textBlockHelp(controller) {
        const ev3 = controller === 'EV3';
        const language = ev3 ? 'C++' : 'Python';
        return {
            title: 'Текстовый блок',
            description: 'Выполняет записанные действия и продолжает схему по выходящей стрелке.',
            notes: 'В обоих режимах редактор подсвечивает синтаксис. Tab добавляет четыре пробела, Shift+Tab убирает один уровень отступа. Если выделено несколько строк, отступ меняется у всех.' +
                (ev3 ? '' : ' После двоеточия Enter добавляет уровень отступа.'),
            sections: [
                {
                    title: 'Команды и формулы',
                    description: 'В этом режиме первое присваивание создаёт переменную. Действия разделяются переносом строки или точкой с запятой. Подпрограмму схемы можно вызвать по имени. В блоке допускается до 65 536 символов.',
                    example: 'speed = 30\nspeed += 10\n' + (ev3
                        ? 'SetMotorSpeed(B, speed)'
                        : 'motor.SetMotor(1, speed)')
                },
                {
                    title: 'Массивы и сравнения',
                    description: 'Нумерация элементов массива начинается с нуля. Результат сравнения можно записать в переменную и указать её в блоке «Условие». Для проверки равенства используй ==.',
                    example: 'speeds[3] = {20, 40, 60}\nselectedSpeed = speeds[1]\nisFast = selectedSpeed >= 40'
                },
                {
                    title: 'Код ' + language,
                    description: 'Чтобы писать команды, условия и циклы на ' + language + ', выбери этот режим в поле «Тип кода». Подпрограммы схемы доступны по имени. ' +
                        (ev3
                            ? 'Переменные, объявленные на C++ внутри блока, действуют до конца блока. Оператор return без значения завершает этот блок.'
                            : 'Для команд контроллера импортируй их модули, как в примере. Код выполняется в текущей схеме, подпрограмме или задаче.'),
                    example: ev3
                        ? 'for (int i = 0; i < 3; ++i) {\n    if (i % 2 == 0) {\n        Wait(100);\n    }\n}'
                        : 'import rcu\nfor i in range(3):\n    if i % 2 == 0:\n        rcu.SetWaitForTime(0.1)'
                },
                {
                    title: 'Как повторить действие стрелками схемы',
                    description: 'В режиме «Команды и формулы» поставь перед циклом текстовый блок с первой строкой. В поле условия блока «Цикл с условием» укажи вторую строку. Соедини выход тела цикла с текстовым блоком, содержащим третью строку, а его выход верни ко входу цикла. По стрелке выхода схема продолжится, когда счётчик достигнет 3.',
                    example: 'count = 0\ncount < 3\ncount += 1'
                }
            ]
        };
    }
    const zmDescriptions = {
        'rcu.SetWaitForTime':'Приостанавливает текущую задачу на заданное время.',
        'aicam.SetAICamCmd':'Переключает ИИ-камеру BE-1756 в выбранный режим распознавания.',
        'aicam.GetAICam':'Читает параметр цели, найденной ИИ-камерой BE-1756.',
        'sensor.SetLightSensorLed':'Управляет подсветкой датчика света на выбранном порту.',
        'sensor.GetScanCamera':'Возвращает результат последнего сканирования камеры.',
        'sensor.WriteRFID522':'Записывает данные на метку через RFID-считыватель.',
        'sensor.GetRFID522':'Проверяет состояние RFID-считывателя на выбранном порту.',
        'sensor.ReadRFID522':'Читает данные метки через RFID-считыватель.',
        'sensor.WriteRFID522Sector':'Записывает данные в выбранный блок сектора RFID-метки.',
        'sensor.ReadRFID522Sector':'Читает выбранный блок сектора RFID-метки.',
        'sensor.GetSoilmoisture':'Читает показание датчика влажности почвы.',
        startTask:'Запускает выбранную задачу параллельно текущей ветке.',
        stopTask:'Останавливает выбранную задачу.',
        waitTask:'Приостанавливает текущую ветку до завершения выбранной задачи.',
        taskRunning:'Проверяет, выполняется ли выбранная задача.'
    };
    const syntaxRows=[
        ['Переменные и формулы','speed = 70\ncorrection = -5.5\nSetMotorSpeed(B, speed + correction)','Переменная создаётся при первом присваивании. Перенос строки и точка с запятой разделяют команды. В главной схеме переменные глобальные, новые переменные внутри подпрограммы локальные.'],
        ['Массивы','x[5] = {1, 4, 2, 3, 0}\nx[2] = 10\nspeed = x[2]','Индексы начинаются с нуля. Запись x[5] отдельной строкой создаёт пять нулей.'],
        ['Условия','sensor1 < 40 && time() >= 1500','Для сравнения используй ==, !=, <, <=, >, >=. Логические операции записываются как &&, || и ! или and, or и not.'],
        ['Датчики и энкодеры','light = sensor1\ndegrees = encoderB','sensor1…sensor4 читают датчик с учётом режима порта. encoderA…encoderD возвращают угол мотора в градусах.'],
        ['Подпрограммы и команды','limit = Limit(speed, 0, 100)\nSetMotorSpeed(B, limit)','Подпрограмму, добавленную в проект, вызывают по имени. Вызов с результатом можно вставить в формулу.'],
        ['Счётчик цикла','sum = sum + x[i]','Имя счётчика из блока for доступно в теле цикла. Конечная граница исключается.']
    ];
    const shortcuts=[
        ['time(0)','Сбросить таймер','Начинает отсчёт заново.','Без результата','time(0)','Время'],
        ['time()','Прочитать таймер','Возвращает время с запуска программы или с последнего сброса.','Миллисекунды','elapsed = time()','Время'],
        ['len(value)','Длина','Принимает строку или массив.','Число элементов','count = len(x)','Текст и массивы'],
        ['RGB(r, g, b[, ambient])','Значение RGB','Три целых цветовых канала и необязательный фоновый канал.','Значение RGB','black = RGB(0, 0, 0)','Датчики'],
        ['abs(x)','Модуль','Абсолютное значение числа.','Число','magnitude = abs(-7)','Математика'],
        ['sgn(x)','Знак','Результат −1, 0 или 1.','Целое число','direction = sgn(-7)','Математика'],
        ['sqrt(x)','Квадратный корень','Извлекает квадратный корень числа.','Число','root = sqrt(25)','Математика'],
        ['pow(x, y)','Степень','Возводит x в степень y. Допустим также оператор **.','Число','squared = pow(3, 2)','Математика'],
        ['min(x, y)','Минимум','Находит меньшее из двух чисел.','Число','limit = min(speed, 100)','Математика'],
        ['max(x, y)','Максимум','Находит большее из двух чисел.','Число','limit = max(speed, 0)','Математика'],
        ['floor(x)','Округление вниз','Округляет в сторону меньшего целого.','Число','whole = floor(4.9)','Математика'],
        ['ceil(x)','Округление вверх','Округляет в сторону большего целого.','Число','whole = ceil(4.1)','Математика'],
        ['sin(x)','Синус','Аргумент в радианах.','Число','part = sin(pi / 2)','Математика'],
        ['cos(x)','Косинус','Аргумент в радианах.','Число','part = cos(pi)','Математика'],
        ['tan(x)','Тангенс','Аргумент в радианах.','Число','part = tan(0)','Математика'],
        ['int(x)','Целая часть','Отбрасывает дробную часть числа. Это вызов функции преобразования.','Число','whole = int(4.9)','Математика'],
        ['float(x)','Числовое значение','Приводит аргумент к числу. Это вызов функции преобразования.','Число','number = float(4)','Математика'],
        ['random(min, max)','Случайное число','Нижняя и верхняя границы.','Число','index = random(0, 4)','Математика']
    ].map(([signature,title,description,result,example,category])=>({signature,title,description,result,example,category}));
    const taskNames=new Set(['startTask','waitTask','stopTask','taskRunning','StartTask','StopTask','WaitTask','TaskRunning','TaskShouldStop']);
    const zmSyntaxRows=[
        ['Переменные и формулы','speed = 70\ncorrection = -5.5\nmotor.SetMotor(1, speed + correction)',
            'Переменная создаётся при первом присваивании. Команды разделяются переносом строки или точкой с запятой.'],
        ['Массивы','values[5] = {1, 2, 3}\nvalues[0] = 10\nspeed = values[0]',
            'Нумерация начинается с нуля. В примере массив из пяти элементов, два последних заполнены нулями.'],
        ['Условия','sensor.GetLightSensor(1) < 1000 and time() >= 1500',
            'Можно использовать сравнения ==, !=, <, <=, >, >= и логические операции and, or и not.'],
        ['Таймер','time(0)\nelapsed = time()',
            'Первый вызов сбрасывает таймер. Второй читает время в миллисекундах. В вызове rcu.SetWaitForTime значение задаётся в секундах.'],
        ['Датчики и энкодеры','light = sensor1\nposition = encoder1\nmotor.SetMotor(M1, 50)',
            'sensor1 читает настроенный датчик на порту P1. encoder1 читает энкодер M1. Доступные номера зависят от контроллера.'],
        ['Подпрограммы','speed = Limit(speed, 0, 100)\nmotor.SetMotor(1, speed)',
            'Добавленную в проект подпрограмму можно вызвать по имени. Подпрограмму с результатом можно использовать в формуле.'],
        ['Счётчик цикла','total = total + values[i]',
            'Счётчик из блока for доступен в теле цикла. Конечная граница исключается.']
    ];
    const zmFunctions=shortcuts.filter(item=>!item.signature.startsWith('RGB('));
    zmFunctions.push(
        {signature:'print(value)',title:'Вывод значения',category:'Текст и массивы',description:'Выводит значение в журнал программы.',
            result:'Без результата',example:'print(sensor.GetLightSensor(1))'},
        {signature:'round(value[, digits])',title:'Округление',category:'Математика',description:'Округляет число до указанного количества знаков.',
            result:'Число',example:'rounded = round(4.912, 2)'}
    );
    const local = text => globalThis.RoboMostLocalize?.(text) ?? text;
    const parameter = (label, type) => local(label) + ' (' + local(resultLabels[type] || type) + ')';
    const localNote = (...parts) => parts.filter(Boolean).map(local).join(' ');
    const exampleComment = /"""[\s\S]*?"""|'''[\s\S]*?'''|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|(#[ \t]*)([^\r\n]+)/g;
    const localizedExample = code => code.replace(exampleComment, (match, prefix, comment) =>
        prefix ? prefix + local(comment) : match);
    const controllerHelp = new Map();

    function zmCatalogHelp(command) {
        if (command.buttonWait) {
            const signature = 'while ' + command.buttonWait + ':';
            return {
                signature, title:command.title, category:command.group,
                description:command.title,
                notes:'Пауза между проверками — 0,01 секунды.',
                result:resultLabels.Void,
                example:signature + '\n    rcu.SetWaitForTime(0.01)'
            };
        }
        const argument = arg => {
            if (arg.type === 'String') return JSON.stringify(arg.default);
            if (arg.type === 'Function') return 'Blink';
            if (arg.type === 'Boolean') return arg.default ? 'True' : 'False';
            return String(arg.default ?? '');
        };
        const apiArgs = command.args.filter(arg => !arg.editorOnly);
        const call = command.function+'('+apiArgs.map(argument).join(', ')+')';
        const [body, example] = command.description.split(/\s+Пример:\s*/u, 2);
        const [description, parameters] = body.split(/\s+Параметр(?:ы)?\s*[:—]\s*/u, 2);
        const summary = description.replace(/\s+Вызов API:[^\n]+$/u,'').trim();
        const [moduleName, method] = command.function.split('.');
        // The catalog contains some examples written before module prefixes were added.
        const qualifiedExample = example && method
            ? example.replace(new RegExp(`(^|[^.\\p{L}\\p{N}_])(${method})(?=\\s*\\()`, 'gu'),
                (_, before, name) => before + moduleName + '.' + name)
            : example;
        const useExample = qualifiedExample?.startsWith(command.function+'(') && command.returnType !== 'Void'
            ? 'value = ' + qualifiedExample : qualifiedExample;
        const result = resultLabels[command.returnType] || command.returnType;
        return {
            signature:command.function+'('+apiArgs.map(arg=>local(arg.label)).join(', ')+')',
            title:command.title,category:command.group,
            description:zmDescriptions[command.id] || summary,
            detail:command.args.length ? command.args.map(arg=>parameter(arg.label, arg.type)).join(' · ') : local(parameters || ''),
            result,
            example:command.example || useExample || (command.returnType==='Void'?call:'value = '+call)
        };
    }

    function textArgument(argument) {
        const value=argument.default;
        if (argument.unit==='seconds') return String(Number(value)*1000);
        if (argument.type==='RGB' && Array.isArray(value)) return 'RGB('+value.join(', ')+')';
        if (argument.type==='String' || argument.type==='Identifier') return JSON.stringify(value ?? '');
        if (argument.type==='Task' || argument.type==='Function') return 'Blink';
        return String(value ?? '');
    }
    function catalogHelp(command) {
        const overload=command.id.startsWith('SendMessage.');
        const name=overload ? 'SendMessage' : command.id;
        const types=command.args.map(arg=>arg.type);
        const displayed=command.args.map(arg=>arg.label.replace(/,\s*с$/u,arg.unit==='seconds'?', мс':', с'));
        const args=command.args.map((arg,index)=>taskNames.has(name)&&index===0?'Blink':textArgument(arg));
        const callExample=name+'('+args.join(', ')+')';
        let result=resultLabels[command.returnType] || command.returnType;
        if (name==='Time') result='Время в миллисекундах с запуска программы';
        if (name==='GetUltrasonicDistance') result='Расстояние в сантиметрах';
        if (name==='GetColorReflected' || name==='GetColorAmbient') result='Освещённость в процентах';
        if (name.endsWith('MotorEncoder') && name.startsWith('Get')) result='Поворот вала в градусах';
        return {
            signature:name+'('+command.args.map(arg=>arg.name).join(', ')+')',
            title:command.title,category:command.group,description:command.description,
            detail:displayed.map((label,index)=>parameter(label, types[index])).join(' · '),
            notes:command.notes || '',result,example:command.returnType==='Void'?callExample:'value = '+callExample
        };
    }
    function catalogFor(controller) {
        const translate = globalThis.RoboMostLocalize;
        const cached = controllerHelp.get(controller);
        if (cached && cached.translate === translate) return cached.help;
        const zm = controller !== 'EV3';
        const available = zm ? zmCatalog.forController(controller) : catalog;
        const help = new Map(available.commands.map(command => {
            const item = zm ? zmCatalogHelp(command) : catalogHelp(command);
            if (command.id === 'Wait' || command.id === 'rcu.SetWaitForTime') {
                const unit = zm ? 'Вызов Python принимает секунды.' : 'Вызов C++ принимает миллисекунды.';
                item.notes = localNote(controlHelp.waitUntil[2], unit, item.notes);
                if (zm) item.example = 'rcu.SetWaitForTime(1)';
            }
            return [command.id, item];
        }));
        controllerHelp.set(controller, {translate, help});
        return help;
    }
    function commandHelp(controller, itemId, title, definition) {
        if (itemId === 'text') return textBlockHelp(controller);
        if (itemId.startsWith('command:'))
            return catalogFor(controller).get(itemId.slice('command:'.length)) || null;
        if (itemId.startsWith('call:')) {
            const name = definition?.name || title || 'Вызов подпрограммы';
            const parameters = definition?.parameters || [];
            const returnType = definition?.returnType || 'Void';
            return {
                title: name,
                description: 'Выполняет выбранную подпрограмму и продолжает схему после её завершения.',
                signature: definition && name + '(' + parameters.map(parameter=>parameter.name).join(', ') + ')',
                detail: parameters.map(arg=>arg.name + ' (' + local(resultLabels[arg.type] || arg.type) + ')').join(' · '),
                result: definition && (resultLabels[returnType] || returnType),
                notes: localNote(
                    parameters.length && 'Укажи аргументы в свойствах блока.',
                    returnType !== 'Void' && 'Результат можно сохранить в переменную.'
                )
            };
        }
        if (!Object.hasOwn(controlHelp, itemId)) return null;
        const [name, description, notes, example] = controlHelp[itemId];
        return {title:name,description,notes,example};
    }
    function tooltip(controller, itemId, title) {
        const description = commandHelp(controller,itemId,title)?.description;
        return description?.trim().split(/(?<=[.!?])\s/u,1)[0] || title || '';
    }
    if (common) {
        module.exports = {commandHelp, tooltip};
        return;
    }

    const dialog=document.getElementById('reference');
    const heading=document.getElementById('referenceTitle');
    const search=document.getElementById('referenceSearch');
    const contents=document.getElementById('referenceContents');
    const defaultHeading=heading.textContent;
    let currentController='EV3';
    function textElement(tag,text) {
        const element=document.createElement(tag);
        element.textContent=text;
        return element;
    }
    function exampleElement(text) {
        const element = textElement('pre', localizedExample(text));
        element.className = 'reference-example';
        return element;
    }
    function render() {
        const query=search.value.trim().toLocaleLowerCase('ru');
        const zm=currentController!=='EV3';
        const rows=[...(zm ? zmFunctions : shortcuts)];
        for (const [id,item] of catalogFor(currentController))
            if (id !== 'task') rows.push(item);
        contents.replaceChildren();
        if (!query) {
            const syntax=document.createElement('details');
            syntax.className='reference-group';
            syntax.open=true;
            syntax.append(textElement('summary','Синтаксис и примеры'));
            for (const [title,example,description] of zm?zmSyntaxRows:syntaxRows)
                syntax.append(textElement('strong',title),textElement('p',description),exampleElement(example));
            contents.append(syntax);
        }
        const groups=new Map();
        for (const row of rows) {
            if (query && !Object.values(row).some(value=>[String(value), local(String(value))].some(text=>text.toLocaleLowerCase().includes(query)))) continue;
            if (!groups.has(row.category)) groups.set(row.category,[]);
            groups.get(row.category).push(row);
        }
        for (const [category,items] of groups) {
            const group=document.createElement('details');
            group.className='reference-group';
            group.open=!!query;
            group.append(textElement('summary',category || 'Команды'));
            for (const item of items) group.append(helpArticle(item,true));
            contents.append(group);
        }
        if (!contents.childElementCount) contents.append(textElement('p','Команды не найдены.'));
    }
    function helpArticle(item, showTitle = false) {
        const row=document.createElement('article');
        row.className='reference-row';
        if (showTitle) row.append(textElement('strong',item.title));
        row.append(textElement('p',item.description));
        if (item.signature) row.append(textElement('code',item.signature));
        if (item.detail) row.append(textElement('p',local('Параметры —')+' '+item.detail));
        if (item.result && item.result !== resultLabels.Void) row.append(textElement('p',local('Результат —')+' '+local(item.result)));
        if (item.notes) row.append(textElement('p',item.notes));
        if (item.example) row.append(exampleElement(item.example));
        for (const section of item.sections || []) {
            const details = document.createElement('section');
            details.className = 'reference-section';
            details.append(textElement('strong', section.title), textElement('p', section.description));
            if (section.example) details.append(exampleElement(section.example));
            row.append(details);
        }
        return row;
    }
    search.addEventListener('input',render);
    const openReference=(controller='EV3')=>{
        currentController=controller;
        heading.textContent=defaultHeading;
        search.hidden=false;
        search.value='';
        render();
        contents.scrollTop=0;
        if (!dialog.open) dialog.showModal();
        search.focus();
    };
    openReference.tooltip=tooltip;
    openReference.openCommand=(controller,itemId,title,definition,command)=>{
        const item=command ? {...command, detail:command.args.map(arg=>parameter(arg.label, arg.type)).join(' · '),
            result:resultLabels[command.returnType] || command.returnType}
            : commandHelp(controller,itemId,title,definition);
        if (!item) return;
        heading.textContent=item.title;
        search.hidden=true;
        contents.replaceChildren(helpArticle(item));
        contents.scrollTop=0;
        if (!dialog.open) dialog.showModal();
        dialog.querySelector('button')?.focus();
    };
    globalThis.RoboMostDiagramReference=openReference;
})();
