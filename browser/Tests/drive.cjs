module.exports=async (p,sleep,url)=>{
await p.addInitScript(()=>{window.showDirectoryPicker=()=>navigator.storage.getDirectory()});
await p.goto(url);
for(const [ctrl,code] of [['E7','import rcu\nprint("ok")\n'],['M6','from gyro_lib import Gyro\nпеременная=1\nprint(переменная)\n'],['E6','if True\n  pass\n']]){
 await p.setInputFiles('#file',{name:'Датчик '+ctrl+'.py',mimeType:'text/plain',buffer:Buffer.from(code)});
 await p.waitForSelector('#new');await p.selectOption('#controller',ctrl);await p.click('#create .primary');await p.click('#uploadRobot');
 await p.waitForFunction(()=>!document.querySelector('#prepareSend').disabled,null,{timeout:60000});
 if(await p.isVisible('#toFolder'))await p.click('#toFolder');
 await p.waitForFunction(()=>!document.querySelector('#sendClose').disabled,null,{timeout:30000});const msg=await p.innerText('#sendStatus');
 const listing=await p.evaluate(async()=>{let m={};for await(const [name,h] of (await navigator.storage.getDirectory()).entries())m[name]=(await h.getFile()).size;return m});
 console.log(ctrl,msg.slice(0,89),listing);
 if(ctrl==='E6'?(msg.includes('проверены')||Object.keys(listing).length!==3):!msg.includes('проверены'))throw Error('wrong status');
 await p.click('#sendClose');await p.click('#home');await sleep(130)
}

};
