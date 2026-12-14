"""Integration with the native EV3 compiler, including diagnostics."""
import subprocess,sys
def compile_program(text):
    return subprocess.run([sys.argv[1], sys.executable],input=text.encode(),capture_output=True,timeout=15)
r=compile_program('SetMotorSpeed(B, 35)\nWait(150)\nStopMotor(B)\n')
assert r.returncode==0 and r.stdout.startswith(b'LEGO'),(r.stderr,r.stdout[:160])
bad=compile_program('x = 2\nif :\n    pass\n')
assert bad.returncode!=0 and b'2' in bad.stderr,bad.stderr
