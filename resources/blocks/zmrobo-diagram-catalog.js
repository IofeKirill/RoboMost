(function (root, factory) {
    if (typeof module === 'object' && module.exports) {
        require('./zmrobo-catalog.js');
        module.exports = factory(root.ZM_CATALOG, root.RC_REFERENCE);
    } else root.RoboMostZmDiagramCatalog = factory(root.ZM_CATALOG, root.RC_REFERENCE);
})(globalThis, function (raw, reference) {
    'use strict';

    const groups = {
        'Контроллер': 'brick', 'Моторы': 'motors', 'Колёсная база': 'drive',
        'Сервоприводы': 'servo', 'Датчики': 'sensors', 'Дополнительные датчики': 'extraSensors',
        'ИИ-камера': 'camera', 'Экран': 'screen', 'Матричный экран': 'matrix', 'Звуки': 'sound',
        'Bluetooth': 'bluetooth', 'Радиосвязь': 'radio', 'IoT': 'iot',
        'Исполнительные устройства': 'actuator'
    };
    const wait = 'rcu.SetWaitForTime';
    const builtInWaits = new Set([
        'rcu.WaitLeftButtonPressed', 'rcu.WaitRightButtonPressed',
        'rcu.WaitLeftButtonReleased', 'rcu.WaitRightButtonReleased'
    ]);
    const portSymbols = {motor:'M', sensor:'P'};
    const catalogues = new Map();

    const basics = new Set([
        wait, 'motor.SetMotor', 'motor.SetMotorConstSpeed', 'motor.SetMotorStop', 'motor.SetMotorAngle',
        'motor.GetMotorCode', 'motor.SetMotorCode', 'move.SetMoveInitialize', 'move.SetMoveSpeed', 'move.SetMoveStop',
        'sensor.GetLightSensor', 'sensor.GetColorSensor', 'sensor.GetTouch', 'sensor.GetUltrasound',
        'rcu.GetLeftButton', 'rcu.GetRightButton', 'rcu.GetData', 'rcu.SetData', 'rcu.SetLCDClear',
        'rcu.SetDisplayString', 'rcu.SetInBeep', 'aicam.SetAICamCmd', 'aicam.GetAICam'
    ]);
    const primaryIcons = {
        [wait]:'Wait', 'motor.SetMotor':'SetMotorPower', 'motor.SetMotorConstSpeed':'SetMotorSpeed',
        'motor.SetMotorAngle':'SetMotorDegrees', 'motor.SetMotorAngleDelay':'SetMotorTarget',
        'motor.SetMotorDirection':'SetMotorReversed', 'motor.SetMotorSecond':'SetMotorTime',
        'motor.GetMotorCode':'GetMotorEncoder', 'motor.SetMotorCode':'ResetMotorEncoder', 'motor.SetMotorStop':'StopMotor',
        'move.SetMoveInitialize':'SetMotorSync', 'move.SetMoveSpeed':'SetMotorSyncTime', 'move.SetMoveStop':'StopAllMotors',
        'sensor.GetLightSensor':'GetColorReflected', 'sensor.GetColorSensor':'GetColor',
        'sensor.GetUltrasound':'GetUltrasonicDistance', 'sensor.GetTouch':'GetTouch',
        'rcu.SetLCDClear':'ClearScreen', 'rcu.SetDisplayString':'ScreenText',
        'rcu.GetLeftButton':'ButtonPressed', 'rcu.GetRightButton':'WaitForButtonRelease',
        'rcu.GetData':'GetSensorValue', 'rcu.SetData':'SetSensorMode', 'rcu.SetInBeep':'PlayTone'
    };
    const groupIcons = {
        brick:'GetScreenSize', motors:'SetMotorPower', drive:'SetMotorSync', servo:'SetMotorTarget',
        sensors:'GetSensorValue', extraSensors:'GetSensorValues', camera:'GetIRBeacon',
        screen:'ScreenText', matrix:'DrawImage', sound:'PlayTone', bluetooth:'WaitForRobot', radio:'GetIRRemote',
        iot:'GetIRRemoteAdvanced', actuator:'SetMotorDegrees', time:'Wait'
    };

    function portLimit(controller, kind) {
        if (kind === 'motor') return controller === 'E7' ? 8 : 4;
        return controller === 'M6' ? 5 : 8;
    }

    function normaliseArgument(command, argument, index, signature, controller) {
        const referenceName = signature?.order[index];
        const metadata = signature?.args.find(arg => arg.name === referenceName);
        const portMatch = metadata?.options?.length && metadata.options.every(([label, value]) => /^[MP][1-8]$/.test(label) && Number(label.slice(1)) === value);
        const module = command.id.split('.')[0];
        const hasPort = argument.label.startsWith('порт') && /^(motor|sensor|trace|aicam|display|actuator|servo|iot|rf)$/.test(module);
        const kind = portMatch ? (metadata.options[0][0][0] === portSymbols.motor ? 'motor' : 'sensor') :
            hasPort ? (module === 'motor' ? 'motor' : 'sensor') : null;
        const type = kind === 'motor' ? 'MotorPort' : kind === 'sensor' ? 'SensorPort' :
            (typeof argument.value === 'string' ? 'String' : typeof argument.value === 'boolean' ? 'Boolean' : 'Number');
        const unit = command.id === wait ? 'seconds' : undefined;
        const controllerOptions = metadata?.controllerOptions?.[controller];
        const options = (controllerOptions ?? metadata?.options)?.filter(([,value])=>!kind || value <= portLimit(controller,kind))
            .map(([label,value])=>[String(typeof value === 'string' && !kind ? JSON.stringify(value) : value),label]);
        return { name:unit ? 'milliseconds' : (typeof referenceName === 'string' ? referenceName : 'arg'+(index+1)),
            label:argument.label, default:controllerOptions?.[0]?.[1] ?? argument.value, type, unit,
            ...(options?.length ? {options, restrictPorts:!!portMatch && kind === 'sensor' &&
                options.length < portLimit(controller, kind)} : {}) };
    }

    function forController(controller) {
        if (catalogues.has(controller)) return catalogues.get(controller);
        const commands = [];
        for (const command of raw.filter(command=>command.sets[controller])) {
            const signatures = reference.blocks.filter(block => block.call === command.id &&
                !block.requiresOriginalCode && (!block.controllers || block.controllers.includes(controller)) &&
                block.order?.length === command.args.length);
            const signature = signatures.find(block=>block.order.every(argument=>typeof argument==='string')) || signatures[0];
            const group = command.id === wait || builtInWaits.has(command.id) ? 'Ожидание и время' : command.sets[controller];
            const category = group === 'Ожидание и время' ? 'time' : groups[group] || 'brick';
            const type = signature?.compare ? null : signature?.output;
            const returnType = {number:'Number', string:'String', boolean:'Boolean'}[type] ||
                (command.output ? 'Any' : 'Void');
            const buttonWait = controller === 'E7' && command.e7ButtonWait;
            const args = command.args.map((argument,index)=>normaliseArgument(command,argument,index,signature,controller));
            const chassis = controller === 'E6' && command.id === 'move.SetMoveInitialize';
            if (chassis) {
                const profile = reference.blocks.find(b => b.id === 'rc_drive_encoder_pulses').args.find(a => a.name === 'PULSES');
                for (let port = 1; port <= 4; port++) {
                    args.push({name:'encoderM' + port, editorOnly:true, label:'M' + port, default:0, type:'Number',
                        options:[['0','Не менять настройки'], ...profile.options.map(([label,value]) => [String(value),label])]});
                }
            }
            commands.push({ id:command.id, title:command.label, function:command.name, group, category,
                description:buttonWait ? command.label : command.description + (chassis ? ' Укажи тип мотора отдельно для каждого порта. Порты с выбором «Не менять настройки» сохранят свои параметры.' : ''),
                args, ...(chassis ? {example:command.e6Example} : {}),
                returnType, sim:command.sim || Boolean(buttonWait), sim3d:command.sim3d, basic:basics.has(command.id),
                ...(buttonWait ? {buttonWait} : {}),
                icon:primaryIcons[command.id] || groupIcons[category] });
        }
        for (const [id,title,returnType] of [
            ['startTask','Запустить задачу','Void'], ['stopTask','Остановить задачу','Void'],
            ['waitTask','Дождаться задачи','Void'], ['taskRunning','Задача выполняется?','Boolean']
        ]) {
            commands.push({id,title,function:id,group:'Задачи',category:'tasks',description:title,
                args:[{name:'task',label:'Задача',type:'Function',default:''}],returnType,sim:true,sim3d:true});
        }
        const byId = Object.fromEntries(commands.map(command=>[command.id,command]));
        const categories = [...new Map(commands.map(command=>[command.category,{ id:command.category, name:command.group }])).values()];
        const catalog = {commands, byId, categories};
        catalogues.set(controller,catalog);
        return catalog;
    }

    return {forController, portLimit};
});
