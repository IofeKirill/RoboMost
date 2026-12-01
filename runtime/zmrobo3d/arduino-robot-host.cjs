'use strict';
const path=require('node:path');
const {createInterface}=require('node:readline');
const {runArduino}=require('./simulator3d/arduino-uno.cjs');

const storage=process.argv[2];
const emit=message=>process.stdout.write(JSON.stringify(message)+'\n');
let runtime,started=false,ended=false;
function finish(){
    if(ended)return;
    ended=true;
    emit({kind:'finished'});
    process.stdin.pause();
    input.close();
}
function abort(error){
    emit({kind:'error',text:error?.message||String(error)});
    if(runtime)runtime.stop();else finish();
}
const input=createInterface({input:process.stdin});
input.on('line',line=>{
    if(ended)return;
    try{
        if(line.length>18*1024*1024)throw Error('Программа Arduino превышает допустимый размер.');
        const msg=JSON.parse(line);
        if(!started&&msg.kind==='start'){
            started=true;
            if(typeof msg.source!=='string'||!path.isAbsolute(msg.source)||path.extname(msg.source).toLowerCase()!=='.ino')
                throw Error('Назначь локальный скетч .ino.');
            const options={
                appRoot:path.resolve(__dirname,'../..'),storage,source:msg.source,robotId:'uno',
                pins:msg.pins,compileOnly:msg.compileOnly===true,emit,onEnd:finish,
                editorBuffer:file=>Object.hasOwn(msg.buffers||{},file)?msg.buffers[file]:null
            };
            runtime=runArduino(options);
        }else if(msg.kind==='arduinoFrameReply')runtime?.reply({...msg,robotId:'uno'});
        else if(msg.kind==='pause')runtime?.pause(msg.value);
        else if(msg.kind==='stop'){if(runtime)runtime.stop();else finish();}
    }catch(error){abort(error);}
});
input.on('close',()=>{if(!ended)runtime?.stop();});
process.on('SIGTERM',()=>{if(runtime)runtime.stop();else finish();});
