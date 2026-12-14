(function (root, factory) {
    const common = typeof module === 'object' && module.exports;
    const api = factory(common ? require('./spike-catalog.js') : root.SPIKE_CATALOG,
        common ? require('../spike/commands-pybricks.json') : []);
    if (common) module.exports = api;
    else root.RoboMostSpikeDiagramCatalog = api;
})(globalThis, function (lego, bundledPybricks) {
    'use strict';

    const categories = new Map(lego.categories.map(category => [category.id, category.name]));
    const diagramCategory = {hub:'brick', display:'matrix'};
    const icons = {
        motors:'SetMotorSpeed', drive:'SetMotorSync', sensors:'GetSensorValue',
        hub:'GetScreenSize', display:'DrawImage', sound:'PlayTone', time:'Wait'
    };
    const legoHubModules = new Set(['port', 'button', 'light', 'light_matrix', 'motion_sensor', 'sound']);
    const legoBasics = new Set([
        'motor.run', 'motor.stop', 'motor.run_for_degrees', 'motor.run_for_time', 'motor.relative_position',
        'motor.reset_relative_position', 'motor_pair.pair', 'motor_pair.move', 'motor_pair.stop',
        'color_sensor.reflection', 'color_sensor.color', 'distance_sensor.distance', 'force_sensor.pressed',
        'button.pressed', 'light_matrix.write', 'light_matrix.clear', 'sound.beep', 'runloop.sleep_ms'
    ]);
    const pybricksColors = lego.enums.Color.map(([label, value]) => [value.replace('color.', 'Color.'), label]);
    const pybricksParameters = new Set(['Axis', 'Color', 'Direction', 'Icon', 'Stop']);
    const pybricksStops = [['Stop.COAST','Накат'], ['Stop.BRAKE','Торможение'], ['Stop.HOLD','Удержание']];
    const pybricksAxes = ['X', 'Y', 'Z'].flatMap(axis => [['Axis.' + axis, axis], ['-Axis.' + axis, '−' + axis]]);
    const pybricksDirections = [['Direction.CLOCKWISE','По часовой стрелке'], ['Direction.COUNTERCLOCKWISE','Против часовой стрелки']];
    const catalogueByProfile = new Map();

    function legoCommands() {
        return lego.commands.map(command => {
            const modules = new Set([command.id.split('.')[0]]);
            const args = command.args.map(argument => {
                const arg = {...argument};
                if (arg.type === 'List') arg.default = JSON.stringify(arg.default);
                const choices = lego.enums[arg.type];
                if (choices) {
                    arg.options = choices.map(([label, value]) => [value, label]);
                    for (const [value] of arg.options) modules.add(value.split('.')[0]);
                }
                return arg;
            });
            const imports = [...modules].sort().map(name => legoHubModules.has(name)
                ? 'from hub import ' + name : 'import ' + name);
            return {...command, function:command.id, args, imports, basic:legoBasics.has(command.id)};
        });
    }

    const number = (name, label, value) => ({name, label, type:'Number', default:value});
    const string = (name, label, value) => ({name, label, type:'String', default:value});
    const flag = (name, label, value) => ({name, label, type:'Boolean', default:value});
    const color = {name:'color', label:'цвет', type:'Color', default:'Color.RED', options:pybricksColors};

    function pybricksCommands(essential, reference) {
        const ports = [...(essential ? 'AB' : 'ABCDEF')].map(port => ['Port.' + port, port]);
        const port = (letter, label = 'порт', name = 'port') => ({name, label, type:'Port',
            default:'Port.' + letter, options:ports});
        const motorPort = port('A');
        const colorPort = port(essential ? 'B' : 'F');
        const distancePort = port(essential ? 'B' : 'D');
        const forcePort = port(essential ? 'B' : 'E');
        const wheelPorts = [port(essential ? 'A' : 'B', 'левый мотор', 'left_motor'),
            port(essential ? 'B' : 'C', 'правый мотор', 'right_motor'),
            number('wheel_diameter', 'диаметр колеса, мм', 56), number('axle_track', 'расстояние между колёсами, мм', 112)];
        const speed = number('speed', 'скорость, град/с', 360);
        const duration = number('duration', 'время, мс', 1000);
        const hue = number('angle', 'угол, °', 0);
        const surface = flag('surface', 'измерять цвет поверхности', true);
        const stop = {name:'then', label:'остановка', type:'Stop', default:'Stop.HOLD', options:pybricksStops};
        const wait = flag('wait', 'ждать завершения', true);
        const pixel = [number('row', 'строка', 2), number('column', 'столбец', 2), number('brightness', 'яркость, %', 100)];
        const hubClass = essential ? 'EssentialHub' : 'PrimeHub';

        function call(category, receiver, method, title, args, returnType = 'Void', basic = true) {
            const name = receiver === 'hub' ? method || hubClass : receiver === 'timer' ? 'StopWatch' : receiver;
            const id = 'pybricks.' + (receiver === 'hub' ? name : receiver ? [name, method].filter(Boolean).join('.') : method);
            const documented = reference.get(id);
            const imports = [];
            if (receiver === 'DriveBase') {
                imports.push('from pybricks.pupdevices import Motor', 'from pybricks.robotics import DriveBase',
                    'from pybricks.parameters import Port, Direction');
            } else if (receiver === 'timer') {
                imports.push('from pybricks.tools import StopWatch');
            } else if (receiver && receiver !== 'hub') {
                imports.push('from pybricks.pupdevices import ' + receiver, 'from pybricks.parameters import Port');
            }
            for (const type of new Set(args.map(arg => arg.type))) {
                if (pybricksParameters.has(type)) imports.push('from pybricks.parameters import ' + type);
            }
            if (!receiver && method === 'wait') imports.push('from pybricks.tools import wait');
            const signature = documented?.signature || id.slice('pybricks.'.length) + '(' + args.map(arg => arg.name).join(', ') + ')';
            return {id, function:method, receiver, title:documented?.title || title, category, args, returnType,
                output:returnType !== 'Void', signature, description:documented?.description || title,
                imports:[...new Set([...imports, ...(documented?.imports || [])])], basic:documented?.basic ?? basic,
                sim:documented?.sim === true, async:false};
        }

        const motor = (method, title, args = [], returnType, basic) =>
            call('motors', 'Motor', method, title, [motorPort, ...args], returnType, basic);
        const drive = (method, title, args = [], returnType, basic) =>
            call('drive', 'DriveBase', method, title, [...wheelPorts, ...args], returnType, basic);
        const sensor = (receiver, method, title, portArg, returnType, args = [], basic) =>
            call('sensors', receiver, method, title, [portArg, ...args], returnType, basic);
        const hub = (method, title, args = [], returnType, basic) =>
            call('hub', 'hub', method, title, args, returnType, basic);
        const display = (method, title, args = [], returnType, basic) =>
            call('display', 'hub', 'display.' + method, title, args, returnType, basic);
        const timer = (method, title, returnType) => call('time', 'timer', method, title, [], returnType);

        const commands = [
            motor('', 'Подключить мотор', [{name:'positive_direction', label:'положительное направление',
                type:'Direction', default:'Direction.CLOCKWISE', options:pybricksDirections},
                {name:'gears', label:'число зубьев шестерён', type:'List', default:'None'},
                flag('reset_angle', 'установить начальный угол', true)], 'Any'),
            motor('run', 'Вращать мотор', [speed]),
            motor('stop', 'Остановить мотор накатом'),
            motor('brake', 'Затормозить мотор'),
            motor('hold', 'Удерживать положение мотора'),
            motor('run_angle', 'Повернуть мотор на угол', [speed, number('rotation_angle', 'угол, °', 360), stop, wait]),
            motor('run_target', 'Повернуть мотор к заданному углу', [speed, number('target_angle', 'положение, °', 90), stop, wait]),
            motor('run_time', 'Вращать мотор заданное время', [speed, {...duration, name:'time'}, stop, wait]),
            motor('dc', 'Задать мощность мотора', [number('duty', 'мощность, %', 50)]),
            motor('angle', 'Прочитать энкодер мотора, °', [], 'Number'),
            motor('speed', 'Скорость мотора, град/с', [number('window', 'интервал измерения, мс', 100)], 'Number'),
            motor('reset_angle', 'Задать показание энкодера', [hue]),
            motor('done', 'Мотор завершил движение?', [], 'Boolean', false),
            motor('stalled', 'Мотор заблокирован?', [], 'Boolean', false),
            motor('load', 'Момент на валу, мН·м', [], 'Number', false),
            drive('', 'Подключить колёсную базу', [], 'Any'),
            drive('drive', 'Двигаться с поворотом', [number('speed', 'скорость, мм/с', 200),
                number('turn_rate', 'скорость поворота, град/с', 0)]),
            drive('straight', 'Проехать заданное расстояние', [number('distance', 'расстояние, мм', 500), stop, wait]),
            drive('turn', 'Повернуть на месте', [number('angle', 'угол поворота, °', 90), stop, wait]),
            drive('arc', 'Проехать по дуге', [number('radius', 'радиус, мм', 200),
                number('angle', 'угол дуги, ° (None для расстояния)', 90),
                number('distance', 'длина дуги, мм (None для угла)', 'None'), stop, wait], 'Void', false),
            drive('settings', 'Настроить скорость и ускорение', [number('straight_speed', 'скорость, мм/с', 200),
                number('straight_acceleration', 'ускорение, мм/с²', 300), number('turn_rate', 'поворот, град/с', 90),
                number('turn_acceleration', 'ускорение поворота, град/с²', 180)], 'Void', false),
            drive('stop', 'Остановить колёсную базу'),
            drive('brake', 'Затормозить колёсную базу', [], 'Void', false),
            drive('distance', 'Пройденное расстояние, мм', [], 'Number'),
            drive('angle', 'Угол поворота базы, °', [], 'Number'),
            drive('state', 'Показания колёсной базы', [], 'Any', false),
            drive('done', 'Колёсная база завершила движение?', [], 'Boolean', false),
            drive('reset', 'Сбросить показания колёсной базы', [number('distance', 'расстояние, мм', 0), hue], 'Void', false),
            drive('use_gyro', 'Управлять движением по гироскопу', [flag('use_gyro', 'включить', true)], 'Void', false),
            sensor('ColorSensor', '', 'Подключить датчик цвета', colorPort, 'Any'),
            sensor('UltrasonicSensor', '', 'Подключить датчик расстояния', distancePort, 'Any'),
            sensor('ForceSensor', '', 'Подключить датчик силы', forcePort, 'Any'),
            sensor('ColorSensor', 'reflection', 'Отражённый свет, %', colorPort, 'Number'),
            sensor('ColorSensor', 'color', 'Цвет поверхности', colorPort, 'Any', [surface]),
            sensor('ColorSensor', 'ambient', 'Внешняя освещённость, %', colorPort, 'Number', [], false),
            sensor('ColorSensor', 'hsv', 'Цвет, насыщенность и яркость', colorPort, 'Any', [surface], false),
            sensor('UltrasonicSensor', 'distance', 'Расстояние, мм', distancePort, 'Number'),
            sensor('UltrasonicSensor', 'presence', 'Присутствует другой ультразвуковой датчик?', distancePort, 'Boolean', [], false),
            sensor('ForceSensor', 'pressed', 'Датчик силы нажат?', forcePort, 'Boolean', [number('force', 'порог усилия, Н', 3)]),
            sensor('ForceSensor', 'force', 'Усилие датчика, Н', forcePort, 'Number'),
            sensor('ForceSensor', 'distance', 'Ход кнопки датчика силы, мм', forcePort, 'Number', [], false),
            sensor('ForceSensor', 'touched', 'Датчик силы задет?', forcePort, 'Boolean', [], false),
            hub('', 'Подключить хаб', [{name:'top_side', label:'верхняя сторона хаба', type:'Axis',
                default:'Axis.Z', options:pybricksAxes}, {name:'front_side', label:'передняя сторона хаба',
                type:'Axis', default:'Axis.X', options:pybricksAxes}], 'Any'),
            hub('buttons.pressed', 'Нажатые кнопки хаба', [], 'Any'),
            hub('imu.heading', 'Угол поворота хаба, °', [], 'Number'),
            hub('imu.reset_heading', 'Задать угол поворота хаба', [hue]),
            hub('imu.ready', 'Гироскоп готов?', [], 'Boolean', false),
            hub('imu.stationary', 'Хаб неподвижен?', [], 'Boolean', false),
            hub('imu.tilt', 'Углы наклона хаба', [], 'Any', false),
            hub('light.on', 'Задать цвет индикатора питания', [color]),
            hub('light.off', 'Выключить индикатор питания'),
            hub('battery.voltage', 'Напряжение аккумулятора, мВ', [], 'Number', false),
            hub('battery.current', 'Ток аккумулятора, мА', [], 'Number', false),
            call('time', null, 'wait', 'Подождать', [{...duration, name:'time'}]),
            timer('', 'Создать секундомер', 'Any'),
            timer('time', 'Время на секундомере, мс', 'Number'),
            timer('reset', 'Сбросить секундомер'),
            timer('pause', 'Приостановить секундомер'),
            timer('resume', 'Продолжить отсчёт секундомера')
        ];
        if (essential) {
            const matrixPort = port('B');
            commands.push(
                call('display', 'ColorLightMatrix', 'on', 'Зажечь матрицу 3×3',
                    [matrixPort, {...color, name:'colors'}]),
                call('display', 'ColorLightMatrix', 'off', 'Выключить матрицу 3×3', [matrixPort])
            );
        } else {
            commands.push(
                display('text', 'Показать бегущую строку', [string('text', 'текст', 'Hello'),
                    number('on', 'время показа символа, мс', 500), number('off', 'пауза между символами, мс', 50)]),
                display('number', 'Показать число', [number('number', 'число', 0)]),
                display('off', 'Очистить матрицу'),
                display('pixel', 'Задать яркость светодиода', pixel),
                display('icon', 'Показать значок на матрице', [{name:'icon', label:'значок', type:'Icon',
                    default:'Icon.CIRCLE', options:[['Icon.CIRCLE','Круг'],['Icon.HEART','Сердце']]}]),
                call('sound', 'hub', 'speaker.beep', 'Воспроизвести тон',
                    [number('frequency', 'частота, Гц', 440), {...duration, default:500}]),
                call('sound', 'hub', 'speaker.volume', 'Задать громкость звука', [number('volume', 'громкость, %', 75)])
            );
        }
        return commands;
    }

    function forProfile(profile, rawPybricks = bundledPybricks) {
        if (profile !== 'pybricks-prime' && profile !== 'pybricks-essential') profile = 'lego-prime';
        if (!Array.isArray(rawPybricks)) rawPybricks = bundledPybricks;
        const cached = catalogueByProfile.get(profile);
        if (cached?.raw === rawPybricks) return cached.catalog;
        const essential = profile === 'pybricks-essential';
        const reference = new Map(rawPybricks.map(command => [command.id, command]));
        const commands = (profile === 'lego-prime' ? legoCommands() : pybricksCommands(essential, reference)).map(command => {
            const group = essential && command.category === 'display' ? 'Цветная матрица 3×3' : categories.get(command.category);
            return {...command, group, category:diagramCategory[command.category] || command.category, icon:icons[command.category]};
        });
        const byId = Object.fromEntries(commands.map(command => [command.id, command]));
        const groups = [...new Map(commands.map(command => [command.category,{id:command.category,name:command.group}])).values()];
        const result = {commands, byId, categories:groups, ports:essential ? 'AB' : 'ABCDEF',
            hubClass:essential ? 'EssentialHub' : 'PrimeHub'};
        catalogueByProfile.set(profile, {raw:rawPybricks, catalog:result});
        return result;
    }

    return {forProfile};
});
