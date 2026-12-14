/* A controller-owned Scratch document: SPIKE Python or NXT NXC. */
'use strict';
const $ = id => document.getElementById(id), bridge = globalThis.RoboMostNative;
const profile=globalThis.ControllerProfile,generator=globalThis.ControllerGenerator;
const controller=profile.controller;
const vex=globalThis.RoboMostVexCode?.isVex(controller) === true;
const vexLanguage=$('vexCodeLanguage');
let vexShowAll=false;
let metadata={};
const language=()=>vex?RoboMostVexCode.languageFor(controller,metadata.codeLanguage):profile.language;
globalThis.RoboMostBlocks=NativePlatformBlocks(profile);
const startReference = {groups:[{id:'brick',name:controller,color:'#855cd6',icon:'controller'}],blocks:[{
    id:'rc_start',group:'brick',text:'задача {TASK}',output:'hat',args:[{name:'TASK',kind:'dropdown',value:1,options:Array.from({length:16},(_,i)=>[String(i+1),i+1])}]
}]};
RoboBlocks.register(Blockly, startReference, {commands:[]});
RoboMostBlocks.register(Blockly,{icon:RoboBlocks.icon});
const escape = RoboBlocks.escape;
function category(id,name,colour,contents,custom='') {
    return '<category id="'+id+'" name="'+escape(name)+'" colour="'+colour+'" secondaryColour="'+colour+'"'+RoboMostIcons.attribute(vex&&id==='drive'?'route':id,colour)+(custom?' custom="'+custom+'"':'')+'>'+contents+'</category>';
}
function toolbox(){
 const start='<block type="rc_start" gap="36"><field name="TASK">1</field></block>';
 const hardware=profile.categories.map((c,i)=>{
  const content=(i===0?start:'')+RoboMostBlocks.categoryXml(c.id,command=>!vex||(command[language()]&&(vexShowAll||command.basic)));
  return content||!vex ? category(c.id,c.name,c.colour,content) : '';
 }).join('');
 const enums=Object.keys(profile.enums||{}).map(type=>'<block type="platform_'+type+'"></block>').join('');
 return '<xml>'+hardware+category('ports','Порты и значения','#855cd6',enums+'<block type="platform_boolean"></block><block type="platform_list"></block><block type="platform_print"></block>')+
 category('control','Управление','#ffab19',RoboBlocks.builtin.control())+category('math','Математика','#59c059',RoboBlocks.builtin.operators()+(controller==='NXT'?RoboMostBlocks.categoryXml('math'):''))+
 category('variables','Переменные','#ff8c1a','','RC_VARIABLES')+category('procedures','Мои блоки','#ff6680','','RC_PROCEDURES')+(controller==='NXT'?category('tasks','Задачи','#855cd6',RoboBlocks.taskPalette()):'')+'</xml>';
}
const media=new URL('vendor/robocode-media/',document.querySelector('link[rel=stylesheet]').href).href;
const workspace=Blockly.inject('workspace',{toolbox:toolbox(),media,trashcan:false,scrollbars:true,sounds:false,
    grid:{spacing:40,length:40,colour:'#393d51',snap:false},zoom:{controls:false,wheel:true,startScale:.8,maxScale:1.6,minScale:.2,scaleSpeed:1.1}});
const layout=RoboLayout(workspace,Blockly,null);
let navigation=null, editingProcedure=null, loading=false, loadError=false, timer, lastResult={code:'',errors:[],warnings:[]}, robot={};
let initialized=!bridge.embedded, busy=false, revision='0',physicalAvailable=false,physicalConnected=false;
const actionButtons=['compile','upload'];
const status=(text,error=false)=>{$('status').textContent=text;$('status').classList.toggle('error',error);};
function enhancedFirmware(){return Object.prototype.hasOwnProperty.call(robot,'nxtEnhancedFirmware')?robot.nxtEnhancedFirmware===true:metadata.nxtEnhancedFirmware===true;}
function project(){return {...metadata,...(controller==='NXT'?{nxtEnhancedFirmware:enhancedFirmware()}:{}),format:'robomost-blocks',version:1,platform:vex?'vex':'ev3',language:profile.language,controller,workspace:{xml:Blockly.Xml.domToText(Blockly.Xml.workspaceToDom(workspace))}};}
function generatorOptions(){
 const aliases={},motorAliases={},sensorAliases={};
 for(const [port,name]of Object.entries(robot.motorNames||{}))if(name){const value=controller==='SPIKE'?'port.'+port:'OUT_'+port;aliases[name]=value;motorAliases[name]=value;}
 for(const [port,name]of Object.entries(robot.sensorNames||{}))if(name){const value=controller==='SPIKE'?'port.'+String.fromCharCode(64+Number(port)):'IN_'+port;aliases[name]=value;sensorAliases[name]=value;}
 return {aliases,motorAliases,sensorAliases,controller,robot,codeLanguage:language(),programPorts:!!robot.programPortNames,enhancedFirmware:controller==='NXT'&&enhancedFirmware()};
}
function compile(){
    const ast=RoboBlocks.workspaceToProgram(workspace,controller);
    const generated=generator.generate(ast,generatorOptions());
    return {...generated,code:generated.code??generated.source??'',errors:generated.errors||[],warnings:generated.warnings||[],ast};
}
function diagnosticText(value){return typeof value==='string'?value:value?.message||String(value);}
function render(){
    try{lastResult=compile();}
    catch(error){lastResult={code:'',errors:[{message:error.message,blockId:error.blockId}],warnings:[]};}
    if(language()==='python')RoboPythonHighlight.render($('code'),lastResult.code);
    else $('code').innerHTML=vex?RoboMostCppHighlight(lastResult.code):RoboMostNxcHighlight(lastResult.code);
    if(vex) {
        vexLanguage.value=language();
        $('export').textContent=language()==='python'?'Экспорт Python…':'Экспорт C++…';
        $('toggleCode').textContent=language()==='python'?'Python':'C++';
    }
    const errors=lastResult.errors.map(diagnosticText),warnings=lastResult.warnings.map(diagnosticText);
    $('compatibility').textContent=[...errors,...warnings].join('\n');
    $('compatibility').classList.toggle('error',!!errors.length);
    for(const id of actionButtons)$(id).disabled=busy||!!errors.length||(id==='upload'&&!physicalAvailable);
    if ($('spikePlay')) $('spikePlay').disabled=busy||!!errors.length||!physicalAvailable;
    if ($('spikeStop')) $('spikeStop').disabled=busy||!physicalConnected||!physicalAvailable;
    $('upload').title=physicalAvailable?'Загрузить на робота · F6':'Загрузка на настоящий '+controller+' пока недоступна · F6';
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
    if(!workspace.isDragging())render();
    clearTimeout(timer);
    timer=setTimeout(function publishChange(){
        if(!initialized)return;
        if(workspace.isDragging()){
            timer=setTimeout(publishChange,60);
            return;
        }
        publish();
        if(!bridge.embedded)try{localStorage.setItem('robomost-'+controller+'-blocks-project',JSON.stringify(project()));}catch{}
    },60);
}
function load(p,initial=false){
    if(p?.format!=='robomost-blocks'||p.version!==1||p.controller!==controller||typeof p.workspace?.xml!=='string'||JSON.stringify(p).length>2097152)
        throw Error('Неверный формат программы из блоков.');
    const previous=project(),saved=metadata;
    clearTimeout(timer); loading=true;Blockly.Events.disable();
    try{
        workspace.clear();metadata={...p};delete metadata.workspace;
        $('controller').value=controller;$('connect').title='Подключение настоящего '+controller+' пока недоступно';$('connect').disabled=!physicalAvailable;
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});workspace.updateToolbox(toolbox());
        RoboBlocks.loadXml(Blockly.Xml.textToDom(p.workspace.xml),workspace);
        workspace.clearUndo();
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
        for(const block of workspace.getAllBlocks())if(block.type==='rc_start')block.setFieldValue(controller,'DEVICE');
        layout.apply();
        $('projectName').textContent=p.name||p.title||'Программа из блоков';
    }catch(error){
        workspace.clear();metadata=saved;$('controller').value=controller;
        RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});workspace.updateToolbox(toolbox());
        RoboBlocks.loadXml(Blockly.Xml.textToDom(previous.workspace.xml),workspace);throw error;
    }finally{Blockly.Events.enable();loading=false;}
    loadError=false;render();
    if(initial&&bridge.embedded)publish('change',{initial:true});
}
const promptModal = $('prompt'), promptInput = $('promptValue');
promptInput.addEventListener('keydown', event => {
    if (event.key === 'Enter' && !event.isComposing) {
        event.preventDefault();
        promptModal.close('ok');
    }
});
function promptDialog(message, value, callback, confirm = false) {
    $('promptLabel').textContent = message;
    promptInput.value = value || '';
    promptInput.hidden = confirm;
    promptModal.onclose = () => {
        const accepted = promptModal.returnValue === 'ok';
        callback(confirm ? accepted : accepted ? promptInput.value : null);
    };
    promptModal.returnValue = 'cancel';
    promptModal.showModal();
    if (!confirm) promptInput.focus();
}
Blockly.prompt = (message, value, callback) => promptDialog(message, value, callback);
Blockly.confirm = (message, callback) => promptDialog(message, '', callback, true);
Blockly.alert = (message, callback) => promptDialog(message, '', () => callback?.(), true);
function newVariable(type) { promptDialog(type === 'list' ? 'Имя списка:' : 'Имя переменной:', '', name => { if (name === null)
    return; if (!generator.identifier(name)) {
    status('Имя должно быть допустимым именем программы без пробелов.', true);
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
    if (all.some(x => !generator.identifier(x)) || new Set(all).size !== all.length || all.some(x => workspace.getAllVariables().some(v => v.name === x))) {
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
$('controller').disabled=true;
$('fileMenuButton').onclick=()=>{const open=$('fileMenu').hidden;$('fileMenu').hidden=!open;$('fileMenuButton').setAttribute('aria-expanded',String(open));};
document.addEventListener('click',event=>{if(!event.target.closest('.fileMenu')){$('fileMenu').hidden=true;$('fileMenuButton').setAttribute('aria-expanded','false');}});
if(vex) {
    const all=document.createElement('button');
    all.id='vexAll';
    all.textContent='Показать все команды';
    all.onclick=()=>{
        vexShowAll=!vexShowAll;
        all.textContent=vexShowAll?'Только основные команды':'Показать все команды';
        workspace.updateToolbox(toolbox());
    };
    document.querySelector('header').append(all);
    if (controller==='IQ1') vexLanguage.querySelector('option[value="python"]').remove();
    vexLanguage.onchange=()=>{metadata.codeLanguage=vexLanguage.value;workspace.updateToolbox(toolbox());publish();};
}
function action(kind){
    if (vex && kind==='exportCpp' && language()==='python') kind='exportPython';
    $('fileMenu').hidden=true;
    if(kind==='connect'){if(!physicalAvailable){status('Подключение настоящего '+controller+' пока недоступно.',true);return;}bridge.send({type:'connect'});return;}
    if(kind==='stop'){bridge.send({type:'stop'});return;}
    if(busy&&['compile','upload','run2d','spikePlay','spikeStop'].includes(kind))return;
    clearTimeout(timer);workspace.cancelCurrentGesture?.();
    if((kind==='spikePlay'||kind==='spikeStop')&&!physicalAvailable)return;
    if(kind==='upload'&&!physicalAvailable){status('Загрузка на настоящий '+controller+' пока недоступна · F6',true);return;}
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
    if(['save','saveAs','exportPython','exportNXC','exportCpp'].includes(kind)){
        const generated=render(),data=kind.startsWith('export')?generated.code:JSON.stringify(project(),null,2);
        const link=document.createElement('a'),url=URL.createObjectURL(new Blob([data],{type:'text/plain;charset=utf-8'}));
        link.href=url;link.download=kind.startsWith('export')?(language()==='python'?'program.py':vex?'program.cpp':'program.nxc'):'program.blocks.json';link.click();setTimeout(()=>URL.revokeObjectURL(url),0);
        status('Файл подготовлен');
    }
}
for(const kind of ['new','open','save','saveAs','compile','upload','stop','connect'])$(kind).onclick=()=>action(kind);
for(const kind of ['spikePlay','spikeStop'])if($(kind))$(kind).onclick=()=>action(kind);
$('simulate').onclick=()=>action('open2d');$('export').onclick=()=>action(language()==='python'?'exportPython':vex?'exportCpp':'exportNXC');
$('copyCode').onclick=()=>{
    if(bridge.embedded){publish();bridge.send({type:'copy-code'});status('Код скопирован');}
    else if(navigator.clipboard)navigator.clipboard.writeText(lastResult.code).then(()=>status('Код скопирован')).catch(()=>status('Выдели и скопируй текст программы.'));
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
        if(message.type==='initialize'||message.type==='load'){
            if(workspace.isDragging?.())workspace.cancelCurrentGesture?.();
            revision=String(message.revision??'0');
            robot=message.robot||robot;RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
            load(message.project,true);initialized=true;
            if(typeof message.dark==='boolean')layout.setTheme(message.dark,message.blue);
            bridge.send({type:'initialized',revision});
        }else if(message.type==='ports'){
            robot=message.robot||{};RoboMostBlocks.setOptions({...generatorOptions(),icon:RoboBlocks.icon});
            workspace.getToolbox()?.refreshSelection?.();changed();
        }else if(message.type==='theme')layout.setTheme(message.dark,message.blue);
        else if(message.type==='activate'){
            requestAnimationFrame(()=>{layout.apply();workspace.startDragMetrics=workspace.getMetrics();workspace.scroll(0,0);navigation.update();});
        }
        else if(message.type==='action')action(message.action);
        else if(message.type==='flush'){
            clearTimeout(timer);workspace.cancelCurrentGesture?.();publish('state',{requestId:String(message.requestId)});
        }else if(message.type==='connection'){
            if(typeof message.available==='boolean')physicalAvailable=message.available;$('connect').disabled=!physicalAvailable;
            physicalConnected=!!message.connected;
            $('connect').title=physicalAvailable?'Подключить настоящий '+controller:'Подключение для этого режима недоступно';
            render();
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
load(vex ? {...RoboBlocks.defaultProject(controller),controller,platform:'vex',language:'cpp'} : RoboBlocks.defaultProject(controller));
if(!bridge.embedded){try{const data=localStorage.getItem('robomost-'+controller+'-blocks-project');if(data)load(JSON.parse(data));}catch(error){status(error.message,true);}}
globalThis.RoboEditor=globalThis.RoboMostEditor={workspace,layout,navigation,project,compile,load,action,createProcedure,editProcedure:createProcedure,incoming};
bridge.send({type:'ready'});
