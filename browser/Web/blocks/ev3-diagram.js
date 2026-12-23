(() => {
    'use strict';

    const $ = id => document.getElementById(id);
    const ev3Catalog = globalThis.RoboMostCatalog;
    const zmCatalog = globalThis.RoboMostZmDiagramCatalog;
    const spikeCatalog = globalThis.RoboMostSpikeDiagramCatalog;
    const bridge = globalThis.RoboMostNative;
    $('diagramToolbar').hidden = bridge.embedded;
    const canvasType = globalThis.Ev3DiagramCanvas;
    const generator = globalThis.RoboMostDiagramGenerator;
    const icons = globalThis.RoboMostDiagramIcons;
    const commandReference = globalThis.RoboMostDiagramReference;
    const subprograms = globalThis.RoboMostDiagramSubprograms;
    const copy = object => JSON.parse(JSON.stringify(object));
    const newId = () => globalThis.crypto?.randomUUID?.() || Math.random().toString(36).slice(2);
    const storageKey = 'robomost-ev3-diagram';
    const commandMime = 'application/x-robomost-diagram-command';
    const isSaveShortcut = event => (event.ctrlKey || event.metaKey) && !event.altKey && !event.isComposing &&
        (event.code === 'KeyS' || event.key.toLowerCase() === 's');
    const blockColor = category => `var(--diagram-block-${category}, var(--diagram-block-algorithm))`;
    const kinds = {
        start:{title:'Начало',icon:'▶\uFE0E'}, end:{title:'Конец',icon:'■'},
        text:{title:'Текстовый блок',icon:'</>',fields:{text:''}},
        if:{title:'Условие',icon:'if',fields:{condition:'true'}},
        while:{title:'Цикл с условием',icon:'while',fields:{condition:'true'}},
        repeat:{title:'Цикл со счётчиком',icon:'for',fields:{count:'3'},legacy:true},
        for:{title:'Цикл со счётчиком',icon:'for',fields:{counter:'i',start:'0',end:'3',step:'1'}},
        switch:{title:'Выбор',icon:'⋮',fields:{value:'0',cases:['0','1']}},
        merge:{title:'Конец условия',icon:'↳',legacy:true},
        endIf:{title:'Конец условия',icon:'↳'},
        parallel:{title:'Параллельные задачи',icon:'⇉',category:'tasks',fields:{branches:2}},
        joinTasks:{title:'Слияние задач',icon:'⇢',category:'tasks'},
        waitUntil:{title:'Подождать',icon:'…',category:'time',legacy:true},
        timerReset:{title:'Сбросить таймер',icon:'↻',category:'time',fields:{}},
        timerRead:{title:'Прочитать таймер',icon:'⏱',category:'time',fields:{result:'elapsed'}},
        comment:{title:'Комментарий',icon:'//',fields:{text:''}},
        return:{title:'Вернуть значение',icon:'↩\uFE0E',fields:{value:''}},
    };
    const ev3WaitPresets = {
        reflected:{title:'Отражённый свет',fn:'GetColorReflected',type:'color',port:'S1',operator:'<',target:'50',unit:'%'},
        distance:{title:'Расстояние',fn:'GetUltrasonicDistance',type:'ultrasonic',port:'S1',operator:'<',target:'30',unit:'см'},
        touch:{title:'Касание',fn:'GetTouch',type:'touch',port:'S1',operator:'==',target:'true',unit:''},
        encoder:{title:'Энкодер',fn:'GetMotorEncoder',type:'motor',port:'B',operator:'>=',target:'360',unit:'°'},
        gyro:{title:'Угол гироскопа',fn:'GetGyroAngle',type:'gyro',port:'S1',operator:'>=',target:'90',unit:'°'},
        color:{title:'Цвет',fn:'GetColor',type:'color',port:'S1',operator:'==',target:'RedColor',unit:''}
    };
    const ev3WaitCommands={time:'Wait',motorStopped:'WaitUntilMotorStop',buttonDown:'WaitForButtonPress',
        buttonUp:'WaitForButtonRelease',robot:'WaitForRobot'};
    const ev3WaitLabels=[['motorStopped','Остановка мотора'],['buttonDown','Нажатие кнопки'],
        ['buttonUp','Отпускание кнопки'],['robot','Подключение робота']];
    const zmWaitPresets = {
        reflected:{title:'Освещённость',fn:'sensor.GetLightSensor',type:'light',port:'1',operator:'<',target:'1000',unit:''},
        distance:{title:'Расстояние',fn:'sensor.GetUltrasound',type:'sonar',port:'1',operator:'<',target:'30',unit:'см'},
        touch:{title:'Касание',fn:'sensor.GetTouch',type:'touch',port:'1',operator:'==',target:'1',unit:''},
        encoder:{title:'Энкодер',fn:'motor.GetMotorCode',type:'motor',port:'1',operator:'>=',target:'360',unit:'°'}
    };
    const zmWaitCommands={time:'rcu.SetWaitForTime',leftDown:'rcu.WaitLeftButtonPressed',rightDown:'rcu.WaitRightButtonPressed',
        leftUp:'rcu.WaitLeftButtonReleased',rightUp:'rcu.WaitRightButtonReleased'};
    const makeWaitProfile = (presets,commands,labels) => ({presets,commands,
        modes:new Map(Object.entries(commands).map(([mode,id])=>[id,mode])),
        options:[['time','По времени'],['condition','По условию'],...Object.entries(presets).map(([id,value])=>[id,value.title]),...labels]});
    const ev3Wait = makeWaitProfile(ev3WaitPresets,ev3WaitCommands,ev3WaitLabels);
    const zmWait = makeWaitProfile(zmWaitPresets,zmWaitCommands,[['leftDown','Нажатие левой кнопки'],
        ['rightDown','Нажатие правой кнопки'],['leftUp','Отпускание левой кнопки'],['rightUp','Отпускание правой кнопки']]);
    const basicFlow=new Set(['start','end','text','if','endIf','while','for','comment','timerReset','timerRead']);
    const basicCommands=new Set([
        'SetMotorSpeed','SetMotorPower','SetMotorDegrees','StopMotor','StopAllMotors','GetMotorEncoder','ResetMotorEncoder',
        'GetColorReflected','GetColor','GetUltrasonicDistance','GetTouch','GetGyroAngle','ResetGyro',
        'Wait','ButtonPressed','SetLED','ScreenTextLine','ClearScreen','PlayTone','StopSound'
    ]);
    const types = [
        ['Void','Без результата'],['Number','Число'],['Boolean','Логическое'],['String','Текст'],
        ['Array:Number','Массив чисел'],['Array:Boolean','Массив логических'],['Array:String','Массив строк']
    ];
    const comparison = ['<','<=','==','!=','>=','>'].map(op => [op,op]);
    const namedTaskCommands = new Set(['startTask','stopTask','waitTask','taskRunning']);
    const sensorTitles = {
        color:'Цвет EV3',ultrasonic:'Ультразвук EV3',gyro:'Гироскоп EV3',touch:'Касание EV3',
        ir:'Инфракрасный EV3',nxt_color:'Цвет NXT',nxt_light:'Освещённость NXT',
        nxt_touch:'Касание NXT',nxt_ultrasonic:'Ультразвук NXT',nxt_sound:'Звук NXT',
        compass:'Компас',irseeker:'ИК-сикер',i2c:'I²C',nxt_i2c:'I²C NXT',energy:'Измеритель энергии',
        none:'Не подключён'
    };
    const spikeSensorTitles = {
        color:'Цвет SPIKE', ultrasonic:'Расстояние SPIKE', touch:'Датчик силы SPIKE', none:'Не подключён'
    };
    const zmSensorTitles = {
        light:'Датчик света',color:'Датчик цвета',line:'Модуль линии',led:'Светодиод',touch:'Касание',
        sonar:'Ультразвук',laser:'Лазерный датчик',ir:'ИК-датчик расстояния',eye:'Умный глаз',gyro:'Гироскоп',
        sound:'Звук',nfc:'NFC',rf:'Радиосвязь',iot:'IoT',ai_camera:'ИИ-камера',camera:'ИИ-камера',none:'Не подключён'
    };
    const modeTitles = {
        reflected:'Отражённый свет',ambient:'Внешнее освещение',color:'Номер цвета',
        reflectedRaw:'Сырое отражение',rgbRaw:'Сырые RGB',rgb:'RGB',red:'Красная подсветка',
        green:'Зелёная подсветка',blue:'Синяя подсветка',distanceCm:'Расстояние, см',
        distanceInches:'Расстояние, дюймы',singleCm:'Одно измерение, см',singleInches:'Одно измерение, дюймы',
        listen:'Прослушивание',angle:'Угол',rate:'Угловая скорость',angleAndRate:'Угол и скорость',
        touch:'Нажатие',bump:'Счётчик нажатий',proximity:'Приближение',seeker:'Маяк',
        remote:'Пульт',remoteAdvanced:'Пульт — расширенный',heading:'Направление',ac:'AC',dc:'DC'
    };
    const enumOptions = {
        BrickButton:[['Up','Вверх'],['Enter','Ввод'],['Down','Вниз'],['Right','Вправо'],['Left','Влево'],['Back','Назад']],
        LEDColor:[['Off','Выкл.'],['Green','Зелёный'],['Red','Красный'],['Orange','Оранжевый'],
            ['GreenFlash','Мигает зелёным'],['RedFlash','Мигает красным'],['OrangeFlash','Мигает оранжевым'],
            ['GreenPulse','Пульсирует зелёным'],['RedPulse','Пульсирует красным'],['OrangePulse','Пульсирует оранжевым']],
        ColorSensorMode:[['Reflected','Отражённый свет'],['Ambient','Внешнее освещение'],['Color','Номер цвета'],
            ['ReflectedRaw','Сырое отражение'],['RGBRaw','Сырые RGB']].map(([value,label])=>['ColorSensorMode::'+value,label]),
        ScreenFont:[['Normal','Обычный'],['Small','Мелкий'],['Large','Крупный'],['Tiny','Очень мелкий']]
            .map(([value,label])=>['ScreenFont::'+value,label]),
        ScreenIcon:[['Info','Информация'],['Warning','Предупреждение'],['Error','Ошибка'],['Check','Галочка'],
            ['Cross','Крестик'],['Up','Вверх'],['Down','Вниз'],['Left','Влево'],['Right','Вправо'],
            ['Question','Вопрос'],['Heart','Сердце'],['Robot','Робот']].map(([value,label])=>['ScreenIcon::'+value,label]),
        Color:[['NoColor','Без цвета'],['Black','Чёрный'],['Blue','Синий'],['GreenColor','Зелёный'],
            ['Yellow','Жёлтый'],['RedColor','Красный'],['White','Белый'],['Brown','Коричневый']]
    };
    function newGraph(prefix) {
        return {
            nodes:[
                {id:prefix+'-start',kind:'start',x:96,y:120,fields:{}},
                {id:prefix+'-end',kind:'end',x:288,y:120,fields:{}}
            ],
            edges:[{id:prefix+'-entry',from:prefix+'-start',to:prefix+'-end',output:'next'}]
        };
    }
    // Optional controller modules are absent in a partial installation.
    // The shared editor first constructs an EV3 document, even for SPIKE.
    const isVexController = id => id === 'IQ1' || id === 'IQ2';
    function emptyProject(controller='EV3', spikeProfile='lego-prime') {
        const zm=['E6','M6','E7'].includes(controller);
        const spike=controller==='SPIKE', vex=isVexController(controller);
        return {
            format:'robomost-diagram',version:1,platform:zm?'zmrobo':vex?'vex':'ev3',controller:zm||spike||vex?controller:'EV3',language:zm||spike?'python':'cpp',
            ...(spike ? {spikeProfile} : {}),
            main:{id:'main',...newGraph('main')},functions:[],tasks:[]
        };
    }
    let project = emptyProject(), active = 'main', robot = {}, selected = null, editingDefinition = null;
    let ready = !bridge.embedded, revision = '0', busy = false, timer = null, frame = null;
    let scene3D = new URLSearchParams(location.search).get('scene') === '3d';
    let result = {code:'',errors:[],warnings:[],sourceMap:[]}, statusText = '', selectionPanel = 'properties';
    let renderedCode = null;
    const ev3Preview = RoboMostEv3CodeLanguage($('ev3CodeLanguage'), $('code'), message=>bridge.send(message),
        ()=>{publish();updateCodeToggle();});
    const e6Preview = RoboMostE6CodeLanguage($('e6CodeLanguage'), $('code'), message=>bridge.send(message), language=>{
        project.codeLanguage=language;
        publish();updateCodeToggle();
    });
    let definitionKind = 'function';
    let showAll = false, inlineEditor = null;
    let undoStack = [], redoStack = [];
    let clipboard = null;
    // The browser iframe has no Qt clipboard bridge. Keep copied nodes in this project.
    const hostClipboard = bridge.embedded && window.parent === window;
    let paletteMenuAnchor = null;
    let subprogramExportAction = '';
    const groupState = new Map();
    let view = {showGrid:true,snapToGrid:true,showLabels:true};

    const isZm = () => project.platform==='zmrobo';
    const isSpike = () => project.controller==='SPIKE';
    const isVex = () => isVexController(project.controller);
    const isPython = () => project.language==='python' || (project.controller==='IQ2' && project.codeLanguage==='python');
    const vexLanguage = $('vexCodeLanguage');
    function syncVexLanguage() {
        vexLanguage.hidden=project.controller!=='IQ2';
        if (!isVex()) return;
        if (!globalThis.RoboMostVexCode || !globalThis.RoboMostVexDiagram) {
            const lang = new URLSearchParams(location.search).get('robomostLanguage');
            const missing = {en:'Install VEX IQ to open this diagram.',
                be:'Каб адкрыць гэту блок-схему, усталюйце VEX IQ.',
                kk:'Бұл блок-схеманы ашу үшін VEX IQ орнатыңыз.',
                'zh-Hans':'请安装 VEX IQ 组件以打开此流程图。'};
            throw Error(missing[lang] || 'Для этой блок-схемы установите компонент VEX IQ.');
        }
        vexLanguage.value=RoboMostVexCode.languageFor(project.controller,project.codeLanguage);
        const language=isPython()?'Python':'C++';
        $('codeLanguage').textContent=language;
        $('exportDiagramCode').textContent='Экспорт '+language+'…';
        $('exportDiagramCode').dataset.action=isPython()?'exportPython':'exportCpp';
    }
    vexLanguage.addEventListener('change',()=>{
        if (project.controller!=='IQ2') return;
        project.codeLanguage=vexLanguage.value;
        syncVexLanguage();
        refresh();
        updateCodeToggle();
        publish();
    });
    const commandCatalog = () => isVex() ? RoboMostVexDiagram.catalogue(project.controller,isPython()?'python':'cpp') : isSpike() ? spikeCatalog.forProfile(project.spikeProfile,robot.spikeCommands)
        : isZm() ? zmCatalog.forController(project.controller) : ev3Catalog;
    const spikeWait = {
        'lego-prime':makeWaitProfile({}, {time:'runloop.sleep_ms'}, []),
        pybricks:makeWaitProfile({}, {time:'pybricks.wait'}, [])
    };
    const waitProfile = () => isVex() ? makeWaitProfile({}, {time:'vex.wait'}, []) : isSpike() ? spikeWait[project.spikeProfile] || spikeWait.pybricks : isZm() ? zmWait : ev3Wait;

    const definitions = () => [...project.functions,...project.tasks];
    const getGraph = id => id === 'main' ? project.main : definitions().find(graph=>graph.id===id);
    const graph = () => getGraph(active) || project.main;
    const diagramId = graph => graph === project.main ? 'main' : graph.id;
    const definitionFor = id => project.functions.find(item=>item.id===id);
    const nodeById = (id,target=graph()) => target.nodes.find(node=>node.id===id);
    const edgeById = (id,target=graph()) => target.edges.find(edge=>edge.id===id);
    const activeItem = () => selected?.type === 'node' ? nodeById(selected.id)
        : ['edge','bend'].includes(selected?.type) ? edgeById(selected.id) : null;
    const button = (text, action, cls='') => {
        const element = document.createElement('button');
        element.type = 'button';
        element.textContent = text;
        if (cls) element.className = cls;
        element.addEventListener('click', action);
        return element;
    };
    const notice = text => {
        const element = document.createElement('p');
        element.className = 'inspector-info';
        element.textContent = text;
        return element;
    };
    function titleOf(node) {
        if (!node) return 'Блок';
        if (isWaitNode(node)) return 'Подождать';
        if (node.kind === 'command') return commandCatalog().byId[node.fields.commandId]?.title || node.fields.commandId || 'Команда';
        if (node.kind === 'call') return definitionFor(node.fields.functionId)?.name || 'Подпрограмма';
        const target = definitions().find(item=>item.id===active);
        if (node.kind === 'return' && target?.returnType === 'Void') return 'Выйти из подпрограммы';
        return kinds[node.kind]?.title || 'Блок';
    }
    function nodeStyle(node) {
        if (isWaitNode(node)) {
            const mode=waitMode(node);
            const description=waitProfile().options.find(([id])=>id===mode)?.[1];
            return {color:blockColor('time'),icon:icons.wait(mode),description};
        }
        if (node.kind === 'command') {
            const command=commandCatalog().byId[node.fields.commandId];
            return {color:blockColor(command?.category || 'algorithm'),icon:icons.command(command?.icon || node.fields.commandId || '')};
        }
        if (node.kind === 'call') return {color:'#8245c2',icon:'data:image/svg+xml,'+encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 40"><path fill="none" stroke="white" stroke-width="2.7" stroke-linejoin="round" d="M3 8h34v24H3z M9 8v24M31 8v24 M13 20h13m-6-6 6 6-6 6"/></svg>')};
        const data = kinds[node.kind];
        const icon = icons.flow(node.kind);
        return {color:blockColor(data?.category || 'algorithm'),icon:icon || data?.icon || '?'};
    }
    function outputOptions(node) {
        if (node.kind === 'if') return [['yes','Истина'],['no','Ложь']];
        if (node.kind === 'while' || node.kind === 'repeat' || node.kind === 'for') return [['body','Цикл'],['exit','Выход из цикла']];
        if (node.kind === 'parallel') return Array.from({length:Math.max(2,Math.min(8,Number(node.fields.branches)||2))},(_,index)=>['task:'+index,'Ветка '+(index+1)]);
        if (node.kind === 'switch')
            return [...(node.fields.cases || []).map((value,i)=>['case:'+i,value || 'Вариант '+(i+1)]),['default','Иначе']];
        if (node.kind === 'end' || node.kind === 'return') return [];
        return [['next','']];
    }
    function argDefault(meta) {
        if (meta.name === 'milliseconds' && meta.unit === 'seconds') return String(Number(meta.default) * 1000);
        if (meta.type === 'RGB') return 'RGB(' + meta.default.join(', ') + ')';
        if (meta.type === 'String' || meta.type === 'Identifier') return JSON.stringify(meta.default);
        if (meta.type === 'Task' || meta.type === 'Function') return '';
        return String(meta.default ?? '');
    }
    function initialCommandArgs(command) {
        if (!isSpike() && !isVex() && command.id === waitProfile().commands.time) return ['1'];
        return command.args.map((arg,index)=>namedTaskCommands.has(command.id)&&index===0?'':argDefault(arg));
    }
    function argTitle(meta,timeUnit) {
        return meta.unit === 'seconds' && timeUnit!=='seconds' ? meta.label.replace(/,\s*с$/, ', мс') : meta.label;
    }
    const portTypes=new Set(['MotorPort','SensorPort','Port']);
    const shortArguments={
        ScreenText:['text'], ScreenTextLine:['text','line'], ScreenCenteredTextLine:['text','line'],
        ScreenInverseText:['text'], ScreenBigTextLine:['text','line'], ScreenCenteredBigTextLine:['text','line'],
        ScreenInverseTextLine:['text','line'], DrawImage:['file'], DrawIcon:['icon'],
        PlayTone:['frequency','duration','milliseconds'], PlayImmediateTone:['frequency','duration','milliseconds'],
        QueueTone:['frequency','duration','milliseconds']
    };

    function keyProperty(fields,key,label,config={}) {
        return {key,label,value:fields[key] ?? '',set(value){fields[key]=value;},...config};
    }
    function resultProperty(fields,label='Записать результат в') {
        return keyProperty(fields,'result',label,{placeholder:'Имя переменной',inline:true,format:value=>'→ '+value});
    }
    function commandProperties(node) {
        const {fields}=node, command=commandCatalog().byId[fields.commandId];
        if (!command) return [];
        if(command.id==='rcu.SetDisplayString'){
          const mode=fields.displayMode||'expression';
          const arg=(i,label,fallback,inline=false)=>({key:'arg:'+i,label,value:fields.args?.[i]??fallback,inline,
            set(v){(fields.args||=['1','','0xFFE0','0x0000'])[i]=v}});
          const rows=[arg(0,'Строка','1',true),
            keyProperty(fields,'displayMode','Вывод',{value:mode,options:[['text','Текст'],['variable','Переменная'],['combined','Текст и переменная'],['expression','Выражение']],refresh:true})];
          if(mode!=='variable')rows.push(arg(1,mode==='expression'?'Выражение':'Текст','',true));
          if(['variable','combined'].includes(mode))rows.push(keyProperty(fields,'displayVar','Переменная',{inline:true}));
          if(mode==='combined')rows.push(keyProperty(fields,'suffix','Текст после значения',{value:fields.suffix??'   '}));
          return [...rows,arg(2,'Цвет текста · 0xFFFF','0xFFE0'),arg(3,'Цвет фона · 0x0000','0x0000')];
        }
        const data=command.args.map((argument,index)=>{
            const port=portTypes.has(argument.type);
            const fallback=argDefault(argument);
            const motorPorts=!isPython() && argument.motorPorts;
            const label=motorPorts ? 'Порты' : argTitle(argument,fields.timeUnit);
            const value=fields.args?.[index] ?? fallback;
            return {
                key:'arg:'+index,label,value:motorPorts ? ev3Catalog.parseMotorPorts(value)?.join(', ') ?? value : value,
                placeholder:motorPorts ? 'B, C' : '',
                set(value){(fields.args ||= command.args.map(argDefault))[index]=value;},
                options:argumentOptions(argument,fields.commandId,index),
                position:port?'top':'bottom',inline:port,name:argument.name,type:argument.type,
                motorProfile:command.id==='move.SetMoveInitialize' && argument.editorOnly,
                format:value=>formatArgument(value,argument,fields.timeUnit)
            };
        });
        if (command.returnType!=='Void') data.push(resultProperty(fields));
        const short=shortArguments[command.id];
        const main=data.filter(item=>!item.inline && !item.motorProfile && (short ? short.includes(item.name) :
            item.type!=='Boolean' || command.args.length===1 || command.id==='SetMotorReversed' || command.id==='SetMotorBrakeMode'));
        for (const item of main.slice(0,command.returnType==='Void'?2:1)) item.inline=true;
        return data;
    }
    function formatArgument(value,argument,timeUnit) {
        if (!value) return '';
        if (!isPython() && argument.motorPorts) {
            return ev3Catalog.parseMotorPorts(value)?.join(', ') ?? value;
        }
        if (isSpike() && argument.type==='Port') return value.split('.').at(-1);
        if (portTypes.has(argument.type)) return isZm() && /^\d+$/.test(value)
            ? (argument.type==='MotorPort'?'M':'P')+value : value;
        if (argument.type==='Boolean') return value==='true'?'Да':value==='false'?'Нет':value;
        const label=argTitle(argument,timeUnit);
        const parts=label.match(/,\s*([^,]+)$/u);
        if (parts) return value+(parts[1]==='°'?'':' ')+parts[1];
        return value;
    }
    function isWaitNode(node) {
        return node.kind==='waitUntil' || (node.kind==='command' && waitProfile().modes.has(node.fields.commandId));
    }
    function waitMode(node) {
        const {modes,presets}=waitProfile();
        return node.kind==='command'?modes.get(node.fields.commandId):presets[node.fields.preset]?node.fields.preset:'condition';
    }
    function setWaitMode(node,mode) {
        if (waitMode(node)===mode) return;
        const {waitSettings={},...previous}=node.fields;
        const settings={...waitSettings,[waitMode(node)]:previous};
        const {presets,commands}=waitProfile();
        const preset=presets[mode];
        const command=commandCatalog().byId[commands[mode]];
        node.kind=command?'command':'waitUntil';
        const fallback=command?{commandId:command.id,args:initialCommandArgs(command)}:
            preset?{preset:mode,port:preset.port,operator:preset.operator,target:preset.target}:{condition:'true'};
        node.fields={...(settings[mode] || fallback),waitSettings:settings};
        if (preset) updateWait(node.fields);
    }
    function waitProperties(node) {
        const {presets,options}=waitProfile();
        const fields=node.fields, mode=waitMode(node), preset=presets[mode];
        const modeField={key:'mode',label:'Режим',value:mode,options,refresh:true,set(value){setWaitMode(node,value);}};
        if (node.kind==='command') return [modeField,...commandProperties(node)];
        if (!preset) return [modeField,keyProperty(fields,'condition','Условие',{inline:true})];
        return [
            modeField,
            {key:'port',label:'Порт',value:fields.port,position:'top',inline:true,
                options:portOptions(preset.type==='motor'?'MotorPort':'SensorPort'),
                set(value){fields.port=value;updateWait(fields);}},
            {key:'operator',label:'Сравнение',value:fields.operator,options:comparison,inline:true,
                set(value){fields.operator=value;updateWait(fields);}},
            {key:'target',label:preset.unit?'Порог, '+preset.unit:'Значение',
                value:fields.target,inline:true,
                options:mode==='color'?enumOptions.Color:mode==='touch'?(isZm()?[['1','Нажат'],['0','Отпущен']]:[['true','Нажат'],['false','Отпущен']]):null,
                format:value=>value+(preset.unit?(preset.unit==='°'?'':' ')+preset.unit:''),
                set(value){fields.target=value;updateWait(fields);}}
        ];
    }
    function callProperties(node) {
        const fields=node.fields, fn=definitionFor(fields.functionId);
        if (!fn) return [];
        const data=fn.parameters.map((parameter,index)=>({
            key:'arg:'+index,label:parameter.name,value:fields.args?.[index] ?? '',
            set(value){(fields.args ||= [])[index]=value;},inline:index<2
        }));
        if (fn.returnType && fn.returnType!=='Void') data.push({...resultProperty(fields),position:'top'});
        return data;
    }
    function propertiesFor(node) {
        const fields=node.fields;
        if (isWaitNode(node)) return waitProperties(node);
        if (node.kind==='command') return commandProperties(node);
        if (node.kind==='call') return callProperties(node);
        switch (node.kind) {
            case 'text': {
                const nativeLabel=isPython()?'Код Python':'Код C++';
                const native=fields.mode==='native';
                return [
                    keyProperty(fields,'mode','Тип кода',{value:native?'native':'',refresh:true,
                        options:[['','Команды и формулы'],['native',nativeLabel]]}),
                    keyProperty(fields,'text',native?nativeLabel:'Команды и формулы',{area:true,indent:true,inline:true,
                        codeLanguage:isPython()?'python':'cpp',
                        placeholder:native?(isPython()?'for i in range(3):\n    print(i)':'for (int i = 0; i < 3; ++i) {\n    Wait(100);\n}')
                            :'speed = 70\nx[5] = {1, 4, 2, 3, 0}'})
                ];
            }
            case 'comment': return [keyProperty(fields,'text','Комментарий',{area:true,inline:true})];
            case 'if': case 'while': return [keyProperty(fields,'condition','Условие',{inline:true})];
            case 'repeat': return [keyProperty(fields,'count','Число повторов',{inline:true})];
            case 'for': return [
                keyProperty(fields,'counter','Счётчик',{inline:true}),keyProperty(fields,'start','От',{inline:true,format:value=>'от '+value}),
                keyProperty(fields,'end','До (не включая)',{inline:true,format:value=>'до '+value}),keyProperty(fields,'step','Шаг')
            ];
            case 'parallel': return [{
                key:'branches',label:'Число веток',value:fields.branches || 2,inline:true,format:value=>'Веток: '+value,
                set(value){fields.branches=Number(value);},options:Array.from({length:7},(_,index)=>[String(index+2),String(index+2)])
            }];
            case 'timerRead': return [resultProperty(fields,'Записать миллисекунды в')];
            case 'switch': return [keyProperty(fields,'value','Значение',{inline:true}),{
                key:'cases',label:'Варианты, по одному в строке',value:(fields.cases || []).join('\n'),area:true,
                set(value){fields.cases=value.split('\n').map(item=>item.trim());}
            }];
            case 'return': return graph()?.returnType==='Void'?[]:[keyProperty(fields,'value','Вернуть',{inline:true})];
            default: return [];
        }
    }
    function parametersLabel(node) {
        if (node.kind === 'text')
            return [{key:'text',text:node.fields.text || '…',position:'bottom',label:'Код'}];
        const properties=propertiesFor(node);
        return properties.filter(property=>property.inline).map(property=>{
            const value=String(property.value ?? '');
            const option=property.position!=='top' && property.options?.find(([stored])=>String(stored)===value);
            let caption=option ? option[1] : property.format ? property.format(value) : value;
            if (property.position==='top') {
                const profile=properties.find(item=>item.motorProfile && item.name==='encoderM'+value);
                if (profile && Number(profile.value)>0) caption+=' · '+profile.value;
            }
            const lines=caption.split('\n').filter(line=>line.trim());
            const text=lines.length>2 ? lines.slice(0,2).join('\n')+' …':lines.join('\n');
            return {key:property.key,text:text||'…',position:property.position || 'bottom',label:property.label};
        });
    }
    const canvas = new canvasType($('canvas'),{
        onSelect: select,
        onMoveNode(id,x,y,split,bends=[]) {
            const node = nodeById(id);
            if (!node || (!split && !bends.length && node.x===x && node.y===y)) return;
            edit(()=>{
                const target=graph();
                const existing=edgeById(split?.edgeId);
                const inbound=target.edges.filter(edge=>edge.to===id);
                const outbound=target.edges.filter(edge=>edge.from===id);
                if (existing && insertionOutput(node) && inbound.length<=1 && outbound.length<=1 &&
                    existing.from!==id && existing.to!==id && !inbound.some(edge=>edge.from===id)) {
                    removeNodes(target,new Set([id]));
                    target.nodes.push(node);
                    splitEdge(existing,node,split);
                }
                Object.assign(node,{x,y});
                for (const bend of bends) {
                    const edge=edgeById(bend.id);
                    if (edge) edge.bends=bend.bends;
                }
            });
        },
        onSelectNodes(ids) {
            if (ids.length>1) select({type:'nodes',ids});
            else select(ids.length ? {type:'node',id:ids[0]} : null);
        },
        onMoveNodes(nodes,bends) {
            edit(()=>{
                for (const {id,x,y} of nodes) {
                    const node=nodeById(id);
                    if (node) Object.assign(node,{x,y});
                }
                for (const bend of bends) {
                    const edge=edgeById(bend.id);
                    if (edge) edge.bends=bend.bends;
                }
            });
        },
        onBendEdge(id,bends,index) {
            const edge=edgeById(id);
            if (edge) edit(()=>{
                edge.bends=bends;
                selected={type:'bend',id,index};
            });
        },
        onReconnectEdge(id,side,node,output) {
            const edge = edgeById(id);
            if (!edge || !['from','to'].includes(side) || edge[side] === node) return;
            if (node && side === 'from' && (!output || graph().edges.some(other =>
                other.id !== id && other.from === node && (other.output || 'next') === output))) return;
            edit(() => {
                if (!node) {
                    graph().edges = graph().edges.filter(other => other.id !== id);
                    selected = null;
                } else {
                    edge[side] = node;
                    if (side === 'from') edge.output = output;
                    selected = {type:'edge',id};
                }
                selectionPanel = 'properties';
            });
        },
        onConnect(from,to,output,bends) {
            edit(() => {
                const id = newId();
                graph().edges.push({id,from,to,output:output || 'next',...(bends?.length?{bends}:{})});
                selected = {type:'edge',id};
                selectionPanel = 'properties';
            });
        },
        onEditNode(id) {
            if (openCall(nodeById(id))) return;
            if (!$('codePanel').hidden) $('toggleCode').click();
            select({type:'node',id});
            $('inspector').querySelector('textarea,input,select')?.focus();
        },
        onNodeContextMenu(id,event,anchor) {
            const node=nodeById(id);
            const definition=node?.kind==='call' && definitionFor(node.fields.functionId);
            const position=node ? {x:node.x+48, y:node.y+48} : null;
            openEditMenu(event,anchor || $('canvas'),position,true,definition);
        },
        onCanvasContextMenu(event, position) {
            openEditMenu(event,$('canvas'),position,false);
        },
        onEditLabel: openInlineEditor,
        onDeleteSelection: removeSelection,
        onDropCommand: addNode
    });
    function select(selection) {
        selected = selection;
        selectionPanel = 'properties';
        paintCanvas();
        paintInspector();
        paintCode();
    }
    function paintCanvas() {
        if (inlineEditor) return;
        const visible = graph();
        const first = result.firstDiagnostic;
        const issue = first && (!first.diagramId || first.diagramId===active) ? first : null;
        canvas.render({
            ...view,selection:selected,
            nodes:visible.nodes.map(node=>({
                ...node,...nodeStyle(node),title:titleOf(node),labels:parametersLabel(node),
                outputs:outputOptions(node).map(([id,label])=>({id,label}))
            })),
            edges:visible.edges,
            nodeErrors:issue?.nodeId && !issue.edgeId ? [issue.nodeId] : [],
            edgeErrors:issue?.edgeId ? [issue.edgeId] : []
        });
        document.dispatchEvent(new Event('rm-selection'));
    }
    function setStatus(text, error=false) {
        statusText = text;
        $('status').textContent = text;
        $('status').classList.toggle('error',error);
        $('status').hidden = !!result.firstDiagnostic && (text==='Готово' || text===result.firstDiagnostic.message) && !busy;
    }
    function flushCompile() {
        if (frame !== null) cancelAnimationFrame(frame);
        frame = null;
        try {
            const motorAliases={}, sensorAliases={};
            const portNames=robot.programPortNames || project.portNames;
            if (!portNames && !isPython()) {
                for (const port of 'ABCD') {
                    const name=portAlias(true,port);
                    if (name) motorAliases[name]=port;
                }
                for (let port=1;port<=4;port++) {
                    const name=portAlias(false,port);
                    if (name) sensorAliases[name]='S'+port;
                }
            }
            if (robot.programInitialSensorModes) project.initialSensorModes=copy(robot.programInitialSensorModes);
            const source=portNames ? {...project,portNames} : project;
            result = generator.generate(source,{robot,motorAliases,sensorAliases,scene3D});
            result = {...result,errors:result.errors || [],warnings:result.warnings || [],sourceMap:result.sourceMap || []};
        } catch (error) {
            const diagnostic={message:error.message,severity:'error'};
            result = {code:'',errors:[diagnostic],warnings:[],sourceMap:[],firstDiagnostic:diagnostic};
        }
        paintCanvas();
        paintDiagnostics();
        if (!$('codePanel').hidden) paintCode();
        setStatus(busy ? statusText : 'Готово');
        for (const item of document.querySelectorAll('[data-action="compile"],[data-action="upload"],[data-action="run2d"]'))
            item.disabled = busy || !!result.errors.length;
        return result;
    }
    function paintDiagnostics() {
        const panel = $('diagnostics');
        panel.replaceChildren();
        const report=result.firstDiagnostic;
        panel.hidden=!report;
        if (!report) return;
        const location=report.line?' · строка '+report.line+(report.column?':'+report.column:''):'';
        panel.append(button(report.message+location,()=>focusLocation(report),report.severity==='error'?'error':''));
    }
    function focusLocation(report) {
        const id = report.diagramId || active;
        if (getGraph(id) && id !== active) switchGraph(id);
        if (report.edgeId) select({type:'edge',id:report.edgeId});
        else if (report.nodeId) select({type:'node',id:report.nodeId});
        if (report.line && report.nodeId) {
            const textarea = $('inspector').querySelector('textarea');
            if (textarea) {
                const lines = textarea.value.split('\n');
                const offset = lines.slice(0,report.line-1).reduce((sum,line)=>sum+line.length+1,0);
                textarea.focus();
                textarea.setSelectionRange(offset,offset+(lines[report.line-1]?.length || 0));
            }
        }
        if (report.nodeId && !canvas.isNodeVisible?.(report.nodeId) && canvas.focusNode)
            canvas.focusNode(report.nodeId);
    }
    function paintCode() {
        if ($('codePanel').hidden) return;
        const pre = $('code');
        const selectable=bridge.embedded && project.controller==='EV3';
        const e6=bridge.embedded && ['E6','M6','E7'].includes(project.controller);
        $('codeLanguage').hidden=selectable || e6 || project.controller==='IQ2';
        if(e6Preview.display(result.code,revision,e6,true,!!result.errors.length)) {
            $('ev3CodeLanguage').hidden=true;
            renderedCode=null;
            return;
        }
        if (ev3Preview.display(result.code,revision,selectable,true,!!result.errors.length)) {
            renderedCode=null;
            return;
        }
        if (renderedCode !== result) {
            const scrollTop = pre.scrollTop;
            const map = new Map(result.sourceMap.map(item=>[item.line,item]));
            const fragment = document.createDocumentFragment();
            for (const [index,text] of (result.code || '').split('\n').entries()) {
                const row = document.createElement('span');
                const at = map.get(index+1);
                row.classList.add('code-line');
                if (isPython()) globalThis.RoboPythonHighlight.render(row,text);
                else row.innerHTML = globalThis.RoboMostCppHighlight(text);
                if (at?.nodeId) {
                    row.dataset.node = at.nodeId;
                    row.dataset.diagram = at.diagramId;
                    row.addEventListener('click',()=>focusLocation({...at,line:at.sourceLine}));
                    row.addEventListener('dblclick',event=>{
                        const target = getGraph(at.diagramId);
                        if (target && openCall(nodeById(at.nodeId,target))) {
                            event.preventDefault();
                            getSelection()?.removeAllRanges();
                        }
                    });
                }
                fragment.append(row);
            }
            pre.replaceChildren(fragment);
            pre.scrollTop = scrollTop;
            renderedCode = result;
        }
        for (const row of pre.querySelectorAll('[data-node]'))
            row.classList.toggle('selected',row.dataset.diagram===active && selected?.id===row.dataset.node);
    }
    function publish(type='change',extra={}) {
        const state = flushCompile();
        bridge.send({type,revision,project,code:state.code,errors:state.errors,warnings:state.warnings,...extra});
    }
    function schedulePublish() {
        if (frame === null) frame = requestAnimationFrame(flushCompile);
        clearTimeout(timer);
        timer=setTimeout(()=>{
            if (!ready) return;
            publish();
            if (!bridge.embedded) {
                try { localStorage.setItem(storageKey,JSON.stringify(project)); } catch {}
            }
        },100);
    }
    function snapshot() {return {project:copy(project),active,selected};}
    function saveHistory(snapshot) {
        undoStack.push(snapshot);
        if (undoStack.length > 80) undoStack.shift();
        redoStack=[];
        paintHistory();
    }
    function edit(operation,repaint=true) {
        const previous=snapshot();
        operation();
        if (JSON.stringify(previous.project) === JSON.stringify(project)) return;
        saveHistory(previous);
        schedulePublish();
        if (repaint) {
            paintCanvas();
            paintInspector();
        }
    }
    function paintHistory() {
        $('undo').disabled = !undoStack.length;
        $('redo').disabled = !redoStack.length;
        publishMenuState();
    }
    function undo(redo=false) {
        const from = redo ? redoStack : undoStack;
        const to = redo ? undoStack : redoStack;
        if (!from.length) return;
        to.push(snapshot());
        const previous = from.pop();
        project=previous.project;
        active=previous.active;
        selected=previous.selected;
        refresh();
        schedulePublish();
    }
    function paletteGroups() {
        const catalog=commandCatalog();
        const {modes,commands}=waitProfile();
        const groups=new Map([['algorithm',{title:'Алгоритмы',items:[]}]]);
        for (const [kind,meta] of Object.entries(kinds)) {
            if (meta.legacy || kind==='return' || ((isSpike() || isVex()) && ['parallel','joinTasks'].includes(kind))) continue;
            if (!showAll && !basicFlow.has(kind)) continue;
            const category=meta.category || 'algorithm';
            if (!groups.has(category)) groups.set(category,{
                title:category==='time'?'Ожидание и время':catalog.categories.find(item=>item.id===category)?.name,
                items:[]
            });
            groups.get(category).items.push({...nodeStyle({kind,fields:{}}),id:kind,title:meta.title});
        }
        for (const command of catalog.commands) {
            if (command.category==='math' || ['Time','rcu.SetSysTime','rcu.GetSysTime'].includes(command.id)) continue;
            if (modes.has(command.id) && command.id!==commands.time) continue;
            if (command.visible === false && !namedTaskCommands.has(command.id)) continue;
            if (!showAll && !(isPython()||isVex()?command.basic:basicCommands.has(command.id))) continue;
            const key=command.category;
            if (!groups.has(key)) groups.set(key,{title:catalog.categories.find(item=>item.id===key)?.name || command.group,items:[]});
            const item={id:'command:'+command.id,title:command.title,keyword:command.id,...nodeStyle({kind:'command',fields:{commandId:command.id}})};
            if (command.id===commands.time) groups.get(key).items.unshift(item);
            else groups.get(key).items.push(item);
        }
        groups.set('procedures',{title:'Подпрограммы',items:project.functions.map(fn=>({id:'call:'+fn.id,title:fn.name,...nodeStyle({kind:'call'})}))});
        return groups;
    }
    const cataloguedCommand = item => commandCatalog().byId[item.keyword];
    function paintPalette() {
        const root=$('palette'), query=$('search').value.trim().toLocaleLowerCase('ru');
        closePaletteMenu();
        root.replaceChildren();
        for (const [key,group] of paletteGroups()) {
            const items=group.items.filter(item=>!query || [item.title,item.keyword,group.title].some(value=>value?.toLocaleLowerCase('ru').includes(query)));
            if (!items.length && !(key==='procedures' && !query)) continue;
            const section=document.createElement('details'), summary=document.createElement('summary');
            summary.textContent=group.title;
            section.append(summary);
            section.open=!!query || (groupState.get(key) ?? ['algorithm','procedures'].includes(key));
            summary.addEventListener('click',()=>{if (!query) groupState.set(key,!section.open);});
            if (key==='procedures' && !query)
                section.append(button('Создать подпрограмму…',()=>openDefinition(null,true),'create-procedure'));
            for (const item of items) {
                const routine=item.id.startsWith('call:') ? definitionFor(item.id.slice(5)) : null;
                let pendingInsert=null;
                const cancelInsert=()=>{clearTimeout(pendingInsert);pendingInsert=null};
                const insert=()=>{
                    const rect=$('canvas').getBoundingClientRect();
                    const point=canvas.screenToWorld(rect.left+rect.width/2,rect.top+rect.height/2);
                    addNode(item.id,point.x,point.y);
                };
                const row=button('',event=>{
                    if(!routine || (event.detail===0 && !event.pointerType)){insert();return}
                    if(pendingInsert!==null){
                        cancelInsert();
                        if(definitionFor(routine.id)===routine)switchGraph(routine.id);
                        return;
                    }
                    // Delay only mouse/touch insertion of a procedure, so opening never edits the graph.
                    const origin=graph();
                    pendingInsert=setTimeout(()=>{
                        pendingInsert=null;
                        if(row.isConnected && graph()===origin && definitionFor(routine.id)===routine)insert();
                    },450);
                },'palette-command');
                row.draggable=true;
                row.title=(isSpike() && cataloguedCommand(item)?.signature) ||
                    commandReference.tooltip(project.controller,item.id,item.title);
                if(routine){
                    row.title+=' · Двойной щелчок открывает подпрограмму';
                    row.style.touchAction='manipulation';
                    row.addEventListener('contextmenu',cancelInsert);
                    row.addEventListener('dragstart',cancelInsert);
                }
                row.setAttribute('aria-haspopup','menu');
                row.addEventListener('contextmenu',event=>{
                    event.preventDefault();
                    openPaletteMenu(event,row,item);
                });
                row.addEventListener('dragstart',event=>{
                    event.dataTransfer.setData(commandMime,item.id);
                    event.dataTransfer.setData('text/plain',item.id);
                    event.dataTransfer.effectAllowed='copy';
                    const bounds=icon.getBoundingClientRect();
                    event.dataTransfer.setDragImage(icon,bounds.width/2,bounds.height/2);
                    canvas.setPaletteDragPreview(item);
                });
                row.addEventListener('dragend',()=>canvas.setPaletteDragPreview(null));
                const icon=document.createElement('span');
                icon.className='palette-icon';
                icon.style.backgroundColor=item.color;
                if (item.icon.startsWith('data:image/')) {
                    const image=document.createElement('img');
                    image.src=item.icon;
                    image.alt='';
                    icon.append(image);
                } else icon.textContent=item.icon;
                row.append(icon,document.createTextNode(item.title));
                section.append(row);
            }
            root.append(section);
        }
        if (!root.childElementCount) root.append(notice('Команды не найдены.'));
    }
    function closePaletteMenu(restoreFocus=false) {
        $('paletteCommandMenu').hidden=true;
        for (const id of ['diagramCopy','diagramPaste','diagramRemove']) {
            $(id).hidden=true;
            $(id).onclick=null;
        }
        $('paletteCommandInfo').onclick=null;
        $('diagramDefinitionProperties').onclick=null;
        $('paletteDeleteDefinition').onclick=null;
        if (restoreFocus) paletteMenuAnchor?.focus({preventScroll:true});
        paletteMenuAnchor=null;
    }
    function requestPaste(position) {
        if (hostClipboard) bridge.send({type:'diagram-paste',revision,position});
        else pasteSelection(clipboard,position);
    }
    function openEditMenu(event,anchor,position,onNode,definition) {
        closePaletteMenu();
        $('paletteCommandInfo').hidden=$('paletteDeleteDefinition').hidden=true;
        const properties=setDefinitionProperties(definition);
        const ids=selected?.ids || [selected?.id];
        const editable=onNode && ids.some(id=>nodeById(id) && nodeById(id).kind!=='start');
        function bind(id,visible,fn) {
            const item=$(id);
            item.hidden=!visible;
            item.onclick=()=>{closePaletteMenu();$('canvas').focus({preventScroll:true});fn();};
            return item;
        }
        const copyButton=bind('diagramCopy',editable,copySelection);
        const pasteButton=bind('diagramPaste',true,()=>requestPaste(position));
        pasteButton.disabled=!hostClipboard && (!clipboard || clipboard.controller!==project.controller);
        const remove=bind('diagramRemove',onNode && !!deleteLabel(),removeSelected);
        if (event.pointerType==='touch' && !editable && !definition && remove.hidden && pasteButton.disabled) return;
        showCommandMenu(event,anchor,editable ? copyButton : definition ? properties : !remove.hidden ? remove : pasteButton);
    }
    function openPaletteMenu(event,row,item) {
        closePaletteMenu();
        const info=$('paletteCommandInfo'), remove=$('paletteDeleteDefinition');
        const definition=item.id.startsWith('call:') ? definitionFor(item.id.slice(5)) : undefined;
        info.hidden=false;
        remove.hidden=!definition;
        setDefinitionProperties(definition);
        info.onclick=()=>{
            closePaletteMenu(true);
            commandReference.openCommand(project.controller,item.id,item.title,definition,
                isSpike() ? cataloguedCommand(item) : undefined);
        };
        if (definition) remove.onclick=()=>deleteDefinition(definition.id);
        showCommandMenu(event,row,info);
    }
    function setDefinitionProperties(definition) {
        const properties=$('diagramDefinitionProperties');
        properties.hidden=!definition;
        properties.onclick=definition ? ()=>{
            closePaletteMenu();
            openDefinition(definition);
        } : null;
        return properties;
    }
    function openDefinitionMenu(event,anchor,definition) {
        closePaletteMenu();
        $('paletteCommandInfo').hidden=true;
        $('paletteDeleteDefinition').hidden=true;
        showCommandMenu(event,anchor,setDefinitionProperties(definition));
    }
    function showCommandMenu(event,anchor,focus) {
        const menu=$('paletteCommandMenu'), bounds=anchor.getBoundingClientRect();
        menu.hidden=false;
        paletteMenuAnchor=anchor;
        const x=event.clientX ?? bounds.left;
        let y=event.clientY ?? bounds.bottom;
        if (event.pointerType==='touch') y=y+menu.offsetHeight+28<innerHeight ? y+24 : y-menu.offsetHeight-24;
        menu.style.left=Math.max(4,Math.min(x,innerWidth-menu.offsetWidth-4))+'px';
        menu.style.top=Math.max(4,Math.min(y,innerHeight-menu.offsetHeight-4))+'px';
        focus.focus({preventScroll:true});
    }
    function addNode(id,x,y,drop) {
        const catalog=commandCatalog();
        const separator=id.indexOf(':');
        let kind=separator===-1?id:id.slice(0,separator);
        const command=separator===-1?'':id.slice(separator+1);
        let fields = {};
        if (kind==='text' && isPython()) fields={text:'',mode:'native'};
        else if (kind === 'command' && catalog.byId[command]) {
            const data=catalog.byId[command];
            fields={commandId:command,args:initialCommandArgs(data)};
            if(command==='rcu.SetDisplayString')Object.assign(fields,{args:['1','Текст','0xFFE0','0x0000'],displayMode:'text',suffix:'   '});
        } else if (kind === 'call' && definitionFor(command)) {
            fields={functionId:command,args:definitionFor(command).parameters.map(()=>''),result:''};
        } else if (kind === 'wait' && waitProfile().presets[command]) {
            const pattern=waitProfile().presets[command];
            kind='waitUntil';
            fields={preset:command,port:pattern.port,operator:pattern.operator,target:pattern.target};
            updateWait(fields);
        } else if (kinds[kind]) fields=copy(kinds[kind].fields || {});
        else return;
        const point=canvas.snapPoint({x,y});
        const node={id:newId(),kind,x:point.x,y:point.y,fields};
        edit(()=>{
            graph().nodes.push(node);
            const previous=drop && edgeById(drop.edgeId);
            if (previous && insertionOutput(node)) splitEdge(previous,node,drop);
            selected={type:'node',id:node.id};
            selectionPanel='properties';
        });
    }
    function insertionOutput(node) {
        if (node.kind==='start' || node.kind==='parallel') return null;
        const outputs=outputOptions(node);
        return outputs.find(([key])=>key==='exit')?.[0] || outputs[0]?.[0];
    }
    function splitEdge(previous,node,drop) {
        const bends=drop.bends || previous.bends || [];
        const next={id:newId(),from:node.id,to:previous.to,output:insertionOutput(node)};
        const after=bends.slice(drop.index);
        const before=bends.slice(0,drop.index);
        if (after.length) next.bends=after;
        if (before.length) previous.bends=before;
        else delete previous.bends;
        previous.to=node.id;
        graph().edges.push(next);
    }
    function removableNodes() {
        const ids=selected?.ids || [selected?.id];
        const entry=graph().nodes.find(n=>n.kind==='start');
        return ids.filter(id=>nodeById(id) && id!==entry?.id);
    }
    function deleteLabel() {
        if (!selected || $('definition').open) return '';
        if (selected.type==='bend' || selected.type==='edge')
            return edgeById(selected.id) ? (selected.type==='bend'?'Удалить точку':'Удалить стрелку') : '';
        const count=removableNodes().length;
        return count>1?'Удалить выделенные значки':count?'Удалить значок':'';
    }
    function removeSelected() {
        if (canvas.gesture || !deleteLabel()) return;
        closePaletteMenu();
        inlineEditor?.apply();
        if (selected?.type==='node'||selected?.type==='nodes') {
            const ids=removableNodes();
            if (ids.length) removeSelection({type:'nodes',ids});
        } else removeSelection();
    }
    function removeSelection(selection=selected) {
        if (!selection) return;
        const target=graph();
        if (selection.type === 'bend') {
            const edge=edgeById(selection.id), bends=canvas.wirePaths.get(String(selection.id))?.bends;
            if (!edge || !bends?.[selection.index]) return;
            edit(()=>{
                const remaining=bends.filter((_,index)=>index!==selection.index);
                if (remaining.length) edge.bends=remaining;
                else delete edge.bends;
                selected={type:'edge',id:edge.id};
            });
            return;
        }
        edit(()=>{
            if (selection.type === 'node' || selection.type === 'nodes') {
                removeNodes(target,new Set(selection.ids || [selection.id]));
            } else target.edges=target.edges.filter(edge=>edge.id!==selection.id);
            selected=null;
        });
    }
    function copySelection() {
        if (selected?.type !== 'node' && selected?.type !== 'nodes') return false;
        const target=graph(), ids=new Set(selected.ids || [selected.id]);
        const nodes=target.nodes.filter(node=>ids.has(node.id) && node.kind!=='start');
        if (!nodes.length) return false;
        const copiedIds=new Set(nodes.map(node=>node.id));
        const edges=target.edges.filter(edge=>copiedIds.has(edge.from) && copiedIds.has(edge.to));
        clipboard=copy({controller:project.controller,nodes,edges});
        if (hostClipboard) bridge.send({type:'diagram-copy',revision,clipboard});
        return true;
    }
    function pasteSelection(data,at) {
        if (!data || data.controller!==project.controller || !Array.isArray(data.nodes) ||
            !Array.isArray(data.edges) || !data.nodes.length) return;
        const target=graph(), catalog=commandCatalog();
        if (target.nodes.length + data.nodes.length > 2500 || target.edges.length + data.edges.length > 8000) {
            setStatus('Слишком много блоков или стрелок в одной схеме.',true);
            return;
        }
        const nodes=data.nodes;
        if (nodes.some(node=>!node || typeof node.id!=='string' || node.kind==='start' ||
            (!Object.hasOwn(kinds,node.kind) && !['command','call'].includes(node.kind)) ||
            !node.fields || typeof node.fields!=='object' || Array.isArray(node.fields) ||
            (node.kind==='call' && !definitionFor(node.fields.functionId)) ||
            (node.kind==='command' && !Object.hasOwn(catalog.byId,node.fields.commandId)))) {
            setStatus('Скопированные блоки недоступны в этой схеме.',true);
            return;
        }
        const coordinate = value => Number.isFinite(Number(value)) ? Math.max(-1e6,Math.min(1e6,Math.round(Number(value)))) : 0;
        const position = node => ({x:coordinate(node.x),y:coordinate(node.y)});
        const first=position(nodes[0]), frame=$('canvas').getBoundingClientRect();
        const topLeft=canvas.screenToWorld(frame.left,frame.top);
        const bottomRight=canvas.screenToWorld(frame.right,frame.bottom);
        const visible=first.x>=topLeft.x && first.x<bottomRight.x && first.y>=topLeft.y && first.y<bottomRight.y;
        const atCursor=Number.isFinite(at?.x) && Number.isFinite(at?.y);
        const destination=atCursor ? at : visible ? {x:first.x+48,y:first.y+48} :
            canvas.screenToWorld(frame.left+frame.width/2,frame.top+frame.height/2);
        const occupied=new Set(target.nodes.map(node=>{
            const at=position(node);
            return `${at.x},${at.y}`;
        }));
        const snapped=canvas.snapPoint(destination);
        let dx=snapped.x-first.x, dy=snapped.y-first.y;
        while (nodes.some(node=>{
            const at=position(node);
            return occupied.has(`${at.x+dx},${at.y+dy}`);
        })) {dx+=48;dy+=48;}
        const ids=new Map(nodes.map(node=>[node.id,newId()]));
        if (ids.size!==nodes.length) return;
        const pasted=nodes.map(node=>{
            const at=position(node);
            return {id:ids.get(node.id),kind:node.kind,fields:copy(node.fields),x:at.x+dx,y:at.y+dy};
        });
        const edges=data.edges.filter(edge=>ids.has(edge?.from) && ids.has(edge.to)).map(edge=>({
            ...edge,id:newId(),from:ids.get(edge.from),to:ids.get(edge.to),
            ...(Array.isArray(edge.bends) ? {bends:edge.bends.filter(Boolean).map(bend=>({x:coordinate(bend.x)+dx,y:coordinate(bend.y)+dy}))} : {})
        }));
        edit(()=>{
            target.nodes.push(...pasted);
            target.edges.push(...edges);
            const pastedIds=pasted.map(node=>node.id);
            selected=pastedIds.length===1 ? {type:'node',id:pastedIds[0]} : {type:'nodes',ids:pastedIds};
            selectionPanel='properties';
        });
    }
    function removeNodes(target,removed,reconnectMultipleInputs=false) {
        const connections=new Map([...removed].map(id=>[id,{incoming:[],outgoing:[]}]));
        const surviving=[];
        for (const edge of target.edges) {
            connections.get(edge.from)?.outgoing.push(edge);
            connections.get(edge.to)?.incoming.push(edge);
            if (!removed.has(edge.from) && !removed.has(edge.to)) surviving.push(edge);
        }
        for (const first of target.edges) {
            if (removed.has(first.from) || !removed.has(first.to)) continue;
            let next=first;
            const visited=new Set();
            const bends=[...(first.bends || [])];
            while (removed.has(next.to)) {
                const point=connections.get(next.to);
                if (visited.has(next.to) || point.outgoing.length!==1 ||
                    (!reconnectMultipleInputs && point.incoming.length!==1)) break;
                visited.add(next.to);
                next=point.outgoing[0];
                bends.push(...(next.bends || []));
            }
            if (removed.has(next.to)) continue;
            if (surviving.some(edge=>edge.from===first.from && edge.to===next.to && edge.output===first.output)) continue;
            const joined={...first,to:next.to};
            if (bends.length) joined.bends=bends;
            surviving.push(joined);
        }
        target.nodes=target.nodes.filter(node=>!removed.has(node.id));
        target.edges=surviving;
    }
    function switchGraph(id) {
        if (!getGraph(id)) return;
        inlineEditor?.apply();
        active=id;
        selected=null;
        selectionPanel='properties';
        paintPalette();
        for (const tab of $('diagrams').children) {
            if (tab.dataset.diagram===id) tab.setAttribute('aria-current','page');
            else tab.removeAttribute('aria-current');
        }
        paintInspector();
        paintCanvas();
        paintCode();
        canvas.resetView();
    }
    function openCall(node) {
        const definition=node?.kind==='call' && definitionFor(node.fields.functionId);
        if (!definition) return false;
        switchGraph(definition.id);
        return true;
    }
    function paintTabs() {
        const root=$('diagrams');
        root.replaceChildren();
        for (const data of [project.main,...definitions()]) {
            const id=diagramId(data);
            const tab=button(id==='main'?'Главная схема':data.name,()=>switchGraph(id));
            tab.dataset.diagram=id;
            if (id === active) tab.setAttribute('aria-current','page');
            if (id !== 'main') {
                tab.title='Двойной щелчок — свойства';
                tab.addEventListener('dblclick',()=>openDefinition(data));
                tab.addEventListener('contextmenu',event=>{
                    event.preventDefault();
                    openDefinitionMenu(event,tab,data);
                });
            }
            root.append(tab);
        }
    }
    const indentUnit='    ';

    function replaceEditorText(editor,value,start,end) {
        editor.setSelectionRange(start,end);
        if (document.execCommand?.('insertText',false,value)) return;
        editor.setRangeText(value,start,end,'end');
        editor.dispatchEvent(new Event('input',{bubbles:true}));
    }
    function indentCode(event) {
        if (event.key!=='Tab' || event.ctrlKey || event.metaKey || event.altKey || event.isComposing) return;
        const editor=event.currentTarget;
        const {value,selectionStart:start,selectionEnd:end}=editor;
        if (!event.shiftKey && !value.slice(start,end).includes('\n')) {
            event.preventDefault();
            replaceEditorText(editor,indentUnit,start,end);
            return;
        }
        const firstLine=start ? value.lastIndexOf('\n',start-1)+1 : 0;
        const newline=value.indexOf('\n',end);
        const lastLine=end>start && value[end-1]==='\n' ? end-1 : newline<0 ? value.length : newline;
        const selectedLines=value.slice(firstLine,lastLine);
        let lineStart=firstLine, selectionStart=start, selectionEnd=end;
        const replacement=selectedLines.split('\n').map(line=>{
            const removed=event.shiftKey ? (line.match(/^(?: {0,3}\t| {1,4})/)?.[0].length || 0) : 0;
            const added=event.shiftKey ? '' : indentUnit;
            if (start>=lineStart) selectionStart+=added.length-Math.min(removed,start-lineStart);
            if (end>=lineStart) selectionEnd+=added.length-Math.min(removed,end-lineStart);
            lineStart+=line.length+1;
            return added+line.slice(removed);
        }).join('\n');
        if (replacement===selectedLines) return;
        event.preventDefault();
        replaceEditorText(editor,replacement,firstLine,lastLine);
        editor.setSelectionRange(selectionStart,selectionEnd);
    }
    function pythonNewline(event) {
        if (event.key!=='Enter' || event.ctrlKey || event.metaKey || event.altKey || event.isComposing) return;
        const editor=event.currentTarget, start=editor.selectionStart, end=editor.selectionEnd;
        const indent=globalThis.RoboPythonHighlight.newlineIndent(editor.value,start);
        if (!indent) return;
        event.preventDefault();
        replaceEditorText(editor,'\n'+indent,start,end);
    }
    function inputControl(property) {
        const {options,area,value,placeholder=''}=property;
        const element=document.createElement(options?'select':area?'textarea':'input');
        if (options) {
            const choices=options.some(([stored])=>String(stored)===String(value)) || !value
                ? options : [[value,value],...options];
            for (const [stored,caption] of choices) element.add(new Option(caption,stored));
        } else {
            element.spellcheck=false;
            element.placeholder=placeholder;
            if (area) element.className='code-editor';
            if (property.indent) element.addEventListener('keydown',indentCode);
            if (property.codeLanguage==='python') element.addEventListener('keydown',pythonNewline);
        }
        element.value=value ?? '';
        return element;
    }
    function paintInputCode(control,language) {
        const text=control.parentElement.querySelector('.highlighted-code-text');
        if (language==='python') globalThis.RoboPythonHighlight.render(text,control.value);
        else text.innerHTML=globalThis.RoboMostCppHighlight(control.value);
    }
    function highlightedControl(control,property) {
        if (!property.codeLanguage) return control;
        const wrapper=document.createElement('span'), preview=document.createElement('pre');
        const text=document.createElement('code');
        wrapper.className='highlighted-code-input';
        preview.className='highlighted-code-preview';
        text.className='highlighted-code-text';
        preview.setAttribute('aria-hidden','true');
        control.wrap='off';
        preview.append(text);
        wrapper.append(preview,control);
        const syncScroll=()=>{text.style.transform=`translate(${-control.scrollLeft}px, ${-control.scrollTop}px)`;};
        const paint=()=>{paintInputCode(control,property.codeLanguage);syncScroll();};
        control.addEventListener('input',paint);
        control.addEventListener('scroll',syncScroll);
        paint();
        return wrapper;
    }
    function propertyField(property) {
        const wrapper=document.createElement('label');
        wrapper.className=property.area?'property-field property-area':'property-field';
        if (property.motorProfile) wrapper.classList.add('motor-profile');
        const caption=document.createElement('span'), element=inputControl(property);
        if (property.key) element.dataset.propertyKey=property.key;
        caption.textContent=property.label;
        let remembered=false;
        element.addEventListener('focus',()=>{remembered=false;});
        element.addEventListener(property.options?'change':'input',()=>{
            if (!remembered) {saveHistory(snapshot());remembered=true;}
            property.set(element.value);
            paintCanvas();
            schedulePublish();
            if (property.refresh) paintInspector();
        });
        wrapper.append(caption,highlightedControl(element,property));
        return wrapper;
    }
    function closeInlineEditor() {
        if (!inlineEditor) return;
        const {form,label}=inlineEditor;
        inlineEditor=null;
        form.replaceWith(label);
    }
    function openInlineEditor(id,key) {
        inlineEditor?.apply();
        const node=nodeById(id);
        const property=node && propertiesFor(node).find(item=>item.key===key);
        if (!property) return;
        select({type:'node',id});
        const label=canvas.parameterLabel(id,key);
        if (!label) return;
        const form=document.createElement('form'), control=inputControl(property), size=document.createElement('span');
        form.className='inline-property';
        form.dataset.labelKey=key;
        if (node.kind!=='text') form.style.minWidth=Math.max(label.offsetWidth,property.area?96:32)+'px';
        form.setAttribute('aria-label',property.label);
        control.setAttribute('aria-label',property.label);
        if (property.area) {
            control.classList.remove('code-editor');
            control.rows=node.kind==='text'?3:1;
            control.cols=1;
            control.wrap='off';
        }
        size.className='inline-size';
        size.setAttribute('aria-hidden','true');
        const measure=()=>{
            const text=property.options ? control.selectedOptions[0]?.text : control.value;
            size.textContent=(text || '')+'\u200b';
        };
        measure();
        control.addEventListener('input',measure);
        form.append(size,highlightedControl(control,property));
        const apply=()=>{
            if (inlineEditor?.form!==form) return;
            const value=control.value;
            closeInlineEditor();
            if (nodeById(id)!==node || value===String(property.value ?? '')) return;
            // Preserve the element receiving the click or keyboard focus.
            edit(()=>property.set(value),false);
            if (selected?.type==='node' && selected.id===id) {
                const field=$('inspector').querySelector(`[data-property-key="${CSS.escape(key)}"]`);
                if (field) {
                    field.value=value;
                    if (property.codeLanguage) paintInputCode(field,property.codeLanguage);
                }
            }
        };
        const applyAndFocusCanvas=()=>{
            apply();
            $('canvas').focus();
        };
        form.addEventListener('submit',event=>{event.preventDefault();applyAndFocusCanvas();});
        form.addEventListener('focusout',event=>{
            if (!form.contains(event.relatedTarget)) apply();
        });
        form.addEventListener('keydown',event=>{
            const shortcut=event.key.toLowerCase();
            if (['f5','f6','f7'].includes(shortcut) || isSaveShortcut(event)) return;
            event.stopPropagation();
            if (event.isComposing) return;
            if (event.key==='Escape') {
                event.preventDefault();
                closeInlineEditor();
                paintCanvas();
                $('canvas').focus();
            } else if (event.key==='Enter' && (!property.area || event.ctrlKey || event.metaKey)) {
                event.preventDefault();
                applyAndFocusCanvas();
            }
        });
        if (property.options) control.addEventListener('change',applyAndFocusCanvas);
        inlineEditor={form,label,apply};
        label.replaceWith(form);
        control.focus({preventScroll:true});
        control.select?.();
    }
    function portAlias(motor,key) {
        const group=motor?'motorNames':'sensorNames';
        const names=robot.programPortNames || project.portNames;
        if (names) return names[group]?.[key];
        return robot[group]?.[key] ?? (motor
            ? robot.motorDevices?.find(device=>device.port===key)?.name
            : robot.sensors?.find(sensor=>Number(sensor.port)===Number(key))?.name);
    }
    function portOptions(kind) {
        if (isVex()) return RoboMostVexCode.smartPorts(robot).map(({port,name})=>
            [String(port),name ? port+' · '+name : String(port)]);
        if (isSpike()) {
            const prefix=project.spikeProfile==='lego-prime'?'port.':'Port.';
            return [...commandCatalog().ports].map((port,index)=>{
                const alias=portAlias(kind!=='SensorPort',kind==='SensorPort'?index+1:port);
                return [prefix+port,alias ? port+' · '+alias : port];
            });
        }
        if (isZm()) {
            const motor=kind==='MotorPort';
            const size=zmCatalog.portLimit(project.controller,motor?'motor':'sensor');
            return Array.from({length:size},(_,index)=>{
                const port=index+1;
                const key=motor?String.fromCharCode(65+index):port;
                const alias=portAlias(motor,key);
                const label=(motor?'M':'P')+port;
                return [String(port),alias ? label+' · '+alias : label];
            });
        }
        if (kind==='MotorPort') return [...'ABCD'].map(port=>{
            const alias=portAlias(true,port);
            return [port,alias ? port+' · '+alias : port];
        });
        return [1,2,3,4].map(port=>{
            const alias=portAlias(false,port);
            return ['S'+port,'S'+port+(alias ? ' · '+alias : '')];
        });
    }
    function argumentOptions(meta,commandId,index) {
        if (portTypes.has(meta.type)) {
            const ports=portOptions(meta.type);
            if (!isPython() && meta.motorPorts) return null;
            return meta.restrictPorts ? ports.filter(([value])=>meta.options.some(([choice])=>choice===value)) : ports;
        }
        if (meta.type==='Task' || meta.type==='Function' || (index===0 && namedTaskCommands.has(commandId)))
            return [['','Выбери задачу'],...project.tasks.map(task=>[task.id,task.name])];
        return meta.options || enumOptions[meta.type] || null;
    }
    function updateWait(fields) {
        const preset=waitProfile().presets[fields.preset];
        fields.condition=preset.fn+'('+fields.port+') '+fields.operator+' ('+fields.target+')';
    }
    function paintPortInspector(root) {
        const ports=document.createElement('dl');
        ports.className='inspector-ports';
        if (isVex()) {
            for (const {port,device,name} of RoboMostVexCode.smartPorts(robot)) {
                const title=document.createElement('dt'), status=document.createElement('dd');
                title.textContent=String(port);
                status.textContent=device ? device.title+(name?' · '+name:'') : '—';
                if (!device) status.className='inspector-port-empty';
                ports.append(title,status);
            }
            if (project.controller==='IQ2') {
                const title=document.createElement('dt'), status=document.createElement('dd');
                title.textContent='Brain';
                status.textContent=RoboMostVexCode.hardware.inertial.title;
                ports.append(title,status);
            }
            root.append(ports);
            if (bridge.embedded) root.append(button('Устройства и порты…',()=>action('devices'),'small-action'));
            return;
        }
        for (const [port,label] of portOptions('SensorPort')) {
            const number=isSpike()?port.at(-1).charCodeAt(0)-64:Number(port.replace(/^S/,''));
            const sensor=(robot.sensors || []).find(item=>Number(item.port)===number);
            const title=document.createElement('dt'), status=document.createElement('dd');
            title.textContent=label;
            const type=sensor?.type || 'none', mode=project.initialSensorModes?.[sensor?.port] || sensor?.mode;
            const device=(isSpike()?spikeSensorTitles:isZm()?zmSensorTitles:sensorTitles)[type] || type;
            status.textContent=type==='none' ? '—' : device;
            status.title=mode && type!=='none' ? device+' · '+(modeTitles[mode]||mode) : device;
            if (type==='none') {
                status.className='inspector-port-empty';
                status.setAttribute('aria-label',device);
            }
            ports.append(title,status);
        }
        const title=document.createElement('dt'), motors=document.createElement('dd');
        title.textContent='Моторы';
        motors.textContent=portOptions('MotorPort').map(([,label])=>label).join(', ');
        ports.append(title,motors);
        root.append(ports);
        if (bridge.embedded) {
            const actions=document.createElement('div');
            actions.className='inspector-port-actions';
            actions.append(button('Устройства и порты…',()=>action('devices'),'small-action'));
            root.append(actions);
        }
    }
    function paintInspector() {
        const root=$('inspector');
        root.replaceChildren();
        $('propertiesTab').setAttribute('aria-pressed',String(selectionPanel==='properties'));
        $('portsTab').setAttribute('aria-pressed',String(selectionPanel==='ports'));
        if (selectionPanel==='ports') {paintPortInspector(root);return;}
        if (selected?.type==='nodes') {
            root.append(notice('Выделено блоков — '+selected.ids.length));
            return;
        }
        const item=activeItem();
        if (!item) {
            if (active!=='main') root.append(button('Свойства схемы',()=>openDefinition(graph()),'small-action'));
            return;
        }
        const heading=document.createElement('h2');
        if (selected.type==='edge' || selected.type==='bend') {
            heading.textContent='Стрелка';
            root.append(heading,notice(titleOf(nodeById(item.from))+' → '+titleOf(nodeById(item.to))));
            const source=nodeById(item.from);
            const outputs=source ? outputOptions(source) : [];
            const options=outputs.map(([value,label])=>[value,label || 'Дальше']);
            if (options.length) root.append(propertyField({
                label:'Переход',value:item.output || options[0][0],options,
                set(value){item.output=value;}
            }));
            if (selected.type==='bend') root.append(button('Удалить точку',()=>removeSelection(),'small-action'));
            if (item.bends?.length) root.append(button('Выпрямить',()=>edit(()=>{
                delete item.bends;
                selected={type:'edge',id:item.id};
            }),'small-action'));
            return;
        }
        heading.textContent=titleOf(item);
        root.append(heading);
        for (const property of propertiesFor(item)) root.append(propertyField(property));
        if (item.kind==='call') {
            const definition=definitionFor(item.fields.functionId);
            if (definition) root.append(button('Открыть подпрограмму',()=>switchGraph(definition.id),'small-action'));
        }
    }
    function refresh() {
        paintPalette();
        paintTabs();
        paintInspector();
        paintHistory();
        flushCompile();
    }
    function setTheme(dark,blue) {
        document.body.classList.toggle('dark',dark);
        document.body.classList.toggle('blue',!!blue);
    }
    function load(data) {
        closeInlineEditor();
        if ($('subprogramExport').open) $('subprogramExport').close();
        if (data?.format!=='robomost-diagram' || !Array.isArray(data.main?.nodes) || !Array.isArray(data.main?.edges))
            throw new Error('Выбери файл блок-схемы.');
        project={...copy(data),functions:copy(data.functions || []),tasks:copy(data.tasks || [])};
        e6Preview.select(project.codeLanguage);
        syncVexLanguage();
        for (const diagram of [project.main,...definitions()])
            for (const node of diagram.nodes) node.fields ||= {};
        active='main';
        selected=null;
        undoStack=[];
        redoStack=[];
        const language=isPython()?'Python':'C++';
        $('codeLanguage').textContent=language;
        updateCodeToggle();
        $('exportDiagramCode').textContent='Экспорт '+language+'…';
        $('exportDiagramCode').dataset.action=isPython()?'exportPython':'exportCpp';
        for (const action of ['exampleRegulator','exampleMove'])
            document.querySelector(`[data-action="${action}"]`).hidden=!bridge.embedded || isPython() || isVex();
        refresh();
        canvas.resetView();
    }

    function changeDefinitionKind() {
        definitionKind=$('definitionKind').value;
        $('functionDefinition').hidden=definitionKind==='task';
        $('definitionTitle').textContent=(editingDefinition?'Свойства':'Новая схема')+(definitionKind==='task'?' · задача':' · подпрограмма');
    }
    function addParameter(parameter={name:'',type:'Number'}, previousIndex) {
        const row=document.createElement('div');
        row.className='parameter-row';
        if (previousIndex!==undefined) row.dataset.previousIndex=String(previousIndex);
        const name=document.createElement('input'), type=document.createElement('select');
        name.placeholder='Имя';
        name.setAttribute('aria-label','Имя параметра');
        name.value=parameter.name;
        for (const [key,caption] of types.slice(1)) type.add(new Option(caption,key));
        type.value=parameter.type;
        row.append(name,type,button('×',()=>row.remove()));
        $('parameters').append(row);
    }
    function openDefinition(target=null,functionOnly=false) {
        editingDefinition=target;
        $('definitionError').textContent='';
        $('definitionKindRow').hidden=!!target || functionOnly || isSpike();
        $('deleteDefinition').hidden=!target;
        $('definitionKind').value=project.tasks.includes(target)?'task':'function';
        $('definitionName').value=target?.name || '';
        $('returnType').value=target?.returnType || 'Void';
        $('parameters').replaceChildren();
        (target?.parameters || []).forEach(addParameter);
        changeDefinitionKind();
        $('definition').showModal();
        $('definitionName').focus();
    }
    function definitionError(message) {$('definitionError').textContent=message;}
    function saveDefinition(event) {
        event.preventDefault();
        const name=$('definitionName').value.trim();
        const validName=value=>isPython() && typeof generator.identifier==='function'
            ? generator.identifier(value,project.controller) : /^[\p{L}_][\p{L}\p{N}_]*$/u.test(value);
        if (!validName(name)) {definitionError('Введи допустимое имя без пробелов и знаков.');return;}
        if (definitions().some(item=>item!==editingDefinition && item.name===name)) {
            definitionError('Имя уже используется.');return;
        }
        const rows=[...$('parameters').children];
        const parameters=rows.map(row=>({
            name:row.querySelector('input').value.trim(),type:row.querySelector('select').value
        }));
        if (definitionKind==='function' && (parameters.some(item=>!validName(item.name)) ||
                new Set(parameters.map(item=>item.name)).size!==parameters.length)) {
            definitionError('Имена параметров должны быть разными.');return;
        }
        const id=editingDefinition?.id || newId();
        const returnType=$('returnType').value;
        edit(()=>{
            const item=editingDefinition || {id,...newGraph(id)};
            if (editingDefinition && definitionKind==='function') {
                subprograms.renameCalls(project,item.name,name);
                for (const diagram of [project.main,...definitions()]) {
                    for (const node of diagram.nodes) {
                        if (node.kind!=='call' || node.fields.functionId!==id) continue;
                        const args=node.fields.args || [];
                        node.fields.args=rows.map(row=>args[row.dataset.previousIndex] ?? '');
                        if (returnType==='Void') delete node.fields.result;
                    }
                }
            }
            item.name=name;
            if (definitionKind==='function') {
                const usedReturn=item.returnType && item.returnType!=='Void';
                const usesReturn=returnType!=='Void';
                if (!!usedReturn!==usesReturn) {
                    for (const terminal of item.nodes.filter(node=>node.kind===(usesReturn?'end':'return'))) {
                        terminal.kind=usesReturn?'return':'end';
                        terminal.fields=usesReturn?{value:''}:{};
                    }
                }
                item.parameters=parameters;
                item.returnType=returnType;
                if (!editingDefinition) project.functions.push(item);
            } else if (!editingDefinition) project.tasks.push(item);
        });
        $('definition').close();
        paintTabs();
        paintPalette();
        switchGraph(id);
    }
    function deleteDefinition(id) {
        const target=getGraph(id);
        if (!target || target===project.main) return;
        inlineEditor?.apply();
        const current=graph();
        const isFunction=project.functions.includes(target);
        edit(()=>{
            project.functions=project.functions.filter(item=>item.id!==id);
            project.tasks=project.tasks.filter(item=>item.id!==id);
            if (active===id) {active='main';selected=null;}
            if (isFunction) {
                for (const diagram of [project.main,...definitions()]) {
                    const calls=diagram.nodes.filter(node=>node.kind==='call' && node.fields.functionId===id);
                    if (!calls.length) continue;
                    removeNodes(diagram,new Set(calls.map(node=>node.id)),true);
                    if (diagram===current) selected=null;
                }
            }
        },false);
        if ($('definition').open) $('definition').close();
        refresh();
    }

    function downloadable(name,data) {
        const link = document.createElement('a');
        const url = URL.createObjectURL(new Blob([data],{type:'text/plain;charset=utf-8'}));
        link.href=url;
        link.download=name;
        link.click();
        setTimeout(()=>URL.revokeObjectURL(url),0);
    }
    function publishMenuState() {
        if (!bridge.embedded || !ready) return;
        bridge.send({type:'diagram-menu',revision,state:{...view,
            toggleCode:!$('codePanel').hidden,undo:!!undoStack.length,redo:!!redoStack.length,
            hasSubprograms:project.functions.length>0}});
    }
    function setViewOption(option, enabled) {
        view[option]=enabled;
        document.querySelector(`[data-view="${option}"]`).checked=enabled;
        paintCanvas();
        publishMenuState();
    }
    function toggleCode() {
        $('codePanel').hidden=!$('codePanel').hidden;
        document.body.classList.toggle('show-code',!$('codePanel').hidden);
        updateCodeToggle();
        paintCode();
        publishMenuState();
    }
    function updateCodeToggle() {
        const toggle=$('toggleCode'), visible=!$('codePanel').hidden;
        const language=bridge.embedded && project.controller==='EV3'
            ? $('ev3CodeLanguage').selectedOptions[0].textContent : bridge.embedded && ['E6','M6','E7'].includes(project.controller)
                ? (project.codeLanguage==='cpp'?'C++':project.codeLanguage==='c'?'C':'Python') : $('codeLanguage').textContent;
        toggle.textContent='Код '+language;
        toggle.title=(visible?'Закрыть':'Открыть')+' код '+language;
        toggle.setAttribute('aria-pressed',String(visible));
    }
    function action(kind) {
        inlineEditor?.apply();
        toggleMenu('fileMenu','file',false);
        if (kind==='undo' || kind==='redo') {undo(kind==='redo');return;}
        if (kind==='toggleCode') {toggleCode();return;}
        if (kind==='saveSubprogramLibrary' || kind==='saveSubprogramFile') {
            openSubprogramExport(kind);
            return;
        }
        if (kind==='loadSubprogramLibrary' || kind==='loadSubprogramFile') {
            if (!$('definition').open && !$('subprogramExport').open)
                bridge.send({type:'diagram-subprogram-file',revision,action:kind});
            return;
        }
        if (kind==='textHelp') {commandReference(project.controller);return;}
        if (Object.hasOwn(view,kind)) {setViewOption(kind,!view[kind]);return;}
        if (kind==='connect' || kind==='stop') {bridge.send({type:kind,revision});return;}
        if (kind==='compile'||kind==='upload'||kind==='open2d'||kind==='run2d') {
            if (busy && kind!=='open2d') return;
            const state=flushCompile();
            if (kind!=='open2d' && state.errors.length) {focusLocation(state.errors[0]);return;}
            publish(kind);
            return;
        }
        if (bridge.embedded) {publish('file',{action:kind});return;}
        if (kind==='new') {
            edit(()=>{project=emptyProject(project.controller,project.spikeProfile);active='main';selected=null;});
            refresh();
        } else if (kind==='open') {
            const input=document.createElement('input');
            input.type='file';
            input.accept='.rmdiagram';
            input.onchange=async()=>{
                try { if (input.files.length) {load(JSON.parse(await input.files[0].text()));schedulePublish();} }
                catch (error) {setStatus(error.message,true);}
            };
            input.click();
        } else if (kind==='exportCpp' || kind==='exportPython') {
            if (!flushCompile().errors.length) downloadable(isPython()?'program.py':'program.cpp',result.code);
        } else if (kind==='save' || kind==='saveAs') downloadable('program.rmdiagram',JSON.stringify(project,null,2));
    }
    function toggleMenu(menu,trigger,open) {
        const panel=$(menu), anchor=$(trigger);
        panel.hidden=!open;
        panel.style.left=anchor.offsetLeft+'px';
        anchor.setAttribute('aria-expanded',String(open));
    }
    function openSubprogramExport(kind) {
        const dialog=$('subprogramExport'), select=$('subprogramToSave');
        if (!project.functions.length || dialog.open || $('definition').open) return;
        const item=activeItem();
        const current=definitionFor(active) || (item?.kind==='call' && definitionFor(item.fields.functionId));
        select.replaceChildren(...project.functions.map(fn=>new Option(fn.name,fn.id)));
        if (current) select.value=current.id;
        let choices=$('rmChoices');
        if(!choices){choices=document.createElement('div');choices.id='rmChoices';select.closest('label').after(choices)}
        const multi=kind==='saveSubprogramLibrary';
        select.closest('label').hidden=multi;select.disabled=multi;
        choices.replaceChildren();choices.style.cssText='max-height:48vh;overflow:auto';
        if(multi)for(const fn of project.functions){
            const l=document.createElement('label'),c=document.createElement('input');
            c.type='checkbox';c.checked=select.value===fn.id;c.value=fn.id;
            l.style.cssText='display:flex;align-items:center;gap:8px;padding:8px';c.style.width='auto';
            l.append(c,document.createTextNode(fn.name));choices.append(l)
        }
        subprogramExportAction=kind;
        dialog.showModal();
        select.focus();
    }
    function importSubprogram(file) {
        inlineEditor?.apply();
        const imported=subprograms.importSubprogram(project,file,newId);
        edit(()=>{
            project.functions.push(...imported.functions);
            project.tasks.push(...imported.tasks);
            active=imported.entryId;
            selected=null;
        },false);
        refresh();
        canvas.resetView();
        clearTimeout(timer);
        publish();
        if (!result.errors.length) setStatus('Подпрограмма загружена.');
    }
    function incoming(message) {
        try {
            switch (message.type) {
                case 'ev3-preview':ev3Preview.receive(message);break;
                case 'e6-preview':e6Preview.receive(message);break;
                case 'initialize':case 'load':
                    revision=String(message.revision ?? '0');
                    if (message.robot) robot=message.robot;
                    if (typeof message.scene3D==='boolean') scene3D=message.scene3D;
                    load(message.project?.format==='robomost-diagram'?message.project:emptyProject(robot.controller));
                    if (typeof message.dark==='boolean') setTheme(message.dark,message.blue);
                    ready=true;
                    bridge.send({type:'initialized',revision});
                    publishMenuState();
                    publish('change',{initial:true});
                    break;
                case 'ports':
                    robot=message.robot || {};
                    if (robot.programPortNames) project.portNames=copy(robot.programPortNames);
                    if (robot.programInitialSensorModes) project.initialSensorModes=copy(robot.programInitialSensorModes);
                    paintInspector();
                    schedulePublish();
                    break;
                case 'theme':setTheme(message.dark,message.blue);break;
                case 'activate':paintCanvas();break;
                case 'action':action(message.action);break;
                case 'diagram-subprogram-import':
                    if (String(message.revision)===revision && !$('definition').open && !$('subprogramExport').open)
                        importSubprogram(message.subprogram);
                    break;
                case 'diagram-subprogram-status':
                    if (String(message.revision)===revision) setStatus(message.text);
                    break;
                case 'diagram-paste':
                    if (String(message.revision)===revision && !$('definition').open) pasteSelection(message.clipboard,message.position);
                    break;
                case 'flush':
                    inlineEditor?.apply();
                    clearTimeout(timer);
                    publish('state',{requestId:String(message.requestId)});
                    break;
                case 'connection':
                    $('connect').textContent=message.connected ? (message.name || 'Робот подключён') : 'Подключить';
                    $('connect').setAttribute('aria-pressed',String(!!message.connected));
                    break;
                case 'busy':
                    busy=!!message.busy;
                    if (busy) statusText=message.text || 'Компиляция…';
                    flushCompile();
                    break;
                case 'result':
                    busy=false;
                    flushCompile();
                    setStatus(message.text || message.error || 'Готово',!!message.error);
                    break;
                case 'error':setStatus(message.message || 'Ошибка',true);break;
            }
        } catch (error) {
            setStatus(error.message,true);
            bridge.send({type:'error',revision,message:error.message});
        }
    }

    $('search').addEventListener('input',paintPalette);
    $('palette').addEventListener('scroll',()=>closePaletteMenu());
    $('paletteCommandMenu').addEventListener('keydown',event=>{
        if (event.key==='Escape') {
            event.preventDefault();
            closePaletteMenu(true);
        }
    });
    document.addEventListener('pointerdown',event=>{
        if (!event.target.closest('#paletteCommandMenu')) closePaletteMenu();
    });
    window.addEventListener('blur',()=>closePaletteMenu());
    $('paletteShowAll').onclick=()=>{
        showAll=!showAll;
        $('paletteShowAll').setAttribute('aria-pressed',String(showAll));
        $('paletteShowAll').textContent=showAll?'Только основные команды':'Показать все команды';
        paintPalette();
    };
    $('file').onclick=()=>toggleMenu('fileMenu','file',$('fileMenu').hidden);
    $('toggleView').onclick=()=>toggleMenu('viewMenu','toggleView',$('viewMenu').hidden);
    document.addEventListener('click',event=>{
        if (inlineEditor && !inlineEditor.form.contains(event.target)) inlineEditor.apply();
    },true);
    window.addEventListener('blur',()=>inlineEditor?.apply());
    document.addEventListener('click',event=>{
        if (!event.target.closest('#fileMenu,#file')) toggleMenu('fileMenu','file',false);
        if (!event.target.closest('#viewMenu,#toggleView')) toggleMenu('viewMenu','toggleView',false);
    });
    for (const input of document.querySelectorAll('[data-view]'))
        input.onchange=()=>setViewOption(input.dataset.view,input.checked);
    for (const item of document.querySelectorAll('[data-action]')) {
        if (item.dataset.action.startsWith('example')) item.hidden=!bridge.embedded;
        item.onclick=()=>action(item.dataset.action);
    }
    $('zoomIn').onclick=()=>canvas.zoomIn();
    $('zoomOut').onclick=()=>canvas.zoomOut();
    $('fit').onclick=()=>canvas.fit();
    $('undo').onclick=()=>undo();
    $('redo').onclick=()=>undo(true);
    $('propertiesTab').onclick=()=>{selectionPanel='properties';paintInspector();};
    $('portsTab').onclick=()=>{selectionPanel='ports';paintInspector();};
    $('textHelp').onclick=()=>action('textHelp');
    $('toggleCode').onclick=toggleCode;
    $('closeCode').onclick=()=>{toggleCode();$('canvas').focus({preventScroll:true});};
    $('copyCode').onclick=()=>{
        if (bridge.embedded) {publish();bridge.send({type:'copy-code',revision,language:['E6','M6','E7'].includes(project.controller)?e6Preview.language():ev3Preview.language()});}
        else navigator.clipboard?.writeText(result.code).then(()=>setStatus('Код скопирован')).catch(()=>setStatus('Выдели и скопируй код.'));
    };
    for (const [type,label] of types) $('returnType').add(new Option(label,type));
    $('newDiagram').onclick=()=>openDefinition();
    $('definitionKind').onchange=changeDefinitionKind;
    $('definitionForm').onsubmit=saveDefinition;
    $('cancelDefinition').onclick=()=>$('definition').close();
    $('deleteDefinition').onclick=()=>deleteDefinition(editingDefinition?.id);
    $('addParameter').onclick=()=>addParameter();
    $('subprogramExportForm').onsubmit=event=>{
        event.preventDefault();
        const ids=subprogramExportAction==='saveSubprogramLibrary'?[...$('rmChoices').querySelectorAll('input:checked')].map(e=>e.value):[$('subprogramToSave').value];
        if(!ids.length){$('rmChoices').querySelector('input')?.focus();return}
        const record=subprograms.exportSubprogram(project,ids[0],ids.slice(1));
        $('subprogramExport').close();
        if(subprogramExportAction==='saveSubprogramLibrary'){
            try{
                const key='rm.subs.'+project.platform,all=JSON.parse(localStorage.getItem(key)||'[]');
                if(all.some(a=>a.name===record.name)&&!confirm('Заменить «'+record.name+'»?'))return;
                localStorage.setItem(key,JSON.stringify([record,...all.filter(a=>a.name!==record.name)]));
                setStatus('Сохранено в коллекцию · '+record.name)
            }catch{setStatus('Не удалось сохранить коллекцию',true)}
        }else bridge.send({type:'diagram-subprogram-file',revision,action:subprogramExportAction,subprogram:record});
    };
    $('cancelSubprogramExport').onclick=()=>$('subprogramExport').close();
    document.addEventListener('keydown',event=>{
        if ($('reference').open) return;
        const ctrl=event.ctrlKey||event.metaKey;
        const key=event.key.toLowerCase();
        const editing=event.target.closest('input,textarea,select,[contenteditable]');
        const historyKey=key==='z'||key==='y' ? key : {KeyZ:'z',KeyY:'y'}[event.code];
        const clipboardKey=['x','c','v'].includes(key)?key:{KeyC:'c',KeyV:'v',KeyX:'x'}[event.code];
        if (key==='f5'||key==='f6'||key==='f7') {
            event.preventDefault();
            action(key==='f7'?'compile':key==='f6'?'upload':event.shiftKey?'stop':ctrl?'run2d':'open2d');
        } else if (isSaveShortcut(event)) {
            event.preventDefault();
            if (!event.repeat) action(event.shiftKey?'saveAs':'save');
        } else if (ctrl && historyKey && !event.altKey && !event.isComposing &&
                !editing && !$('definition').open && !event.defaultPrevented) {
            event.preventDefault();
            undo(historyKey==='y'||event.shiftKey);
        } else if (ctrl && clipboardKey && !event.altKey && !event.shiftKey && !event.isComposing &&
                !event.repeat && !event.defaultPrevented && !editing && !$('definition').open &&
                !event.target.closest('#codePanel') && !getSelection()?.toString()) {
            if(clipboardKey==='x'){
                if(copySelection()){
                    event.preventDefault();
                    removeSelection({type:'nodes',ids:clipboard.nodes.map(n=>n.id)});
                }
            } else if (clipboardKey==='c') {
                if (copySelection()) event.preventDefault();
            } else {
                event.preventDefault();
                const position=canvas.pastePosition();
                requestPaste(position);
            }
        } else if (key==='delete'&&!event.repeat&&!editing&&!event.defaultPrevented&&!$('definition').open) {
            event.preventDefault();
            removeSelection();
        }
    });

    const libraryBtn=document.createElement('button');
    libraryBtn.textContent='Коллекция';libraryBtn.title='Подпрограммы';
    $('newDiagram').after(libraryBtn);
    libraryBtn.onclick=()=>{
        const dlg=document.createElement('dialog');document.body.append(dlg);dlg.onclose=()=>dlg.remove();
        const add=(name,fn)=>{const b=document.createElement('button');b.textContent=name;b.style.cssText='display:block;width:100%;margin:7px 0;padding:9px';b.onclick=()=>{dlg.close();try{fn()}catch(e){setStatus(e.message,true)}};dlg.append(b);return b};
        add('Сохранить в коллекцию…',()=>openSubprogramExport('saveSubprogramLibrary')).disabled=!project.functions.length;
        for(const entry of JSON.parse(localStorage.getItem('rm.subs.'+project.platform)||'[]'))add('＋ '+entry.name,()=>importSubprogram(entry));
        add('Закрыть',()=>{});dlg.showModal()
    };
    bridge.onMessage(incoming);
    if (!bridge.embedded) {
        try {
            const saved=localStorage.getItem(storageKey);
            if (saved) project=JSON.parse(saved);
        } catch {}
    }
    try {load(project);} catch {load(emptyProject());}
    globalThis.RoboMostEditor={
        project:()=>copy(project),compile:flushCompile,load,action,incoming,
        canvas,addNode,selection:()=>selected,deleteLabel,removeSelected
    };
    bridge.send({type:'ready'});
})();
