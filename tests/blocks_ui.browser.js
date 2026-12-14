/* Runs inside the real bundled Scratch SVG renderer (Qt WebEngine/WebView2). */
(async()=>{
'use strict';
const editor=RoboMostEditor,ws=editor.workspace,B=Blockly,failures=[];let checks=0;
const assert=(value,label)=>{checks++;if(!value)failures.push(label);};
const pause=()=>new Promise(resolve=>setTimeout(resolve,80));

// The same palette and actions are rendered for every controller document.
{
 const categories=[...document.querySelectorAll('.scratchCategoryMenuItem')];
 assert(categories.length>0&&document.querySelectorAll('.scratchCategoryItemBubble').length===0,'every category uses a thematic icon instead of a colour dot');
 assert(categories.every(item=>{const icon=item.querySelector('.scratchCategoryItemIcon');return icon&&icon.style.backgroundImage.includes('data:image/svg+xml');}),'all category icons are offline SVG assets');
 assert(new Set(categories.map(item=>item.querySelector('.scratchCategoryItemIcon')?.style.backgroundImage)).size>=6,'category pictograms differ by subject');
 const toolbar=document.querySelector('.actionToolbar'),host=document.getElementById('workspace');
 const toolbarRect=toolbar.getBoundingClientRect(),hostRect=host.getBoundingClientRect();
 assert(toolbar.parentElement===host&&!document.querySelector('body>.runbar'),'actions float inside workspace instead of occupying a top text row');
 const iconButtons=['compile','upload','simulate','stop'];
 if (toolbar.querySelector('#spikePlay')) iconButtons.push('spikePlay','spikeStop');
 assert(iconButtons.every(id=>{const b=toolbar.querySelector('#'+id);return b&&b.querySelector('svg')&&b.getAttribute('aria-label')&&!b.textContent.trim();}),'each action has a labelled icon');
 const selector=toolbar.querySelector('#uploadLanguage');
 if(selector)assert(selector.title&&selector.getAttribute('aria-label'),'upload language selector is accessible');
 assert(toolbarRect.right<=hostRect.right&&hostRect.right-toolbarRect.right<=22&&toolbarRect.bottom<=hostRect.bottom&&hostRect.bottom-toolbarRect.bottom<=24,'floating actions stay at the bottom-right of the workspace');
 assert(['compile','upload','simulate','stop'].every((id,index)=>{const button=document.getElementById(id);return button.getAttribute('aria-label')&&button.title.includes(['F7','F6','F5','Shift+F5'][index]);}),'icon action names and keyboard equivalents remain accessible');
 const sent=[];const collect=event=>sent.push(event.detail);window.addEventListener('robomost-outgoing',collect);
 document.getElementById('simulate').click();
 assert(sent.some(message=>message.type==='open2d')&&!sent.some(message=>message.type==='compile'),'monitor action opens 2D without starting or compiling it');
 sent.length=0;document.dispatchEvent(new KeyboardEvent('keydown',{key:'F5',shiftKey:true,bubbles:true,cancelable:true}));
 assert(sent.some(message=>message.type==='stop')&&!sent.some(message=>message.type==='open2d'),'Shift+F5 stops instead of accidentally opening the model');
 sent.length=0;document.dispatchEvent(new KeyboardEvent('keydown',{key:'F5',ctrlKey:true,bubbles:true,cancelable:true}));
 assert(sent.some(message=>message.type==='run2d'&&message.project&&typeof message.code==='string')&&!sent.some(message=>message.type==='open2d'),'Ctrl+F5 starts 2D with a complete current program snapshot');
 editor.incoming({type:'busy',busy:true,text:'Сборка'});sent.length=0;editor.action('compile');
 assert(document.getElementById('compile').disabled&&document.getElementById('upload').disabled&&!sent.some(message=>message.type==='compile'),'busy actions are dimmed and cannot be triggered by a shortcut');
 editor.incoming({type:'busy',busy:false});window.removeEventListener('robomost-outgoing',collect);
}
// The standalone browser may retain a previous manual project in localStorage.
// Start from the same empty fixture the native editor sends on initial load.
editor.load(RoboBlocks.defaultProject('EV3'));await pause();
const initial=editor.project();
assert(document.querySelectorAll('.scratchCategoryMenuItem').length===12,'EV3 categories exclude empty debug and retired two-motor palette');
const categoryLabels=[...document.querySelectorAll('.scratchCategoryMenuItem')].map(n=>n.textContent.trim());
assert(categoryLabels.filter(t=>t==='Математика').length===1&&!categoryLabels.some(t=>/Операторы|Математика C\+\+|Два мотора/.test(t)),'visible EV3 sidebar has one merged Math and no retired two-motor category');
assert(!document.getElementById('fullscreen')&&!Array.from(document.querySelectorAll('header button')).some(b=>/На весь экран|Назад/.test(b.textContent)),'embedded toolbar has no fullscreen or back action');
const outputLanguage=document.getElementById('ev3CodeLanguage');
assert(outputLanguage.value==='cpp'&&[...outputLanguage.options].map(o=>o.value).join(',')==='cpp,python,basic','EV3 defaults to C++ with Python and BASIC alternatives');
assert(!editor.compile().errors.length,'default project generates C++');
const oldCategory=editor.layout.prefs.category;document.getElementById('categoryResize').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));
assert(editor.layout.prefs.category===oldCategory+16,'keyboard resizing changes category width');editor.layout.prefs.category=oldCategory;editor.layout.apply();
const flyout=ws.getFlyout();flyout.setPin(false);assert(!editor.layout.prefs.pinned&&ws.getToolbox().width===oldCategory,'unpin returns palette space to canvas');
flyout.hide();editor.layout.apply();assert(document.getElementById('paletteResize').hidden,'hidden flyout has no stale resize bar');flyout.setPin(true);ws.getToolbox().setSelectedCategoryById('brick');editor.layout.apply();
// A fixed palette viewport reveals only the hovered row, without exposing its neighbour.
const savedPalette=editor.layout.prefs.palette;editor.layout.prefs.palette=200;editor.layout.apply();
B.defineBlocksWithJsonArray([{type:'robomost_qa_long_palette',message0:'Проверка длинного блока палитры, который должен выходить за границу только при наведении указателя',extensions:['colours_control','shape_statement']}]);
flyout.show([...B.Xml.textToDom('<xml><block type="robomost_qa_long_palette"/><block type="robomost_qa_long_palette"/></xml>').children]);editor.layout.apply();await pause();
const cards=flyout.getWorkspace().getTopBlocks(false),paletteEdge=flyout.clipRect_.getBoundingClientRect().right;
const hitCard=(card,x)=>{const r=card.getSvgRoot().getBoundingClientRect(),hit=document.elementFromPoint(x,r.top+r.height/2);return card.getSvgRoot().contains(hit)||hit===card.flyoutRect_;};
assert(!!flyout.getWorkspace().svgGroup_.getAttribute('clip-path')&&cards.every(c=>!hitCard(c,paletteEdge+20)),'long rows are clipped at palette boundary');
cards[0].getSvgRoot().dispatchEvent(new MouseEvent('mousemove',{bubbles:true,buttons:0}));
const hoverHits=cards.map(card=>hitCard(card,paletteEdge+20));
assert(hoverHits[0]&&!hoverHits[1],'hover reveals one full row while neighbour remains clipped '+JSON.stringify({hits:hoverHits,edge:paletteEdge,clip:[...flyout.clipRect_.parentNode.children].map(r=>({x:r.getAttribute('x'),y:r.getAttribute('y'),w:r.getAttribute('width'),h:r.getAttribute('height')}))}));
flyout.svgGroup_.dispatchEvent(new MouseEvent('mouseleave'));
assert(cards.every(c=>!hitCard(c,paletteEdge+20)),'leaving palette restores all row clips');
editor.layout.prefs.palette=savedPalette;ws.getToolbox().setSelectedCategoryById('math');editor.layout.apply();await pause();
const operatorTypes=flyout.getWorkspace().getTopBlocks(false).map(b=>b.type);
assert(operatorTypes.filter(t=>t==='rc_arithmetic').length===1&&!operatorTypes.some(t=>['operator_add','operator_subtract','operator_multiply','operator_divide','operator_join','operator_letter_of','operator_length','operator_contains','operator_strToNum','operator_numToStr'].includes(t)),'EV3 operator palette contains one arithmetic dropdown and numeric/logic operators');
ws.getToolbox().setSelectedCategoryById('control');await pause();
assert(!flyout.getWorkspace().getTopBlocks(false).some(b=>/RunCpp|Watch/.test(b.type)),'EV3 control palette omits raw code and Watch');
for(const cat of RoboMostCatalog.categories){const types=[...B.Xml.textToDom('<xml>'+RoboMostBlocks.categoryXml(cat.id)+'</xml>').children].map(n=>n.getAttribute('type'));assert(!types.some(t=>/^ev3_(motor_port|sensor_port|button|led|sensor_mode|font|icon|color)$/.test(t)||/Watch|RunCpp/.test(t)),'EV3 palette hides literals and raw debug commands '+cat.id);}
const number=ws.newBlock('math_number');number.setFieldValue('42','NUM');number.initSvg();number.render();number.moveBy(700,100);
function contrast(fg,bg){const l=c=>{const n=c.match(/[\d.]+/g).slice(0,3).map(v=>{v=Number(v)/255;return v<=.04045?v/12.92:Math.pow((v+.055)/1.055,2.4);});return .2126*n[0]+.7152*n[1]+.0722*n[2];};const a=l(fg),b=l(bg);return(Math.max(a,b)+.05)/(Math.min(a,b)+.05);}
for(const dark of [false,true]){editor.layout.setDark(dark);number.getField('NUM').showEditor_();await pause();const input=document.querySelector('.blocklyHtmlInput'),style=getComputedStyle(input),selection=getComputedStyle(input,'::selection');assert(contrast(style.color,style.backgroundColor)>=4.5,'numeric input text contrast '+(dark?'dark':'light'));assert(contrast(selection.color,selection.backgroundColor)>=4.5,'numeric selection contrast '+(dark?'dark':'light'));assert(input.selectionStart===0&&input.selectionEnd===input.value.length,'numeric value is selected for typing '+dark);input.value='-12.5';input.dispatchEvent(new Event('input',{bubbles:true}));B.WidgetDiv.hide();assert(number.getFieldValue('NUM')==='-12.5','numeric edits preserve signed decimals '+dark);}
number.dispose(false);ws.getToolbox().setSelectedCategoryById('brick');editor.layout.apply();
const constant=RoboMostGenerator.generate({version:1,controller:'EV3',variables:[],functions:[],body:[{type:'command',id:'ScreenTextLine',args:[{type:'literal',value:0},{type:'constant',name:'pi'}]}]});
assert(!constant.errors.length,'math constant generation supports embedded browser');
B.Events.disable();
for(const command of RoboMostCatalog.commands){
 try{const b=ws.newBlock(command.type);b.initSvg();b.render();b.dispose(false);assert(true,command.id);}
 catch(error){assert(false,command.id+': '+error.message);}
}
for(const category of RoboMostCatalog.categories){
 try{ws.clear();B.Xml.domToWorkspace(B.Xml.textToDom('<xml>'+RoboMostBlocks.categoryXml(category.id)+'</xml>'),ws);assert(true,'shadows '+category.id);}
 catch(error){assert(false,'shadows '+category.id+': '+error.message);}
}
B.Events.enable();editor.load(initial);await pause();
// Task names are editable; references keep stable ids through rename and save.
const named=ws.newBlock('rc_start');named.initSvg();named.render();named.setFieldValue('Monitor','NAME');named.moveBy(560,90);await pause();
const namedId=named.getFieldValue('TASK'),run=ws.newBlock('rc_task_start');run.initSvg();run.render();run.setFieldValue(namedId,'TASK');
ws.getTopBlocks(false).find(b=>b.type==='rc_start'&&b!==named).nextConnection.connect(run.previousConnection);
assert(run.getField('TASK').getOptions().some(o=>o[0]==='Monitor'&&o[1]===namedId),'task dropdown lists declared names');
named.setFieldValue('Guard','NAME');assert(run.getField('TASK').getOptions().some(o=>o[0]==='Guard'&&o[1]===namedId),'task rename keeps reference identity');
let namedCode=editor.compile();assert(!namedCode.errors.length&&namedCode.code.includes('task Guard()')&&!/TaskGate|TaskSlot|rm_run|namespace RoboMostProgram/.test(namedCode.code),'named tasks generate short C++ without visible runtime scaffolding');
const namedProject=editor.project();editor.load(namedProject);assert(editor.compile().code===namedCode.code,'named tasks survive XML round trip');
editor.load(initial);await pause();
// Exercise the same parameter/return dialog and creation handler used by users.
editor.createProcedure();document.getElementById('procedureName').value='Square';
document.getElementById('procedureArgs').value='value';document.getElementById('procedureReturns').checked=true;
document.getElementById('procedureCreate').click();
const def=ws.getTopBlocks().find(b=>b.type==='procedures_definition');
assert(!!def&&RoboBlocks.returnsValue(def),'custom return checkbox is preserved');
const proto=def?.getInputTargetBlock('custom_block'),mutation=proto?.mutationToDom();
assert(mutation?.getAttribute('proccode')==='Square %s','custom block parameter mutation');
const ret=ws.newBlock('rc_return');ret.initSvg();ret.render();def.nextConnection.connect(ret.previousConnection);
const arg=ws.newBlock('argument_reporter_string_number');arg.setFieldValue('value','VALUE');arg.initSvg();arg.render();ret.getInput('VALUE').connection.connect(arg.outputConnection);
await pause(); // Deliver Scratch connection events before inspecting the new procedure.
let generated=editor.compile();
assert(!generated.errors.length&&generated.code.includes('RoboMost::Value Square(RoboMost::Value value)'),'custom block generates returning C++ function');
ws.getToolbox().setSelectedCategoryById('procedures');await pause();
const flyoutTypes=ws.getFlyout().getWorkspace().getTopBlocks().map(b=>b.type);
assert(flyoutTypes.includes('rc_procedure_value')&&flyoutTypes.includes('procedures_call'),'custom palette has statement and value calls');
const saved=editor.project();editor.load(saved);generated=editor.compile();
assert(!generated.errors.length&&generated.code.includes('RoboMost::Value Square'),'custom definitions survive XML round trip');
// Real category, typed dropdown and alias behavior.
editor.incoming({type:'ports',robot:{motorNames:{B:'LEFT_MOTOR'},sensorNames:{1:'LIGHT'}}});
ws.getToolbox().setSelectedCategoryById('motors');await pause();
const motor=ws.getFlyout().getWorkspace().getTopBlocks().find(b=>b.type==='ev3_SetMotorSpeed');
assert(motor.getField('PORT'),'motor port can be configured');
const b=ws.newBlock('ev3_SetMotorSpeed');b.setFieldValue('LEFT_MOTOR','PORT');b.initSvg();b.render();
assert(b.getFieldValue('PORT')==='LEFT_MOTOR','named motor is retained in the port field');
generated=editor.compile();assert(!generated.errors.length&&generated.code.includes('constexpr MotorPort LEFT_MOTOR = B'),'named port declaration is visible in C++');
b.dispose(false);
{
 const model=ws.createVariable('driveSpeedTest');
 let numeric,variable;
 B.Events.disable();
 try {
  numeric=ws.newBlock('ev3_SetMotorSpeed');variable=ws.newBlock('data_variable');
  numeric.initSvg();numeric.render();variable.initSvg();variable.render();
  variable.setFieldValue(model.getId(),'VARIABLE');
 } finally { B.Events.enable(); }
 const socket=numeric.getInput('SPEED').connection;
 assert(variable.outputConnection.checkType_(socket),'a scalar variable can connect to an EV3 numeric motor speed socket');
 socket.connect(variable.outputConnection);
 assert(numeric.getInputTargetBlock('SPEED')===variable,'the EV3 speed socket retains the variable reporter');
 numeric.dispose(false);
}
// Both code themes, preview on the right, overview SVG and zoom controls.
editor.layout.setCodeVisible(true);editor.layout.setDark(false);await pause();
assert(!document.body.classList.contains('dark'),'light theme active');
assert(document.getElementById('codePane').getBoundingClientRect().left>document.getElementById('workspace').getBoundingClientRect().left,'C++ panel is on right');
assert(document.querySelectorAll('#code .cpp-token').length>0||document.querySelector('#code').innerHTML.includes('span'),'C++ preview highlighted');
editor.navigation.setVisible(true);
// The overview draws on requestAnimationFrame, which can arrive after an 80ms
// timer when several offscreen WebEngine tests share the same CPU. Wait for
// the rendered result, while still failing if its viewport never appears.
const overview=document.getElementById('projectOverview'),overviewDeadline=performance.now()+3000;
while(!overview.querySelector('svg .overviewViewport')&&performance.now()<overviewDeadline)
 await new Promise(resolve=>setTimeout(resolve,20));
assert(!overview.hidden&&overview.querySelector('svg .overviewViewport'),'overview displays viewport '+JSON.stringify({hidden:overview.hidden,visibility:document.visibilityState,svg:overview.querySelector('svg')?.outerHTML.slice(0,400)}));
const scale=ws.scale;document.getElementById('blocksZoomIn').click();assert(ws.scale>scale,'zoom button changes actual workspace');
document.getElementById('blocksZoomOut').click();
editor.layout.setDark(true);assert(document.body.classList.contains('dark'),'dark theme restored');
editor.navigation.setVisible(false);editor.load(initial);editor.layout.setCodeVisible(false);ws.getToolbox().setSelectedCategoryById('motors');await pause();
// Native harness performs the final drag with genuine desktop mouse events.
const card=ws.getFlyout().getWorkspace().getTopBlocks().find(b=>b.type==='ev3_SetMotorSpeed');
const rect=card.getSvgRoot().getBoundingClientRect(),host=document.getElementById('workspace').getBoundingClientRect();
const drag={from:{x:rect.x+24,y:rect.y+16},to:{x:host.right-180,y:host.top+220},before:ws.getAllBlocks().length};
RoboMostNative.send({type:'qa',checks,failures,drag});
})().catch(error=>RoboMostNative.send({type:'qa',checks:0,failures:[error.stack||error.message]}));
