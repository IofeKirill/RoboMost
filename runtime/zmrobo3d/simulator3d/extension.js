'use strict';
const Portable=require('../simulator/portable.js');
const {packAssets,unpackAssets}=require('./project-assets.js');
const {createPersonalFields}=require('../simulator/personal-fields.js');
const {sanitizeGraphicsSettings}=require('./graphics-config.js');
const isLego=controller=>['EV3','NXT','SPIKE'].includes(controller);
const externalController=controller=>isLego(controller)||controller==='UNO';
const textPrograms={
 UNO:{label:'Arduino',extensions:['ino','rmcircuit'],starter:'#include "RoboMostPins.h"\nusing namespace RoboMostPins;\n\nvoid setup() {\n}\n\nvoid loop() {\n}\n'},
 EV3:{label:'C++',extensions:['cpp','cc','cxx'],starter:'int main()\n{\n    return 0;\n}\n'},
 NXT:{label:'NXC',extensions:['nxc'],starter:'task main()\n{\n}\n'},
 SPIKE:{label:'Python',extensions:['py'],starter:'import runloop\n\nasync def main():\n    pass\n\nrunloop.run(main())\n'},
 ZMROBO:{label:'Python',extensions:['py'],starter:'import rcu\n\ndef task1():\n    pass\n\ntask1()\n'}
};
const waterStarters={
 EV3:'int main()\n{\n    // Гребные колёса: B и C. Ультразвук: S1 спереди, S2 справа.\n    // Гироскоп: S3. Датчик цвета: S4.\n    return 0;\n}\n',
 UNO:'#include "RoboMostPins.h"\nusing namespace RoboMostPins;\n\n// Гребные колёса: LEFT_EN/IN1/IN2 и RIGHT_EN/IN1/IN2.\n// HC-SR04: SONAR_TRIG и SONAR_ECHO. Датчик цвета: WATER_RED/GREEN/BLUE.\nvoid setup() {\n}\n\nvoid loop() {\n}\n'
};
const zmControllers=['E6','E7','M6'];
const isDiagram=file=>path.extname(file).toLowerCase()==='.rmdiagram';
const executableName=file=>file.replace(/\.(?:zmblocks|rmdiagram)$/i,'.py');
function emptyDiagram(controller){
 const zmrobo=zmControllers.includes(controller);
 return {format:'robomost-diagram',version:1,platform:zmrobo?'zmrobo':'ev3',
  language:zmrobo?'python':'cpp',controller,
  main:{nodes:[{id:'start',kind:'start',x:96,y:120,fields:{}},{id:'end',kind:'end',x:240,y:120,fields:{}}],
   edges:[{id:'entry',from:'start',to:'end',output:'next'}]},functions:[],tasks:[]};
}
function requireDiagramController(project,controller){
 if(!Portable.diagram(project))throw Error('Выбери корректную блок-схему RoboMost.');
 if(project.controller!==controller)throw Error('В блок-схеме выбран '+project.controller+', у робота — '+controller+'.');
}
const programFormat=controller=>textPrograms[externalController(controller)?controller:zmControllers.includes(controller)?'ZMROBO':''];
const controllerOf=robot=>robot.model==='Mecanum'?(robot.controller||'E6'):robot.model==='Car'?'E6':robot.model;
const motorModel2D=robot=>({standard:'be-3570',sport:'be-9523','be-3582':'be-3582'})[robot.motorType]||(robot.model==='E7'?'be-3582':'be-3570');
const portableMotorType=options=>{const models=options.motorModels||[];return models.length&&models.every(m=>m==='be-3582')?'be-3582':models.length&&models.every(m=>m==='be-9523')?'sport':!models.length&&options.profile==='e7'?'be-3582':'standard';};
const CAR=require('./media/car/robot.json');
const driveMotorCount=o=>o?.drive==='articulated'||o?.geometry?.kind==='articulated'||o?.studio?.descriptor?.kind==='articulated'?0:o?.drive==='mecanum'?4:2;
const optionsController=o=>o?.controller||o?.studio?.descriptor?.controller||o?.geometry?.controller||require('./media/physics.cjs').PROFILES[o?.profile]?.controller||'E6';
function carFallback(robot){
 const modelScale=(robot.bodySize||39.2)/(CAR.footprintMm[0]/10),cx=CAR.footprintRect[0]+CAR.footprintRect[2]/2,cz=CAR.footprintRect[1]+CAR.footprintRect[3]/2;
 return {profile:'car',modelScale,wheelDiameter:65,bodySize:CAR.footprintMm[0],motorModels:Array(2).fill(motorModel2D(robot)),reversed:[!!robot.reversed?.[0],!robot.reversed?.[1]],devices:Object.fromEntries(Object.entries(robot.sensors||{}).map(([p,a])=>[p,{kind:a[0],x:a[1]/100/modelScale+cx,z:a[2]/100/modelScale+cz,angle:a[3],height:(a[4]||1)/100/modelScale,direction:a[5]||'down'}]))};
}
const path=require('node:path'),fs=require('node:fs'),{spawn}=require('node:child_process'),{createInterface}=require('node:readline'),{randomBytes}=require('node:crypto');
function activate(context,vscode=require('vscode'),desktop={}){
 const personalFields=createPersonalFields(context,vscode);
 const fullscreen=desktop.fullscreen||require('../simulator/fullscreen.js')(vscode,context);let studioSource;let panel,child,programRef,lastProgram,seq=0,pending,starting=false,launchId=0,multiPool,arduinoRun,ev3Run,activeRobotId='robot-1';const programSlots=new Map();
 const disposedPanels=new WeakSet(),sidebarWatchers=new WeakMap();
 // VS Code marks a webview disposed before its disposal listeners run. Never
 // let a final worker notification prevent those listeners from detaching it.
 const live=current=>!!current&&panel===current&&!disposedPanels.has(current);
 const post=(m,current=panel)=>{if(!live(current))return;const message=m.kind==='program'?{robotId:activeRobotId,...m}:m.kind==='project3d'?packAssets(m):m;try{return Promise.resolve(current.webview.postMessage(message)).catch(()=>false);}catch{return false;}};
 const slotId=id=>/^robot-[1-8]$/.test(id)?id:'robot-1';
 function stashProgram(){programSlots.set(activeRobotId,{reference:programRef,lastProgram});}
 function selectProgram(id){stashProgram();activeRobotId=slotId(id);const slot=programSlots.get(activeRobotId)||{};programRef=slot.reference;lastProgram=slot.lastProgram;}
 async function freshFor(id,controller,empty=false,current=panel,options){if(!live(current))return null;const before=activeRobotId;selectProgram(id);try{return await freshProgram(controller,empty,current,programRef,options);}finally{if(live(current)){stashProgram();selectProgram(before);}}}
 function bindings(){stashProgram();return Object.fromEntries([...programSlots].map(([id,p])=>[id,{reference:p.reference||null,assigned:!!p.reference||!!p.lastProgram,name:p.reference?path.basename(p.reference.path):p.lastProgram?.name||'Не выбрана',source:p.lastProgram?.source||'',embedded:!p.reference&&!!p.lastProgram,...(p.lastProgram?{snapshot:Portable.snapshot(p.lastProgram)}:{})}]));}
 const python=(script='robot_worker.py')=>{const configured=desktop.python||vscode.workspace.getConfiguration('zmrobo2d').get('pythonPath'),bundled=path.join(context.extensionPath,'runtime','win32-x64','python.exe');const executable=configured||(process.platform==='win32'&&fs.existsSync(bundled)?bundled:process.platform==='win32'?'py':'python3');return [executable,[...(executable==='py'?['-3']:[]),'-I','-X','utf8','-u',path.join(__dirname,'../simulator',script)]];};
 const folder=()=>vscode.workspace.workspaceFolders?.[0]?.uri.fsPath||context.extensionPath;
 function stop(){const avr=arduinoRun,ev3=ev3Run;arduinoRun=null;ev3Run=null;avr?.stop();ev3?.stop();if(ev3)void desktop.ev3?.cancelBuild?.().catch(()=>{});++launchId;starting=false;multiPool?.stop();multiPool=null;if(pending?.timer)clearTimeout(pending.timer);pending=null;if(child){const old=child;child=null;old.stdin.destroy();old.kill();setTimeout(()=>{if(old.exitCode===null)old.kill('SIGKILL');},1000).unref?.();}post({kind:'stopped'});}
 function idle(){if(child||multiPool?.running||arduinoRun||ev3Run||starting)throw Error('Сначала останови программу.');}
 const validRef=ref=>ref&&typeof ref.path==='string'&&path.isAbsolute(ref.path)&&['.py','.zmblocks','.zmentry','.cpp','.cc','.cxx','.nxc','.ino','.rmcircuit','.rmdiagram'].includes(path.extname(ref.path).toLowerCase());
 function binding(){return {reference:programRef||null,assigned:!!programRef||!!lastProgram,name:programRef?path.basename(programRef.path):lastProgram?.name||'Не выбрана',source:lastProgram?.source||'',embedded:!programRef&&!!lastProgram,...(lastProgram?{snapshot:Portable.snapshot(lastProgram)}:{})};}
 async function readBytes(uri,limit){if(uri.scheme!=='file')throw Error('Выбери локальный файл.');if((await vscode.workspace.fs.stat(uri)).size>limit)throw Error('Файл слишком большой.');return Buffer.from(await vscode.workspace.fs.readFile(uri));}
 const readJson=async(uri,limit=40000000)=>JSON.parse((await readBytes(uri,limit)).toString('utf8'));
 async function freshProgram(controller='E6',allowEmpty=false,current=panel,reference=programRef,options){
  if(externalController(controller)){if(allowEmpty)return null;throw Error('В 3D-модели LEGO доступно ручное управление.');}
  if(!reference){if(lastProgram){if(lastProgram.controller&&lastProgram.controller!==controller)throw Error('Контроллер программы не совпадает с роботом.');return lastProgram;}if(allowEmpty)return null;throw Error('Сначала назначь программу роботу.');}
  if(!validRef(reference))throw Error('Некорректная ссылка на программу.');
  const uri=vscode.Uri.file(reference.path),ext=path.extname(uri.fsPath).toLowerCase();let p;
  try{
   if(ext==='.py'){
    await readBytes(uri,400000);const doc=await vscode.workspace.openTextDocument(uri);const source=doc.isDirty?doc.getText():new TextDecoder('utf-8',{fatal:true}).decode(await readBytes(uri,400000));p=Portable.program({kind:'python',name:path.basename(uri.fsPath),source});p.filename=uri.fsPath;
   }else if(ext==='.zmblocks'){
    await readBytes(uri,2000000);const result=await vscode.commands.executeCommand('zmroboBlocks.compileFile',uri);if(!result)throw Error('Не удалось скомпилировать блоки.');if(result.unsupported?.length)throw Error('В симуляторе недоступны: '+result.unsupported.join(', '));p={...Portable.snapshot(result),filename:result.filename};
   }else if(ext==='.rmdiagram'&&desktop.compileZmDiagram){
    await readBytes(uri,2000000);
    const result=await desktop.compileZmDiagram(uri.fsPath,controller,options);
    p={...Portable.snapshot(result),filename:result.filename};
   }else if(ext==='.zmentry'){const d=Portable.envelope(await readJson(uri,30000000),'zmrobo-participant');p=Portable.program(d.program);p.filename=path.join(path.dirname(uri.fsPath),executableName(p.name));}
   else throw Error('Выбери программу ZMROBO на Python, из блоков или блок-схему.');
  }catch(e){throw Error('Не удалось прочитать назначенную программу '+path.basename(uri.fsPath)+': '+e.message);}
  if(p.controller&&p.controller!==controller)throw Error('В программе выбран '+p.controller+', у робота — '+controller+'.');if(live(current))lastProgram=p;return p;
 }
 async function assignFile(uri,controller,current=panel){
  if(!live(current))return;
  idle();
  if(!uri||!validRef({path:uri.fsPath}))throw Error('Выбери локальный файл программы.');
  const reference={path:uri.fsPath};let program;
  if(isDiagram(uri.fsPath))requireDiagramController(await readJson(uri,2000000),controller);
  else program=await freshProgram(controller,false,current,reference);
  if(!live(current))return;
  const deviceConfiguration=await desktop.programDevices?.(uri.fsPath);
  if(!live(current))return;
  programRef=reference;lastProgram=program;post({kind:'program',...binding(),deviceConfiguration},current);
 }
 const unoReference=file=>validRef({path:file})&&['.ino','.rmcircuit'].includes(path.extname(file).toLowerCase());
 async function readUnoSource(file){
  if(!unoReference(file))throw Error('Назначь скетч .ino или проект .rmcircuit выбранному Arduino.');
  if(path.extname(file).toLowerCase()==='.rmcircuit'){
   if(!desktop.arduino?.resolveSketch)throw Error('Для проекта Arduino нужна настольная версия RoboMost.');
   file=await desktop.arduino.resolveSketch(file);
  }
  if(!unoReference(file)||path.extname(file).toLowerCase()!=='.ino')throw Error('Проект Arduino не содержит скетча .ino.');
  await readBytes(vscode.Uri.file(file),16000000);
  return file;
 }
 async function showProgram(reference,msg){
  const file=reference?.path;
  if(!validRef(reference)||path.extname(file).toLowerCase()==='.zmentry')
   throw Error('У программы пакета нет отдельного файла. Сначала извлеки её.');
  const controller=msg.controller||'E6',format=programFormat(controller);
  const extension=path.extname(file).slice(1).toLowerCase();
  const diagramAvailable=controller==='EV3'&&desktop.ev3?.build||zmControllers.includes(controller)&&desktop.compileZmDiagram;
  const allowed=externalController(controller)?format?.extensions:['py','zmblocks'];
  if(!format||!allowed.includes(extension)&&!(extension==='rmdiagram'&&diagramAvailable))
   throw Error('Выбери файл программы для '+controller+'.');
  if(controller==='UNO'&&desktop.arduino?.editSketch){
   await desktop.arduino.editSketch(file,msg.pins||{},msg.water===true,slotId(msg.robotId));return;
  }
  if(desktop.openProgram){
   const opened=await desktop.openProgram(file,controller,slotId(msg.robotId),msg.water===true,msg.devices);
   if(opened===false)throw Error('Не удалось открыть программу в редакторе RoboMost.');
   return;
  }
  const uri=vscode.Uri.file(file);
  if(extension==='zmblocks')await vscode.commands.executeCommand('vscode.openWith',uri,'zmrobo.blocks');
  else await vscode.window.showTextDocument(await vscode.workspace.openTextDocument(uri));
 }
 async function programFile(msg,current){
  idle();
  if(!/^robot-[1-8]$/.test(msg.robotId))return;
  const controller=msg.controller||'E6',external=externalController(controller),format=programFormat(controller);
  if(!format)throw Error('Неизвестный контроллер программы.');
  const creating=msg.kind==='createProgram';
  const diagramAvailable=controller==='EV3'&&desktop.ev3?.build||zmControllers.includes(controller)&&desktop.compileZmDiagram;
  const diagramLabel=controller==='EV3'?'Блок-схема EV3':'Блок-схема ZMROBO';
  const openFilters={[external?format.label:'Программа робота']:external?format.extensions:['py','zmblocks']};
  const createFilters={[format.label]:[format.extensions[0]]};
  if(diagramAvailable){openFilters[diagramLabel]=['rmdiagram'];createFilters[diagramLabel]=['rmdiagram'];}
  let uri=creating?await vscode.window.showSaveDialog({filters:createFilters,saveLabel:'Создать программу',robotProgram:!!desktop.adoptProgram})
      :(await vscode.window.showOpenDialog({canSelectMany:false,filters:openFilters,robotProgram:!!desktop.adoptProgram})||[])[0];
  if(!uri||!live(current))return;
  idle();
  if(creating&&!path.extname(uri.fsPath))uri=vscode.Uri.file(uri.fsPath+'.'+format.extensions[0]);
  const extension=path.extname(uri.fsPath).slice(1).toLowerCase();
  if(!Object.values(creating?createFilters:openFilters).flat().includes(extension))
      throw Error('Выбери файл программы для '+controller+'.');
  const starter=extension==='rmdiagram'?JSON.stringify(emptyDiagram(controller),null,2)
      :msg.water===true?(waterStarters[controller]||format.starter):format.starter;
  if(creating)await fs.promises.writeFile(uri.fsPath,starter,{flag:'wx'}).catch(error=>{
      if(error.code==='EEXIST')throw Error('Такой файл уже есть. Выбери «Открыть программу» или другое имя.');
      throw error;
  });
  if(desktop.adoptProgram){
   const file=await desktop.adoptProgram(uri.fsPath);
   if(!file||!live(current))return;
   uri=vscode.Uri.file(file);
  }
  if(!live(current))return;
  if(external||desktop.openProgram&&['zmblocks','rmdiagram'].includes(extension)){
   if(controller==='UNO')await readUnoSource(uri.fsPath);
   else if(extension==='zmblocks'){
    const project=await readJson(uri,2000000);
    const zmrobo=project?.format==='zmrobo-blocks'||project?.format==='robomost-blocks'&&project.platform==='zmrobo';
    if(!zmrobo||project.version!==1||!project.workspace)
     throw Error('Выбери проект ZMROBO Блоки.');
    if(project.controller!==controller)
     throw Error('В программе выбран '+project.controller+', у робота — '+controller+'.');
   }else if(extension==='rmdiagram'){
    requireDiagramController(await readJson(uri,2000000),controller);
   }else await readBytes(uri,400000);
   if(!live(current))return;
   idle();
   if(msg.robotId!==activeRobotId)selectProgram(msg.robotId);
   const deviceConfiguration=await desktop.programDevices?.(uri.fsPath);
   if(!live(current))return;
   programRef={path:uri.fsPath};lastProgram=undefined;
   await post({kind:'program',...binding(),deviceConfiguration},current);
  }else{
   if(msg.robotId!==activeRobotId)selectProgram(msg.robotId);
   await assignFile(uri,controller,current);
  }
  if(live(current)&&(desktop.openProgram||controller==='UNO'&&creating&&desktop.arduino?.editSketch))
   await showProgram({path:uri.fsPath},msg);
 }
 async function runEv3(msg,current){
  idle();
  if(!desktop.ev3?.build||!vscode.workspace.isTrusted)throw Error('Для запуска EV3 в 3D нужна настольная версия RoboMost.');
  const options=msg.options,robotId=msg.robotId??(options.water===true?activeRobotId:null);
  if(!/^robot-[1-8]$/.test(robotId))throw Error('Выбери робота EV3 на поле.');
  const reference=robotId===activeRobotId?programRef:programSlots.get(robotId)?.reference;
  const source=reference?.path;
  if(!validRef(reference)||!['.cpp','.cc','.cxx','.rmdiagram'].includes(path.extname(source).toLowerCase()))
   throw Error('Назначь локальную программу EV3 (.cpp, .cc, .cxx или .rmdiagram).');
  const generation=++launchId;starting=true;
  try{
   await readBytes(vscode.Uri.file(source),isDiagram(source)?2000000:400000);
   if(generation!==launchId||!live(current))return;
   const {runEv3Program}=require('./water-ev3.cjs');
   ev3Run=runEv3Program({build:desktop.ev3.build,source,options,robotId,nextCallId:()=>++seq,emit:m=>post(m,current),onEnd:error=>{
    if(generation!==launchId||!ev3Run)return;
    ev3Run=null;
    if(!error)post({kind:'finished'},current);
   }});
  }catch(error){
   if(generation===launchId&&live(current))throw error;
  }finally{if(generation===launchId)starting=false;}
 }
 function validateCells(values) {
  if (!values || typeof values !== 'object' || Array.isArray(values) ||
      Object.entries(values).some(([key, value]) => !/^\d+$/.test(key) || Number(key) < 1 ||
       Number(key) > 156 || !Number.isFinite(value) || Math.abs(value) > 1e9)) {
   throw Error('Память: ячейки 1–156, числа от −1 000 000 000 до 1 000 000 000.');
  }
  return values;
 }
 async function choose(ext,title){const [uri]=await vscode.window.showOpenDialog({canSelectMany:false,filters:{[title]:Array.isArray(ext)?ext:[ext]}})||[];return uri;}
 async function save(data,ext,title,limit=40000000){const uri=await vscode.window.showSaveDialog({filters:{[title]:[ext]},saveLabel:'Сохранить'});if(uri)await vscode.workspace.fs.writeFile(uri,Portable.encode(data,limit));}
 async function utility(script,input,args=[]){const [exe,base]=python(script);return new Promise((resolve,reject)=>{const proc=spawn(exe,[...base,...args],{windowsHide:true,shell:false,stdio:'pipe'});let output=[],size=0,errors='';const timer=setTimeout(()=>{proc.kill();reject(Error('Обработка файла заняла слишком много времени.'));},60000);proc.stdout.on('data',b=>{size+=b.length;if(size>30000000){proc.kill();reject(Error('Результат импорта слишком большой.'));}else output.push(b);});proc.stderr.on('data',b=>{errors=(errors+b.toString('utf8')).slice(-3000);});proc.stdin.on('error',()=>{});proc.on('error',e=>{clearTimeout(timer);reject(e);});proc.on('close',code=>{clearTimeout(timer);if(code)reject(Error(errors||'Не удалось открыть поле.'));else resolve(Buffer.concat(output));});proc.stdin.end(input);});}
 async function filesAction(msg,current){
  const reply=m=>post(m,current);
  idle();
  if(msg.kind==='importStudio'||msg.kind==='reimportStudio'){const uri=msg.kind==='reimportStudio'?studioSource?.uri:await choose('io','Робот Studio');if(!uri||!live(current))return;const owner=current;reply({kind:'studioLoading',active:true});try{const bytes=msg.kind==='reimportStudio'?studioSource.bytes:await readBytes(uri,50000000);if(!live(current))return;studioSource={uri,bytes};const front=['auto','+X','-X','+Z','-Z'].includes(msg.front)?msg.front:'auto';const result=JSON.parse((await utility('studio_import.py',bytes,[JSON.stringify({front})])).toString('utf8'));result.descriptor.title=path.basename(uri.fsPath,'.io');if(panel===owner)reply({kind:'studioImported',studio:result});}finally{if(panel===owner)reply({kind:'studioLoading',active:false});}return;}

  if(msg.kind==='loadArticulation'){const uri=await choose('json','Механика робота');if(!uri||!live(current))return;const data=await readJson(uri,2000000);if(!live(current))return;const schema=require('./media/physics.cjs');if(data?.format==='zmrobo-mechanism'&&data.version===1){schema.validateMechanics(data.geometry);reply({kind:'mechanismRobot',geometry:data.geometry});}else if(data?.format==='zmrobo-articulation'&&data.version===1){if(!data.articulation||typeof data.articulation!=='object')throw Error('Не задана физическая механика.');reply({kind:'articulationConfig',articulation:data.articulation,...(data.chassisBoxes?{chassisBoxes:data.chassisBoxes}:{})});}else throw Error('Нужен JSON механизма ZMROBO: zmrobo-mechanism или zmrobo-articulation, версия 1.');return;}
  if(msg.kind==='loadField'){const uri=await choose(['xml','zmfield'],'Полигон');if(!uri||!live(current))return;const bytes=await readBytes(uri,12000000);if(path.extname(uri.fsPath).toLowerCase()==='.xml'){const result=JSON.parse((await utility('scene_xml.py',bytes)).toString('utf8'));reply({kind:'field2d',scene:result.scene});}else{const d=Portable.envelope(JSON.parse(bytes.toString('utf8')),'zmrobo-3d-field');reply({kind:'fieldLoaded',field:d.field});}return;}
  if(msg.kind==='saveField'){await save({format:'zmrobo-3d-field',version:1,field:msg.field},'zmfield','Полигон RoboMost 3D');return;}
  if(msg.kind==='loadFieldImage'){const uri=await choose(['png','jpg','jpeg','webp'],'Изображение поля');if(!uri||!live(current))return;const bytes=await readBytes(uri,8000000),ext=path.extname(uri.fsPath).toLowerCase(),mime=ext==='.png'?'png':ext==='.webp'?'webp':'jpeg';reply({kind:'fieldImage',data:'data:image/'+mime+';base64,'+bytes.toString('base64')});return;}
  if(msg.kind==='importMemory'){const uri=await choose('json','Память');if(uri)reply({kind:'memory',cells:validateCells(await readJson(uri,50000))});return;}
  if(msg.kind==='exportMemory'){await save(validateCells(msg.cells),'json','Память');return;}
  if(msg.kind==='save3dProject'||msg.kind==='saveEntry'){
   const o=msg.options;if(msg.kind==='saveEntry'&&externalController(o.controller))throw Error('Сохрани робота LEGO в проекте 3D RoboMost.');if(msg.kind==='saveEntry'&&(o.geometry?.articulation||o.studio?.descriptor?.articulation))throw Error('Физическую механику сохрани кнопкой «Сохранить проект 3D»: перенос в 2D-участника пока недоступен.');const p=await freshProgram(o.controller,msg.kind==='save3dProject',current,programRef,o),program=p?Portable.snapshot(p):null,cells=validateCells(msg.cells);if(!live(current))return;
   if(msg.kind==='save3dProject'){
    const programs={};stashProgram();
    for(const participant of o.participants||[{id:activeRobotId,options:o}]){const id=slotId(participant.id),options=participant.options||o,snapshot=await freshFor(id,optionsController(options),true,current,options);if(!live(current))return;const slot=programSlots.get(id)||{};programs[id]={program:snapshot?Portable.snapshot(snapshot):null,programRef:slot.reference||null};}
    await save(packAssets({format:'zmrobo-3d-project',version:1,options:o,cells,program,programRef:o.participants?.length===0?null:programRef||null,programs,activeRobotId,startOffset:msg.startOffset,startAngle:msg.startAngle}),'zm3d','Проект RoboMost 3D');
   }
   else {
    const scale=Number(o.modelScale??1);if(!Number.isFinite(scale)||scale<.2||scale>5)throw Error('Масштаб робота должен быть от 20% до 500%.');
    const {fieldData,obstacles,course,lineWidth,robotBanks,participants,participantBanks,activeRobotId:ignoredActive,...robot3d}=o,descriptor=o.geometry||o.studio?.descriptor||o;
    const car=descriptor.kind==='car',rect=descriptor.footprintRect,centre=car&&rect?[rect[0]+rect[2]/2,rect[1]+rect[3]/2]:[0,0];
    const baseBody=o.drive==='mecanum'?21:['robot1','robot2'].includes(o.profile)&&!o.geometry?18:(descriptor.footprintMm?.[0]??o.bodySize??(car?392:180))/10;
    const robot={model:o.drive==='mecanum'?'Mecanum':car?'Car':o.controller||'E6',...(car?{differential:true}:{}),...(o.drive==='mecanum'?{controller:o.controller||'E6',mecanum:{...o.mecanum,wheelbase:o.mecanum.wheelbase*scale,track:o.mecanum.track*scale}}:{}),motorType:portableMotorType(o),bodySize:baseBody*scale,wheelDirt:o.wheelDirt,wheelDiameter:o.wheelDiameter*scale,wheels:o.ports,reversed:car?[!!o.reversed?.[0],!o.reversed?.[1]]:o.reversed,cells,sensors:Object.fromEntries(Object.entries(o.devices||{}).map(([p,d])=>[p,[d.kind,(d.x-centre[0])*100*scale,(d.z-centre[1])*100*scale,d.angle,Math.max(1,Math.min(5,Math.round(d.height*100*scale))),['light','color'].includes(d.kind)&&(d.direction==='forward'||d.direction==='model'&&d.axis?.[1]>-.1)?'forward':'down']]))};
    await save({format:'zmrobo-participant',version:1,robot,program,simulation3d:robot3d},'zmentry','Участник ZMROBO',30000000);
   }return;
  }
  if(msg.kind==='load3dProject'){
   const uri=await choose('zm3d','Проект RoboMost 3D');if(!uri)return;const d=unpackAssets(Portable.envelope(await readJson(uri),'zmrobo-3d-project'));const p=d.program?Portable.program(d.program):null;validateCells(d.cells);if(!d.options||!['studio','mechanism'].includes(d.options.profile)&&!Object.hasOwn(require('./media/physics.cjs').PROFILES,d.options.profile))throw Error('Неизвестная конструкция.');for(const o of [d.options,...(Array.isArray(d.options.participants)?d.options.participants.map(p=>p.options||p):[])])if(o.profile==='mechanism')require('./media/physics.cjs').validateMechanics(o.geometry,{wheelPorts:o.ports});const restored=new Map();for(const [id,slot]of Object.entries(d.programs||{})){if(!/^robot-[1-8]$/.test(id)||!slot||typeof slot!=='object')throw Error('Некорректная программа участника.');restored.set(id,{reference:validRef(slot.programRef)?slot.programRef:undefined,lastProgram:slot.program?Portable.program(slot.program):null});}
   if(!live(current))return;programSlots.clear();for(const [id,slot]of restored)programSlots.set(id,slot);activeRobotId=slotId(d.activeRobotId||d.options.activeRobotId);const selected=programSlots.get(activeRobotId);programRef=selected?.reference||(validRef(d.programRef)?d.programRef:undefined);lastProgram=selected?.lastProgram||p;reply({kind:'project3d',...binding(),robotId:activeRobotId,programs:bindings(),cells:d.cells,options:d.options,startOffset:d.startOffset,startAngle:d.startAngle});return;
  }
  if(msg.kind==='loadEntry'){
   const uri=await choose('zmentry','Участник ZMROBO');if(!uri)return;const d=Portable.envelope(await readJson(uri,30000000),'zmrobo-participant'),p=Portable.program(d.program),r=Portable.configuration(d.robot);validateCells(r.cells||{});if(p.controller&&p.controller!==controllerOf(r))throw Error('Контроллер программы не совпадает с участником.');if(r.claw)throw Error('В готовой конструкции нет захвата этого участника.');
   if(!live(current))return;const options=d.simulation3d||{profile:r.model==='Mecanum'?'mecanum':r.model==='E7'?'e7':'robot2',...(r.model==='Mecanum'?{drive:'mecanum',mecanum:r.mecanum,bodySize:(r.bodySize||21)*10,wheelDiameter:r.wheelDiameter||66.271,motorModels:Array(4).fill(motorModel2D(r))}:r.model==='E7'?{motorModels:Array(2).fill(motorModel2D(r))}:{}),controller:controllerOf(r),wheelDirt:r.wheelDirt,ports:r.wheels||[1,3],sensorPorts:[1,2],reversed:r.reversed||[false,false],devices:Object.fromEntries(Object.entries(r.sensors||{}).map(([p,a])=>[p,{kind:a[0],x:a[1]/100,z:a[2]/100,angle:a[3],height:(a[4]||1)/100,direction:a[5]||'down'}])),...(r.model==='Car'?carFallback(r):{})};programRef={path:uri.fsPath};lastProgram=p;reply({kind:'project3d',...binding(),cells:r.cells||{},options,keepField:true});return;
  }
 }
 async function runMany(msg,current){
  if(!vscode.workspace.isTrusted)throw Error('Для запуска Python открой доверенную папку.');idle();
  if(!Array.isArray(msg.robots)||msg.robots.length<1||msg.robots.length>8||new Set(msg.robots.map(r=>r.id)).size!==msg.robots.length||msg.robots.some(r=>!/^robot-[1-8]$/.test(r.id)))throw Error('Нужны разные роботы из состава поля.');
  const generation=++launchId;starting=true;const specs=[];
  try{for(const participant of msg.robots){const id=slotId(participant.id),o=participant.options||{};validateCells(participant.cells||{});for(const key of ['ports','sensorPorts'])if(!Array.isArray(o[key])||o[key].length!==(key==='ports'?driveMotorCount(o):2)||new Set(o[key]).size!==o[key].length||o[key].some(p=>!Number.isInteger(p)||p<1||p>(key==='sensorPorts'?(o.controller==='M6'?5:8):o.controller==='E7'?8:4)))throw Error('Проверь порты робота '+id+'.');
    const program=await freshFor(id,o.controller||'E6',false,current,o);if(generation!==launchId||!live(current))return;specs.push({id,program:{filename:program.filename||path.join(folder(),executableName(program.name)),source:program.source},robot:{model:o.controller||'E6',drive:o.drive,wheel_ports:o.ports,count:o.controller==='E7'?8:4,sensors:Object.fromEntries(Object.entries(o.devices||{}).map(([p,d])=>[p,[d.kind,0,0,0]])),left:o.ports[0],right:o.ports[1],left_mount_sign:1,reversed:o.reversed||[false,false],cells:{},encoders:{},targets:{}}});
   }
   const workingDirectory=await desktop.pythonWorkingDirectory?.();
   if(generation!==launchId||panel!==current)return;if(!vscode.workspace.isTrusted)throw Error('Открой доверенную папку.');
   for(const [id,b]of Object.entries(bindings()))post({kind:'program',robotId:id,...b},current);
   const {workerPool}=require('./workers.js');multiPool=workerPool({specs,python,workingDirectory,nextCallId:()=>++seq,emit:m=>{if(generation===launchId)post(m,current);}});
  }finally{if(generation===launchId)starting=false;}
 }
 async function run(msg,current){
  if(!vscode.workspace.isTrusted)throw Error('Для запуска Python открой доверенную папку.');
  idle();const o=msg.options;
  for(const key of ['ports','sensorPorts']){
   const ports=o?.[key],drive=key==='ports',limit=drive?(o?.controller==='E7'?8:4):(o?.controller==='M6'?5:8);
   const count=drive?driveMotorCount(o):o?.water===true?ports?.length:2;
   // Articulated robots have no wheel motors. Their motor ports belong to joints.
   if(!Array.isArray(ports)||(!drive&&count<1)||ports.length!==count||ports.some(v=>!Number.isInteger(v)||v<1||v>limit)||new Set(ports).size!==ports.length)
    throw Error('Проверь порты моторов и датчиков.');
  }
  validateCells(msg.cells);
  const generation=++launchId;starting=true;
  let p,workingDirectory;
  try{
   p=await freshProgram(o.controller,false,current,programRef,o);
   workingDirectory=await desktop.pythonWorkingDirectory?.();
  }catch(e){if(generation===launchId)starting=false;throw e;}
  if(generation!==launchId||panel!==current)return;if(!vscode.workspace.isTrusted){starting=false;throw Error('Открой доверенную папку.');}
  const filename=p.filename||path.join(folder(),executableName(p.name));
  const robot={model:o.controller||'E6',drive:o.drive,wheel_ports:o.ports,count:o.controller==='E7'?8:4,sensors:Object.fromEntries(Object.entries(o.devices||{}).map(([p,d])=>[p,[d.kind,0,0,0]])),left:o.ports[0],right:o.ports[1],left_mount_sign:1,reversed:o.reversed||[false,false],cells:{},encoders:{},targets:{}};
  const [exe,args]=python();const proc=spawn(exe,args,{cwd:workingDirectory||path.dirname(filename),windowsHide:true,shell:false,stdio:'pipe'});child=proc;starting=false;pending=null;let stderr='',timer;
  const output=m=>{if(child===proc)post(m,current);};
  output({kind:'program',...binding()});output({kind:'started'});
  const lines=createInterface({input:proc.stdout});lines.on('line',line=>{if(child!==proc||line.length>500000)return;let m;try{m=JSON.parse(line);}catch{return;}if(m.kind==='call'){if(pending){output({kind:'error',text:'Ошибка обмена с Python.'});stop();return;}pending={id:++seq,proc};output({...m,id:seq});clearTimeout(timer);timer=setTimeout(()=>{if(child===proc){output({kind:'error',text:'3D-сцена (beta) не отвечает. Повтори запуск.'});stop();}},30000+(m.op==='advance'?Math.max(0,Math.min(3600,Number(m.args?.[0])||0))*1000:0));timer.unref?.();pending.timer=timer;}else if(['log','error','variables','display','buttonWait'].includes(m.kind))output(m);});
  proc.stderr.setEncoding('utf8').on('data',b=>{stderr=(stderr+b).slice(-6000);});proc.stdin.on('error',()=>{});proc.on('error',e=>output({kind:'error',text:'Не удалось запустить Python: '+e.message}));
  proc.on('close',code=>{clearTimeout(timer);lines.close();if(child!==proc)return;pending=null;if(stderr)output({kind:'error',text:stderr});else if(code&&code!==1)output({kind:'error',text:'Python завершился с кодом '+code});child=null;post({kind:'finished'},current);});
  proc.stdin.write(JSON.stringify({scene:{},program:{filename,source:p.source},robot,rate:1})+'\n');
 }
 function releasePanel(current){
  disposedPanels.add(current);
  const owned=panel===current;if(owned)panel=undefined;
  try{sidebarWatchers.get(current)?.dispose();}
  finally{sidebarWatchers.delete(current);if(owned)stop();}
  if(fullscreen.owns(current))void fullscreen.set(current,false).catch(()=>{});
 }
 context.subscriptions.push(vscode.commands.registerCommand('zmrobo3d.open',async()=>{
  const finishSidebar=fullscreen.beginSidebar();try{
  if(panel){const previous=panel;try{previous.reveal(undefined,false);fullscreen.syncSidebar();return;}catch(error){if(!/disposed/i.test(error.message||''))throw error;releasePanel(previous);}}
  const media=vscode.Uri.file(path.join(__dirname,'media')),current=vscode.window.createWebviewPanel('zmrobo3d','ZMROBO: 3D beta',{viewColumn:vscode.ViewColumn.Active,preserveFocus:false},{enableScripts:true,retainContextWhenHidden:true,localResourceRoots:[media,vscode.Uri.file(path.join(__dirname,'../simulator/media'))]});panel=current;
  current.onDidDispose(()=>releasePanel(current));
  try{
  sidebarWatchers.set(current,fullscreen.watchSidebar(current,{viewType:'zmrobo3d'}));
  const reply=m=>post(m,current),personalSubscription=personalFields.subscribe(reply);current.onDidDispose(()=>personalSubscription.dispose());
  const nonce=randomBytes(18).toString('base64'),asset=rel=>current.webview.asWebviewUri(vscode.Uri.joinPath(media,rel)).toString();let html=fs.readFileSync(path.join(__dirname,'media/index.html'),'utf8');const shared=vscode.Uri.file(path.join(__dirname,'../simulator/media')),sharedAsset=rel=>current.webview.asWebviewUri(vscode.Uri.joinPath(shared,rel)).toString();const values={nonce,csp:current.webview.cspSource,style:asset('style.css'),script:asset('app.js'),assets:asset('')+'/',screenCss:sharedAsset('robot-screen.css'),screenJs:sharedAsset('robot-screen.js'),screenAssets:sharedAsset('')+'/'};current.webview.html=html.replace(/\{\{(\w+)\}\}/g,(_,key)=>String(values[key]).replaceAll('&','&amp;').replaceAll('"','&quot;'));
  current.webview.onDidReceiveMessage(async msg=>{try{
   if(!msg||typeof msg!=='object'||!live(current))return;if(msg.robotAssets)msg=unpackAssets(msg);
   if(msg.kind==='personalFields'){try{if(msg.action!=='list')idle();}catch(error){reply({kind:'personalFieldsResult',requestId:msg.requestId,entries:personalFields.list(),error:error.message});return;}await personalFields.handle(msg,reply);return;}
   if(msg.kind==='getGraphicsSettings'){reply({kind:'graphicsSettings',settings:sanitizeGraphicsSettings(context.globalState?.get('zmrobo3d.graphics.v1'))});return;}
   if(msg.kind==='saveGraphicsSettings'){const settings=sanitizeGraphicsSettings(msg.settings);await context.globalState?.update('zmrobo3d.graphics.v1',settings);reply({kind:'graphicsSettings',settings});return;}
   if(msg.kind==='ready'){if(msg.programs&&typeof msg.programs==='object')for(const [id,slot]of Object.entries(msg.programs))if(/^robot-[1-8]$/.test(id)&&slot&&typeof slot==='object')programSlots.set(id,{reference:validRef(slot.reference)?slot.reference:undefined,lastProgram:slot.snapshot?Portable.program(slot.snapshot):typeof slot.source==='string'&&slot.source.trim()?Portable.program({kind:'python',name:slot.name||'program.py',source:slot.source}):undefined});activeRobotId=slotId(msg.robotId);const known=programSlots.get(activeRobotId);if(known){programRef=known.reference;lastProgram=known.lastProgram;}if(validRef(msg.reference))programRef=msg.reference;if(!programRef&&!lastProgram&&typeof msg.legacySource==='string'&&msg.legacySource.trim())lastProgram=Portable.program({kind:'python',name:'program.py',source:msg.legacySource});reply({kind:'program',...binding()});return;}
   if(msg.kind==='syncPrograms'){idle();programSlots.clear();for(const [id,slot]of Object.entries(msg.programs||{}))if(/^robot-[1-8]$/.test(id)&&slot&&typeof slot==='object')programSlots.set(id,{reference:validRef(slot.reference)?slot.reference:undefined,lastProgram:slot.snapshot?Portable.program(slot.snapshot):typeof slot.source==='string'&&slot.source.trim()?Portable.program({kind:'python',name:slot.name||'program.py',source:slot.source}):undefined});activeRobotId=slotId(msg.robotId);const selected=programSlots.get(activeRobotId)||{};programRef=selected.reference;lastProgram=selected.lastProgram;return;}
   if(msg.kind==='selectRobot'){selectProgram(msg.robotId);reply({kind:'program',...binding()});return;}
   if(msg.kind==='reply'){if(ev3Run){ev3Run.reply(msg);return;}if(multiPool?.running){multiPool.reply(msg);return;}if(!pending||pending.proc!==child||msg.id!==pending.id)return;const p=pending;pending=null;clearTimeout(p.timer);const reply=typeof msg.error==='string'?{error:msg.error.slice(0,2000)}:{result:msg.result??null};if(Buffer.byteLength(JSON.stringify(reply))>50000){stop();return;}p.proc.stdin.write(JSON.stringify(reply)+'\n');return;}
   if(msg.kind==='attachArduinoSketch'){
    idle();
    if(!desktop.arduino||!/^robot-[1-8]$/.test(msg.robotId))return;
    await readUnoSource(msg.reference);
    if(!live(current))return;
    selectProgram(msg.robotId);
    programRef={path:msg.reference};lastProgram=undefined;
    reply({kind:'program',...binding(),robotId:msg.robotId});
    return;
   }
   if(msg.kind==='runArduino'){
    idle();
    if(!desktop.arduino||!/^robot-[1-8]$/.test(msg.robotId))throw Error('Для Arduino нужна настольная версия RoboMost.');
    if(msg.robotId!==activeRobotId)selectProgram(msg.robotId);
    const generation=++launchId;starting=true;
    try{
     const source=await readUnoSource(programRef?.path);
     if(generation!==launchId||!live(current))return;
     const {runArduino}=require('./arduino-uno.cjs');
     arduinoRun=runArduino({...desktop.arduino,source,pins:msg.pins,water:msg.water===true,robotId:msg.robotId,emit:reply,onEnd:()=>{
       if(arduinoRun){arduinoRun=null;reply({kind:'finished'});}
     }});
    }finally{if(generation===launchId)starting=false;}
    return;
   }
   if(msg.kind==='arduinoFrameReply'){arduinoRun?.reply(msg);return;}
   if(msg.kind==='run'){if(msg.options?.controller==='EV3')await runEv3(msg,current);else if(Array.isArray(msg.robots))await runMany(msg,current);else await run(msg,current);return;}if(msg.kind==='stop'){stop();return;}
   if(msg.kind==='chooseProgram'||msg.kind==='createProgram'){await programFile(msg,current);return;}
   if(msg.kind==='openProgram'){idle();if(msg.robotId&&msg.robotId!==activeRobotId)selectProgram(msg.robotId);await showProgram(programRef,msg);return;}
   if(msg.kind==='clearProgram'){idle();programRef=undefined;lastProgram=undefined;reply({kind:'program',...binding()});return;}
   if(msg.kind==='extractProgram'){
    idle();const p=await freshProgram(msg.controller||'E6',false,current);if(!live(current))return;
    const filters=p.kind==='diagram'?{'Блок-схема ZMROBO':['rmdiagram']}:p.project?{'ZMROBO Блоки':['zmblocks']}:{Python:['py']};
    const uri=await vscode.window.showSaveDialog({filters,saveLabel:'Извлечь программу'});
    if(uri&&live(current)){await vscode.workspace.fs.writeFile(uri,Buffer.from(p.project?JSON.stringify(p.project,null,2):p.source));await assignFile(uri,msg.controller||'E6',current);}
    return;
   }
   if(msg.kind==='fullscreen'){await fullscreen.set(current,msg.enabled===true);return;}
   if(msg.kind==='frontendError'){reply({kind:'error',text:String(msg.text).slice(0,1000)});return;}
   if(['loadArticulation','importStudio','reimportStudio','loadField','saveField','loadFieldImage','load3dProject','save3dProject','loadEntry','saveEntry','importMemory','exportMemory'].includes(msg.kind))await filesAction(msg,current);
  }catch(e){if(live(current))starting=false;reply({kind:'error',text:e.message||String(e)});}});
  current.onDidChangeViewState?.(()=>{
   if(!live(current))return;let visible;
   try{visible=current.visible;}catch(error){if(!/disposed/i.test(error.message||''))throw error;releasePanel(current);return;}
   if(!visible){stop();if(fullscreen.owns(current))void fullscreen.set(current,false).catch(()=>{});}
  });
  }catch(error){releasePanel(current);current.dispose();throw error;}
  }finally{await finishSidebar();}
 }),{dispose(){stop();panel?.dispose();}});
}
exports.activate=activate;
