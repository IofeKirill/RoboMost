"""One exchange at the simulation deadline, independent of the program syntax.

Works for Python and converted programs. The host can return fresh scalar
readings with the completed wait. Never reuse data across a step or pre-read
devices with side effects (edges, sonar echo history, mailboxes, encoders).
"""
import threading


def transport(wire):
    pending, known, sampled, fresh = [], set(), {}, {}
    enabled = False
    previous = set()
    lock = threading.RLock()

    def flush():
        while pending:
            wire('motor', *pending.pop(0))

    def exchange(op, *args):
        nonlocal enabled, previous
        with lock:
            single = threading.active_count() == 1
            if not single:
                flush()
                sampled.clear()
                fresh.clear()
                previous.clear()
                enabled = False
                return wire(op, *args)
            if op == 'advance' and len(args)==1 and 0 < args[0] <= .020:
                # Wait for two matching cycles. The first is also the
                # warm-up of a possible multi-tick plan.
                wants = [key for key in sampled if key in previous][:16]
                previous = set(sampled)
                moves = pending[:]
                pending.clear()
                fresh.clear()
                sampled.clear()
                reply = wire(op, args[0], wants, moves)
                enabled = isinstance(reply, list) and len(reply)==len(wants)
                if enabled:
                    fresh.update((key, v) for key,v in zip(wants,reply) if type(v) in (float,int))
                return None

            if op == 'motor' and len(args)==2:
                p, power = args
                if (enabled and type(p) is int and p in known and type(power) in (int,float)
                        and 0 < abs(power) <= 1e300 and len(pending)<2):
                    pending.append(args)
                    return None
                flush()
                value = wire(op,*args)
                if type(p) is int:
                    known.add(p)
                return value

            flush()
            if ((op=='system_time' and not args)
                    or (op=='get_default' and len(args)==3 and args[0]=='cells' and type(args[1]) is int and args[2]==0)
                    or (op=='read' and len(args)==3 and type(args[0]) is int and args[1]=='light' and args[2] is None)):
                key = (op,*args)
                if len(sampled)<16:
                    sampled[key] = None
                if key in fresh:
                    return fresh.pop(key)
            elif op not in ('read','contains','get','get_default'):
                fresh.clear()
                if op in ('control_scan','state_scan','advance'):
                    enabled = False
                    previous.clear()
                    sampled.clear()
            return wire(op,*args)
    return exchange
