const fs=require('node:fs'),path=require('node:path');
const dir=path.join(__dirname,'../../resources/fields'),make=require(path.join(dir,'rally-v7.cjs'));
const presets=path.join(dir,'../simulator3d/all-presets.json');
const list=JSON.parse(fs.readFileSync(presets));
for(const [i,p] of list.entries())if(p.family==='rally'){
    list[i]={id:p.id,title:p.title,family:p.family,seed:1,rallySource:7};
    for(let n=1;n<=10;n++){
        const f=path.join(dir,p.id+(n===1?'':'-'+n)+'.json');
        const {robots}=JSON.parse(fs.readFileSync(f));
        const layout=make(p.id,n);
        [robots[0].x,robots[0].y,robots[0].angle]=layout.startPosition;
        fs.writeFileSync(f,JSON.stringify({...layout,robots,realistic:false,wear:25},(k,v)=>typeof v==='number'?Math.round(v*1e10)/1e10:v)+'\n');
    }
}
fs.writeFileSync(presets,JSON.stringify(list)+'\n');
