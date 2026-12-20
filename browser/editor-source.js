import {EditorView,basicSetup} from 'codemirror';
import {keymap} from '@codemirror/view';
import {python} from '@codemirror/lang-python';
import {cpp} from '@codemirror/lang-cpp';
import {oneDark} from '@codemirror/theme-one-dark';
import {indentWithTab} from '@codemirror/commands';
import {autocompletion} from '@codemirror/autocomplete';
import {linter} from '@codemirror/lint';
function basic(view){
 const doc=view.state.doc,defs=new Set,uses=[],ignore=/^(true|false|for|to|step|if|then|elseif|else|endif|endfor|sub|endsub|return|mod|not|or|and|while|endwhile|goto)$/i;
 for(let i=1;i<=doc.lines;i++){
 const line=doc.line(i),s=line.text.replace(/"(?:[^"]|"")*"|'[^\n]*|\bRem\b.*/ig,m=>' '.repeat(m.length));
 for(const m of s.matchAll(/\b[a-z_]\w*\b/ig)){
 const v=m[0].toLowerCase(),prev=s.slice(0,m.index).trim(),next=s.slice(m.index+v.length).trim();
 if(ignore.test(v)||prev.endsWith('.')||/^[.(\:]/.test(next)||/^(sub|goto)$/i.test(prev))continue;
 if((!prev||prev.toLowerCase()==='for')&&/^(?:\[.*?\]\s*)*=/.test(next))defs.add(v);
 else uses.push({v,from:line.from+m.index,to:line.from+m.index+v.length});
 }}
 return uses.filter(x=>!defs.has(x.v)).map(x=>({...x,severity:'warning',message:'Нет присваивания переменной '+x.v}));
}
const api=['motor.SetMotor','motor.SetMotorStop','rcu.GetData','rcu.SetData','rcu.SetWaitForTime','rcu.GetSysTime','sensor.GetLightSensor','sensor.GetUltrasound','move.SetMoveInitialize','move.SetMoveStop','move.SetMoveSpeedSecond'];
function complete(ctx){
 const match=ctx.matchBefore(/[\w.]+/);if(!match)return null;
 const names=[...ctx.state.doc.toString().matchAll(/\b(?:def\s+|class\s+)?([a-z_]\w*)\s*(?==|\()/ig)].map(x=>x[1]);
 return {from:match.from,options:[...new Set([...api,...names])].map(label=>({label,type:'variable'}))};
}
window.makeEditor=(parent,doc,kind,dark,changed)=>new EditorView({doc,parent,extensions:[basicSetup,keymap.of([indentWithTab]),dark?oneDark:[],kind==='python'?[python(),autocompletion({override:[complete]})]:kind==='basic'?linter(basic):cpp(),EditorView.updateListener.of(u=>{if(u.docChanged)changed()})]});
