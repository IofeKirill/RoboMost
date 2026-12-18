'use strict';
const fs=require('node:fs/promises');
const {existsSync}=require('node:fs');
const path=require('node:path');
const os=require('node:os');
const {spawn}=require('node:child_process');
const {createInterface}=require('node:readline');
const {unoPins,unoPinsHeader}=require('./media/physics.cjs');

const HZ=16000000, FRAME=128000, MICROSECOND=16;
const high=(outputs,pin)=>!!pin&&outputs[pin]>=2.5;
const clamp=(value,lo,hi)=>Math.min(hi,Math.max(lo,value));

// Both 2D and 3D use this host. Pace by completed oscillator cycles, including
// partial batches and instruction overshoot. Never bill a pause as CPU work.
function framePacer(now=()=>performance.now()) {
    let deadline;
    return {
        reset(){deadline=now();},
        complete(cycles){
            const t=now();
            deadline=Math.max(deadline??t,t-100)+cycles*1000/HZ;
        },
        delay(){return Math.max(0,(deadline??now())-now());}
    };
}
exports.framePacer=framePacer;

function electronics(pins, water) {
    let outputs={}, lastCycle=0, triggerRise=null, echoStart=Infinity, echoEnd=Infinity;
    let sensor={line:Array(5).fill(water?0:100),distance:4};
    let drive=[0,0], elapsed=0, lastDrive=[0,0];
    const channels=[{pin:pins.grip,rise:null,value:null},{pin:pins.lift,rise:null,value:null}];
    const motor=(side,state)=>{
        const plus=high(state,pins[side+'In1']),minus=high(state,pins[side+'In2']);
        return high(state,pins[side+'Enable'])?(Number(plus)-Number(minus)):0;
    };
    const inputs=()=>{
        const result={};
        for(let i=0;i<5;i++){
            const pin=pins['line'+i];
            if(pin)result[pin]=pin.startsWith('A')?clamp(sensor.line[i],0,100)*.05:(sensor.line[i]>=50?5:0);
        }
        if(pins.echo)result[pins.echo]=(lastCycle>=echoStart&&lastCycle<echoEnd)?5:0;
        return result;
    };
    return {
        inputs,
        // The helper reports GPIO changes at instruction boundaries. An echo
        // rising/falling edge is the only asynchronous input within this frame.
        nextInputCycles(){
            if(!pins.echo || echoStart>=echoEnd || lastCycle>=echoEnd)return 0;
            const next=lastCycle<echoStart ? echoStart : echoEnd;
            return Math.max(1,Math.min(160000,next-lastCycle));
        },
        observe(next,cycle){
            if(!Number.isSafeInteger(cycle)||cycle<lastCycle)throw Error('Неверное время Arduino.');
            const delta=cycle-lastCycle;
            drive[0]+=delta*motor('left',outputs);
            drive[1]+=delta*motor('right',outputs);
            elapsed+=delta;
            if(high(next,pins.trigger)!==high(outputs,pins.trigger)){
                if(high(next,pins.trigger))triggerRise=cycle;
                else if(triggerRise!==null&&cycle-triggerRise>=9*MICROSECOND){
                    echoStart=cycle+200*MICROSECOND;
                    const width=sensor.distance<4?Math.max(116,Math.round(sensor.distance*2/343*1e6)):0;
                    echoEnd=echoStart+width*MICROSECOND;
                    triggerRise=null;
                }
            }
            for(const channel of channels)if(high(next,channel.pin)!==high(outputs,channel.pin)){
                if(high(next,channel.pin))channel.rise=cycle;
                else if(channel.rise!==null){
                    const us=(cycle-channel.rise)/MICROSECOND;
                    if(us>=400&&us<=2700)channel.value=clamp((us-544)/(2400-544),0,1);
                    channel.rise=null;
                }
            }
            outputs=next;lastCycle=cycle;
        },
        frame(){
            const result={cycles:elapsed,motors:drive.map(value=>elapsed?100*value/elapsed:0),servos:channels.map(channel=>channel.value)};
            drive=[0,0];elapsed=0;
            lastDrive=lastDrive.map((power,i)=>power+(result.motors[i]-power)*.57);
            result.motors=lastDrive;
            return result;
        },
        setSensors(value){
            if(Array.isArray(value.line)&&value.line.length===5&&value.line.every(Number.isFinite)&&Number.isFinite(value.distance))
                sensor={line:value.line,distance:clamp(value.distance,0,4)};
        }
    };
}

function runArduino({appRoot,storage,source,pins,robotId,emit,editorBuffer,onEnd,compileOnly=false,water=false}) {
    const io=electronics(unoPins(pins),water);
    let processHandle, temp, frameId=0, waiting=0, cycle=0, stopped=false, timer;
    const pace=framePacer();
    let pendingDelay,paused=false,awaitingSensors=false;
    const win=process.platform==='win32', executable=(name)=>name+(win?'.exe':'');
    function stop(error){
        if(stopped)return;
        stopped=true;clearTimeout(timer);clearTimeout(pendingDelay);
        if(processHandle){processHandle.stdin.destroy();processHandle.kill();}
        if(error)emit({kind:'error',text:error.message||String(error)});
        onEnd();
    }
    function cleanup(){if(temp)void fs.rm(temp,{recursive:true,force:true,maxRetries:5}).catch(()=>{});}
    function deadline(fn,ms){clearTimeout(timer);timer=setTimeout(fn,ms);timer.unref?.();}
    function send(message){
        if(!stopped&&processHandle)processHandle.stdin.write(JSON.stringify(message)+'\n');
    }
    function step(){
        deadline(()=>stop(Error('AVR перестал отвечать.')),10000);
        send({op:'step',cycles:FRAME,inputs:io.inputs(),reactive:true,robotField:true,ioQuantumCycles:io.nextInputCycles(),allowPartial:true});
    }
    async function compile(){
        const sdk=process.env.ROBOMOST_ARDUINO_SDK||path.join(appRoot,'arduino-sdk');
        const cli=path.join(sdk,'bin',executable('arduino-cli'));
        if(!existsSync(cli))throw Error('Не найден Arduino SDK RoboMost. Установи накопительное обновление.');
        const workspace=await fs.mkdtemp(path.join(os.tmpdir(),'robomost-uno-'));
        temp=workspace;
        try{
            const directory=path.dirname(source);
            const siblings=new Set((await fs.readdir(directory)).map(file=>file.toLowerCase()));
            let name='RoboMostUno';
            for(let n=2;siblings.has(name.toLowerCase()+'.ino');n++)name='RoboMostUno'+n;
            const sketch=path.join(workspace,name),build=path.join(workspace,'build');
            await fs.mkdir(sketch,{recursive:true});
            const multiTab=path.basename(directory).toLowerCase()===path.basename(source,path.extname(source)).toLowerCase();
            let size=0;
            async function copySources(src,dest,nested=false){
                for(const entry of await fs.readdir(src,{withFileTypes:true})){
                    const input=path.join(src,entry.name);
                    const output=path.join(dest,input===source?name+'.ino':entry.name);
                    if(entry.isDirectory()&&(nested||entry.name==='src')){
                        if(entry.name.startsWith('.'))continue;
                        await fs.mkdir(output);await copySources(input,output,true);
                    }else if(entry.isFile()&&/\.(?:ino|c|cpp|cc|cxx|h|hpp|hh|s)$/i.test(entry.name)){
                        if(/\.ino$/i.test(entry.name)&&input!==source&&!multiTab)continue;
                        if(!nested&&entry.name.toLowerCase()==='robomostpins.h')continue;
                        const info=await fs.stat(input);size+=info.size;
                        if(size>16*1024*1024)throw Error('Исходники скетча превышают 16 МБ.');
                        const buffer=editorBuffer?await editorBuffer(input):null;
                        if(typeof buffer==='string')await fs.writeFile(output,buffer);
                        else await fs.copyFile(input,output);
                    }
                }
            }
            await copySources(directory,sketch);
            if(!existsSync(path.join(sketch,name+'.ino')))throw Error('Не удалось прочитать основной файл .ino.');
            await fs.writeFile(path.join(sketch,'RoboMostPins.h'),unoPinsHeader(pins,water));
            if(stopped)return;
            const state=process.env.ROBOMOST_ARDUINO_STATE_HOME||path.join(storage,'..','arduino');
            let config;
            try{
                const bundle=JSON.parse(await fs.readFile(path.join(sdk,'ROBOMOST_BUNDLED_SDK.json'),'utf8'));
                const candidate=path.join(state,'arduino-cli-'+bundle.bundleId.slice(0,24)+'.yaml');
                if(existsSync(candidate))config=candidate;
            }catch(error){if(error.code!=='ENOENT')throw error;}
            if(!config){
                config=path.join(workspace,'arduino-cli.yaml');
                await fs.writeFile(config,JSON.stringify({directories:{data:path.join(sdk,'data'),user:path.join(sdk,'user'),downloads:path.join(workspace,'downloads')},updater:{enable_notification:false}}));
            }
            // Local field updates leave the installed circuit simulator alone.
            const fieldHelper=path.join(appRoot,executable('robomost-avr-field'));
            const helper=process.env.ROBOMOST_AVR_HELPER||
                (existsSync(fieldHelper)?fieldHelper:path.join(appRoot,executable('robomost-avr-helper')));
            if(!existsSync(helper))throw Error('Не найден robomost-avr-helper.');
            emit({kind:'log',robotId,text:'Компиляция скетча для Arduino Uno…\n'});
            await new Promise((resolve,reject)=>{
                const compiler=spawn(cli,['--config-file',config,'compile','--fqbn','arduino:avr:uno','--build-path',build,sketch],{windowsHide:true});
                processHandle=compiler;let errors='';
                compiler.stdout.resume();
                compiler.stderr.on('data',data=>{errors=(errors+data.toString()).slice(-10000);});
                compiler.stdin.on('error',()=>{});
                compiler.once('error',reject);
                compiler.once('close',code=>code===0?resolve():reject(Error(errors||'Не удалось скомпилировать скетч Uno.')));
                deadline(()=>stop(Error('Arduino CLI не завершил компиляцию.')),180000);
            });
            if(stopped)return;
            clearTimeout(timer);
            const hex=path.join(build,name+'.ino.hex');
            if(!existsSync(hex))throw Error('Arduino CLI не выдал прошивку HEX.');
            if(compileOnly){emit({kind:'compiled',robotId});stop();return;}
            const avr=spawn(helper,['--elf',path.join(build,name+'.ino.elf'),'--board','uno'],{windowsHide:true,stdio:['pipe','pipe','pipe']});
            processHandle=avr;let diagnostics='';
            avr.stderr.on('data',data=>{diagnostics=(diagnostics+data.toString()).slice(-2000);});
            avr.stdin.on('error',()=>{});
            avr.once('error',stop);avr.once('close',()=>{stop(Error(diagnostics.trim()||'AVR завершил работу.'));cleanup();});
            function sendFrame(){
                waiting=++frameId;
                if(!paused)deadline(()=>stop(Error('Поле не ответило Arduino.')),10000);
                const frame=io.frame();
                if(!frame.cycles)pace.reset();
                else pace.complete(frame.cycles);
                emit({kind:'arduinoFrame',id:waiting,robotId,...frame});
            }
            createInterface({input:avr.stdout}).on('line',line=>{
                if(stopped)return;
                try{
                    const msg=JSON.parse(line);
                    if(msg.event==='error')return stop(Error(msg.message));
                    if(msg.event==='ready'){emit({kind:'started',arduino:true});return sendFrame();}
                    if(msg.event==='io'){
                        cycle=msg.request.cycle;
                        io.observe(msg.request.outputs,cycle);
                        if(msg.request.replay)return;
                        return send({op:'io-reply',requestId:msg.requestId,inputs:io.inputs(),
                            ioQuantumCycles:io.nextInputCycles()});
                    }
                    if(msg.event==='i2c')return send({op:'i2c-reply',requestId:msg.requestId,ack:false,data:255});
                    if(msg.event==='step'){
                        cycle+=msg.cycles;
                        io.observe(msg.outputs,cycle);
                        if(msg.serial)emit({kind:'log',robotId,text:Buffer.from(msg.serial,'base64').toString('utf8')});
                        sendFrame();
                    }
                }catch(error){stop(error);}
            });
            deadline(()=>stop(Error('Не удалось запустить AVR.')),10000);
        }finally{
            if(stopped||!processHandle)cleanup();
        }
    }
    void compile().catch(error=>{stop(error);cleanup();});
    function scheduleStep(){
        if(!paused&&awaitingSensors){
            awaitingSensors=false;
            const remaining=pace.delay();
            if(remaining<=0){step();return;}
            pendingDelay=setTimeout(()=>{
                pendingDelay=null;
                if(stopped)return;
                if(paused){awaitingSensors=true;return;}
                step();
            },Math.ceil(remaining));
        }
    }
    return {stop,pause(value){
        if(stopped || Boolean(value)===paused)return;
        paused=Boolean(value);
        if(paused&&pendingDelay){clearTimeout(pendingDelay);pendingDelay=null;awaitingSensors=true;}
        if(!paused)pace.reset();
        if(paused&&waiting)clearTimeout(timer);
        if(!paused){
            if(waiting)deadline(()=>stop(Error('Поле не ответило Arduino.')),10000);
            scheduleStep();
        }
    },reply(message){
        if(stopped||message.robotId!==robotId||message.id!==waiting||!waiting)return;
        waiting=0;clearTimeout(timer);
        io.setSensors(message);
        awaitingSensors=true;
        scheduleStep();
    }};
}
exports.runArduino=runArduino;
exports.electronics=electronics;
