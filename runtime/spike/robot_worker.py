"""Execute SPIKE App 3 Python independently of EV3 and ZMROBO runtimes."""
import contextlib
import io
import json
from pathlib import Path
import sys
import time
import traceback

sys.path.insert(0, str(Path(__file__).resolve().parent))
from api import API
from pybricks_sim import install as install_pybricks
from source_profile import profile

if hasattr(sys.stdin, 'reconfigure'):
    sys.stdin.reconfigure(encoding='utf-8', errors='strict')
_wire_in, _wire_out = sys.stdin, sys.stdout


def send(kind, **fields):
    _wire_out.write(json.dumps(dict(kind=kind, **fields), ensure_ascii=True) + '\n')
    _wire_out.flush()


def call(op, *args):
    send('call', op=op, args=args)
    line = _wire_in.readline()
    if not line:
        raise SystemExit()
    value = json.loads(line)
    if 'error' in value:
        raise ValueError(value['error'])
    return value.get('result')


class Log(io.TextIOBase):
    budget = 16000
    def write(self, text):
        if self.budget > 0 and text:
            send('log', text=text[:self.budget]); self.budget -= len(text)
        return len(text)


def main():
    request, api, success = None, None, True
    try:
        request = json.loads(_wire_in.readline())
        program = request['program']; filename = program['filename']
        api = API(call, request['robot'])
        source = program['source'].lstrip('\ufeff')
        firmware, model = profile(source)
        configured_model = request['robot'].get('model', 'Prime')
        essential = configured_model == 'Essential'
        configured_firmware = 'pybricks' if essential else request['robot'].get('firmware')
        if model and model != configured_model:
            raise ValueError(f'Выбери SPIKE {model} в настройках робота.')
        if configured_firmware and firmware and configured_firmware != firmware:
            raise ValueError('Выбери прошивку SPIKE в настройках робота по библиотекам программы.')
        firmware = firmware or configured_firmware
        if firmware == 'pybricks':
            install_pybricks(api, essential)
        sys.path.insert(1, str(Path(filename).parent)); sys.argv = [filename]
        previous, last = {}, 0.
        def observe(frame, event, arg):
            nonlocal previous, last
            if frame.f_code.co_filename != filename: return None
            now = time.monotonic()
            if event == 'return' or now - last >= .1:
                values = {}
                for scope in (frame.f_globals, frame.f_locals):
                    for key, value in list(scope.items())[:200]:
                        if not key.startswith('_') and type(value) in (int, float, str, bool, type(None)):
                            values[key[:80]] = repr(value)[:160]
                        if len(values) >= 60: break
                if values != previous: send('variables', values=values); previous = values
                last = now
            return observe
        with contextlib.redirect_stdout(Log()), contextlib.redirect_stderr(Log()):
            sys.settrace(observe)
            exec(compile(source, filename, 'exec'), {'__name__': '__main__', '__file__': filename})
            sys.settrace(None)
            if firmware != 'pybricks':
                api.drain()
    except SystemExit as error:
        if error.code not in (None, 0): success = False; send('error', text=str(error.code))
    except BaseException as error:
        success = False
        send('error', text=traceback.format_exc(limit=12), details={'type': type(error).__name__, 'message': str(error)})
    finally:
        sys.settrace(None)
        if api:
            try: api.halt()
            except (SystemExit, BrokenPipeError): pass
    send('done', success=success)
    return 0 if success else 1


if __name__ == '__main__':
    raise SystemExit(main())
