"""Validate the public build input, including canonical Ed25519 subgroup membership."""
import base64, sys
from pathlib import Path
p = 2**255 - 19
d = -121665 * pow(121666, -1, p) % p
def add(a,b):
    x,y=a
    u,v=b
    t=d*x*y*u*v%p
    return ((x*v+y*u)*pow(1+t,-1,p)%p, (y*v+x*u)*pow(1-t,-1,p)%p)
def validate(path):
    with open(path,'rb') as f:
        line=f.read(129)
    if len(line)>128: return False
    data=base64.b64decode(line.strip(), validate=True)
    if len(data)!=32 or base64.b64encode(data)!=line.strip(): return False
    y=int.from_bytes(data,'little') % (2**255)
    if y>=p or y==1: return False
    r=(y*y-1)*pow(d*y*y+1,-1,p)%p
    x=pow(r,(p+3)//8,p)
    if (x*x-r)%p: x=x*pow(2,(p-1)//4,p)%p
    if (x*x-r)%p: return False
    # Subgroup membership is identical for a point and its inverse.
    q=(0,1)
    for bit in bin(2**252+27742317777372353535851937790883648493)[2:]:
        q=add(q,q)
        if bit=='1': q=add(q,(x,y))
    return q==(0,1)
try:
    sys.exit(0 if validate(Path(sys.argv[1])) else 1)
except (OSError,ValueError):
    sys.exit(1)
