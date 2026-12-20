'use strict';
importScripts('python/pyodide.js');
self.onmessage=async({data})=>{
 try{
  const path=new URL('python/',location.href).href;
  const py=await loadPyodide({indexURL:path});
  const lib=await fetch(path+'prepare.py');
  if(!lib.ok)throw Error('Не найдена библиотека подготовки Python.');
  py.FS.writeFile('/home/pyodide/prepare.py',await lib.text());
  py.globals.set('request',JSON.stringify(data));
  const result=py.runPython(`
import ast, json, prepare
p=json.loads(request)
filename, code=(p['name'],p['code']) if p.get('plain') else prepare.prepare_program(p['name'], p['code'].lstrip('\\ufeff'))
tree=ast.parse(code,filename)
compile(tree,filename,'exec')
gyro=any((isinstance(n,ast.ImportFrom) and n.module=='gyro_lib') or
         (isinstance(n,ast.Import) and any(alias.name=='gyro_lib' for alias in n.names)) for n in ast.walk(tree))
json.dumps(dict(filename=filename,code=code,gyro=gyro))
`);
  self.postMessage(JSON.parse(result));
 }catch(e){self.postMessage({error:String(e.message||e).trim().split('\n').slice(-4).join('\n')})}
};
