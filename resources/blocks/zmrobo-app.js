/* Original ZMROBO catalog, Scratch renderer and Python generator in the native offline host. */
'use strict';
const $ = id => document.getElementById(id), bridge = globalThis.RoboMostNative;
const scene3D=bridge.embedded&&new URLSearchParams(location.search).get('scene')==='3d';
if(scene3D){
    for(const id of ['new','open','connect','upload','stop']) $(id).hidden=true;
    $('simulate').title='Вернуться в 3D-модель · F5';
    $('simulate').setAttribute('aria-label','Вернуться в 3D-модель');
    $('controller').title='Контроллер выбранного робота в 3D-модели';
    document.querySelector('footer span:last-child').textContent='Ctrl+S — сохранить · F7 — проверить · F5 — в 3D-модель';
}
const catalog=globalThis.ZM_CATALOG,reference=globalThis.RC_REFERENCE;
RoboBlocks.register(Blockly,reference,catalog);
const media=new URL('vendor/robocode-media/',document.querySelector('link[rel=stylesheet]').href).href;
const workspace=Blockly.inject('workspace',{toolbox:RoboBlocks.toolbox('E6'),media,trashcan:false,scrollbars:true,sounds:false,
    grid:{spacing:40,length:40,colour:'#393d51',snap:false},zoom:{controls:false,wheel:true,startScale:.8,maxScale:1.6,minScale:.2,scaleSpeed:1.1}});
const layout=RoboLayout(workspace,Blockly,null);
let navigation=null, editingProcedure=null, loading=false, loadError=false, timer, lastResult={code:'',errors:[],warnings:[]}, robot={}, metadata={};
let initialized=!bridge.embedded, busy=false, revision='0';
let controller='E6'; const actionButtons=['compile','upload'];
const e6Preview=RoboMostE6CodeLanguage($('e6CodeLanguage'),$('code'),message=>bridge.send(message),language=>{
    metadata.codeLanguage=language;
    publish();
});
$('uploadLanguage').onclick=()=>bridge.send({type:'e6-upload-menu',revision});
$('controller').disabled=bridge.embedded;
if(!scene3D) $('controller').title=bridge.embedded?'Контроллер выбранного робота настраивается рядом с 2D-моделью':'';
const status=(text,error=false)=>{$('status').textContent=text;$('status').classList.toggle('error',error);};
function project(){return {...metadata,format:'robomost-blocks',version:1,platform:'zmrobo',language:'python',controller,workspace:{xml:Blockly.Xml.domToText(Blockly.Xml.workspaceToDom(workspace))}};}
function compile(){
    const ast=RoboBlocks.workspaceToProgram(workspace,controller);
    const generated=ZmPython.generate(ast,catalog,{scene3D,portNames:robot.programPortNames});
    return {...generated,code:generated.source,errors:[],warnings:generated.unsupported.length?
        [(scene3D?'В 3D-модели недоступны: ':'В 2D-модели недоступны: ')+generated.unsupported.join(', ')]:generated.compatibility?.length?
        ['Без физической модели, режим совместимости: '+generated.compatibility.join(', ')]:[],ast};
}
function diagnosticText(value){return typeof value==='string'?value:value?.message||String(value);}
function render(){
    try{lastResult=compile();}
    catch(error){lastResult={code:'',errors:[{message:error.message,blockId:error.blockId}],warnings:[]};}
    const e6 = bridge.embedded && ['E6','M6','E7'].includes(controller);
    $('plainLanguage').hidden = e6;
    $('uploadLanguage').hidden = !e6 || scene3D;
    if (!e6Preview.display(lastResult.code, revision, e6, !$('codePane').hidden, !!lastResult.errors.length))
        RoboPythonHighlight.render($('code'),lastResult.code);
    $('toggleCode').textContent = e6Preview.language() === 'cpp' ? 'C++' : e6Preview.language() === 'c' ? 'C' : 'Python';
    const errors=lastResult.errors.map(diagnosticText),warnings=lastResult.warnings.map(diagnosticText);
    $('compatibility').textContent=[...errors,...warnings].join('\n');
    $('compatibility').classList.toggle('error',!!errors.length);
    for(const id of actionButtons)$(id).disabled=busy||!!errors.length;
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
        if(!bridge.embedded)try{localStorage.setItem('robomost-zmrobo-blocks-project',JSON.stringify(project()));}catch{}
    },60);
}
function refreshControllerToolbox(){
    // Scratch recycles flyout blocks by type. The same type can have different
    // controller labels and wheel ports when a different robot is selected.
    const flyout=workspace.getFlyout();
    flyout.setRecyclingEnabled(false);
    try {workspace.updateToolbox(RoboBlocks.toolbox(controller,robot));}
    finally {flyout.setRecyclingEnabled(true);}
}
function load(p,initial=false){
    if(p?.controller==='H')throw Error('Контроллер H-RCU больше не поддерживается в RoboMost.');
    if(['M5','C6'].includes(p?.controller))throw Error('Для контроллера '+p.controller+' пока нет подтверждённого каталога блоков. Программа остаётся проектом ZMROBO.');
    if(p?.format==='zmrobo-blocks'&&!p.workspace?.xml)p=RoboMigrate(p,reference,catalog);
    if(!['robomost-blocks','zmrobo-blocks'].includes(p?.format)||p.version!==1||!['E6','M6','E7'].includes(p.controller)||typeof p.workspace?.xml!=='string'||JSON.stringify(p).length>2097152)
        throw Error('Неверный формат программы ZMROBO из блоков.');
    const previous=project(),saved=metadata;
    clearTimeout(timer); loading=true;Blockly.Events.disable();
    try{
        workspace.clear();metadata={...p};delete metadata.workspace;e6Preview.select(p.codeLanguage);
        controller=p.controller;$('controller').value=controller;
        refreshControllerToolbox();
        RoboBlocks.loadXml(Blockly.Xml.textToDom(p.workspace.xml),workspace);
        workspace.clearUndo();RoboBlocks.updatePorts(workspace,controller);
        for(const block of workspace.getAllBlocks())if(block.type==='rc_start')block.setFieldValue(controller+'RCU','DEVICE');
        layout.apply();$('projectName').textContent=p.name||p.title||'Программа ZMROBO из блоков';
    }catch(error){
        workspace.clear();metadata=saved;controller=previous.controller;$('controller').value=controller;
        refreshControllerToolbox();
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
    return; if (!ZmPython.identifier(name)) {
    status('Имя должно быть допустимым именем Python без пробелов.', true);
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
    if (all.some(x => !ZmPython.identifier(x)) || new Set(all).size !== all.length || all.some(x => workspace.getAllVariables().some(v => v.name === x))) {
        $('procedureError').textContent = 'Проверь имена: без пробелов, повторов и совпадений с переменными.';
        return;
    }
    const existing = workspace.getTopBlocks(false).filter(b => b.type === 'rc_function').map(b => b.getInputTargetBlock('custom_block')?.mutationToDom().getAttribute('proccode').replace(/\s*%[snb]/g, '').trim());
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
        if (def) RoboBlocks.setReturns(def,$('procedureReturns').checked);
        editingProcedure.callback(mutation);
        editingProcedure = null;
    }
    else {
        const xml=Blockly.Xml.textToDom('<xml>' + RoboBlocks.procedureXml(name, args) + '</xml>');
        const m=document.createElement('mutation');m.setAttribute('returns',String($('procedureReturns').checked));xml.firstChild.insertBefore(m,xml.firstChild.firstChild);
        if($('procedureReturns').checked){const body=Blockly.Xml.textToDom('<xml><statement name="BODY"><block type="rc_return"><value name="VALUE"><shadow type="math_number"><field name="NUM">0</field></shadow></value></block></statement></xml>').firstChild;xml.firstChild.appendChild(body);}
        RoboBlocks.loadXml(xml, workspace);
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
$('controller').onchange=()=>{if(bridge.embedded){$('controller').value=controller;return;}controller=$('controller').value;refreshControllerToolbox();RoboBlocks.updatePorts(workspace,controller);for(const b of workspace.getAllBlocks())if(b.type==='rc_start')b.setFieldValue(controller+'RCU','DEVICE');layout.apply();changed();};
$('fileMenuButton').onclick=()=>{const open=$('fileMenu').hidden;$('fileMenu').hidden=!open;$('fileMenuButton').setAttribute('aria-expanded',String(open));};
document.addEventListener('click',event=>{if(!event.target.closest('.fileMenu')){$('fileMenu').hidden=true;$('fileMenuButton').setAttribute('aria-expanded','false');}});
function action(kind){
    if(scene3D&&['new','open','connect','upload','stop','run2d'].includes(kind))return;
    $('fileMenu').hidden=true;
    if(kind==='connect'){bridge.send({type:'connect'});return;}
    if(kind==='stop'){bridge.send({type:'stop'});return;}
    if(busy&&['compile','upload','run2d'].includes(kind))return;
    clearTimeout(timer);workspace.cancelCurrentGesture?.();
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
        const input=document.createElement('input');input.type='file';input.accept='.zmblocks,.json';
        input.onchange=async()=>{try{load(JSON.parse(await input.files[0].text()));changed();}catch(error){status(error.message,true);}};input.click();return;
    }
    if(['save','saveAs','exportPython'].includes(kind)){
        const generated=render(),data=kind==='exportPython'?generated.code:JSON.stringify(project(),null,2);
        const link=document.createElement('a'),url=URL.createObjectURL(new Blob([data],{type:'text/plain;charset=utf-8'}));
        link.href=url;link.download=kind==='exportPython'?'program.py':'program.zmblocks';link.click();setTimeout(()=>URL.revokeObjectURL(url),0);
        status('Файл подготовлен');
    }
}
for(const kind of ['new','open','save','saveAs','compile','upload','stop','connect'])$(kind).onclick=()=>action(kind);
$('simulate').onclick=()=>action('open2d');$('export').onclick=()=>action('exportPython');
$('copyCode').onclick=()=>{
    if(bridge.embedded){publish();bridge.send({type:'copy-code',language:e6Preview.language()});status('Код скопирован');}
    else if(navigator.clipboard)navigator.clipboard.writeText(lastResult.code).then(()=>status('Код скопирован')).catch(()=>status('Выдели и скопируй текст Python.'));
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
            if(bridge.embedded && message.hostZmSelector)
                $('controller').closest('.controllerLabel').style.display='none';
            const nextRobot=message.robot||robot;
            if(message.project?.controller==='H'||nextRobot.controller==='H')throw Error('Контроллер H-RCU больше не поддерживается в RoboMost.');
            if(nextRobot.platform==='zmrobo'&&message.project?.controller!==nextRobot.controller)
                throw Error('Программа из блоков предназначена для другого контроллера.');
            if(workspace.isDragging?.())workspace.cancelCurrentGesture?.();
            revision=String(message.revision??'0');
            robot=nextRobot;
            RoboBlocks.setPortNames(workspace, robot.programPortNames);
            load(message.project,true);initialized=true;
            if(typeof message.dark==='boolean')layout.setTheme(message.dark,message.blue);
            bridge.send({type:'initialized',revision});
        }else if(message.type==='ports'){
            const nextRobot=message.robot||{};
            if(nextRobot.controller==='H')throw Error('Контроллер H-RCU больше не поддерживается в RoboMost.');
            if(nextRobot.controller&&nextRobot.controller!==controller)return;
            const driveChanged = robot.leftPort!==nextRobot.leftPort || robot.rightPort!==nextRobot.rightPort;
            robot=nextRobot;RoboBlocks.setPortNames(workspace, robot.programPortNames);
            if(driveChanged)refreshControllerToolbox();
            workspace.getToolbox()?.refreshSelection?.();changed();
        }else if(message.type==='theme')layout.setTheme(message.dark,message.blue);
        else if(message.type==='activate'){
            requestAnimationFrame(()=>{layout.apply();workspace.startDragMetrics=workspace.getMetrics();workspace.scroll(0,0);navigation.update();});
        }
        else if(message.type==='action')action(message.action);
        else if(message.type==='e6-preview')e6Preview.receive(message);
        else if(message.type==='flush'){
            clearTimeout(timer);workspace.cancelCurrentGesture?.();publish('state',{requestId:String(message.requestId)});
        }else if(message.type==='connection'){
            $('connectionDot').classList.toggle('connected',!!message.connected);
            $('connectionLabel').textContent=message.connected?(message.name||'ZMROBO подключён'):'Подключить';
        }else if(message.type==='busy'){
            busy=!!message.busy;render();if(busy)status(message.text||'Компиляция…');
        }else if(message.type==='result'){
            busy=false;render();status(message.text||message.error||'Готово',!!message.error);
        }else if(message.type==='error')status(message.message||'Ошибка',true);
    }catch(error){loadError=true;status(error.message,true);bridge.send({type:'error',message:error.message});}
}
bridge.onMessage(incoming);
load(RoboBlocks.defaultProject(controller));
if(!bridge.embedded){try{const data=localStorage.getItem('robomost-zmrobo-blocks-project');if(data)load(JSON.parse(data));}catch(error){status(error.message,true);}}
globalThis.RoboEditor=globalThis.RoboMostEditor={workspace,layout,navigation,project,compile,load,action,createProcedure,editProcedure:createProcedure,incoming};
bridge.send({type:'ready'});
