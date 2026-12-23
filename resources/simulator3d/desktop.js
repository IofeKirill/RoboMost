(function () {
    'use strict';
    const native = globalThis.RoboMostNative;
    const base = new URL('./', location.href);
    const requests = new Map();
    const incoming = [];
    let state, ready = false, sequence = 0, compiler;

    function loadScript(name) {
        const script = document.createElement('script');
        script.nonce = 'robomost';
        script.src = new URL(name, base);
        script.dataset.assets = base.href;
        return new Promise((resolve, reject) => {
            script.onload = resolve;
            script.onerror = () => reject(Error('Не удалось загрузить ' + name));
            document.head.append(script);
        });
    }

    function report(error) {
        const text = String(error?.message || error);
        const loading = document.getElementById('loading');
        if (loading) loading.textContent = text;
        native.send({type: 'scene', message: {kind: 'frontendError', text}});
    }

    const browserFetch = window.fetch.bind(window);
    window.fetch = (input, options) => {
        const url = new URL(input instanceof Request ? input.url : input, base);
        if (url.protocol !== 'file:' || !url.href.startsWith(base.href))
            return browserFetch(input, options);
        const id = ++sequence;
        return new Promise((resolve, reject) => {
            requests.set(id, {resolve, reject});
            native.send({type: 'asset', id, name: decodeURIComponent(url.pathname.slice(base.pathname.length))});
        });
    };

    let lastState = '';
    globalThis.acquireVsCodeApi = () => ({
        getState: () => state,
        setState(value) {
            state = value;
            const serialized = JSON.stringify(value);
            if (serialized === lastState) return;
            lastState = serialized;
            native.send({type: 'state', state: value});
        },
        postMessage: message => native.send({type: 'scene', message})
    });

    async function compile(project) {
        if (project?.format !== 'zmrobo-blocks' || project.version !== 1 ||
            !['E6', 'M6', 'E7'].includes(project.controller) || !project.workspace)
            throw Error('Некорректный проект ZMROBO Блоки.');
        compiler ??= (async () => {
            for (const name of ['vendor/blockly_compressed.js', 'vendor/blocks_compressed.js',
                'vendor/ru.js']) await loadScript('compiler/' + name);
            globalThis.LegacyBlockly = Blockly;
            for (const name of ['legacy/v1-blocks.js', 'vendor/scratch-blocks.js', 'robocode-locale.js',
                'catalog-data.js', 'core.js', 'reference-blocks.js', 'migrate-v1.js'])
                await loadScript('compiler/' + name);
            RoboBlocks.register(Blockly, RC_REFERENCE, ZM_CATALOG);
        })().catch(error => { compiler = undefined; throw error; });
        await compiler;
        const normalized = project.workspace.xml ? project : RoboMigrate(project, RC_REFERENCE, ZM_CATALOG);
        const workspace = new Blockly.Workspace();
        Blockly.Events.disable();
        try {
            RoboBlocks.loadXml(Blockly.Xml.textToDom(normalized.workspace.xml), workspace);
            RoboBlocks.updatePorts(workspace, normalized.controller);
            return ZmPython.generate(RoboBlocks.workspaceToProgram(workspace, normalized.controller), ZM_CATALOG);
        } finally {
            try { workspace.dispose(); } finally { Blockly.Events.enable(); }
        }
    }

    function deliver(message) {
        if (ready) window.dispatchEvent(new MessageEvent('message', {data: message}));
        else incoming.push(message);
    }

    native.onMessage(async message => {
        if (message.type === 'boot') {
            state = message.state;
            lastState = JSON.stringify(state);
            try {
                await loadScript('field-dirt.js');
                await loadScript('vex-iq-profiles.js');
                await loadScript('vex-iq-support.js');
                await loadScript('app.js');
                ready = true;
                for (const event of incoming.splice(0)) deliver(event);
            } catch (error) { report(error); }
        } else if (message.type === 'asset') {
            const request = requests.get(message.id);
            if (!request) return;
            requests.delete(message.id);
            if (message.error) request.reject(Error(message.error));
            else {
                const bytes = typeof Uint8Array.fromBase64 === 'function'
                    ? Uint8Array.fromBase64(message.data)
                    : Uint8Array.from(atob(message.data), character => character.charCodeAt(0));
                request.resolve(new Response(bytes));
            }
        } else if (message.type === 'scene') deliver(message.message);
        else if (message.type === 'theme') {
            document.documentElement.dataset.theme = message.light ? 'light' : 'dark';
            document.documentElement.dataset.accent = message.blue ? 'blue' : 'green';
        }
        else if (message.type === 'compileBlocks') {
            try {
                const result = await compile(message.project);
                native.send({type: 'response', id: message.id, result});
            } catch (error) {
                native.send({type: 'response', id: message.id, error: error.message});
            }
        }
    });

    native.send({type: 'boot'});
})();
