"""Shared optical/acoustic ray hits. Units: centimetres; angles: radians."""
import math

BALL_PROFILES = {
    'tennis': dict(diameter=6.7, mass=.057, transfer=.90, drag=1.9, bounce=.50, color='#b7d636'),
    'plastic': dict(diameter=5.0, mass=.012, transfer=.97, drag=1.05, bounce=.38, color='#df252b'),
    'pingpong': dict(diameter=4.0, mass=.0027, transfer=.99, drag=2.6, bounce=.65, color='#ed8524'),
}

def cast(world,x,y,heading,limit):
    """Nearest opaque hit: distance, RGB, absolute incidence cosine. Never sees through a hit."""
    from engine import ray_rect, rotate, circle_hit, ray_polygon
    dx,dy=math.cos(heading),math.sin(heading)
    best=(limit,None,0.)
    def offer(distance,color,cosine):
        nonlocal best
        if 0<=distance<best[0]:best=(distance,color,cosine)
    def rectangle(rect,ox,oy,ux,uy,color=(180,180,180)):
        distance=ray_rect(ox,oy,ux,uy,rect,limit)
        a,b,w,h=rect;px,py=ox+distance*ux,oy+distance*uy
        edge=min((abs(px-a),abs(ux)),(abs(px-a-w),abs(ux)),(abs(py-b),abs(uy)),(abs(py-b-h),abs(uy)))
        offer(distance,color,edge[1])
    for rect in world.walls:rectangle(rect,x,y,dx,dy)
    for a,b,_,c,s,rect in world.segments:rectangle(rect,*rotate(x-a,y-b,c,s),*rotate(dx,dy,c,s))
    for cx,cy,r in world.circles:
        d=circle_hit(x,y,dx,dy,(cx,cy,r),limit)
        nx,ny=x+d*dx-cx,y+d*dy-cy
        offer(d,(160,160,160),abs(nx*dx+ny*dy)/max(r,1e-9))
    for obj in world.props:
        if obj.inactive:continue
        d=circle_hit(x,y,dx,dy,obj.circle(),limit)
        color=getattr(obj,'color','#dddddd').lstrip('#')
        rgb=tuple(int(color[i:i+2],16) for i in (0,2,4))
        offer(d,rgb,abs((x+d*dx-obj.x)*dx+(y+d*dy-obj.y)*dy)/obj.radius)
    for other in world.others:
        c,s=math.cos(other.heading),math.sin(other.heading)
        origin=rotate(x-other.x,y-other.y,c,s);direction=rotate(dx,dy,c,s)
        for rect in other.parts:rectangle(rect,*origin,*direction,(100,120,140))
        for poly in other.extra:offer(ray_polygon(*origin,*direction,poly,limit),(100,120,140),1.)
    a,b,c,d=world.bounds
    for pos,v,lo,hi in ((x,dx,a,c),(y,dy,b,d)):
        if abs(v)>1e-12:offer(((hi if v>0 else lo)-pos)/v,(180,180,180),abs(v))
    return best

def distance(world,p,kind,limit):
    _,x,y,a=world.sensor_pose(p)
    offsets=(0,) if kind=='laser' else (-15,-7.5,0,7.5,15)
    found=limit;blind=False
    for offset in offsets:
        d,color,incidence=cast(world,x,y,a+math.radians(offset),limit)
        if color is None:continue
        if d<(1 if kind=='laser' else 3):blind=True
        # Specular smooth walls: require a returning echo, rather than mere cone contact.
        threshold=.94 if not world.realistic else .96+.015*world.wear
        if kind=='sonar' and incidence<threshold:continue
        if kind=='sonar' and world.realistic and d>limit*incidence**2:continue
        found=min(found,d)
    if blind:
        # One deterministic sample per 50 ms, independent of the number of API reads.
        import random
        return random.Random(f'{world.robot_id}:{p}:{int(world.time/.05)}:blind').uniform(0,limit)
    if world.realistic and found<limit:
        absolute=(.1+.5*world.wear) if kind=='laser' else (.4+1.5*world.wear)
        relative=(.002+.02*world.wear) if kind=='laser' else (.005+.035*world.wear)
        found=max(0,min(limit,found+world.sensor_error(p)*(absolute+relative*found)))
    return found

def forward_rgb(world,p):
    _,x,y,a=world.sensor_pose(p)
    d,rgb,incidence=cast(world,x,y,a,8.)
    if rgb is None or d>6 or incidence<.15:return None
    gain=max(.08,1-(d/8)**2)*max(.2,incidence)
    return tuple(v*gain for v in rgb)
