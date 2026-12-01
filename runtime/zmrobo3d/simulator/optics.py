"""Shared optical/acoustic ray hits. Units: centimetres; angles: radians."""
import math

BALL_PROFILES = {
    'tennis': dict(diameter=6.7, mass=.057, transfer=.90, drag=1.9, bounce=.50, color='#b7d636'),
    'plastic': dict(diameter=5.0, mass=.012, transfer=.97, drag=1.05, bounce=.38, color='#df252b'),
    'pingpong': dict(diameter=4.0, mass=.0027, transfer=.99, drag=2.6, bounce=.65, color='#ed8524'),
}

def reflective_regions(scene):
    """Explicit optical coatings are independent of the visible silver colour."""
    regions=[]
    for shape in scene.get('shapes',[]):
        if 'reflectance' not in shape:continue
        value=shape['reflectance']
        if type(value) not in (int,float) or not math.isfinite(value) or not 0<=value<=100:
            raise ValueError('Отражение покрытия: 0–100%.')
        if shape.get('material') not in (None,'silver'):
            raise ValueError('Неизвестное покрытие поля.')
        points=shape.get('points',[])
        if not isinstance(points,list) or len(points)<2 or any(not isinstance(p,(list,tuple)) or len(p)!=2 or any(type(v) not in (int,float) or not math.isfinite(v) for v in p) for p in points):
            raise ValueError('Некорректная область отражающего покрытия.')
        regions.append(shape)
    return regions

def surface_reflectance(world,x,y):
    for shape in reversed(getattr(world,'reflective_regions',[])):
        clip=shape.get('clip')
        if clip and not (clip[0]<=x<=clip[0]+clip[2] and clip[1]<=y<=clip[1]+clip[3]):continue
        points=shape['points'];kind=shape['kind'];inside=False
        if kind in ('rectangle','ellipse'):
            a,b=points[:2];left,right=sorted((a[0],b[0]));top,bottom=sorted((a[1],b[1]))
            inside=left<=x<=right and top<=y<=bottom
            if inside and kind=='ellipse':inside=((x-(left+right)/2)/max((right-left)/2,1e-9))**2+((y-(top+bottom)/2)/max((bottom-top)/2,1e-9))**2<=1
        elif kind in ('triangle','polygon'):
            for a,b in zip(points,points[1:]+points[:1]):
                if (a[1]>y)!=(b[1]>y) and x<(b[0]-a[0])*(y-a[1])/(b[1]-a[1])+a[0]:inside=not inside
        else:
            half=shape.get('width',0)/2
            for a,b in zip(points,points[1:]):
                dx,dy=b[0]-a[0],b[1]-a[1];length=dx*dx+dy*dy
                t=((x-a[0])*dx+(y-a[1])*dy)/length if length else 0
                if shape.get('lineCap','round')=='butt' and not 0<=t<=1:continue
                t=max(0,min(1,t))
                if math.hypot(x-a[0]-t*dx,y-a[1]-t*dy)<=half:inside=True;break
        if inside:return shape['reflectance']
    return None

def cast(world,x,y,heading,limit,acoustic=False):
    """Nearest opaque hit: distance, RGB, absolute incidence cosine. Never sees through a hit."""
    from engine import ray_rect, rotate, circle_hit, ray_polygon
    dx,dy=math.cos(heading),math.sin(heading)
    best=(limit,None,0.,False)
    def offer(distance,color,cosine,rounded=False):
        nonlocal best
        if 0<=distance<best[0]:best=(distance,color,cosine,rounded)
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
        offer(d,(160,160,160),abs(nx*dx+ny*dy)/max(r,1e-9),True)
    for obj in world.props:
        if obj.inactive:continue
        d=circle_hit(x,y,dx,dy,obj.circle(),limit)
        color=getattr(obj,'color','#dddddd').lstrip('#')
        rgb=tuple(int(color[i:i+2],16) for i in (0,2,4))
        if getattr(obj,'reflectance',None) is not None:rgb=(obj.reflectance*2.55,)*3
        offer(d,rgb,abs((x+d*dx-obj.x)*dx+(y+d*dy-obj.y)*dy)/obj.radius,True)
    for other in world.others:
        c,s=math.cos(other.heading),math.sin(other.heading)
        origin=rotate(x-other.x,y-other.y,c,s);direction=rotate(dx,dy,c,s)
        for rect in other.parts:rectangle(rect,*origin,*direction,(100,120,140))
        for poly in other.extra:offer(ray_polygon(*origin,*direction,poly,limit),(100,120,140),1.)
    a,b,c,d=world.bounds
    for pos,v,lo,hi in ((x,dx,a,c),(y,dy,b,d)):
        if abs(v)>1e-12:offer(((hi if v>0 else lo)-pos)/v,(180,180,180),abs(v))
    return best if acoustic else best[:3]

def sonar_echoes(world):
    now=world.time
    if now<getattr(world,'_sonar_clock',now)-1e-10:
        world._sonar_echoes={}
    world._sonar_clock=now
    echoes=getattr(world,'_sonar_echoes',None)
    if echoes is None:echoes=world._sonar_echoes={}
    return echoes

def sonar_echo(world,p,value,limit,pose,opaque):
    """A short acoustic echo lifetime, measured in simulation time, not reads."""
    now=world.time;echoes=sonar_echoes(world)
    previous=echoes.get(p)
    signature=tuple(world.sensors[p])
    if previous:
        old=previous['pose']
        angle=math.atan2(math.sin(pose[2]-old[2]),math.cos(pose[2]-old[2]))
        if previous['sensor']!=signature or math.hypot(pose[0]-old[0],pose[1]-old[1])>10 or abs(angle)>math.pi/6:
            previous=None;echoes.pop(p,None)
    # A missed pin may expose a farther wall rather than the maximum range.
    # Reject that isolated upward jump for the same bounded echo lifetime.
    if previous and now-previous['time']<=.0600000001 and value>previous['value']+max(3.,previous['value']*.15) and opaque>=previous['value']-.05:
        return previous['value']
    if value<limit:
        echoes[p]=dict(value=value,time=now,pose=pose,sensor=signature)
        return value
    # A nearer opaque surface must never reveal a previous target behind it.
    if previous and now-previous['time']<=.0600000001 and opaque>=previous['value']-.05:
        return previous['value']
    echoes.pop(p,None)
    return limit

def distance(world,p,kind,limit):
    _,x,y,a=world.sensor_pose(p)
    offsets=(0,) if kind=='laser' else (-15,-7.5,0,7.5,15)
    found=limit;blind=False;opaque=limit
    for offset in offsets:
        d,color,incidence,rounded=cast(world,x,y,a+math.radians(offset),limit,acoustic=True)
        if color is None:continue
        opaque=min(opaque,d)
        if d<(1 if kind=='laser' else 3-1e-8):blind=True
        # A curved pin returns a diffuse echo. Treating it as a polished flat
        # wall discarded almost every ray except the exact cylinder centre.
        threshold=.08 if rounded else .94 if not world.realistic else .96+.015*world.wear
        if kind=='sonar' and incidence<threshold:continue
        if kind=='sonar' and world.realistic and not rounded and d>limit*incidence**2:continue
        found=min(found,d)
    if blind:
        # The intentionally noisy blind zone is not a valid acoustic echo:
        # neither reuse an earlier target nor retain this random sample.
        if kind=='sonar':sonar_echoes(world).pop(p,None)
        # One deterministic sample per 50 ms, independent of the number of API reads.
        import random
        return random.Random(f'{world.robot_id}:{p}:{int(world.time/.05)}:blind').uniform(0,limit)
    if kind=='sonar':found=sonar_echo(world,p,found,limit,(x,y,a),opaque)
    if world.realistic and found<limit:
        absolute=(.1+.5*world.wear) if kind=='laser' else (.08+.22*world.wear)
        relative=(.002+.02*world.wear) if kind=='laser' else (.003+.012*world.wear)
        found=max(0,min(limit,found+world.sensor_error(p)*(absolute+relative*found)))
    return found

def forward_rgb(world,p):
    _,x,y,a=world.sensor_pose(p)
    d,rgb,incidence=cast(world,x,y,a,8.)
    if rgb is None or d>6 or incidence<.15:return None
    gain=max(.08,1-(d/8)**2)*max(.2,incidence)
    return tuple(v*gain for v in rgb)
