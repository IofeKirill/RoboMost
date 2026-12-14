'use strict';
{
    const code = globalThis.RoboMostVexCode, data = globalThis.RoboMostVexData;
    const controller = new URLSearchParams(location.search).get('vexController') === 'IQ2' ? 'IQ2' : 'IQ1';
    // Keep commands that are available in either output language in the shared palette.
    const commands = new Map([...code.catalogue(controller,'cpp'),
        ...(controller==='IQ2'?code.catalogue(controller,'python'):[])].map(c=>[c.id,c]));
    globalThis.ControllerProfile = {controller,language:'cpp',categories:data.categories,commands:[...commands.values()],
        enums:Object.fromEntries(Object.entries(data.enums).map(([name,values])=>[name,values.map(([id,label])=>[label,id])]))};
    globalThis.ControllerGenerator = code;
}
