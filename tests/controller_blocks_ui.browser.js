(async()=>{
const editor=RoboMostEditor,profile=ControllerProfile,B=Blockly,failures=[];let checks=0;
const assert=(v,label)=>{checks++;if(!v)failures.push(label);};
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
const categoryLabels=[...document.querySelectorAll('.scratchCategoryMenuItem')].map(n=>n.textContent.trim());
assert(categoryLabels.filter(t=>t==='Математика').length===1&&!categoryLabels.some(t=>/Операторы|Математика C\+\+/.test(t)),'controller sidebar has one merged Math category');
assert(!document.getElementById('fullscreen')&&!Array.from(document.querySelectorAll('header button')).some(b=>/На весь экран|Назад/.test(b.textContent)),'controller toolbar has no fullscreen or back action');
const ws=editor.workspace,flyout=ws.getFlyout(),savedPalette=editor.layout.prefs.palette;editor.layout.prefs.palette=200;editor.layout.apply();
B.defineBlocksWithJsonArray([{type:'robomost_qa_long_palette',message0:'Проверка длинного блока палитры, который должен выходить за границу только при наведении указателя',extensions:['colours_control','shape_statement']}]);
flyout.show([...B.Xml.textToDom('<xml><block type="robomost_qa_long_palette"/><block type="robomost_qa_long_palette"/></xml>').children]);editor.layout.apply();await pause();
const cards=flyout.getWorkspace().getTopBlocks(false),paletteEdge=flyout.clipRect_.getBoundingClientRect().right;
const hitCard=(card,x)=>{const r=card.getSvgRoot().getBoundingClientRect(),hit=document.elementFromPoint(x,r.top+r.height/2);return card.getSvgRoot().contains(hit)||hit===card.flyoutRect_;};
assert(!!flyout.getWorkspace().svgGroup_.getAttribute('clip-path')&&cards.every(c=>!hitCard(c,paletteEdge+20)),'controller palette clips all long rows normally');
cards[0].getSvgRoot().dispatchEvent(new MouseEvent('mousemove',{bubbles:true,buttons:0}));
const hoverHits=cards.map(card=>hitCard(card,paletteEdge+20));
assert(hoverHits[0]&&!hoverHits[1],'controller hover reveals only one long row '+JSON.stringify({hits:hoverHits,edge:paletteEdge,clip:[...flyout.clipRect_.parentNode.children].map(r=>({x:r.getAttribute('x'),y:r.getAttribute('y'),w:r.getAttribute('width'),h:r.getAttribute('height')}))}));
flyout.svgGroup_.dispatchEvent(new MouseEvent('mouseleave'));assert(cards.every(c=>!hitCard(c,paletteEdge+20)),'controller hover preview closes on leave');
editor.layout.prefs.palette=savedPalette;ws.getToolbox().setSelectedCategoryById('math');editor.layout.apply();await pause();
const operatorTypes=flyout.getWorkspace().getTopBlocks(false).map(b=>b.type);
assert(operatorTypes.filter(t=>t==='rc_arithmetic').length===1&&!operatorTypes.some(t=>['operator_add','operator_subtract','operator_multiply','operator_divide'].includes(t)),'controller palette has one arithmetic dropdown');
const number=ws.newBlock('math_number');number.setFieldValue('42','NUM');number.initSvg();number.render();number.moveBy(700,100);
function contrast(fg,bg){const l=c=>{const n=c.match(/[\d.]+/g).slice(0,3).map(v=>{v=Number(v)/255;return v<=.04045?v/12.92:Math.pow((v+.055)/1.055,2.4);});return .2126*n[0]+.7152*n[1]+.0722*n[2];};const a=l(fg),b=l(bg);return(Math.max(a,b)+.05)/(Math.min(a,b)+.05);}
for(const dark of [false,true]){editor.layout.setDark(dark);number.getField('NUM').showEditor_();await pause();const input=document.querySelector('.blocklyHtmlInput'),style=getComputedStyle(input),selection=getComputedStyle(input,'::selection');assert(contrast(style.color,style.backgroundColor)>=4.5,'controller numeric input contrast '+dark);assert(contrast(selection.color,selection.backgroundColor)>=4.5,'controller numeric selection contrast '+dark);assert(input.selectionStart===0&&input.selectionEnd===input.value.length,'controller numeric value selected '+dark);input.value='-12.5';input.dispatchEvent(new Event('input',{bubbles:true}));B.WidgetDiv.hide();assert(number.getFieldValue('NUM')==='-12.5','controller numeric signed decimal edit '+dark);}
number.dispose(false);ws.getToolbox().setSelectedCategoryById(profile.categories[0].id);editor.layout.apply();
assert(typeof RoboMostGenerator==='undefined'&&typeof ZmPython==='undefined','other-controller generators absent');
assert(!document.body.textContent.includes('C++'),'controller UI contains no EV3 C++ label');
assert(editor.project().language===profile.language&&editor.project().controller===profile.controller,'controller owns its language and metadata');
assert(RoboBlocks.defaultProject().platform==='ev3'&&RoboBlocks.defaultProject().language===profile.language,'new workspace helper declares controller language and platform');
for(const c of profile.commands){
 try{
  const card=RoboMostBlocks.blockXml(c);const xml='<xml><block type="rc_start"><next>'+(c.output||c.returnType!=='Void'?'<block type="platform_print"><value name="VALUE">'+card+'</value></block>':card)+'</next></block></xml>';
  const advanced=profile.controller==='NXT'&&c.category==='math';
  const p=editor.project();p.workspace.xml=xml;editor.load(p);
  if(advanced){
   assert(editor.compile().errors.length>0,c.id+' reports unsupported firmware');
   editor.incoming({type:'ports',robot:{controller:'NXT',nxtEnhancedFirmware:true}});
  }
  const r=editor.compile();
  if(advanced)editor.incoming({type:'ports',robot:{controller:'NXT',nxtEnhancedFirmware:false}});
  assert(!r.errors.length&&r.code.length>0,c.id+': '+r.errors.join('; '));
  assert(!/RoboMost::|#include\s*["<]ev3|rcu\.Set/.test(r.code),'no foreign firmware syntax '+c.id);
 }catch(e){assert(false,c.id+': '+e.message);}
}
const p=editor.project();p.workspace.xml='<xml><block type="rc_start" x="40" y="50"><next><block type="control_repeat"><value name="TIMES"><shadow type="math_whole_number"><field name="NUM">3</field></shadow></value><statement name="SUBSTACK"><block type="control_wait"><value name="DURATION"><shadow type="math_positive_number"><field name="NUM">0.01</field></shadow></value></block></statement></block></next></block><block type="rc_start" x="400" y="50"><field name="TASK">2</field></block></xml>';
editor.load(p);const generated=editor.compile();assert(!generated.errors.length,'cooperative loop and parallel start hats generate');
if(profile.controller==='SPIKE'){assert(generated.code.includes('async def main')&&generated.code.includes('await runloop.sleep_ms(0)')&&generated.code.includes('task2()'),'official SPIKE async task form');}
else assert(generated.code.includes('task main()')&&!generated.code.includes('int main()'),'NXT uses NXC task form');
const roundtrip=editor.project();editor.load(JSON.parse(JSON.stringify(roundtrip)));assert(editor.compile().code===generated.code,'XML roundtrip preserves source');
if(profile.controller==='NXT'){
 const named=ws.newBlock('rc_start');named.initSvg();named.render();named.setFieldValue('Monitor','NAME');named.moveBy(650,140);await pause();
 const taskId=named.getFieldValue('TASK'),call=ws.newBlock('rc_task_start');call.initSvg();call.render();call.setFieldValue(taskId,'TASK');
 assert(call.getField('TASK').getOptions().some(o=>o[0]==='Monitor'&&o[1]===taskId),'NXT task picker lists declared names');
 named.setFieldValue('Guard','NAME');assert(call.getField('TASK').getOptions().some(o=>o[0]==='Guard'&&o[1]===taskId),'NXT task rename keeps selected id');
 assert(!editor.compile().errors.length&&editor.compile().code.includes('task Guard()'),'NXT task uses the declared name');
 editor.load(roundtrip);
 const math=editor.project();math.workspace.xml='<xml><block type="rc_start"><next><block type="platform_print"><value name="VALUE"><block type="operator_mathop"><field name="OPERATOR">sin</field><value name="NUM"><shadow type="math_number"><field name="NUM">30</field></shadow></value></block></value></block></next></block></xml>';
 editor.load(math);assert(editor.compile().errors.length>0&&!editor.compile().code,'standard firmware rejects advanced NXC math');
 editor.incoming({type:'ports',robot:{controller:'NXT',nxtEnhancedFirmware:true}});assert(!editor.compile().errors.length&&editor.compile().code.includes('sin(')&&editor.project().nxtEnhancedFirmware===true,'robot enhanced-firmware setting reaches generator and saved metadata');
 editor.incoming({type:'ports',robot:{controller:'NXT',nxtEnhancedFirmware:false}});assert(editor.compile().errors.length>0&&!editor.project().nxtEnhancedFirmware,'turning off enhanced firmware invalidates advanced math');
 editor.load(roundtrip);
}
editor.layout.setCodeVisible(true);editor.layout.setDark(false);await pause();assert(!document.body.classList.contains('dark'),'light controller preview');editor.layout.setDark(true);
const messages=[];const off=RoboMostNative.onMessage(()=>{});window.addEventListener('robomost-outgoing',e=>messages.push(e.detail));
editor.action('save');assert(messages.some(m=>m.type==='file'&&m.action==='save'&&m.project.controller===profile.controller&&m.code===editor.compile().code),'save action carries the whole latest native snapshot');
await pause();RoboMostNative.send({type:'qa',checks,failures});
})().catch(e=>RoboMostNative.send({type:'qa',checks:0,failures:[e.stack||e.message]}));
