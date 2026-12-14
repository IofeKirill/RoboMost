(async()=>{
'use strict';
const editor=RoboMostEditor,ws=editor.workspace,B=Blockly,ref=RC_REFERENCE,failures=[];let checks=0;
const assert=(condition,label)=>{checks++;if(!condition)failures.push(label);};
const pause=()=>new Promise(r=>setTimeout(r,100));

// The same palette and actions are rendered for every controller document.
{
 const categories=[...document.querySelectorAll('.scratchCategoryMenuItem')];
 assert(categories.length>0&&document.querySelectorAll('.scratchCategoryItemBubble').length===0,'every category uses a thematic icon instead of a colour dot');
 assert(categories.every(item=>{const icon=item.querySelector('.scratchCategoryItemIcon');return icon&&icon.style.backgroundImage.includes('data:image/svg+xml');}),'all category icons are offline SVG assets');
 assert(new Set(categories.map(item=>item.querySelector('.scratchCategoryItemIcon')?.style.backgroundImage)).size>=6,'category pictograms differ by subject');
 const toolbar=document.querySelector('.actionToolbar'),host=document.getElementById('workspace');
 const toolbarRect=toolbar.getBoundingClientRect(),hostRect=host.getBoundingClientRect();
 assert(toolbar.parentElement===host&&!document.querySelector('body>.runbar'),'actions float inside workspace instead of occupying a top text row');
 assert(toolbar.querySelectorAll('button').length===5&&[...toolbar.querySelectorAll('button')].every(button=>button.querySelector('svg')&&button.textContent.trim()===''),'toolbar actions use icons without replacement text labels');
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
const project=(controller,xml)=>({format:'robomost-blocks',version:1,platform:'zmrobo',controller,workspace:{xml}});
{
 const event = new MouseEvent('contextmenu', {clientX: 550, clientY: 220, button: 2});
 const labels = () => [...document.querySelectorAll('.blocklyContextMenu .goog-menuitem')]
  .map(item => item.textContent.trim());
 const click = label => {
  const item = [...document.querySelectorAll('.blocklyContextMenu .goog-menuitem')]
   .find(item => item.textContent.trim() === label);
  if (!item) return;
  for (const type of ['mousedown', 'mouseup'])
   item.dispatchEvent(new MouseEvent(type, {bubbles: true, button: 0, clientX: 560, clientY: 230}));
 };
 editor.load(project('E6','<xml><block type="rc_start"><next><block type="rc_motor_run"><next><block type="rc_motor_run"/></next></block></next></block></xml>'));
 const block = ws.getTopBlocks(false)[0].getNextBlock();
 const expected = ['Дублировать цепочку','Дублировать блок','Добавить комментарий','Свернуть блок','Удалить блок'];
 block.showContextMenu_(event);
 assert(JSON.stringify(labels()) === JSON.stringify(expected), 'expanded motor-block menu has Russian labels');
 click('Свернуть блок'); await pause();
 assert(block.isCollapsed(), 'the translated collapse action still collapses the block');
 block.showContextMenu_(event);
 expected[3] = 'Развернуть блок';
 assert(JSON.stringify(labels()) === JSON.stringify(expected), 'collapsed motor-block menu offers a Russian expand action');
 click('Развернуть блок'); await pause();
 assert(!block.isCollapsed(), 'the translated expand action still expands the block');
 ws.showContextMenu_(event);
 assert(labels().includes('Упорядочить блоки'), 'workspace context menu uses Russian cleanup label');
 B.ContextMenu.hide();

 const commands = '<block type="rc_motor_run" id="placement-motor"><value name="M"><shadow type="rc_motor_port"><field name="PORT">3</field></shadow></value><next><block type="control_wait"><next><block type="rc_motor_stop"/></next></block></next></block>';
 editor.load(project('E6', '<xml><block type="rc_start" id="placement-start" x="450" y="40"><next>'
  + commands + '</next></block></xml>'));
 await pause();
 const start = ws.getBlockById('placement-start');
 const motor = ws.getBlockById('placement-motor');
 const chain = block => {
  const types = [];
  for (; block; block = block.getNextBlock()) types.push(block.type);
  return types.join(',');
 };
 const stackTypes = chain(motor);
 const overlapping = (first, second) => {
  const a = first.getBoundingRectangle(), b = second.getBoundingRectangle();
  return a.topLeft.x < b.bottomRight.x && a.bottomRight.x > b.topLeft.x
   && a.topLeft.y < b.bottomRight.y && a.bottomRight.y > b.topLeft.y;
 };
 motor.showContextMenu_(event);
 click('Дублировать блок'); await pause();
 const single = ws.getTopBlocks(false).find(root => root !== start);
 assert(single && chain(single) === 'rc_motor_run' && single.getInputTargetBlock('M').getFieldValue('PORT') === '3'
  && !overlapping(start, single) && !ws.isDragging(), 'single duplication preserves inputs and places only the selected command clear of the source');
 ws.undo(false); await pause();
 assert(ws.getTopBlocks(false).length === 1 && start.getNextBlock() === motor && chain(motor) === stackTypes,
  'single duplication is one undo step and preserves the source chain');

 motor.showContextMenu_(event);
 click('Дублировать цепочку'); await pause();
 const copy = ws.getTopBlocks(false).find(root => root !== start);
 assert(copy && chain(copy) === stackTypes && !overlapping(start, copy) && !ws.isDragging(),
  'chain duplication places the entire suffix clear of the source');
 motor.select();
 document.dispatchEvent(new KeyboardEvent('keydown', {key: 'c', keyCode: 67, ctrlKey: true, bubbles: true}));
 document.dispatchEvent(new KeyboardEvent('keydown', {key: 'v', keyCode: 86, ctrlKey: true, bubbles: true}));
 await pause();
 const pasted = ws.getTopBlocks(false).find(root => root !== start && root !== copy);
 assert(pasted && copy && chain(pasted) === stackTypes && !overlapping(start, pasted) && !overlapping(copy, pasted),
  'clipboard paste places a copied suffix clear of both existing chains');

 if (copy) {
  const from = copy.getRelativeToSurfaceXY(), target = motor.getRelativeToSurfaceXY();
  copy.moveBy(target.x - from.x + 8, target.y - from.y + 8);
  copy.previousConnection.bumpAwayFrom_(motor.previousConnection);
 }
 assert(copy && pasted && !overlapping(start, copy) && !overlapping(pasted, copy) && chain(motor) === stackTypes,
  'separating nearby connections clears the complete stack without reconnecting it');
}
const categoryLabels=[...document.querySelectorAll('.scratchCategoryMenuItem')].map(n=>n.textContent.trim());
assert(categoryLabels.filter(t=>t==='Математика').length===1&&!categoryLabels.some(t=>/Операторы|Математика C\+\+/.test(t)),'ZM sidebar has one Math category');
const outputLanguage=document.getElementById('e6CodeLanguage');
assert(outputLanguage.value==='python'&&[...outputLanguage.options].map(o=>o.value).join(',')==='python,c,cpp','ZMROBO defaults to Python and can generate C and C++');
assert(typeof RoboMostGenerator==='undefined'&&typeof RoboMostCatalog==='undefined','LEGO catalog/generator absent');
assert(editor.project().platform==='zmrobo'&&editor.compile().code.includes('def task1()'),'native default generates Python');
for(const d of ref.blocks.filter(x=>!x.separator)){
 const controller=d.controllers?.[0]||'E6';
 try{
  const xml='<xml>'+(d.output&&d.output!=='hat'?'<block type="rc_print"><value name="VALUE">'+RoboBlocks.blockXml(d)+'</value></block>':RoboBlocks.blockXml(d))+'</xml>';
  editor.load(project(controller,xml));
  if(d.requiresOriginalCode||d.special==='encoderPulses'){
   let rejected=false;try{editor.compile();}catch{rejected=true;}assert(rejected,'unverified reference card rejects '+d.id);
  }else assert(editor.compile().code.length>0,'reference card generates '+d.id);
 }catch(error){assert(false,d.id+': '+error.message);}
}
assert([...document.querySelector('#controller').options].map(o=>o.value).join(',')==='E6,M6,E7','only supported controllers are offered');
for(const controller of ['E6','M6','E7']){
 editor.load(RoboBlocks.defaultProject(controller));
 assert(editor.project().controller===controller,'controller restored '+controller);
 assert(editor.compile().code.includes('task1()'),'entry remains callable '+controller);
}
const beforeH=JSON.stringify(editor.project());
let rejectedH=false;try{editor.load(project('H','<xml><block type="rc_start"/></xml>'));}catch(error){rejectedH=/H-RCU/.test(error.message);}
assert(rejectedH&&JSON.stringify(editor.project())===beforeH,'H import is rejected without replacing the workspace');
// SmartEye controls are independent swatches, not a colour applied to the row.
for(const id of ['rc_eye_mode','rc_eye_colors']){
 const d=ref.blocks.find(b=>b.id===id);editor.load(project('E6','<xml><block type="rc_start"><next>'+RoboBlocks.blockXml(d)+'</next></block></xml>'));
 const eye=ws.getAllBlocks(false).find(b=>b.type===id),colours=d.args.filter(a=>a.kind==='colour'),primary=eye.getColour();
 assert(eye.toString().includes('Умный глаз'),'SmartEye has the requested name '+id);
 for(const [index,a] of colours.entries())eye.setFieldValue('#'+(index+1).toString(16).padStart(6,'0'),a.name);
 const field=eye.getField(colours[0].name);assert(field.box_&&field.box_.getAttribute('fill')==='#000001','embedded RGB swatch renders '+id);
 field.showEditor_();assert(document.querySelector('input[type=color][aria-label="Цвет RGB"]'),'RGB colour picker opens '+id);B.DropDownDiv.hideWithoutAnimation();
 assert(eye.getColour()===primary,'RGB selection keeps the command colour '+id);
 const expected=id==='rc_eye_mode'?'sensor.SetSmartEyeMode(1, 9, 0x000001)':'sensor.SetSmartEyeAllLed(1, 0x000001, 0x000002, 0x000003, 0x000004, 0x000005, 0x000006, 0x000007, 0x000008)';
 assert(editor.compile().code.includes(expected),'all RGB Python arguments are independent '+id);
 const savedEye=editor.project();editor.load(savedEye);assert(editor.compile().code.includes(expected),'RGB fields survive old inline-field XML format '+id);
}
editor.load(project('M6','<xml><block type="rc_start"><next><block type="rc_print"><value name="VALUE"><block type="rc_light_value"><value name="P"><shadow type="rc_sensor_port"><field name="PORT">6</field></shadow></value></block></value></block></next></block></xml>'));
let invalid=false;try{editor.compile();}catch(e){invalid=/M6|P1/.test(e.message);}assert(invalid,'M6 rejects sensor port6 without silently replacing');
editor.load(project('E7','<xml><block type="rc_start"><next><block type="rc_motor_run"><value name="M"><shadow type="rc_motor_port"><field name="PORT">8</field></shadow></value><value name="S"><shadow type="math_number"><field name="NUM">20</field></shadow></value></block></next></block></xml>'));
assert(editor.compile().code.includes('motor.SetMotor(8, 20)'),'E7 keeps extended motor port');
editor.load({"format": "zmrobo-blocks", "version": 1, "controller": "E6", "workspace": {"blocks": {"languageVersion": 0, "blocks": [{"type": "zm_start", "id": "P%EpO=qyb/;K,xVA,Nd$", "x": 0, "y": 0, "next": {"block": {"type": "zm_motor_SetMotor", "id": "I?7h-ATBs3yB]^kCH`.H", "inputs": {"ARG0": {"block": {"type": "math_number", "id": "cHaBz][%{IyUf68U,.|)", "fields": {"NUM": 1}}}, "ARG1": {"block": {"type": "math_number", "id": "[:MR?_Vz|yMZ2|:-P$7M", "fields": {"NUM": 50}}}}, "next": {"block": {"type": "zm_motor_SetMotor", "id": "eZ+cc/!sEl3FfY6A-9Q5", "inputs": {"ARG0": {"block": {"type": "math_number", "id": "gSVr!qkDM@~}dt~%f:dE", "fields": {"NUM": 3}}}, "ARG1": {"block": {"type": "math_number", "id": "+ogbp0=qVc+qZAa),86X", "fields": {"NUM": 50}}}}, "next": {"block": {"type": "zm_rcu_SetWaitForTime", "id": "t}|m.IfIO[Ft-aWmJv7e", "inputs": {"ARG0": {"block": {"type": "math_number", "id": "arv}9egdeB3E.pK?xN08", "fields": {"NUM": 1}}}}, "next": {"block": {"type": "zm_motor_SetMotorStop", "id": "$Cw^QA[E:QBB/n=9iYXc", "inputs": {"ARG0": {"block": {"type": "math_number", "id": "R%4B(%53}c_P0{zjYl0=", "fields": {"NUM": 1}}}}, "next": {"block": {"type": "zm_motor_SetMotorStop", "id": "n}$b:EH)Q~qhn@FWrPWR", "inputs": {"ARG0": {"block": {"type": "math_number", "id": "bsl`lcHIV}0g}soZ*H`+", "fields": {"NUM": 3}}}}}}}}}}}}}}}]}}});assert(editor.compile().code.includes('motor.SetMotor'),'legacy v1 blocks migrate in native document');
editor.load(RoboBlocks.defaultProject('E6'));editor.createProcedure();document.getElementById('procedureName').value='Square';document.getElementById('procedureArgs').value='value';document.getElementById('procedureReturns').checked=true;document.getElementById('procedureCreate').click();
const def=ws.getTopBlocks().find(b=>b.type==='rc_function');assert(!!def&&RoboBlocks.returnsValue(def),'current function block supports return signature');
const saved=editor.project();editor.load(saved);assert(editor.compile().code.includes('def Square(value):'),'function signature persists in native project');
editor.layout.setCodeVisible(true);editor.layout.setDark(false);await pause();assert(!document.body.classList.contains('dark'),'light theme');assert(document.querySelector('#code .py-flow'),'Python highlighting active');
editor.layout.setDark(true);editor.navigation.setVisible(true);await pause();assert(document.querySelector('#projectOverview svg .overviewViewport'),'shared overview works with ZMR blocks');editor.navigation.setVisible(false);
editor.load(project('E6','<xml><block type="rc_start"><next><block type="rc_motor_run"><value name="M"><shadow type="rc_motor_port"><field name="PORT">2</field></shadow></value><value name="S"><shadow type="math_number"><field name="NUM">47</field></shadow></value></block></next></block></xml>'));await pause();
RoboMostNative.send({type:'qa',checks,failures});
})().catch(e=>RoboMostNative.send({type:'qa',checks:0,failures:[e.stack||e.message]}));
