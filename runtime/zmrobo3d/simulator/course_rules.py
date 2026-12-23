"""Course judges for 5.0. No program inspection and no access to a generated solution."""
import copy
import json
import math

TYPES={'wide','narrow','inverse','profi','mazeBeginner','mazeReturn','ringBeginner','ringMacro','travelJunior','travelSenior','twins','relay','rescue','rallyCircle','rallyEight','rallyHard','rallyExtreme','parking1','parking2','parking3','parking4','slalom'}

def normalize_parking_geometry(scene):
    """Keep legacy black parking markings optical, including the orange duplicate."""
    course=(scene.get('task') or {}).get('course',{})
    if course.get('type') not in ('parking1','parking2','parking3','parking4'):
        return scene
    paint=course.get('parkingPaintLines',course.get('blackWalls',[]))
    if not paint:return scene
    def same_ends(a,b):
        return (all(abs(a[i]-b[i])<1e-6 for i in range(4)) or
                all(abs(a[i]-b[(i+2)%4])<1e-6 for i in range(4)))
    result=dict(scene)
    result['segments']=[row for row in scene.get('segments',[]) if not any(same_ends(row,p) for p in paint)]
    result['shapes']=list(scene.get('shapes',[]))
    for row in paint:
        if not any(s.get('kind')=='line' and len(s.get('points',[]))==2 and
                   same_ends([*s['points'][0],*s['points'][1]],row) and
                   abs(s.get('width',0)-row[4])<1e-6 and s.get('stroke','').lower() in ('#000000','#111111')
                   for s in result['shapes']):
            result['shapes'].append(dict(kind='line',points=[row[:2],row[2:4]],width=row[4],
                                         stroke='#111111',fill=None,lineCap='butt'))
    return result

def validate_spec(spec):
    if not isinstance(spec,dict) or spec.get('kind')!='course' or not isinstance(spec.get('course'),dict):raise ValueError('Некорректное задание.')
    c=spec['course']
    if c.get('type') not in TYPES:raise ValueError('Неизвестный вид соревнования.')
    if len(json.dumps(spec,allow_nan=False))>250000:raise ValueError('Слишком большое задание.')
    def walk(v,depth=0):
        if depth>16:raise ValueError('Слишком сложное задание.')
        if type(v) in (float,int) and (not math.isfinite(v) or abs(v)>1e8):raise ValueError('Некорректное число задания.')
        if isinstance(v,dict):
            for value in v.values():walk(value,depth+1)
        elif isinstance(v,list):
            for value in v:walk(value,depth+1)
        elif v is not None and not isinstance(v,(str,bool,int,float)):raise ValueError('Некорректный параметр задания.')
    # Variant identifiers are uint32, unlike bounded geometry and timing values.
    seed=c.get('seed',0)
    if type(seed) is not int or not 0<=seed<=0xffffffff:raise ValueError('Некорректный номер варианта задания.')
    walk({key:value for key,value in c.items() if key!='seed'})
    if not 1<=c.get('limit',180)<=1800:raise ValueError('Некорректное время попытки.')
    for name in ('route','stages','centerline'):
        if name in c:
            for p in c[name]:
                if not isinstance(p,list) or len(p) not in (2,3) or any(type(v) not in (int,float) for v in p):raise ValueError('Некорректная геометрия задания.')

def shortest_return(maze, cells):
    path=maze['path']
    if not cells or len(cells)!=len(path) or cells[0]!=path[-1] or cells[-1]!=path[0]:
        return False
    if not maze.get('edges'):
        return cells==path[::-1]
    edges={tuple(sorted(edge)) for edge in maze['edges']}
    return all(tuple(sorted(pair)) in edges for pair in zip(cells,cells[1:]))

class CourseJudge:
    def __init__(self,scene,robots,checkpoint=None):
        validate_spec(scene['task']);self.spec=scene['task'];self.c=copy.deepcopy(self.spec['course']);self.regions={r['id']:copy.deepcopy(r) for r in scene.get('regions',[])};self.resolve_zones();self.robots=robots;self.players=list(robots)
        self.props=next(iter(robots.values())).props;self.objects={getattr(p,'object_id','prop'+str(i+1)):p for i,p in enumerate(self.props)}
        self.time=0.;self.status='running';self.reason='';self.vars={'Баллы':0,'Штраф, с':0,'Этап':0,'Круги':0};self.events=[];self.messages=[]
        self.line_loss={};self.relay_exited=set();self.relay_directions={};self.relay_locked=set();self.course_clock=None
        self.previous={k:(w.x,w.y,w.heading) for k,w in robots.items()};self.route={k:0 for k in robots};self.stage=0;self.done=set();self.stationary={};self.offline={};self.outside={};self.cells={};self.cell_time={};self.visited={k:[] for k in robots};self.penalized=set();self.returning=False;self.stop_seen=False;self.stop_done=False;self.stop_entered=False;self.last_progress=0.;self.last_holder=None;self.baton_lap=False;self.baton_ready=False;self.relay_pending=None;self.return_stage=0;self.last_tick=0.;self.travel_return_cells=[];self.wall_offsets=[];wall_lengths=[0.,0.]
        for i,row in enumerate(next(iter(robots.values())).segments):
            self.wall_offsets.append(wall_lengths[i%2]);wall_lengths[i%2]+=row[5][2]
        for w in robots.values():
            # Body-fixed claws already belong to corners. Sensors count in the overall footprint too.
            from task_rules import projection
            local=[];c,s=math.cos(w.heading),math.sin(w.heading)
            for poly in projection(w):
                local.extend(((x-w.x)*c+(y-w.y)*s,-(x-w.x)*s+(y-w.y)*c) for x,y in poly)
            length=max(x for x,y in local)-min(x for x,y in local);width=max(y for x,y in local)-min(y for x,y in local)
            if (length>=self.c.get('maxSize',40)-1e-6 if self.c.get('strictSize') else length>self.c.get('maxSize',40)+1e-6) or (width>=self.c.get('maxWidth',self.c.get('maxSize',40))-1e-6 if self.c.get('strictSize') else width>self.c.get('maxWidth',self.c.get('maxSize',40))+1e-6):self.finish(False,'Габариты робота с датчиками и неподвижными клешнями превышают ограничения.');break
            if self.c.get('car') and w.model!='Car':self.finish(False,'Для ралли нужен автомобиль с рулевым управлением.');break
            if self.c['type'] in ('ringBeginner','ringMacro') and w.claw and w.claw['kind'] in ('gripper','kicker'):self.finish(False,'В этой категории разрешены корпус и неподвижные клешни, без моторных механизмов.');break
        if self.c.get('twins') or self.c.get('relay'):
            if len(robots)!=2:self.finish(False,'В этом виде нужны два робота.')
        if self.c.get('twins') and len(robots)==2:
            follower=list(robots.values())[1]
            if any(s[0] not in ('gyro','led','light','color','line') or s[0] in ('light','color') and follower.sensor_directions.get(p)=='forward' for p,s in follower.sensors.items()):self.finish(False,'Ведомый робот не должен иметь датчиков обнаружения препятствий.')
        if not checkpoint and self.status=='running':
            starts=self.c.get('zoneBindings',{}).get('starts',[])
            for id,w in zip(starts,robots.values()):
                if self.zone_coverage(id,w)<.99999:self.finish(False,'Робот должен полностью находиться в своей зоне старта.');break
            if self.c.get('relay'):
                id=self.c.get('zoneBindings',{}).get('transfer')
                if id and any(self.zone_coverage(id,w)<.99999 for w in robots.values()):self.finish(False,'Оба робота должны полностью находиться в зоне передачи.')
        if checkpoint:self.restore(checkpoint)
    def resolve_zones(self):
        c=self.c;b=c.get('zoneBindings',{})
        def region(name):
            if name not in self.regions:raise ValueError('Отсутствует зона проверки: '+str(name))
            return self.regions[name]
        def point(name):
            x,y,w,h=region(name)['rect'];return [x+w/2,y+h/2,min(w,h)/2]
        for name in ('home','finish'):
            if name in b:c[name]=point(b[name])
        for name in ('stages','twinFirstTargets','finishes','wrongFinishes'):
            if name in b:c[name]=[point(id) for id in b[name]]
        if 'ring' in b:
            x,y,w,h=region(b['ring'])['rect'];c['ring']={'cx':x+w/2,'cy':y+h/2,'radius':min(w,h)/2}
        if 'transfer' in b:c['transfer']['rect']=region(b['transfer'])['rect'][:]
        if 'stop' in b:
            x,y,w,h=region(b['stop'])['rect'];c['stop'].update(point=[x+w/2,y+h/2],width=w,half=h/2)
        if 'detours' in b:c['detours']=[region(id)['rect'][:] for id in b['detours']]
        for name,triangle in [('liveZone','liveTriangle'),('deadZone','deadTriangle')]:
            if name not in b:continue
            old=c[name];new=region(b[name])['rect'][:]
            if triangle in c:c[triangle]=[[new[0]+(x-old[0])/old[2]*new[2],new[1]+(y-old[1])/old[3]*new[3]] for x,y in c[triangle]]
            c[name]=new
        for name in b.values():
            for id in name if isinstance(name,list) else [name]:region(id)
        if c.get('maze'):
            m=c['maze'];ox,oy=m['origin'];size=m.get('cell',30)
            def cell(p):
                x,y=int((p[0]-ox)//size),int((p[1]-oy)//size)
                if not 0<=x<m['cols'] or not 0<=y<m['rows']:raise ValueError('Зона старта или финиша находится за пределами лабиринта.')
                return x+y*m['cols']
            home,goal=cell(c['home']),cell(c['finish']);graph=[[] for _ in range(m['cols']*m['rows'])]
            for a,z in m['edges']:graph[a].append(z);graph[z].append(a)
            parents={goal:None};todo=[goal]
            for a in todo:
                for z in graph[a]:
                    if z not in parents:parents[z]=a;todo.append(z)
            path=[home]
            while path[-1]!=goal:path.append(parents[path[-1]])
            m.update(homeCell=home,goalCell=goal,path=path)

    def zone_coverage(self,id,w):
        from task_rules import projection,union_area,clipped,region_polygon
        r=self.regions[id];x,y,width,height=r['rect'];polys=projection(w);points=[p for poly in polys for p in poly]
        if max(p[0] for p in points)<x or min(p[0] for p in points)>x+width or max(p[1] for p in points)<y or min(p[1] for p in points)>y+height:return 0.
        if r['kind']=='rectangle' and all(x<=px<=x+width and y<=py<=y+height for poly in polys for px,py in poly):return 1.
        clip=region_polygon(r);return union_area([clipped(poly,clip) for poly in polys])/max(1e-9,union_area(polys))

    def check_rows(self):
        c=self.c;ws=list(self.robots.items());key,w=ws[0];rows=[]
        def add(id,title,value,target,unit=''):
            rows.append({'id':id,'title':title,'value':value,'target':target,'unit':unit,'done':value>=target})
        if c.get('travel'):
            add('out','Прямые этапы',min(self.stage,4),4)
            add('cans','Вытолкнутые кегли',sum(id in self.done for id in c['white']),8)
            if c.get('return'):
                add('back','Обратные этапы',sum('return-'+str(i) in self.done for i in range(4)),4)
                add('cargo','Доставка центральной кегли',int(self.status=='success'),1)
        elif c.get('slalom'):
            for i,p in enumerate(c['slalomCans']):add('can-'+str(i),'Банка '+str(i+1)+' · '+('слева' if p['side']=='left' else 'справа'),int('slalom-correct-'+str(i) in self.done),1)
            add('finish','Финиш',int(self.status=='success'),1)
        elif c.get('parking'):
            inside=self.zone_coverage(c['zoneBindings']['finish'],w)>=.99999
            add('inside','Весь робот внутри парковки',int(inside),1)
            add('stop','Непрерывная остановка на парковке',round(min(2,self.vars.get('Остановка в зоне, с',0)),2),2,'с')
        elif c.get('maze'):
            add('finish','Финишная ячейка',int(self.returning or self.status=='success'),1)
            if c.get('return'):add('home','Возврат в стартовую ячейку',int(self.status=='success'),1)
            else:add('distance','Приближение к финишу',max(0,len(c['maze']['path'])-1-self.vars.get('Осталось ячеек',len(c['maze']['path'])-1)),len(c['maze']['path'])-1,'ячеек')
        elif c['type'].startswith('ring'):
            add('cans','Белые банки за рингом',sum(id in self.done for id in c['white']),len(c['white']))
            if c['type']=='ringBeginner':add('stop','Остановка внутри ринга',round(min(2,self.stationary.get(key,0)),2),2,'с')
        elif c.get('twins'):
            add('first','Первый участок: оба робота',sum('first-'+k in self.done for k,r in ws),2)
            add('cans','Правильные банки',sum(p['correct'] in self.done for p in c['pairs']),3)
            add('finish','Правильные финиши',sum('finish-'+k in self.done for k,r in ws),2)
        elif c.get('relay'):
            add('transfers','Подтверждённые передачи',self.vars['Круги'],1)
            add('clock','Время попытки',round(min(self.time,c['limit']),2),c['limit'],'с')
        elif c.get('rescue'):
            add('tiles','Плитки по порядку',self.stage,len(c['tiles']))
            add('live','Серебристые пострадавшие',sum(v['live'] and v['id'] in self.done for v in c['victims']),2)
            add('dead','Чёрный пострадавший',sum(not v['live'] and v['id'] in self.done for v in c['victims']),1)
            add('stop','Остановка на финише',round(min(5,self.stationary.get(key,0)),2) if self.near(w,c['finish']) else 0,5,'с')
        else:
            add('route','Маршрут по порядку',self.route[key],len(c.get('route',[])))
            if c.get('car') and c.get('rallyVersion')!=7:add('stop','Обработка стоп-линии',int(self.stop_done),1)
            add('finish','Финиш после маршрута',int(self.status=='success'),1)
        return rows

    def outcome(self,score):
        c=self.c;time=round(self.time,3);penalty=self.vars.get('Штраф, с',0);metric='points'
        if c.get('rallyVersion') == 7:
            time = round(0 if self.course_clock is None else self.time-self.course_clock,3)
        if c.get('slalom'):metric='slalom'
        elif c['type'] in ('wide','narrow','inverse','profi','ringMacro') or c.get('car') or c.get('parking'):metric='time'
        elif c['type']=='mazeBeginner':metric='distance'
        elif c.get('relay'):metric='transfers'
        elif c['type']=='ringBeginner':metric='cans'
        return {'metric':metric,'score':max(0,score),'time':time,'penalty':penalty,'adjustedTime':self.vars.get('Результат, с',time+penalty),'remainingCells':self.vars.get('Осталось ячеек'),'limit':c['limit'],'penaltyPoints':self.vars.get('Штрафные очки',0)}

    def finish(self,success=None,reason=''):
        self.status='incomplete' if success is None else 'success' if success else 'failed';self.reason=reason
    def event(self,key,text,points=0,penalty=0):
        if key in self.done:return False
        self.done.add(key);self.vars['Баллы']+=points;self.vars['Штраф, с']+=penalty
        e={'id':key,'time':round(self.time,3)};self.events.append(e);self.messages.append({'time':round(self.time,3),'text':text});return True
    def near(self,w,p):return math.hypot(w.x-p[0],w.y-p[1])<=p[2]
    def body(self,w):
        from task_rules import projection
        return [point for poly in projection(w) for point in poly]
    def in_cell(self,w,p,size=30):return all(abs(x-p[0])<=size/2 and abs(y-p[1])<=size/2 for x,y in self.body(w))
    def stopped(self,k,w):
        old=self.previous[k];dt=max(1e-9,self.time-self.last_tick)
        return math.hypot(w.x-old[0],w.y-old[1])/dt<.03 and abs(math.atan2(math.sin(w.heading-old[2]),math.cos(w.heading-old[2])))/dt<.003
    def tick(self,time):
        if self.status!='running':return
        self.time=time;dt=max(0,time-self.last_tick);c=self.c;worlds=list(self.robots.items());key,w=worlds[0]
        if c['type']=='mazeBeginner' and self.course_clock is None and self.area_in_square(w,c['home'][0],c['home'][1],c['maze'].get('cell',30))<1e-6:self.course_clock=time
        elapsed=max(0,time-(self.course_clock if self.course_clock is not None else time)) if c['type']=='mazeBeginner' else time
        moving={k:not self.stopped(k,r) for k,r in worlds}
        for k,r in worlds:
            if moving[k]:self.stationary[k]=0
            else:self.stationary[k]=self.stationary.get(k,0)+dt
        for k,r in worlds:
            if not r.mechanism_port:continue
            cs,sn=math.cos(r.heading),math.sin(r.heading)
            local=[((x-r.x)*cs+(y-r.y)*sn,-(x-r.x)*sn+(y-r.y)*cs) for x,y in self.body(r)]
            if max(x for x,y in local)-min(x for x,y in local)>c.get('runningMaxSize',c.get('maxSize',40))+1e-6 or max(y for x,y in local)-min(y for x,y in local)>c.get('runningMaxWidth',c.get('maxWidth',c.get('runningMaxSize',c.get('maxSize',40))))+1e-6:self.finish(False,'Механизм вышел за допустимый габарит робота.');return
        if c.get('car'):
            self.rally(key,w,moving[key])
            if c.get('rallyVersion') == 7:
                elapsed = 0 if self.course_clock is None else max(0, time - self.course_clock)
        elif c.get('slalom'):
            self.slalom(key,w,dt)
        elif c.get('parking'):
            inside=self.zone_coverage(c['zoneBindings']['finish'],w)>=.99999
            self.vars['Остановка в зоне, с']=self.vars.get('Остановка в зоне, с',0)+dt if inside and not moving[key] else 0
            if self.vars['Остановка в зоне, с']>=2-1e-8:self.finish(True,'Парковка выполнена: робот полностью в зоне и неподвижен 2 секунды.')
        elif c.get('maze'):
            self.maze(key,w)
        elif c['type'].startswith('ring'):
            self.ring(key,w)
        elif c.get('travel'):
            self.travel(key,w)
        elif c.get('twins'):
            self.twins(worlds)
        elif c.get('rescue'):
            self.rescue(key,w)
        elif c.get('relay'):
            self.relay(worlds)
        else:
            self.progress(key,w)
            if self.route[key]>=len(c.get('route',[])) and (not c.get('zoneBindings') or self.zone_coverage(c['zoneBindings']['finish'],w)>=.5):self.finish(True,'Трасса пройдена.')
            self.check_line(key,w,dt)
        if self.status=='running' and elapsed>=c.get('limit',180):
            if c['type']=='ringMacro':
                missing=sum(p not in self.done for p in c['white']);self.vars['Штраф, с']+=missing*10
                self.finish(False,'Не вытолкнута ни одна белая кегля.' ) if missing==len(c['white']) else self.finish(False,'Робот не остановился к концу минуты.') if moving[key] else self.finish(True,'Время истекло: добавлены штрафы за оставшиеся белые кегли.')
            elif c.get('relay'):self.finish(True,'Время эстафеты истекло.')
            elif c.get('rescue') or c['type']=='ringBeginner':self.finish(None,'Время попытки истекло. Сохранён частичный результат.')
            else:self.finish(False,'Превышено время попытки.')
        self.vars['Этап']=self.stage;self.vars['Результат, с']=round(elapsed+self.vars['Штраф, с'],3)
        for k,r in worlds:self.previous[k]=(r.x,r.y,r.heading)
        self.last_tick=time
    def slalom(self,key,w,dt):
        c=self.c;old=self.previous[key]
        def penalty(id,text,points):
            if self.event(id,text):self.vars['Штрафные очки']=self.vars.get('Штрафные очки',0)+points
        for i,p in enumerate(c['slalomCans']):
            obj=self.objects[p['id']];x,y=p['origin'];dx,dy=p['direction'];before=(old[0]-x)*dx+(old[1]-y)*dy;after=(w.x-x)*dx+(w.y-y)*dy
            if math.hypot(obj.x-x,obj.y-y)>5:penalty('slalom-moved-'+str(i),'Банка '+str(i+1)+' сдвинута больше 5 см: +1 очко.',1)
            if before<0<=after and 'slalom-pass-'+str(i) not in self.done:
                f=-before/max(1e-9,after-before);px=old[0]+f*(w.x-old[0]);py=old[1]+f*(w.y-old[1]);side=dx*(py-y)-dy*(px-x)
                # Reject crossing another leg: this gate belongs to its local straight.
                if abs(side)>60:continue
                for earlier in range(i):
                    if 'slalom-pass-'+str(earlier) not in self.done:penalty('slalom-order-'+str(earlier),'Банка '+str(earlier+1)+' пропущена: +3 очка.',3);self.done.add('slalom-pass-'+str(earlier))
                # Projection includes fixed claws/sensors and uses interpolated heading at the gate.
                heading=w.heading;w.heading=old[2]+f*math.atan2(math.sin(heading-old[2]),math.cos(heading-old[2]));offsets=[dx*(v-w.y)-dy*(u-w.x) for u,v in self.body(w)];w.heading=heading
                good=(side+max(offsets)<-obj.radius) if p['side']=='left' else (side+min(offsets)>obj.radius)
                self.event('slalom-pass-'+str(i),'Пройдена банка '+str(i+1)+'.')
                if good:self.event('slalom-correct-'+str(i),'Банка обойдена с правильной стороны.')
                else:penalty('slalom-side-'+str(i),'Банка '+str(i+1)+' обойдена с неверной стороны: +3 очка.',3)
        nearest=self.path_distance(w,c['centerline']);self.offline[key]=self.offline.get(key,0)+dt if nearest>w.extent+2.5 else 0
        if self.offline[key]>10:self.finish(False,'Линия потеряна более чем на 10 секунд.');return
        if self.zone_coverage(c['zoneBindings']['finish'],w)>=.99999:
            for i in range(len(c['slalomCans'])):
                if 'slalom-pass-'+str(i) not in self.done:penalty('slalom-order-'+str(i),'Банка '+str(i+1)+' пропущена: +3 очка.',3);self.done.add('slalom-pass-'+str(i))
            self.finish(True,'Финиш слалома. Штрафные очки: '+str(self.vars.get('Штрафные очки',0))+'.')

    def progress(self,key,w,route=None):
        if route is None:route=self.c.get('route',[]);
        i=self.route[key]
        while i<len(route) and self.near(w,route[i]):
            i+=1;self.route[key]=i;self.last_progress=self.time
    @staticmethod
    def path_distance(w,points):
        nearest=1e9
        for a,b in zip(points,points[1:]):
            dx,dy=b[0]-a[0],b[1]-a[1];f=max(0,min(1,((w.x-a[0])*dx+(w.y-a[1])*dy)/max(1e-9,dx*dx+dy*dy)))
            nearest=min(nearest,math.hypot(w.x-a[0]-f*dx,w.y-a[1]-f*dy))
        return nearest

    def check_line(self,key,w,dt):
        if not self.c.get('line'):return
        # Centerline distance uses the robot's actual footprint extent, not a magic sensor value.
        points=self.c.get('centerline',[]);nearest=1e9
        for a,b in zip(points,points[1:]):
            dx,dy=b[0]-a[0],b[1]-a[1];f=max(0,min(1,((w.x-a[0])*dx+(w.y-a[1])*dy)/max(1e-9,dx*dx+dy*dy)))
            nearest=min(nearest,math.hypot(w.x-a[0]-f*dx,w.y-a[1]-f*dy))
        if nearest>w.extent+self.c.get('lineWidth',5)/2:
            self.offline[key]=self.offline.get(key,0)+dt
            self.line_loss.setdefault(key,self.route[key])
        else:
            if key in self.line_loss and self.c['type']=='narrow':
                gates=self.c.get('route',[])
                distances=[math.hypot(w.x-p[0],w.y-p[1]) for p in gates]
                if distances:
                    closest=min(range(len(gates)),key=lambda i:(distances[i],abs(i-self.line_loss[key])))
                    if closest>self.line_loss[key]+1:self.finish(False,'Возврат на линию дальше точки схода.');return
            self.offline[key]=0;self.line_loss.pop(key,None)
        if self.offline.get(key,0)>5 or (self.c['type'] in ('wide','inverse') and nearest>3*w.half*2):self.finish(False,'Робот сошёл с линии за допустимые пределы.')
    def rally(self,key,w,moving):
        if self.c.get('rallyVersion') == 7:
            x, y = self.c['coordinateTranslationCm']
            front = max((px - x) * self.c['sign'] for px, _ in self.body(w))
            crossed = (abs(w.y - y) <= self.c.get('halfWidth',100) and
                       getattr(self, 'rally_front', -1) < 0 <= front)
            self.rally_front = front
            if self.course_clock is None:
                if crossed:
                    self.course_clock = self.time
                return
            self.progress(key,w)
            if (crossed and self.route[key] >= len(self.c['route']) and
                    self.time - self.course_clock <= self.c.get('limit',180)):
                self.vars['Круги'] = 1
                self.finish(True,'Круг завершён.')
            return
        self.progress(key,w);stop=self.c['stop'];x,y=stop['point'];a=stop['heading'];cs,sn=math.cos(a),math.sin(a)
        coords=[((px-x)*cs+(py-y)*sn,-(px-x)*sn+(py-y)*cs) for px,py in self.body(w)]
        lo=min(p[0] for p in coords);hi=max(p[0] for p in coords);lateral=abs(-(w.x-x)*sn+(w.y-y)*cs)
        if lateral<stop['half']+w.extent and lo<12.5 and hi>-12.5:
            self.stop_seen=True
            if not moving and self.stationary.get(key,0)>=.03 and not self.stop_done:
                self.stop_done=True
                self.event('stop','Остановка на стоп-линии.',penalty=10 if hi>12.5 else 0)
        if self.stop_seen and lo>=12.5 and not self.stop_done:
            self.stop_done=True;self.event('stop','Стоп-линия пройдена без остановки: +20 с.',penalty=20)
        if w.blocked:
            # Each physical metre of wall is charged once per lap, even if the car remains touching it.
            best=None
            for i,row in enumerate(w.segments):
                sx,sy,_,cs0,sn0,box=row;length=box[2]
                f=max(0,min(length,(w.x-sx)*cs0+(w.y-sy)*sn0));d=math.hypot(w.x-sx-f*cs0,w.y-sy-f*sn0)
                if best is None or d<best[0]:best=(d,i,int(f/100))
            if best:
                idx=best[1];row=w.segments[idx];along=max(0,min(row[5][2],(w.x-row[0])*row[3]+(w.y-row[1])*row[4]));metre=int((self.wall_offsets[idx]+along)/100)
                self.event('wall-'+str((idx%2,metre)),'Касание борта: +10 с.',penalty=10)
        if self.stationary.get(key,0)>10:self.finish(False,'Робот не перемещается более 10 секунд.')
        if self.route[key]>=len(self.c['route']) and (not self.c.get('zoneBindings') or self.zone_coverage(self.c['zoneBindings']['finish'],w)>=.5):self.vars['Круги']=1;self.finish(True,'Круг завершён. Штрафы включены во время.')
    def maze(self,key,w):
        ctype=self.c['type'];m=self.c['maze'];ox,oy=m['origin'];size=m.get('cell',30);x,y=int((w.x-ox)//size),int((w.y-oy)//size)
        cell=x+y*m['cols']
        if not (0<=x<m['cols'] and 0<=y<m['rows']):self.finish(False,'Робот покинул лабиринт.');return
        if self.cells.get(key)!=cell:
            self.cells[key]=cell;self.cell_time[key]=self.time;self.visited[key].append(cell)
        cx=ox+(x+.5)*size;cy=oy+(y+.5)*size
        if self.in_cell(w,[cx,cy],size):
            if ctype=='mazeBeginner':
                graph={i:[] for i in range(m['cols']*m['rows'])}
                for a,b in m['edges']:graph[a].append(b);graph[b].append(a)
                goal_cell=m.get('goalCell',0);distances={goal_cell:0};todo=[goal_cell]
                for a in todo:
                    for b in graph[a]:
                        if b not in distances:distances[b]=distances[a]+1;todo.append(b)
                self.vars['Осталось ячеек']=min(self.vars.get('Осталось ячеек',10**6),distances[cell])
            phase='back' if self.returning else 'out'
            start_cell=m.get('goalCell',0) if self.returning else m.get('homeCell',m['cols']*m['rows']-1)
            if ctype=='mazeReturn' and cell in m['path'] and cell!=start_cell:self.event(phase+'-cell-'+str(cell),'Пройдена ячейка кратчайшего пути.',points=1)
            elif ctype=='mazeReturn' and self.returning and cell not in m['path']:self.event(phase+'-detour-'+str(cell),'Отклонение от кратчайшего пути: +10 с.',penalty=10)
        if self.time-self.cell_time.get(key,self.time)>30:self.finish(False,'Робот не покидает ячейку более 30 секунд.')
        goal=self.c['home'] if self.returning else self.c['finish']
        if self.in_cell(w,goal,size):
            if self.c.get('return') and not self.returning:self.returning=True;self.stage=1;self.event('finish','Достигнут финиш. Возвращайся на старт.',points=0)
            else:self.event('home','Маршрут завершён.',points=0);self.finish(True,'Лабиринт пройден туда и обратно.' if self.returning else 'Финишная ячейка достигнута.')
    def ring(self,key,w):
        c=self.c;r=c['ring'];cx,cy,radius=r['cx'],r['cy'],r['radius']
        for objid in c['white']+c.get('black',[]):
            p=self.objects[objid]
            if math.hypot(p.x-cx,p.y-cy)-p.radius>=radius:
                black=objid in c.get('black',[]);self.event(objid,'Вытолкнута '+('чёрная' if black else 'белая')+' кегля.',points=0 if black else 1,penalty=15 if black else 0)
        from task_rules import projection
        def touches(poly):
            inside=True
            for a,b in zip(poly,poly[1:]+poly[:1]):
                dx,dy=b[0]-a[0],b[1]-a[1]
                if dx*(cy-a[1])-dy*(cx-a[0])<0:inside=False
                t=max(0,min(1,((cx-a[0])*dx+(cy-a[1])*dy)/max(1e-12,dx*dx+dy*dy)))
                if math.hypot(a[0]+t*dx-cx,a[1]+t*dy-cy)<=radius:return True
            return inside
        outside=not any(touches(poly) for poly in projection(w))
        self.outside[key]=self.outside.get(key,0)+(self.time-self.last_tick) if outside else 0
        if outside and (c['type']=='ringMacro' or self.outside[key]>5):self.finish(False,'Робот покинул ринг.')
        elif all(p in self.done for p in c['white']) and (c['type']=='ringMacro' or (not outside and self.stationary.get(key,0)>=2)):self.finish(True,'Все белые кегли вытолкнуты; условия финиша выполнены.')
        elif c['type']=='ringBeginner' and not outside and self.stationary.get(key,0)>=2:self.finish(None,'Остановка внутри ринга на две секунды. Сохранено число вытолкнутых банок.')
    def travel(self,key,w):
        stages=self.c['stages']
        def at_gate(p):
            if self.c.get('travelVersion')!='4.2':return self.near(w,p)
            return max(abs(w.x-p[0]),abs(w.y-p[1]))<=p[2]
        if self.stage<len(stages) and (self.near(w,stages[self.stage]) if self.stage==3 else at_gate(stages[self.stage])):
            self.event('stage-'+str(self.stage),'Пройден этап '+str(self.stage+1),points=[40,80,40,0][self.stage]);self.stage+=1
        if self.stage==1 and not self.returning:
            m=self.c['travelMaze'];ox,oy=m['origin']
            if not ox-w.extent<=w.x<=ox+m['cols']*m.get('cell',30)+w.extent or not oy<=w.y<=oy+m['rows']*m.get('cell',30):self.finish(False,'Робот покинул лабиринт до его финиша.');return
        if self.stage==1:
            m=self.c['travelMaze'];cell_size=m.get('cell',30);ox,oy=m['origin'];cell=int((w.x-ox)//cell_size)+m['cols']*int((w.y-oy)//cell_size)
            if self.cells.get(key)!=cell:self.cells[key]=cell;self.cell_time[key]=self.time
            if self.time-self.cell_time.get(key,self.time)>=30:self.finish(False,'Робот не покидает ячейку лабиринта 30 секунд.');return
        if self.stage in (0,2):
            line=self.c['stageLines'][self.stage]
            detour=any(x<=w.x<=x+ww and y<=w.y<=y+h for x,y,ww,h in self.c.get('detours',[]))
            if not detour and self.path_distance(w,line)>w.extent+1.5:self.finish(False,'Сход с линии вне зоны объезда.');return
        ring=self.c['ring'];remaining=[]
        for objid in self.c['white']:
            p=self.objects[objid]
            if math.hypot(p.x-ring['cx'],p.y-ring['cy'])-p.radius>=ring['radius']:self.event(objid,'Кегля вытолкнута.',points=5)
            else:remaining.append(objid)
        if self.stage==len(stages):
            if not self.c.get('return') and (self.zone_coverage(self.c['zoneBindings']['finish'],w)>=.999 if self.c.get('zoneBindings') else self.near(w,self.c['finish'])) and self.stationary.get(key,0)>=.1:self.finish(True,'Большое путешествие завершено.')
            if self.c.get('return'):
                if not self.returning:self.returning=True;self.return_stage=len(stages)-2
                targets=self.c.get('returnZones') or list(reversed(stages[:-1]))+[self.c['home']]
                idx=len(stages)-2-self.return_stage
                if idx==2:
                    m=self.c['travelMaze'];ox,oy=m['origin'];cx,cy=int((w.x-ox)//m.get('cell',30)),int((w.y-oy)//m.get('cell',30))
                    inside=0<=cx<m['cols'] and 0<=cy<m['rows']
                    if not inside and not self.near(w,[*stages[1][:2],35]) and not at_gate(targets[2]):self.finish(False,'Робот покинул лабиринт на обратном пути.');return
                    if inside:
                        cell=cx+cy*m['cols']
                        if not self.travel_return_cells or self.travel_return_cells[-1]!=cell:
                            self.travel_return_cells.append(cell)
                            self.cell_time[key]=self.time
                        elif self.time-self.cell_time.get(key,self.time)>=30:
                            self.finish(False,'Робот не покидает ячейку лабиринта 30 секунд.');return
                entered=idx==1 and self.c.get('travelVersion')=='4.2' and at_gate(targets[1])
                if entered:
                    self.travel_return_cells=[self.c['travelMaze']['cols']-1]
                    self.cell_time[key]=self.time
                if idx in (1,3) and not entered:
                    line=self.c['stageLines'][2 if idx==1 else 0]
                    detour=any(x<=w.x<=x+ww and y<=w.y<=y+h for x,y,ww,h in self.c.get('detours',[]))
                    if not detour and self.path_distance(w,line)>w.extent+1.5:self.finish(False,'Сход с линии на обратном пути.');return
                if idx<len(targets) and at_gate(targets[idx]):
                    cargo=self.objects[self.c['cargo']];carried=math.hypot(cargo.x-w.x,cargo.y-w.y)<w.extent+cargo.radius+2
                    self.event('return-'+str(idx),('Выход из кегельринга' if idx==0 else 'Обратный этап '+str(idx)),points=(80 if carried else 40) if idx==2 and shortest_return(self.c['travelMaze'],self.travel_return_cells) else 40 if carried else 20)
                    if idx==2 and shortest_return(self.c['travelMaze'],self.travel_return_cells):self.event('shortest-return','Обратный лабиринт пройден по кратчайшему пути.')
                    self.return_stage-=1
                    if idx==len(targets)-1:
                        x,y,r=self.c['home']
                        if carried and math.hypot(max(0,abs(cargo.x-x)-r),max(0,abs(cargo.y-y)-r))<=cargo.radius:self.finish(True,'Центральная кегля доставлена на старт.')
                        else:self.finish(False,'Робот вернулся без центральной кегли.')
    def twins(self,worlds):
        for pair in self.c['pairs']:
            for name,points in [('correct',20),('wrong',-40)]:
                p=self.objects[pair[name]];origin=pair['origin'];sign=1 if name=='correct' else -1;expected=origin if sign==1 else pair.get('wrongOrigin',[origin[0],760-origin[1]]);expected_y=expected[1]
                if math.hypot(max(0,abs(p.x-expected[0])-3.5),max(0,abs(p.y-expected_y)-3.5))>=p.radius:self.event(pair[name],'Ведомый вытолкнул '+('нужную' if name=='correct' else 'неверную')+' кеглю.',points=points)
        targets=self.c.get('twinFirstTargets')
        if targets:
            for i,(key,r) in enumerate(worlds):
                if self.near(r,targets[i]):self.done.add('first-'+key)
                if 'first-'+key not in self.done and self.path_distance(r,self.c['twinPaths'][i])>r.extent+(2.5 if i==0 else 10):self.finish(False,'Робот сошёл с линии или из коридора первого участка.');return
                if i==1 and 'first-'+key not in self.done:
                    from types import SimpleNamespace
                    if any(self.path_distance(SimpleNamespace(x=x,y=y),self.c['twinPaths'][1])>15 for x,y in self.body(r)):self.finish(False,'Часть ведомого робота вышла за границы коридора.');return
            if all('first-'+key in self.done for key,r in worlds):self.event('line-stage','Оба робота прошли первый участок.',points=80)
        else:
            for i,(key,r) in enumerate(worlds):
                if r.x<self.c['twinFirstEnd'] and self.path_distance(r,self.c['twinPaths'][i])>r.extent+(2.5 if i==0 else 10):self.finish(False,'Робот сошёл с линии или из коридора первого участка.');return
            if all(r.x>=self.c['twinFirstEnd'] for key,r in worlds):self.event('line-stage','Оба робота прошли первый участок.',points=80)
        for i,(key,r) in enumerate(worlds):
            segments=self.c.get('twinLineSegments',[[],[]])[i]
            if 'first-'+key in self.done and segments and min(self.path_distance(r,segment) for segment in segments)>r.extent+2.5:
                self.finish(False,'Робот сошёл с линии после первого участка.');return
        finished=[]
        for i,(key,w) in enumerate(worlds):
            finish=self.c['finishes'][i]
            ids=self.c.get('zoneBindings',{}).get('finishes');inside=self.zone_coverage(ids[i],w)>.5 if ids else self.area_in_square(w,finish[0],finish[1],25)>.5
            good=inside and self.stationary.get(key,0)>=.05
            wrong=self.c.get('wrongFinishes',[])
            ids=self.c.get('zoneBindings',{}).get('wrongFinishes');bad=i<len(wrong) and (self.zone_coverage(ids[i],w)>.5 if ids else self.area_in_square(w,wrong[i][0],wrong[i][1],25)>.5) and self.stationary.get(key,0)>=.05
            finished.append(good or bad)
            if good:self.event('finish-'+key,'Робот финишировал.',points=30)
            wrong=self.c.get('wrongFinishes',[])
            if bad:self.event('wrong-finish-'+key,'Робот выбрал неверную зону финиша.',points=-60)
        if all(finished):self.vars['Баллы']=max(0,self.vars['Баллы']);self.finish(True,'Оба робота завершили заезд. Учтены правильные и ошибочные зоны финиша.')
    @staticmethod
    def area_in_square(w,cx,cy,size):
        from task_rules import projection
        def area(poly):return abs(sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(poly,poly[1:]+poly[:1])))/2 if len(poly)>2 else 0
        total=inside=0.
        for original in projection(w):
            total+=area(original);poly=original
            for axis,bound,sign in [(0,cx-size/2,1),(0,cx+size/2,-1),(1,cy-size/2,1),(1,cy+size/2,-1)]:
                out=[]
                for a,b in zip(poly,poly[1:]+poly[:1]):
                    aa=sign*(a[axis]-bound)>=0;bb=sign*(b[axis]-bound)>=0
                    if aa:out.append(a)
                    if aa!=bb:
                        t=(bound-a[axis])/(b[axis]-a[axis]);out.append(tuple(a[k]+t*(b[k]-a[k]) for k in (0,1)))
                poly=out
            inside+=area(poly)
        return inside/max(1e-9,total)

    def rescue(self,key,w):
        c=self.c;tiles=c.get('tiles',[]);ox,oy=c.get('tileOrigin',[320,160]);cols=7
        def on_tile(tile):
            bindings=c.get('zoneBindings',{}).get('tileZones');index=tiles.index(tile)
            if bindings:return self.zone_coverage(bindings[index],w)>.5
            n=tile['node'];return self.area_in_square(w,ox+(n%cols+.5)*30,oy+(n//cols+.5)*30,30)>.5
        # Sequential visitation prevents skipping directly to evacuation; obstacles score on next tile.
        if self.stage<len(tiles) and on_tile(tiles[self.stage]):
            previous=self.stage-1
            if previous>=0:
                kind=tiles[previous]['type'];bonus=20 if kind=='obstacle' else 10 if kind in ('gap','tee','crossroads') else 0
                self.event('hazard-'+str(previous),'Пройдена помеха: '+kind,points=bonus)
            self.done.add('visited-'+str(self.stage));self.stage+=1
            if tiles[self.stage-1]['type']=='checkpoint':self.rescue_commit_tiles()
        stages=c['stages']
        if self.stage<len(tiles):return
        if 170<=w.x<=290 and 160<=w.y<=250 and tiles:
            kind=tiles[-1]['type'];bonus=20 if kind=='obstacle' else 10 if kind in ('gap','tee','crossroads') else 0
            self.event('hazard-'+str(len(tiles)-1),'Пройдена последняя плитка.',points=bonus)
        for victim in c['victims']:
            objid=victim['id'];p=self.objects[objid];x,y,width,height=c['liveZone' if victim['live'] else 'deadZone']
            inside=x+p.radius<=p.x<=x+width-p.radius and y+p.radius<=p.y<=y+height-p.radius
            tri=c.get('liveTriangle' if victim['live'] else 'deadTriangle')
            if tri:
                for a,b in zip(tri,tri[1:]+tri[:1]):
                    dx,dy=b[0]-a[0],b[1]-a[1]
                    if dx*(p.y-a[1])-dy*(p.x-a[0]) < p.radius*math.hypot(dx,dy):inside=False
            # Held state alone is insufficient: a released victim may still touch the robot.
            from tennis_rules import distance
            contact=any(distance((p.x,p.y),a,b)<=p.radius+.05 for a,b in zip(self.body(w),self.body(w)[1:]+self.body(w)[:1]))
            if inside and p.held_by is None and not contact and math.hypot(p.vx,p.vy)<1:
                if not victim['live'] and any(v['live'] and v['id'] not in self.done for v in c['victims']):continue
                self.event(objid,'Эвакуирован '+('живой' if victim['live'] else 'погибший')+' пострадавший.')
        rescued=sum(v['id'] in self.done for v in c['victims']);self.vars['Эвакуировано']=rescued
        self.vars['Множитель эвакуации']=round(1.4**rescued,6)
        finish_zone=c.get('zoneBindings',{}).get('finish');at_finish=self.zone_coverage(finish_zone,w)>.5 if finish_zone else self.near(w,c['finish'])
        if at_finish and self.stationary.get(key,0)>5:
            self.rescue_commit_tiles();self.event('exit','Финишная остановка: бонус выхода.',points=60);self.finish(True,'Робот завершил маршрут и остановился на финише более 5 секунд.')

    def rescue_commit_tiles(self):
        for i in range(self.stage):
            # The route may return through an already scored junction after a U-turn.
            # That visit still enforces the route, but does not create another tile.
            if not self.c['tiles'][i].get('repeat') and 'visited-'+str(i) in self.done:
                self.event('tile-'+str(i),'Плитка зачтена на контрольной точке.',points=5)

    def relay(self,worlds):
        p=self.objects[self.c['baton']];holder=next((key for key,w in worlds if p.held_by is w),None)
        x,y,width,height=self.c['transfer']['rect'];inside=x<=p.x<=x+width and y<=p.y<=y+height
        if holder:
            w=self.robots[holder]
            routes=self.c.get('relayRoutes')
            if holder!=self.last_holder:
                if self.last_holder and self.baton_lap and self.baton_ready and inside:self.relay_pending=holder
                self.last_holder=holder;self.route[holder]=0;self.baton_lap=False;self.baton_ready=False;self.relay_locked.discard(holder);self.relay_directions[holder]=0 if math.cos(w.heading)>0 else 1
            if holder not in self.relay_locked:
                dx=w.x-self.previous[holder][0]
                direction=0 if dx>0 else 1
                if abs(dx)>.001 and direction!=self.relay_directions[holder]:self.relay_directions[holder]=direction;self.route[holder]=0
            direction=self.relay_directions[holder];self.progress(holder,w,routes[direction] if routes else None)
            if all(not(x<=px<=x+width and y<=py<=y+height) for px,py in self.body(w)):self.relay_exited.add(holder);self.relay_locked.add(holder)
            if self.route[holder]>=len(routes[direction] if routes else self.c['route']) and holder in self.relay_exited:self.baton_lap=True
            if self.relay_pending==holder and all(not (x<=px<=x+width and y<=py<=y+height) for px,py in self.body(w)) and not inside:
                self.vars['Баллы']+=1;self.vars['Круги']+=1;self.messages.append({'time':self.time,'text':'Эстафета передана, следующий робот выехал на круг.'});self.vars.setdefault('Первая передача, с',round(self.time,3));self.relay_pending=None
            self.check_line(holder,w,self.time-self.last_tick)
            if self.offline.get(holder,0)>0:
                self.event('off-'+str(self.vars['Круги']),'Сход с линии.',points=-1);self.finish(False,'Сход с линии: заезд прерван, сохранён штраф.')
        elif inside and self.baton_lap:self.baton_ready=True
        elif self.last_holder and not inside:
            self.event('drop-'+str(self.vars['Круги']),'Потеря палочки вне зоны передачи.',points=-1);self.finish(False,'Палочка потеряна вне зоны передачи.')
    def snapshot(self):
        score=self.vars['Баллы'];variables=copy.deepcopy(self.vars)
        if self.c.get('rescue'):
            variables['Очки линии и выхода']=score;score=round(score*self.vars.get('Множитель эвакуации',1),3);variables['Баллы']=score
        return dict(status=self.status,reason=self.reason,time=round(self.time,3),score=max(0,score),variables=variables,checks=self.check_rows(),outcome=self.outcome(score),zones={id:round(max(self.zone_coverage(id,w) for w in self.robots.values()),3) for id in self.regions},events=self.events[-200:],messages=self.messages[-100:],course=dict(type=self.c['type'],seed=self.c.get('seed'),stage=self.stage))
    def checkpoint(self):
        return {k:sorted(v) if isinstance(v,set) else copy.deepcopy(v) for k,v in self.__dict__.items() if k not in ('robots','players','props','objects','spec','c','regions')}
    def restore(self,state):
        for k,v in state.items():
            if k not in ('robots','players','props','objects','spec','c','regions'):setattr(self,k,set(v) if k in ('done','penalized','relay_exited','relay_locked') else copy.deepcopy(v))
