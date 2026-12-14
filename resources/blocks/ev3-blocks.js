/* EV3 commands and typed sensor values for the original Scratch renderer. */
(function (root, factory) {
    const catalog = typeof module === 'object' && module.exports ? require('./ev3-catalog.js') : root.RoboMostCatalog;
    const api = factory(root, catalog);
    if (typeof module === 'object' && module.exports) module.exports = api;
    root.RoboMostBlocks = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function (root, catalog) {
    'use strict';
    let config = {}, Blockly;
    const escape = value => String(value).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[c]));
    const enums = {
        MotorPort: [['A','A'],['B','B'],['C','C'],['D','D'],['E','E'],['F','F']],
        SensorPort: [['S1','S1'],['S2','S2'],['S3','S3'],['S4','S4'],['S5','S5'],['S6','S6'],...Array.from({length:6},(_,i)=>['IN'+(i+1),'IN'+(i+1)])],
        BrickButton: [['вверх','Up'],['ввод','Enter'],['вниз','Down'],['вправо','Right'],['влево','Left'],['назад','Back']],
        LEDColor: [['выключен','Off'],['зелёный','Green'],['красный','Red'],['оранжевый','Orange'],['зелёный мигает','GreenFlash'],['красный мигает','RedFlash'],['оранжевый мигает','OrangeFlash'],['зелёный пульсирует','GreenPulse'],['красный пульсирует','RedPulse'],['оранжевый пульсирует','OrangePulse']],
        ColorSensorMode: [['отражение','ColorSensorMode::Reflected'],['внешний свет','ColorSensorMode::Ambient'],['цвет','ColorSensorMode::Color'],['сырое отражение','ColorSensorMode::ReflectedRaw'],['сырые RGB','ColorSensorMode::RGBRaw']],
        ScreenFont: [['обычный','ScreenFont::Normal'],['маленький','ScreenFont::Small'],['крупный','ScreenFont::Large'],['очень маленький','ScreenFont::Tiny']],
        ScreenIcon: [['информация','ScreenIcon::Info'],['предупреждение','ScreenIcon::Warning'],['ошибка','ScreenIcon::Error'],['галочка','ScreenIcon::Check'],['крестик','ScreenIcon::Cross'],['стрелка вверх','ScreenIcon::ArrowUp'],['стрелка вниз','ScreenIcon::ArrowDown'],['стрелка влево','ScreenIcon::ArrowLeft'],['стрелка вправо','ScreenIcon::ArrowRight'],['вопрос','ScreenIcon::Question'],['сердце','ScreenIcon::Heart'],['робот','ScreenIcon::Robot']],
        ColorID: [['нет цвета','NoColor'],['чёрный','Black'],['синий','Blue'],['зелёный','GreenColor'],['жёлтый','Yellow'],['красный','RedColor'],['белый','White'],['коричневый','Brown']],
        Function: Array.from({length:16}, (_,i)=>['задача '+(i+1),String(i+1)])
    };
    const icons = {motors:'wheel',sensors:'sensor',time:'controller',debug:'eye',screen:'controller',brick:'controller',sound:'bolt',tasks:'controller',communication:'wifi',files:'data',math:'operators'};
    const fieldTypes = new Set([...Object.keys(enums),'Identifier']);
    function aliases(type) {
        const value = type === 'MotorPort' ? config.motorAliases : type === 'SensorPort' ? config.sensorAliases : null;
        if (!value) return [];
        const entries = Array.isArray(value) ? value.map(x => [x.name || x.alias,x.port]) : Object.entries(value);
        return entries.filter(([name,port]) => typeof name === 'string' && /^[A-Za-z_][A-Za-z_0-9]*$/.test(name) && enums[type].some(o=>o[1]===port)).map(([name,port])=>[name+' ('+port+')',name]);
    }
    function options(type) {
        const count=config.controller==='SPIKE'?6:config.controller==='NXT'?3:4;
        if(type==='MotorPort') {
            const ports=[...enums.MotorPort.filter(([,value])=>value.charCodeAt(0)-65<count),
                ...aliases(type).filter(([,value])=>{
                    const raw=Array.isArray(config.motorAliases)
                        ? config.motorAliases.find(x=>(x.name||x.alias)===value)?.port : config.motorAliases?.[value];
                    return raw?.charCodeAt(0)-65<count;
                })];
            return ports;
        }
        if(type==='SensorPort')return config.controller==='SPIKE'?[...Array.from({length:6},(_,i)=>[String.fromCharCode(65+i),'IN'+(i+1)]),...aliases(type)]:[...enums.SensorPort.filter(([label,value])=>/^S[1-4]$/.test(value)),...aliases(type)];
        const entries=[...(enums[type]||[]),...aliases(type)];
        return entries.filter(([label,value])=>type==='BrickButton'?(config.controller==='NXT'?!['Up','Down'].includes(value):config.controller==='SPIKE'?['Left','Right','Enter'].includes(value):true):true);
    }
    function available(command,controller=config.controller) {
        return !['NXT','SPIKE'].includes(controller)||!(command.id==='SetLED'||command.id==='GetBatteryCurrent'||/^(?:GetIR|GetGyro|ResetGyro)/.test(command.id));
    }
    // Definitions stay registered so older projects retain their commands.
    const builtinMath = new Set(['SinDegrees','CosDegrees','Sign','std::sqrt','std::fabs','std::floor','std::ceil','round','std::exp','std::log','std::log10']);
    function visible(command) { return command.visible !== false && !command.simulationOnly && command.id !== 'Watch' && !builtinMath.has(command.id) && available(command); }
    function colour(category) { return catalog.categories.find(c=>c.id===category)?.colour || '#855cd6'; }
    function outputShape(block, type) {
        if (type === 'Void') { block.setPreviousStatement(true); block.setNextStatement(true); }
        else {
            block.setOutput(true,type === 'Any' ? null : type);
            if (block.setOutputShape) block.setOutputShape(type === 'Boolean' ? Blockly.OUTPUT_SHAPE_HEXAGONAL : Blockly.OUTPUT_SHAPE_ROUND);
        }
    }
    function decorate(block, category, returnType, tooltip) {
        block.setColour(colour(category));
        if (block.setColourSecondary) block.setColourSecondary(colour(category));
        block.setInputsInline(true); outputShape(block,returnType);
        if (tooltip) block.setTooltip(tooltip);
    }
    function fieldDropdown(B,type, selected) {
        const field = new B.FieldDropdown(()=>options(type));
        if (selected !== undefined && options(type).some(o=>o[1]===String(selected))) field.setValue(String(selected));
        return field;
    }
    function register(B, settings = {}) {
        Blockly=B; config={...settings};
        const variable = B.Blocks.data_variable;
        if (variable) {
            const initVariable = variable.init;
            variable.init = function () {
                initVariable.call(this);
                // Scratch labels this reporter as String, but its value can be numeric.
                this.outputConnection.setCheck(null);
            };
        }
        for (const command of catalog.commands) {
            B.Blocks[command.type] = {init() {
                const first=this.appendDummyInput('TITLE');
                const icon=config.icon || root.RoboBlocks?.icon;
                if (icon && B.FieldImage) first.appendField(new B.FieldImage(icon(icons[command.category] || 'sensor'),24,24,''));
                first.appendField(command.id==='std::mt19937'?'Начальное число случайных чисел':command.title);
                for (const arg of command.args) {
                    if (arg.type === 'Identifier' || arg.motorPorts && (!config.controller || config.controller === 'EV3')) {
                        const normalise = arg.motorPorts ? input => catalog.parseMotorPorts(input)?.join(', ') ?? input : undefined;
                        this.appendDummyInput().appendField(arg.label).appendField(new B.FieldTextInput(String(arg.default), normalise),arg.key);
                    }
                    else if (fieldTypes.has(arg.type)) this.appendDummyInput().appendField(arg.label).appendField(fieldDropdown(B,arg.type,arg.default),arg.key);
                    else {
                        const input=this.appendValueInput(arg.key).appendField(arg.label);
                        if (input.setCheck && arg.type !== 'Any' && arg.type !== 'String') input.setCheck(arg.type);
                    }
                }
                decorate(this,command.category,command.returnType,command.description+'\n'+command.notes);
            }};
        }
        const simple = (type, category, result, build, tooltip='') => {
            B.Blocks[type]={init(){build.call(this);decorate(this,category,result,tooltip);}};
        };
        simple('ev3_boolean','math','Boolean',function(){this.appendDummyInput().appendField(new B.FieldDropdown([['да','TRUE'],['нет','FALSE']]),'VALUE');});
        simple('ev3_button_mask','brick','Number',function(){this.appendDummyInput().appendField(new B.FieldDropdown([['любая кнопка','63'],['вверх','1'],['ввод','2'],['вниз','4'],['вправо','8'],['влево','16'],['назад','32']]),'VALUE');});
        simple('ev3_file_mode','files','Boolean',function(){this.appendDummyInput().appendField(new B.FieldDropdown([['перезаписать','FALSE'],['дописать','TRUE']]),'VALUE');});
        for (const [type,name,label,def] of [
            ['MotorPort','ev3_motor_port','мотор','B'],['SensorPort','ev3_sensor_port','датчик','S1'],
            ['BrickButton','ev3_button','кнопка','Enter'],['LEDColor','ev3_led','индикатор','Green'],
            ['ColorSensorMode','ev3_sensor_mode','режим','ColorSensorMode::Reflected'],
            ['ScreenFont','ev3_font','шрифт','ScreenFont::Normal'],['ScreenIcon','ev3_icon','значок','ScreenIcon::Info'],['ColorID','ev3_color','цвет','Black']]) {
            simple(name,type==='ColorID'?'sensors':'brick',type==='ColorID'?'Number':type,function(){this.appendDummyInput().appendField(label).appendField(fieldDropdown(B,type,def),'VALUE');});
        }
        simple('ev3_rgb','sensors','RGB',function(){
            this.appendDummyInput().appendField('RGB');
            for (const [key,label]of [['RED','красный'],['GREEN','зелёный'],['BLUE','синий'],['BACKGROUND','фон']])this.appendValueInput(key).setCheck('Number').appendField(label);
        },'Четыре сырых канала RGB. Для калибровки укажи измеренные значения, не проценты.');
        const components=[
            ['ev3_rgb_component','RGB','канал RGB',[['красный','red'],['зелёный','green'],['синий','blue'],['фон','background']]],
            ['ev3_hsv_component','HSV','канал HSV',[['тон H','hue'],['насыщенность S','saturation'],['яркость V','value']]],
            ['ev3_reflection_component','RawReflection','сырое отражение',[['отражение','light'],['фон','background']]],
            ['ev3_gyro_component','GyroReading','показания гироскопа',[['угол','angle'],['скорость','rate']]],
            ['ev3_beacon_component','IRBeacon','показания ИК-маяка',[['направление','heading'],['расстояние','distance']]],
            ['ev3_screen_component','ScreenSize','размер экрана',[['ширина','width'],['высота','height']]]
        ];
        for (const [type,valueType,label,fields]of components) simple(type,valueType==='ScreenSize'?'screen':'sensors','Number',function(){this.appendValueInput('VALUE').setCheck(valueType).appendField(label);this.appendDummyInput().appendField(new B.FieldDropdown(fields),'COMPONENT');});
        simple('ev3_beacon_detected','sensors','Boolean',function(){this.appendValueInput('VALUE').setCheck('IRBeacon').appendField('ИК-маяк обнаружен');});
        simple('ev3_list_channel','sensors','Any',function(){this.appendValueInput('VALUE').appendField('элемент списка');this.appendValueInput('INDEX').setCheck('Number').appendField('номер (от 1)');});
        simple('ev3_task','tasks','Task',function(){this.appendDummyInput().appendField('задача').appendField(new B.FieldDropdown(enums.Function),'TASK');});
        simple('ev3_task_start','tasks','Void',function(){this.appendDummyInput().appendField('запустить').appendField(new B.FieldDropdown(enums.Function),'TASK');});
        simple('ev3_shared_get','tasks','Number',function(){this.appendDummyInput().appendField('общее значение').appendField(new B.FieldTextInput('counter'),'NAME');});
        simple('ev3_shared_set','tasks','Void',function(){this.appendDummyInput().appendField('общее значение').appendField(new B.FieldTextInput('counter'),'NAME');this.appendValueInput('VALUE').setCheck('Number').appendField('установить');});
        return catalog;
    }
    function numericShadow(value=0){return '<shadow type="math_number"><field name="NUM">'+escape(value)+'</field></shadow>';}
    function rgbShadow(value=[0,0,0,0]) { return '<shadow type="ev3_rgb">'+['RED','GREEN','BLUE','BACKGROUND'].map((key,i)=>'<value name="'+key+'">'+numericShadow(value[i]??0)+'</value>').join('')+'</shadow>'; }
    function shadow(arg) {
        if (fieldTypes.has(arg.type)) { const value=config.controller==='SPIKE'&&arg.type==='SensorPort'?String(arg.default).replace(/^S([1-6])$/,'IN$1'):arg.default;return '<field name="'+arg.key+'">'+escape(value)+'</field>'; }
        let child;
        if (arg.editor==='buttonMask') child='<shadow type="ev3_button_mask"><field name="VALUE">'+escape(arg.default)+'</field></shadow>';
        else if (arg.editor==='fileWriteMode') child='<shadow type="ev3_file_mode"><field name="VALUE">'+(arg.default?'TRUE':'FALSE')+'</field></shadow>';
        else if (arg.type==='Boolean') child='<shadow type="ev3_boolean"><field name="VALUE">'+(arg.default?'TRUE':'FALSE')+'</field></shadow>';
        else if (arg.type==='RGB') child=rgbShadow(arg.default);
        else if (arg.type==='Task') child='<shadow type="ev3_task"><field name="TASK">'+escape(arg.default)+'</field></shadow>';
        else if (arg.type==='String') child='<shadow type="text"><field name="TEXT">'+escape(arg.default)+'</field></shadow>';
        else child=numericShadow(typeof arg.default==='number'?arg.default:0);
        return '<value name="'+arg.key+'">'+child+'</value>';
    }
    function blockXml(command) { return '<block type="'+command.type+'" gap="16">'+command.args.map(shadow).join('')+'</block>'; }
    function helperXml(type, values='') { return '<block type="'+type+'" gap="16">'+values+'</block>'; }
    function valueInput(name,child) { return '<value name="'+name+'">'+child+'</value>'; }
    function commandShadow(id) { return '<shadow type="'+catalog.byId[id].type+'">'+catalog.byId[id].args.map(shadow).join('')+'</shadow>'; }
    function helpers(category) {
        if(category==='sensors')return helperXml('ev3_rgb', ['RED','GREEN','BLUE','BACKGROUND'].map(k=>valueInput(k,numericShadow())).join(''))+
            [['ev3_rgb_component','GetColorRGBRaw'],['ev3_hsv_component','GetColorHSV'],['ev3_reflection_component','GetColorReflectionRaw'],['ev3_gyro_component','GetGyroAngleAndRate'],['ev3_beacon_component','GetIRBeacon'],['ev3_beacon_detected','GetIRBeacon']].filter(([type,id])=>available(catalog.byId[id])).map(([type,id])=>helperXml(type,valueInput('VALUE',commandShadow(id)))).join('')+
            helperXml('ev3_list_channel',valueInput('VALUE',commandShadow('GetSensorValues'))+valueInput('INDEX',numericShadow(1)));
        if(category==='screen')return helperXml('ev3_screen_component',valueInput('VALUE',commandShadow('GetScreenSize')));
        if(category==='tasks')return (root.RoboBlocks?.taskPalette?.() || helperXml('ev3_task_start'))+helperXml('ev3_shared_get')+helperXml('ev3_shared_set',valueInput('VALUE',numericShadow(0)));
        if(category==='brick')return helperXml('ev3_boolean');
        return '';
    }
    function categoryXml(id) {
        let previous='';
        return catalog.commands.filter(c=>c.category===id&&visible(c)).map(command=>{
            const heading=id==='sensors' && command.group!==previous?'<label text="'+escape(config.controller==='SPIKE'&&command.group==='I2C и NXT'?'Показания датчиков':command.group)+'"/>':'';
            previous=command.group;return heading+blockXml(command);
        }).join('')+helpers(id);
    }
    function toolboxXml() { return '<xml>'+catalog.categories.filter(c=>c.id!=='debug').map(c=>'<category name="'+escape(c.name)+'" id="'+c.id+'" colour="'+c.colour+'">'+categoryXml(c.id)+'</category>').join('')+'</xml>'; }
    function toolbox() { return {kind:'categoryToolbox',contents:catalog.categories.filter(c=>c.id!=='debug').map(c=>({kind:'category',id:c.id,name:c.name,colour:c.colour,contents:catalog.commands.filter(x=>x.category===c.id&&visible(x)).map(command=>({kind:'block',type:command.type}))}))}; }
    function setOptions(settings={}) {
        config={...config,...settings};
        if(!Blockly)return;
        for(const workspace of Blockly.Workspace.getAll?.() || []) for(const block of workspace.getAllBlocks?.(false) || []) {
            const command=catalog.byType[block.type];
            if(!command)continue;
            for(const arg of command.args.filter(a=>a.type==='MotorPort'||a.type==='SensorPort')) {
                const field=block.getField(arg.key),current=field?.getValue();if(!(field instanceof Blockly.FieldDropdown))continue;
                field.menuGenerator_=()=>{const opts=options(arg.type);if(current&&!opts.some(o=>o[1]===current))opts.push(['Недоступное имя '+current,current]);return opts;};
            }
        }
    }
    function field(block,key,fallback) { let value=block.getFieldValue(key);if(value===undefined||value===null||value==='')return fallback;try {if(/^"/.test(value))return JSON.parse(value);}catch{}return value; }
    function toAst(block,input) {
        const command=catalog.byType[block.type];
        if(command) return {type:'command',id:command.id,args:command.args.map(arg=>{
            if(arg.type==='Identifier')return {type:'literal',value:String(field(block,arg.key,arg.default))};
            if(arg.type==='Function')return {type:'taskFunction',id:String(field(block,arg.key,arg.default))};
            if(arg.motorPorts)return {type:'enum',enumType:arg.type,value:String(block.getFieldValue(arg.key) ?? arg.default)};
            if(fieldTypes.has(arg.type))return {type:'enum',enumType:arg.type,value:String(field(block,arg.key,arg.default))};
            return input(arg.key,arg.default);
        })};
        if(block.type==='ev3_boolean'||block.type==='ev3_file_mode')return {type:'literal',value:field(block,'VALUE','TRUE')==='TRUE'};
        if(block.type==='ev3_button_mask')return {type:'literal',value:Number(field(block,'VALUE','63'))};
        const enumHelpers={ev3_motor_port:'MotorPort',ev3_sensor_port:'SensorPort',ev3_button:'BrickButton',ev3_led:'LEDColor',ev3_sensor_mode:'ColorSensorMode',ev3_font:'ScreenFont',ev3_icon:'ScreenIcon',ev3_color:'ColorID'};
        if(enumHelpers[block.type])return {type:'enum',enumType:enumHelpers[block.type],value:String(field(block,'VALUE',options(enumHelpers[block.type])[0]?.[1]||''))};
        if(block.type==='ev3_rgb')return {type:'rgb',channels:['RED','GREEN','BLUE','BACKGROUND'].map(k=>input(k,0))};
        const structs={ev3_rgb_component:'RGB',ev3_hsv_component:'HSV',ev3_reflection_component:'RawReflection',ev3_gyro_component:'GyroReading',ev3_beacon_component:'IRBeacon',ev3_screen_component:'ScreenSize',ev3_beacon_detected:'IRBeacon'};
        if(structs[block.type])return {type:'component',structType:structs[block.type],property:block.type==='ev3_beacon_detected'?'detected':String(field(block,'COMPONENT','')),value:input('VALUE',0)};
        if(block.type==='ev3_list_channel')return {type:'listItem',list:input('VALUE',0),index:input('INDEX',1)};
        if(block.type==='ev3_task')return {type:'taskRef',id:String(field(block,'TASK','1'))};
        if(block.type==='ev3_task_start')return {type:'taskStart',id:String(field(block,'TASK','1'))};
        if(block.type==='ev3_shared_get')return {type:'sharedGet',name:String(field(block,'NAME','counter'))};
        if(block.type==='ev3_shared_set')return {type:'sharedSet',name:String(field(block,'NAME','counter')),value:input('VALUE',0)};
        return undefined;
    }
    return {register,setOptions,available,visible,toAst,blockXml,categoryXml,toolboxXml,toolbox,catalog,enums,escape};
});
