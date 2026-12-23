export function tag(t,text,cls){let n=document.createElement(t);if(text!=null)n.textContent=text;if(cls)n.className=cls;return n}
export function button(text,fn){let n=tag('button',text);n.type='button';n.onclick=fn;return n}
export function pick(values,sel){let n=tag('select');for(let v of values)n.add(Array.isArray(v)?new Option(v[1],v[0]):new Option(v,v));n.value=sel;return n}
export function modal(title){
 const dlg=tag('dialog',null,'win'),nav=tag('nav'),box=tag('div'),warn=tag('p','','warn');
 nav.append(tag('strong',title),button('×',()=>dlg.close()));nav.lastChild.ariaLabel='Закрыть';
 dlg.append(nav,box);document.body.append(dlg);dlg.onclose=()=>dlg.remove();dlg.showModal();
 return {dlg,box,save(fn,text='Применить'){let row=tag('section',null,'actions'),ok=button(text,async()=>{ok.disabled=true;try{if(await fn()!==false)dlg.close()}catch(e){warn.textContent=e.message;warn.scrollIntoView({block:'nearest'})}finally{ok.disabled=false}});ok.className='primary';row.append(button('Отмена',()=>dlg.close()),ok);box.append(warn,row)}}
}
export function memory(){
 const store=document.getElementById('cells'), draft=JSON.parse(store.value||'{}');
 const {box,save}=modal('Ячейки памяти'),nav=tag('section',null,'row'),grid=tag('section',null,'memgrid'),label=tag('b');
 let page=0;
 function commit(){
  for(const n of grid.querySelectorAll('input')){
   let raw=n.value.trim().replace(',','.'),v=Number(raw);
   if(!Number.isFinite(v)||Math.abs(v)>1e9){n.focus();n.setCustomValidity('Введите число от −1 000 000 000 до 1 000 000 000');n.reportValidity();return false}
   if(v||Object.hasOwn(draft,n.dataset.n))draft[n.dataset.n]=v
  }return true
 }
 const prev=button('←',()=>commit()&&draw(page-1)),next=button('→',()=>commit()&&draw(page+1));
 function draw(index){
  page=index;let start=1+index*64,end=Math.min(156,start+63);prev.disabled=!page;next.disabled=end===156;label.textContent=start+'–'+end+' из 156';grid.replaceChildren();
  for(let i=start;i<=end;i++){
   let l=tag('label',i),n=tag('input');n.inputMode='decimal';n.dataset.n=i;n.value=draft[i]??0;n.ariaLabel='Ячейка '+i;n.oninput=()=>n.setCustomValidity('');n.onfocus=()=>n.select();l.append(n);grid.append(l)
  }
 }
 nav.append(prev,label,next,button('Обнулить',()=>{if(confirm('Обнулить все 156 ячеек?')){for(let k in draft)delete draft[k];draw(page)}}));box.append(nav,grid);draw(0);
 save(()=>{if(!commit())return false;store.value=JSON.stringify(draft);store.dispatchEvent(new Event('change'))})
}
