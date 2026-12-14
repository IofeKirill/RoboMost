(async () => {
    const failures = [];
    let checks = 0;
    const check = (v, name) => { ++checks; if (!v) failures.push(name); };
    try {
        const editor = globalThis.RoboMostEditor;
        check(!!document.querySelector('#canvas svg'), 'Diagram canvas');
        check(editor.project().controller === 'SPIKE', 'Controller');
        check(editor.project().main.nodes.length === 2, 'Initial diagram');
        editor.addNode('command:runloop.sleep_ms', 240, 120, {edgeId:'entry', index:0});
        editor.action('toggleCode');
        check(editor.project().main.nodes.length === 3, 'Insert delay');
        check(editor.project().main.edges.length === 2, 'Reconnect edges');
        editor.action('undo');
        check(editor.project().main.nodes.length === 2, 'Undo');
        editor.action('redo');
        check(editor.project().main.nodes.length === 3, 'Redo');
        await new Promise(resolve => setTimeout(resolve, 300));
        check(document.querySelector('#codePanel')?.textContent.includes('sleep_ms'), 'Python preview');
    } catch (error) {
        failures.push(String(error));
    }
    RoboMostNative.send({type:'qa', failures, checks});
})();
