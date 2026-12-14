/* The original ZMROBO Scratch renderer with EV3 commands and C++ generation. */
'use strict';
const $ = id => document.getElementById(id), bridge = globalThis.RoboMostNative;
let controller='EV3';
const startReference = {groups:[{id:'brick',name:'EV3',color:'#855cd6',icon:'controller'}],blocks:[{
    id:'rc_start',group:'brick',text:'задача {TASK}',output:'hat',args:[{name:'TASK',kind:'dropdown',value:1,options:Array.from({length:16},(_,i)=>[String(i+1),i+1])}]
}]};
RoboBlocks.register(Blockly, startReference, {commands:[]});
RoboMostBlocks.register(Blockly,{icon:RoboBlocks.icon});
const escape = RoboBlocks.escape;
function category(id,name,colour,contents,custom='') {
    return '<category id="'+id+'" name="'+escape(name)+'" colour="'+colour+'" secondaryColour="'+colour+'"'+RoboMostIcons.attribute(id,colour)+(custom?' custom="'+custom+'"':'')+'>'+contents+'</category>';
}
function toolbox() {
    const api=RoboMostBlocks, meta=RoboMostCatalog.categories;
    const commands=id=>api.categoryXml(id), colour=id=>meta.find(c=>c.id===id)?.colour||'#855cd6';
    const start='<block type="rc_start" gap="36"><field name="TASK">1</field></block>';
    return '<xml>'+category('brick',controller,colour('brick'),start+commands('brick')+commands('time'))+
        category('motors','Мотор',colour('motors'),commands('motors'))+
        category('screen','Экран',colour('screen'),commands('screen'))+category('sound','Звуки',colour('sound'),commands('sound'))+
        category('sensors','Датчики',colour('sensors'),commands('sensors'))+category('communication','Связь',colour('communication'),commands('communication'))+
        category('control','Управление','#ffab19',RoboBlocks.builtin.control())+
        category('math','Математика','#59c059',RoboBlocks.builtin.operators()+commands('math'))+
        category('variables','Переменные','#ff8c1a','','RC_VARIABLES')+category('procedures','Мои блоки','#ff6680','','RC_PROCEDURES')+
        category('tasks','Задачи',colour('tasks'),commands('tasks'))+
        category('files','Файлы',colour('files'),commands('files'))+'</xml>';
}
const media=new URL('vendor/robocode-media/',document.querySelector('link[rel=stylesheet]').href).href;
const workspace=Blockly.inject('workspace',{toolbox:toolbox(),media,trashcan:false,scrollbars:true,sounds:false,
    grid:{spacing:40,length:40,colour:'#393d51',snap:false},zoom:{controls:false,wheel:true,startScale:.8,maxScale:1.6,minScale:.2,scaleSpeed:1.1}});
const layout=RoboLayout(workspace,Blockly,null);
let navigation=null, editingProcedure=null, loading=false, loadError=false, timer, lastResult={code:'',errors:[],warnings:[]}, robot={}, metadata={};
let initialized=!bridge.embedded, busy=false, revision='0';
const actionButtons=['compile','upload'];
const status=(text,error=false)=>{$('status').textContent=text;$('status').classList.toggle('error',error);};
const ev3Preview = RoboMostEv3CodeLanguage($('ev3CodeLanguage'), $('code'), message=>bridge.send(message), ()=>publish());
function project(){return {...metadata,format:'robomost-blocks',version:1,platform:'ev3',language:'cpp',controller,workspace:{xml:Blockly.Xml.domToText(Blockly.Xml.workspaceToDom(workspace))}};}
function generatorOptions(){
    const motorAliases={},sensorAliases={};
    for(const [port,name]of Object.entries(robot.motorNames||{}))if(name&&/^[A-F]$/.test(port)&&port.charCodeAt(0)-65<(controller==='SPIKE'?6:controller==='NXT'?3:4))motorAliases[name]=port;
    for(let n=1;n<=(controller==='SPIKE'?6:4);n++){
        const name=robot.sensorNames?.[String(n)]??robot.sensors?.find(s=>Number(s.port)===n)?.name;
        if(name)sensorAliases[name]='S'+n;
    }
    return {motorAliases,sensorAliases,controller,programPorts:!!robot.programPortNames};
}
function compile(){
    const ast=RoboBlocks.workspaceToProgram(workspace,controller);
    const generated=RoboMostGenerator.generate(ast,generatorOptions());
    return {...generated,code:generated.code??generated.source??'',errors:generated.errors||[],warnings:generated.warnings||[],ast};
}
function diagnosticText(value){return typeof value==='string'?value:value?.message||String(value);}
function render(){
    try{lastResult=compile();}
    catch(error){lastResult={code:'',errors:[{message:error.message,blockId:error.blockId}],warnings:[]};}
    const errors=lastResult.errors.map(diagnosticText),warnings=lastResult.warnings.map(diagnosticText);
    const selectable=bridge.embedded && controller==='EV3';
    $('defaultCodeLanguage').hidden=selectable;
    $('uploadLanguage').hidden=!selectable;
    $('uploadLanguage').disabled=busy||!!errors.length;
    if (!ev3Preview.display(lastResult.code,revision,selectable,!$('codePane').hidden,!!errors.length))
        $('code').innerHTML=RoboMostCppHighlight(lastResult.code);
    $('compatibility').textContent=[...errors,...warnings].join('\n');
    $('compatibility').classList.toggle('error',!!errors.length);
    for(const id of actionButtons)$(id).disabled=busy||!!errors.length||(id==='upload'&&controller!=='EV3');
    $('upload').title=controller!=='EV3'?'Загрузка на настоящий '+controller+' пока недоступна · F6':'Скомпилировать и загрузить без запуска · F6';
    if(!busy)status(errors[0]||'Готово',!!errors.length);
    navigation?.update();
    return lastResult;
}
function publish(type='change',extra={}){
    const generated=render();
    bridge.send({type,revision,project:project(),code:generated.code,errors:generated.errors,warnings:generated.warnings,...extra});
}
function changed(){
    if(loading||loadError)return;
    render();
    clearTimeout(timer);
    timer=setTimeout(()=>{
        if(!initialized)return;
        publish();
        if(!bridge.embedded)try{localStorage.setItem('robomost-blocks-project',JSON.stringify(project()));}catch{}
    },60);
}
function load(p,initial=false){
    if(p?.format!=='robomost-blocks'||p.version!==1||p.controller!=='EV3'||typeof p.workspace?.xml!=='string'||JSON.stringify(p).length>2097152)
        throw Error('Неверный формат программы из блоков.');
    const previous=project(),saved=metadata;
    clearTimeout(timer); loading=true;Blockly.Events.disable();
    try{
        workspace.clear();metadata={...p};delete metadata.workspace;
        controller=p.controller;$('controller').value=controller;$('connect').title='Подключить настоящий '+controller;$('connect').disabled=controller==='SPIKE';
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});workspace.updateToolbox(toolbox());
        RoboBlocks.loadXml(Blockly.Xml.textToDom(p.workspace.xml),workspace);
        workspace.clearUndo();
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
        for(const block of workspace.getAllBlocks())if(block.type==='rc_start')block.setFieldValue(controller,'DEVICE');
        layout.apply();
        $('projectName').textContent=p.name||p.title||'Программа из блоков';
    }catch(error){
        workspace.clear();metadata=saved;controller=previous.controller;$('controller').value=controller;
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});workspace.updateToolbox(toolbox());
        RoboBlocks.loadXml(Blockly.Xml.textToDom(previous.workspace.xml),workspace);throw error;
    }finally{Blockly.Events.enable();loading=false;}
    loadError=false;render();
    if(initial&&bridge.embedded)publish('change',{initial:true});
}
function promptDialog(message, value, callback, confirm = false) { const d = $('prompt'); $('promptLabel').textContent = message; $('promptValue').value = value || ''; $('promptValue').hidden = confirm; d.onclose = () => callback(confirm ? d.returnValue === 'ok' : d.returnValue === 'ok' ? $('promptValue').value : null); d.returnValue = 'cancel'; d.showModal(); if (!confirm)
    $('promptValue').focus(); }
Blockly.prompt = (message, value, callback) => promptDialog(message, value, callback);
Blockly.confirm = (message, callback) => promptDialog(message, '', callback, true);
Blockly.alert = (message, callback) => promptDialog(message, '', () => callback?.(), true);
function newVariable(type) { promptDialog(type === 'list' ? 'Имя списка:' : 'Имя переменной:', '', name => { if (name === null)
    return; if (!RoboMostGenerator.identifier(name)) {
    status('Имя должно быть допустимым именем C++ без пробелов.', true);
    return;
} if (workspace.getAllVariables().some(v => v.name === name)) {
    status('Такое имя уже существует.', true);
    return;
} workspace.createVariable(name, type); RoboBlocks.refresh(workspace); changed(); }); }
function createProcedure(mutation, callback) { if (!mutation?.getAttribute)
    mutation = null; editingProcedure = mutation ? { mutation, callback } : null; $('procedureError').textContent = ''; $('procedureName').value = mutation ? mutation.getAttribute('proccode').replace(/\s*%[snb]/g, '').trim() : 'MyFunction'; $('procedureArgs').value = mutation ? JSON.parse(mutation.getAttribute('argumentnames') || '[]').join(', ') : ''; $('procedureReturns').checked = mutation ? RoboBlocks.returnsValue(Blockly.Procedures.getDefineBlock(mutation.getAttribute('proccode'),workspace)) : false; $('procedureDialog').showModal(); $('procedureName').focus(); }
$('procedureCancel').onclick = () => $('procedureDialog').close();
$('procedureCreate').onclick = () => {
    const name = $('procedureName').value.trim(), args = $('procedureArgs').value.split(',').map(x => x.trim()).filter(Boolean), all = [name, ...args];
    if (all.some(x => !RoboMostGenerator.identifier(x)) || new Set(all).size !== all.length || all.some(x => workspace.getAllVariables().some(v => v.name === x))) {
        $('procedureError').textContent = 'Проверь имена: без пробелов, повторов и совпадений с переменными.';
        return;
    }
    const existing = workspace.getTopBlocks(false).filter(b => b.type === 'procedures_definition').map(b => b.getInputTargetBlock('custom_block')?.mutationToDom().getAttribute('proccode').replace(/\s*%[snb]/g, '').trim());
    if (existing.includes(name) && (!editingProcedure || editingProcedure.mutation.getAttribute('proccode').replace(/\s*%[snb]/g, '').trim() !== name)) {
        $('procedureError').textContent = 'Блок с таким именем уже есть.';
        return;
    }
    if (editingProcedure) {
        const xml = Blockly.Xml.textToDom('<xml>' + RoboBlocks.procedureXml(name, args) + '</xml>'), mutation = xml.querySelector('mutation'), oldNames = JSON.parse(editingProcedure.mutation.getAttribute('argumentnames') || '[]'), oldIds = JSON.parse(editingProcedure.mutation.getAttribute('argumentids') || '[]');
        const newIds = args.map((_, i) => oldIds[i] || 'arg_' + i + '_' + name);
        mutation.setAttribute('argumentids', JSON.stringify(newIds));
        const oldCode = editingProcedure.mutation.getAttribute('proccode'), prototype = Blockly.Procedures.getPrototypeBlock(oldCode, workspace), def = prototype?.getParent();
        if (def)
            for (const b of def.getDescendants())
                if (b.type.startsWith('argument_reporter_')) {
                    const index = oldNames.indexOf(b.getFieldValue('VALUE'));
                    if (index >= 0 && args[index])
                        b.setFieldValue(args[index], 'VALUE');
                }
        if (def) def.data = $('procedureReturns').checked ? 'robomost:return' : null;
        editingProcedure.callback(mutation);
        editingProcedure = null;
    }
    else {
        const xml=Blockly.Xml.textToDom('<xml>' + RoboBlocks.procedureXml(name, args) + '</xml>');
        if ($('procedureReturns').checked) { const data=document.createElement('data');data.textContent='robomost:return';xml.firstChild.appendChild(data); }
        Blockly.Xml.domToWorkspace(xml, workspace);
    }
    $('procedureDialog').close();
    RoboBlocks.refresh(workspace);
    changed();
};
RoboBlocks.bind(workspace, { variable: newVariable, procedure: createProcedure });
workspace.addChangeListener(e => { if (e.type !== Blockly.Events.UI && e.type !== 'ui')
    changed(); });
new ResizeObserver(() => { layout.apply(); navigation?.update(); }).observe($('workspace'));

navigation=RoboMostNavigation(workspace,Blockly,layout);
$('controller').disabled=bridge.embedded;$('controller').onchange=()=>{if(bridge.embedded){$('controller').value=controller;return;}const p=project();p.controller=$('controller').value;load(p);changed();};
$('fileMenuButton').onclick=()=>{const open=$('fileMenu').hidden;$('fileMenu').hidden=!open;$('fileMenuButton').setAttribute('aria-expanded',String(open));};
document.addEventListener('click',event=>{if(!event.target.closest('.fileMenu')){$('fileMenu').hidden=true;$('fileMenuButton').setAttribute('aria-expanded','false');}});
function action(kind){
    $('fileMenu').hidden=true;
    if(kind==='connect'){if(controller==='SPIKE'){status('Подключение настоящего SPIKE пока недоступно.',true);return;}bridge.send({type:'connect'});return;}
    if(kind==='stop'){bridge.send({type:'stop'});return;}
    if(busy&&['compile','upload','run2d'].includes(kind))return;
    clearTimeout(timer);workspace.cancelCurrentGesture?.();
    if(kind==='upload'&&controller!=='EV3'){status('Загрузка на настоящий '+controller+' пока недоступна · F6',true);return;}
    if(kind==='connect'&&controller==='SPIKE'){status('SPIKE доступен в 2D-модели. Подключение настоящего хаба пока недоступно.',true);return;}
    if(['compile','upload','open2d','run2d'].includes(kind)){
        const result=render();
        if(kind!=='open2d'&&result.errors.length){
            const first=result.errors[0];if(first?.blockId)workspace.getBlockById(first.blockId)?.select();
            status(diagnosticText(first),true);return;
        }
        publish(kind);return;
    }
    if(bridge.embedded){publish('file',{action:kind});return;}
    if(kind==='new'){
        promptDialog('Создать новую программу из блоков?','',yes=>{if(yes){load(RoboBlocks.defaultProject(controller));changed();}},true);return;
    }
    if(kind==='open'){
        const input=document.createElement('input');input.type='file';input.accept='.json';
        input.onchange=async()=>{try{load(JSON.parse(await input.files[0].text()));changed();}catch(error){status(error.message,true);}};input.click();return;
    }
    if(['save','saveAs','exportCpp'].includes(kind)){
        const generated=render(),data=kind==='exportCpp'?generated.code:JSON.stringify(project(),null,2);
        const link=document.createElement('a'),url=URL.createObjectURL(new Blob([data],{type:'text/plain;charset=utf-8'}));
        link.href=url;link.download=kind==='exportCpp'?'program.cpp':'program.blocks.json';link.click();setTimeout(()=>URL.revokeObjectURL(url),0);
        status('Файл подготовлен');
    }
}
for(const kind of ['new','open','save','saveAs','compile','upload','stop','connect'])$(kind).onclick=()=>action(kind);
$('simulate').onclick=()=>action('open2d');$('export').onclick=()=>action('exportCpp');
$('uploadLanguage').onclick=()=>bridge.send({type:'ev3-upload-menu',revision});
$('toggleCode').addEventListener('click',()=>render());
$('copyCode').onclick=()=>{
    if(bridge.embedded){publish();bridge.send({type:'copy-code',language:ev3Preview.language()});status('Код скопирован');}
    else if(navigator.clipboard)navigator.clipboard.writeText(lastResult.code).then(()=>status('Код скопирован')).catch(()=>status('Выдели и скопируй текст C++.'));
};
document.addEventListener('keydown',event=>{
    if(event.shiftKey&&event.key==='F5'){
        event.preventDefault();event.stopPropagation();action('stop');
    }else if((event.ctrlKey||event.metaKey)&&event.key==='F5'){
        event.preventDefault();event.stopPropagation();action('run2d');
    }else if(event.key==='F6'||event.key==='F7'||event.key==='F5'){
        event.preventDefault();event.stopPropagation();action(event.key==='F6'?'upload':event.key==='F7'?'compile':'open2d');
    }else if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==='s'){
        event.preventDefault();event.stopPropagation();action(event.shiftKey?'saveAs':'save');
    }
});
function incoming(message){
    try{
        if(message.type==='ev3-preview')ev3Preview.receive(message);
        else if(message.type==='initialize'||message.type==='load'){
            if(workspace.isDragging?.())workspace.cancelCurrentGesture?.();
            revision=String(message.revision??'0');
            robot=message.robot||robot;if(robot.controller&&robot.controller!=='EV3')throw Error('Выбери программу для '+robot.controller+'.');RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
            load(message.project,true);initialized=true;
            if(typeof message.dark==='boolean')layout.setTheme(message.dark,message.blue);
            bridge.send({type:'initialized',revision});
        }else if(message.type==='ports'){
            robot=message.robot||{};if(robot.controller&&robot.controller!=='EV3')throw Error('Выбери программу для '+robot.controller+'.');RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
            workspace.getToolbox()?.refreshSelection?.();changed();
        }else if(message.type==='theme')layout.setTheme(message.dark,message.blue);
        else if(message.type==='activate'){
            requestAnimationFrame(()=>{layout.apply();workspace.startDragMetrics=workspace.getMetrics();workspace.scroll(0,0);navigation.update();});
        }
        else if(message.type==='action')action(message.action);
        else if(message.type==='flush'){
            clearTimeout(timer);workspace.cancelCurrentGesture?.();publish('state',{requestId:String(message.requestId)});
        }else if(message.type==='connection'){
            $('connectionDot').classList.toggle('connected',!!message.connected);
            $('connectionLabel').textContent=message.connected?(message.name||controller+' подключён'):'Подключить';
        }else if(message.type==='busy'){
            busy=!!message.busy;render();if(busy)status(message.text||'Компиляция…');
        }else if(message.type==='result'){
            busy=false;render();status(message.text||message.error||'Готово',!!message.error);
        }else if(message.type==='error')status(message.message||'Ошибка',true);
    }catch(error){loadError=true;status(error.message,true);bridge.send({type:'error',message:error.message});}
}
bridge.onMessage(incoming);
load(RoboBlocks.defaultProject(controller));
if(!bridge.embedded){try{const data=localStorage.getItem('robomost-blocks-project');if(data)load(JSON.parse(data));}catch(error){status(error.message,true);}}
globalThis.RoboEditor=globalThis.RoboMostEditor={workspace,layout,navigation,project,compile,load,action,createProcedure,editProcedure:createProcedure,incoming};
bridge.send({type:'ready'});
