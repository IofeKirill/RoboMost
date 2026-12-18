'use strict';

const path = require('node:path');
const net = require('node:net');
const {spawn} = require('node:child_process');
const {randomBytes} = require('node:crypto');
const {mkdir} = require('node:fs/promises');

const MAX_LINE = 131072;
const HOST = '127.0.0.1';

// Use the same native EV3 API and private loopback protocol as the 2D model.
function runEv3Program({build, source, options, robotId, nextCallId, emit, onEnd}) {
    let child, client, pending, ended = false;
    const water = options.water === true;
    const vex = /^IQ[12]$/.test(options.controller);
    const abort = new AbortController();
    const watched = Object.create(null);
    const token = randomBytes(24).toString('hex');
    const server = net.createServer(connect);
    const safeEmit = msg => { if (!ended) emit(msg); };

    function finish(error) {
        if (ended) return;
        ended = true;
        abort.abort();
        if (pending) clearTimeout(pending.timer);
        pending = null;
        client?.destroy();
        if (server.listening) server.close();
        if (child && child.exitCode === null && child.signalCode === null) child.kill();
        if (error) emit({kind:'error', text:error.message || String(error)});
        onEnd(error);
    }

    function connect(socket) {
        if (ended || client) { socket.destroy(); return; }
        client = socket;
        socket.setNoDelay(true);
        let buffer = Buffer.alloc(0), authorized = false;
        socket.on('error', () => socket.destroy());
        socket.on('close', () => {
            if (client === socket) client = null;
            if (pending?.socket === socket) { clearTimeout(pending.timer); pending = null; }
        });
        socket.setTimeout(5000, () => { if (!authorized) socket.destroy(); });
        socket.on('data', data => {
            buffer = Buffer.concat([buffer, data]);
            if (buffer.length > MAX_LINE) { socket.destroy(); return; }
            for (let end = buffer.indexOf(10); end >= 0; end = buffer.indexOf(10)) {
                const fields = buffer.subarray(0, end).toString('utf8').replace(/\r$/, '').split('\t');
                buffer = buffer.subarray(end + 1);
                if (!authorized) {
                    authorized = fields.length === 3 && fields[0] === 'HELLO' && fields[1] === token && fields[2] === '0';
                    if (!authorized) { socket.end('ERR\tAuthentication%20failed\n'); return; }
                    socket.setTimeout(0);
                    socket.write('OK\n');
                    continue;
                }
                if (pending) { socket.destroy(); return; }
                const [operation, ...rawArgs] = fields;
                if (!/^[a-z0-9_]{1,40}$/.test(operation)) { socket.write('ERR\tInvalid%20command\n'); continue; }
                let args;
                try { args = rawArgs.map(decodeURIComponent); }
                catch { socket.write('ERR\tInvalid%20argument\n'); continue; }
                const id = nextCallId();
                const timer = setTimeout(() => finish(Error('3D-модель не ответила программе EV3.')), 12000);
                timer.unref();
                pending = {socket, id, timer, operation, args};
                safeEmit({kind:'call', op:water ? 'water_ev3' : vex ? 'vex_native' : 'ev3', args:[operation, ...args], id,
                    ...(water ? {} : {robotId})});
            }
        });
    }

    async function start() {
        const result = await build(source, options, abort.signal);
        if (ended) return;
        if (!result || result.error || !path.isAbsolute(result.executable || '') || !path.isAbsolute(result.config || ''))
            throw Error(result?.error || 'Не получена программа EV3 для 3D-модели.');
        const stage = path.dirname(result.executable);
        const data = path.join(stage, 'data');
        await mkdir(data, {recursive:true});
        if (ended) return;
        server.once('error', finish);
        server.listen(0, HOST, () => {
            if (ended) { server.close(); return; }
            const env = {...process.env, EV3STUDIO_HOST:HOST, EV3STUDIO_PORT:String(server.address().port),
                EV3STUDIO_TOKEN:token, EV3STUDIO_FIELD_CLOCK:'1', EV3STUDIO_STEP_CLOCK:'1', EV3STUDIO_ROBOT:'0', EV3STUDIO_CONFIG:result.config,
                EV3STUDIO_ASSET_DIR:stage, EV3STUDIO_DATA_DIR:data};
            child = spawn(result.executable, [], {cwd:path.dirname(source), env, windowsHide:true,
                shell:false, stdio:['ignore','pipe','pipe']});
            child.once('error', error => finish(Error('Не удалось запустить программу EV3: '+error.message)));
            child.once('spawn', () => safeEmit({kind:'started', ev3:true, stepped:true, ...(water ? {} : {robotId})}));
            for (const stream of [child.stdout, child.stderr])
                stream.setEncoding('utf8').on('data', data => safeEmit({kind:'log', robotId, text:data}));
            child.once('close', (code, signal) => finish(signal ? Error('Программа EV3 прервана ('+signal+').')
                : code ? Error('Программа EV3 завершилась с кодом '+code+'.') : null));
        });
    }

    void start().catch(finish);
    return {
        stop: () => finish(),
        reply({id, error, result}) {
            if (!pending || pending.id !== id) return;
            const {socket, timer, operation, args} = pending;
            pending = null;
            clearTimeout(timer);
            const value = error ? String(error).slice(0,2000) : typeof result === 'boolean' ? Number(result) : result ?? '';
            socket.write((error ? 'ERR' : 'OK')+'\t'+encodeURIComponent(String(value))+'\n');
            if (!error && operation === 'watch' && args[0] && args[1]!=null &&
                (Object.hasOwn(watched,args[0]) || Object.keys(watched).length<128)) {
                watched[args[0].slice(0,80)] = args[1].slice(0,500);
                safeEmit({kind:'variables', robotId, values:{...watched}});
            }
        }
    };
}

module.exports = {runEv3Program};
