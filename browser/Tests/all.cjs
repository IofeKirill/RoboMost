module.exports=async (p,sleep,url)=>{
await p.goto(url);await sleep(300);
let n=0;
for (const [family,boards] of [[0,['E6','M6','E7']],[1,['EV3','SPIKE','NXT']],[2,['IQ1','IQ2']],[3,['UNO','NANO','MEGA']]]){
 for(const board of boards){
  let kinds;
  for(let i=0;!kinds||i<kinds.length;i++){
    await p.click('[data-family="'+family+'"]');await p.selectOption('#controller',board);
    if(!kinds)kinds=await p.locator('#kind option').evaluateAll(a=>a.map(x=>x.value));
    const k=kinds[i];
    await p.selectOption('#kind',k);await p.fill('#name','Передача '+board+' '+k);await p.locator('#create .primary').click();
    if(k==='basic'){await p.locator('#code .cm-content').click();await p.keyboard.insertText('Program.Delay(1)')}
    await p.click('#uploadRobot');

    if(!await p.isVisible('#hardware'))throw Error(await p.innerText('#infoText'));
    if(k==='blocks'||k==='diagram'){
     const item=await p.evaluate(()=>{const obj=document.getElementById('visual').contentWindow.RoboMostEditor;const r=obj.compile();return [obj.project().codeLanguage,(r.code||r.source||'').slice(0,200)]});
     console.log('VISUAL',JSON.stringify(item))
    }
    
    await p.waitForFunction(()=>!document.querySelector('#prepareSend').disabled,null,{timeout:85000});
    console.log(++n,board,k,(await p.innerText('#sendStatus')).slice(0,350));
    if(!/^Готово к (экспорту|передаче)/.test(await p.innerText('#sendStatus')))throw Error(board+' '+k);
    await p.click('#sendClose');await p.click('#home');await sleep(130);
  }
 }
}

};
