"""Native Studio ZIP/MPD importer. No vendor executable, network or extra packages."""
import base64, collections, json, math, struct, sys, zipfile, io
from pathlib import PurePosixPath
HARDWARE=json.loads((__import__('pathlib').Path(__file__).parent/'catalog/hardware.json').read_text(encoding='utf-8'))
CATALOG=HARDWARE['parts']
COLORS={'0':'05131d','1':'0055bf','2':'237841','4':'c91a09','5':'c870a0','7':'9ba19d','11':'55a5af','14':'f2cd37','15':'ffffff','16':'c9cbd0','71':'a0a5a9','72':'6c6e68','85':'3f3691','86':'7c503a'}
def key(s):
 s=s.strip().replace('\\','/').lower()
 if '\x00' in s or s.startswith('/') or any(p in ('..','') for p in s.split('/')) or ':' in s: raise ValueError('Недопустимое имя детали в архиве.')
 return s
I=[1,0,0,0,1,0,0,0,1]
def mv(m,v):return [sum(m[i*3+j]*v[j] for j in range(3)) for i in range(3)]
def add(a,b):return [a[i]+b[i] for i in range(3)]
def sub(a,b):return [a[i]-b[i] for i in range(3)]
def mul(a,b):return [sum(a[i*3+k]*b[k*3+j] for k in range(3)) for i in range(3) for j in range(3)]
def bounds(v):return [[min(p[i] for p in v),max(p[i] for p in v)] for i in range(3)]
def center(b):return [(a+c)/2 for a,c in b]
def length(v):return math.sqrt(sum(x*x for x in v))
def norm(v):
 n=length(v)
 if n<1e-9:raise ValueError('Нулевая ось детали.')
 return [x/n for x in v]
def parse(data):
 if len(data)>50000000:raise ValueError('Файл .io больше 50 МБ.')
 z=zipfile.ZipFile(io.BytesIO(data));names={};total=0
 if len(z.infolist())>10000:raise ValueError('Слишком много файлов в .io.')
 for f in z.infolist():
  total+=f.file_size
  if total>250000000 or f.file_size>100000000:raise ValueError('Слишком большой распакованный архив .io.')
  if not f.is_dir():
   n=key(f.filename)
   if n in names:raise ValueError('Повторяющееся имя файла в .io.')
   names[n]=f
 def read(n):return z.read(names[n]).decode('utf-8-sig',errors='strict')
 if 'model.ldr' not in names:raise ValueError('В .io нет model.ldr.')
 sections={};root=None
 def mpd(s,default):
  nonlocal root
  current=key(default);sections.setdefault(current,[])
  for line in s.splitlines():
   if len(line)>4096:raise ValueError('Слишком длинная строка LDraw.')
   t=line.strip().split()
   if not t:continue
   if t[:2]==['0','FILE']:
    current=key(' '.join(t[2:]));sections[current]=[]
    if root is None:root=current
   elif t[:2]==['0','NOFILE']:continue
   else:sections[current].append(t)
 mpd(read('model.ldr'),'model.ldr');root=root or 'model.ldr'
 main_sections=set(sections)
 # Expanded MPD supplies standard parts/submodels absent from CustomParts.
 if 'model2.ldr' in names:
  old={k:v for k,v in sections.items() if v};mpd(read('model2.ldr'),'model2.ldr');sections.update(old)
 part_files=set()
 for n in names:
  if n.startswith('customparts/') and n.endswith('.dat'):
   part_name=n[len('customparts/'):];part_files.add(part_name)
   sections[part_name]=[l.strip().split() for l in read(n).splitlines() if l.strip()]
 # Studio names MPD groups freely (e.g. "SubModel Group 1", without a suffix).
 # Follow those assembly definitions, while preserving the identity of actual
 # devices/parts whose .dat geometry may itself reference other .dat files.
 assembly_names={name for name,rows in sections.items()
                 if name not in part_files and name not in CATALOG
                 and (name in main_sections or not name.endswith('.dat'))
                 and not any(t[0] in ('3','4') for t in rows)
                 and not any(t[:2]==['0','!LDRAW_ORG'] and any('part' in v.lower() or 'primitive' in v.lower() for v in t[2:]) for t in rows)}
 cache={};visiting=set();triangles=0
 def geo(n):
  nonlocal triangles
  if n in cache:return cache[n]
  if n in visiting or len(visiting)>32:raise ValueError('Цикл или слишком много вложенных деталей.')
  if n not in sections:raise ValueError('Не найдена геометрия детали '+n+'. Сохрани .io с пользовательскими деталями.')
  visiting.add(n);out=[]
  for t in sections[n]:
   if t[0] in ('3','4'):
    count=int(t[0]);v=list(map(float,t[2:]))
    if len(v)!=count*3 or any(not math.isfinite(x) or abs(x)>100000 for x in v):raise ValueError('Некорректные координаты LDraw.')
    pts=[v[i:i+3] for i in range(0,len(v),3)]
    for ids in ([(0,1,2)] if count==3 else [(0,1,2),(0,2,3)]):out.append((t[1],[pts[i] for i in ids]));triangles+=1
   elif t[0]=='1':
    c,p,m,ref=reference(t)
    for color,vs in geo(ref):out.append((c if color=='16' else color,[add(mv(m,v),p) for v in vs]))
   if triangles>1000000 or len(out)>1000000:raise ValueError('Слишком подробная модель: больше миллиона треугольников.')
  visiting.remove(n);cache[n]=out;return out
 def reference(t):
  if len(t)<15:raise ValueError('Неполная запись детали LDraw.')
  v=list(map(float,t[2:14]))
  if any(not math.isfinite(x) or abs(x)>100000 for x in v):raise ValueError('Некорректное преобразование детали.')
  return t[1],v[:3],v[3:],key(' '.join(t[14:]))
 instances=[]
 def walk(n,m=I,p=(0,0,0),chain=(),inherited='16'):
  if n in chain or len(chain)>32:raise ValueError('Цикл вложенных сборок.')
  if n not in sections:raise ValueError('Не найдена деталь '+n)
  for t in sections[n]:
   if t[0]!='1':continue
   c,q,r,ref=reference(t);c=inherited if c=='16' else c;r2=mul(m,r);q2=add(mv(m,q),p)
   # MPD submodels are expanded; actual .dat parts remain individual instances.
   if ref in assembly_names or ref.endswith(('.ldr','.io','.mpd')):walk(ref,r2,q2,chain+(n,),c)
   else:
    g=geo(ref)
    if not g:raise ValueError('У детали '+ref+' нет поверхности.')
    b=bounds([v for _,vs in g for v in vs]);worldb=bounds([add(mv(r2,v),q2) for v in ([a,bv,c] for a in b[0] for bv in b[1] for c in b[2])])
    info=CATALOG.get(ref)
    if info is None:
     header=' '.join(' '.join(t[1:]) for t in sections.get(ref,[])[:8] if t[0]=='0')
     import re
     match=re.search(r'(?:tyre|tire).*?(\d+(?:\.\d+)?)\s*mm',header,re.I)
     if match:
      axis=min(range(3),key=lambda i:b[i][1]-b[i][0]);info={'role':'wheel','title':ref,'diameter':float(match[1])/1000,'axis':[int(i==axis) for i in range(3)]}
     elif re.search(r'\b(E6|E7|M6|M5|C6|H)[ _-]*RCU\b',header,re.I):
      controller=re.search(r'\b(E6|E7|M6|M5|C6|H)[ _-]*RCU\b',header,re.I).group(1).upper();info={'role':'controller','title':controller+' RCU','controller':controller}
     elif re.search(r'\bAxle\b',header,re.I):
      axis=max(range(3),key=lambda i:b[i][1]-b[i][0]);info={'role':'shaft','title':ref,'axis':[int(i==axis) for i in range(3)]}
     elif 'hub' in header.lower():info={'role':'hub','title':ref}
     else:info={'role':'unsupported' if ref.startswith('be-') else 'structure','title':ref}
    instances.append({'id':len(instances),'part':ref,'color':c,'matrix':r2,'position':q2,'bounds':worldb,'localBounds':b,**info})
    if len(instances)>2000:raise ValueError('Больше 2000 деталей в сборке.')
 walk(root)
 if not instances:raise ValueError('В сборке нет деталей.')
 return instances,cache

def encode_glb(instances,geometries,point,rotation,scale,wheel_names=(),wheelids=(),hubs=None,wheelpts=(),supports=None,moving=None):
 # Use the same native CAD encoder for wheel bases and explicit mechanisms.
 hubs=hubs or {};supports=supports or [];moving=moving or []
 blob=bytearray();views=[];access=[];meshes=[];materials=[];matmap={};meshmap={}
 def accessor(values,components,kind,ctype):
  while len(blob)%4:blob.append(0)
  start=len(blob);blob.extend(struct.pack('<'+kind*len(values),*values));vi=len(views);views.append({'buffer':0,'byteOffset':start,'byteLength':len(blob)-start});a={'bufferView':vi,'componentType':ctype,'count':len(values)//components,'type':{1:'SCALAR',3:'VEC3'}[components]}
  if components==3:a.update(min=[min(values[i::3]) for i in range(3)],max=[max(values[i::3]) for i in range(3)])
  access.append(a);return len(access)-1
 def material(c):
  if c not in matmap:
   h=c[3:] if c.startswith('0x2') else COLORS.get(c,'c9cbd0')
   try:rgb=[int(h[i:i+2],16)/255 for i in (0,2,4)]
   except ValueError:rgb=[.5,.5,.5]
   rgb=[v/12.92 if v<=.04045 else ((v+.055)/1.055)**2.4 for v in rgb]
   matmap[c]=len(materials);materials.append({'name':'LDraw '+c,'pbrMetallicRoughness':{'baseColorFactor':rgb+[1],'metallicFactor':0,'roughnessFactor':.72},'doubleSided':True})
  return matmap[c]
 for p in instances:
  k=(p['part'],p['color'])
  if k in meshmap:continue
  groups=collections.defaultdict(list)
  for c,vs in geometries[p['part']]:groups[p['color'] if c=='16' else c].append(vs)
  primitives=[]
  for c,tris in groups.items():
   verts=[];idx=[];seen={}
   for tri in tris:
    for v in tri:
     t=tuple(v)
     if t not in seen:seen[t]=len(verts)//3;verts.extend(v)
     idx.append(seen[t])
   primitives.append({'attributes':{'POSITION':accessor(verts,3,'f',5126)},'indices':accessor(idx,1,'I',5125),'material':material(c)})
  meshmap[k]=len(meshes);meshes.append({'name':p['part'],'primitives':primitives})
 nodes=[{'name':'body','children':[]}]+[{'name':name,'children':[]} for name in wheel_names];rootnodes=list(range(len(nodes)))
 for support in supports:
  support['node']='support-'+str(support['id']);support['group']=len(nodes);rootnodes.append(len(nodes));nodes.append({'name':support['node'],'children':[]})
 for p in instances:
  j=wheelids.index(p['id']) if p['id'] in wheelids else hubs.get(p['id']);group=0 if j is None else j+1;off=[0,0,0] if j is None else wheelpts[j]
  m=[x*scale for x in mul(rotation,p['matrix'])];pos=sub(point(p['position']),off)
  matrix=[m[0],m[3],m[6],0,m[1],m[4],m[7],0,m[2],m[5],m[8],0,*pos,1]
  motion=next((g for g in moving if g['id']==p['id']),None);support=next((b for b in supports if b['id']==p['id']),None)
  if motion:
   wrapper=len(nodes);nodes[0]['children'].append(wrapper);nodes.append({'name':'motion-'+str(p['id']),'translation':motion['center'],'children':[]});group=wrapper;matrix[12:15]=sub(point(p['position']),motion['center'])
  if support:group=support['group'];matrix[12:15]=sub(point(p['position']),support['center'])
  nodes[group]['children'].append(len(nodes));nodes.append({'name':p['part']+' #'+str(p['id']),'mesh':meshmap[(p['part'],p['color'])],'matrix':matrix})
 doc={'asset':{'version':'2.0','generator':'ZMROBO native Studio importer'},'scene':0,'scenes':[{'nodes':rootnodes}],'nodes':nodes,'meshes':meshes,'materials':materials,'buffers':[{'byteLength':len(blob)}],'bufferViews':views,'accessors':access}
 js=json.dumps(doc,separators=(',',':')).encode();js+=b' '*((-len(js))%4);blob+=b'\0'*((-len(blob))%4);glb=struct.pack('<III',0x46546c67,2,28+len(js)+len(blob))+struct.pack('<II',len(js),0x4e4f534a)+js+struct.pack('<II',len(blob),0x004e4942)+blob
 return glb


def camera_device(part, item, rotation, controller):
 model = part['cameraModel']
 if model == 'be-1756' and controller != 'E7':
  raise ValueError('Камера BE-1756 работает только с E7.')
 item.update(cameraModel=model, direction='model',
             up=norm(mv(rotation,mv(part['matrix'],part['up']))))
 return item


def assign_device_ports(items, controller):
 limit = HARDWARE['controllers'][controller]['sensorPorts']
 serial = {'M6':[5], 'E6':[8], 'E7':[7,8]}[controller]
 ports = {}
 for camera in (d for d in items if d['kind']=='camera'):
  preferred = serial[::-1] if camera['cameraModel']=='be-1743' else serial
  free = next((p for p in preferred if str(p) not in ports), None)
  if free is None:
   raise ValueError('В сборке больше камер, чем последовательных портов.')
  ports[str(free)] = camera
 for device in (d for d in items if d['kind']!='camera'):
  free = next((p for p in range(1,limit+1) if str(p) not in ports), None)
  if free is None:
   raise ValueError('Число распознанных датчиков превышает порты '+controller+'.')
  ports[str(free)] = device
 return ports


def model_signature(instances):
 """Exact ordered part-layout identity; independent of ZIP names and comments."""
 import hashlib
 rows=[[p['part'],[round(v,6) for v in p['position']],[round(v,6) for v in p['matrix']]] for p in instances]
 return hashlib.sha256(json.dumps(rows,separators=(',',':'),ensure_ascii=True).encode('utf-8')).hexdigest()

def articulated_profile(instances,config):
 explicit=config.get('articulatedProfile')
 signature=model_signature(instances)
 if explicit is not None:
  if not isinstance(explicit,dict):raise ValueError('Некорректный профиль шагающего механизма.')
  if explicit.get('signature',signature)!=signature:raise ValueError('Профиль механизма относится к другой сборке.')
  return explicit
 directory=__import__('pathlib').Path(__file__).parent/'catalog'/'walker-profiles'
 if not directory.is_dir():return None
 for filename in sorted(directory.glob('*.json'))[:64]:
  if filename.stat().st_size>2000000:raise ValueError('Слишком большой профиль механизма.')
  profile=json.loads(filename.read_text(encoding='utf-8'))
  if isinstance(profile,dict) and profile.get('signature')==signature:return profile
 return None

def rotated_articulated_descriptor(descriptor,transform):
 """A front change rotates the chassis frame, not each link's local frame."""
 import copy
 d=copy.deepcopy(descriptor)
 theta=math.atan2(transform[2],transform[0]);a=[0,math.sin(theta/2),0,math.cos(theta/2)]
 def qmul(b):
  x,y,z,w=a;xx,yy,zz,ww=b
  return [w*xx+x*ww+y*zz-z*yy,w*yy-x*zz+y*ww+z*xx,w*zz+x*yy-y*xx+z*ww,w*ww-x*xx-y*yy-z*zz]
 for box in d.get('boxes',[]):
  box['center']=mv(transform,box['center']);box['half']=[sum(abs(transform[i*3+j])*box['half'][j] for j in range(3)) for i in range(3)]
 for body in d.get('articulation',{}).get('bodies',[]):
  body['position']=mv(transform,body['position']);body['quaternion']=qmul(body.get('quaternion',[0,0,0,1]))
 for joint in d.get('articulation',{}).get('joints',[]):
  if joint.get('parent')=='chassis':
   for field in ('pivotA','axisA'):
    if field in joint:joint[field]=mv(transform,joint[field])
 for part in d.get('movingParts',[]):
  part['center']=mv(transform,part['center']);part['axis']=mv(transform,part['axis'])
 for support in d.get('supports',[]):support['center']=mv(transform,support['center'])
 for field in ('footprintMm','footprintRect'):d.pop(field,None)
 return d

def convert_articulated(instances,geometries,profile,config,warnings):
 controllers=[p for p in instances if p['role']=='controller'];motors=[p for p in instances if p['role']=='motor']
 if len(controllers)!=1 or not motors:raise ValueError('Для профиля механизма нужны один контроллер и приводной мотор.')
 controller=controllers[0]['controller']
 if controller not in ('E6','E7','M6'):raise ValueError('Контроллер '+controller+' распознан, но его выполнение пока не поддерживается.')
 frame=profile.get('cadFrame',{});origin=frame.get('origin');scale=frame.get('scale')
 if not isinstance(origin,list) or len(origin)!=3 or any(not isinstance(v,(int,float)) or not math.isfinite(v) or abs(v)>100000 for v in origin) or not isinstance(scale,(int,float)) or not math.isfinite(scale) or not .000001<=scale<=.01:raise ValueError('Профиль механизма не задаёт систему координат CAD.')
 fronts={'+X':[1,0,0],'-X':[-1,0,0],'+Z':[0,0,1],'-Z':[0,0,-1]}
 base_front=frame.get('front','-Z');front=config.get('front','auto');front=base_front if front=='auto' else front
 if front not in fronts or base_front not in fronts:raise ValueError('Некорректное направление переда.')
 if front!=base_front and not profile.get('allowFrontRotation',False):raise ValueError('Для этой настроенной механики перед закреплён профилем: '+base_front+'. Выбери «Авто» или '+base_front+'.')
 def rotation_for(name):
  f=fronts[name];return f+[0,-1,0]+[f[2],0,-f[0]]
 rotation=rotation_for(front);old=rotation_for(base_front);transform=mul(rotation,[old[j*3+i] for i in range(3) for j in range(3)])
 descriptor=profile.get('descriptor')
 if not isinstance(descriptor,dict) or not isinstance(descriptor.get('articulation'),dict):raise ValueError('Профиль не задаёт физические звенья механизма.')
 if descriptor.get('controller',controller)!=controller:raise ValueError('Контроллер профиля не совпадает с моделью.')
 d=rotated_articulated_descriptor(descriptor,transform)
 def point(v):return [x*scale for x in mv(rotation,sub(v,origin))]
 base_height=d.get('baseHeight')
 if base_height is None:base_height=-min(point([a,b,c])[1] for p in instances for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2])
 if not isinstance(base_height,(int,float)) or not math.isfinite(base_height) or not .01<=base_height<=1:raise ValueError('Высота корпуса механизма должна быть от 0,01 до 1 м.')
 ids={p['id'] for p in instances};bound={i for b in d['articulation'].get('bodies',[]) for i in b.get('partIds',[])}
 if not bound<=ids:raise ValueError('Профиль механизма ссылается на отсутствующие детали CAD.')
 if not d.get('boxes'):
  boxes=[]
  for p in instances:
   if p['id'] in bound:continue
   b=p['localBounds'];bb=bounds([point(add(mv(p['matrix'],[a,bv,c]),p['position'])) for a in b[0] for bv in b[1] for c in b[2]]);half=[(hi-lo)/2 for lo,hi in bb]
   if min(half)>.001:boxes.append({'center':center(bb),'half':half,'partId':p['id']})
  d['boxes']=boxes
 elif any(b.get('partId') in bound or any(i in bound for i in b.get('partIds',[])) for b in d['boxes']):raise ValueError('Подвижная деталь осталась в неподвижном коллайдере корпуса.')
 devices=[]
 for p in instances:
  if p['role'] in ('light','color','sonar','ir','laser','touch','gyro','led','line','camera'):
   v=point(add(mv(p['matrix'],p['point']),p['position']));axis=norm(mv(rotation,mv(p['matrix'],p['direction'])))
   mode='down' if axis[1]<-.98 else 'forward' if abs(axis[1])<.02 else 'model'
   item={'id':p['id'],'title':p['title'],'pickBounds':bounds([point([a,b,c]) for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2]]),'kind':p['role'],'x':v[0],'z':v[2],'height':max(.001,v[1]+base_height),'angle':math.degrees(math.atan2(axis[2],axis[0])),'direction':mode,'axis':axis,'poseEstimated':p.get('poseEstimated',False)}
   devices.append(camera_device(p,item,rotation,controller) if p['role']=='camera' else item)
 devices.sort(key=lambda item:(item['kind']!='light',item['z']))
 configured=d.get('devices') or {};by_id={item['id']:item for item in devices}
 if configured and all(item.get('id') in by_id for item in configured.values()) and (
     not any(item['kind']=='camera' for item in devices) or len(configured)==len(devices)):
  devices={str(port):by_id[item['id']] for port,item in configured.items()}
 else:
  devices=assign_device_ports(devices,controller)
 if len(devices)>HARDWARE['controllers'][controller]['sensorPorts']:raise ValueError('В модели слишком много датчиков для '+controller+'.')
 weights={'motor':.12,'light':.02,'sonar':.03};mass=0
 for p in instances:
  if p['id'] in bound:continue
  volume=math.prod((hi-lo)*scale for lo,hi in p['localBounds']);mass+=HARDWARE['controllers'][controller]['massKg'] if p['role']=='controller' else weights.get(p['role'],max(.001,min(.02,volume*250)))
 worldbounds=bounds([point([a,b,c]) for p in instances for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2]])
 d.update(version=1,controller=controller,kind='articulated',drive='articulated',front=front,baseHeight=base_height,wheelNames=[],wheelPositions=[],wheelWidths=[],wheelSources=[],ports=[],reversed=[],motorModels=[],motorSpecs=[],driveMotorIds=[],caster=[0,0,0],casterRadius=0,supports=[],devices=devices,inventory=[{k:p[k] for k in ('id','part','role','title')} for p in instances],footprintMm=[(worldbounds[i][1]-worldbounds[i][0])*1000 for i in range(3)])
 d['nativeArticulation']={'signature':model_signature(instances),'front':base_front,'frontLocked':not profile.get('allowFrontRotation',False)}
 motor_specs=[HARDWARE['motors'][p['motor']] for p in motors]
 d.setdefault('title','Шагающий робот · '+str(len(instances))+' деталей');d.setdefault('mass',round(max(.2,mass),3));d.setdefault('rpm',sum(m['rpm'] for m in motor_specs)/len(motor_specs));d.setdefault('torque',max(m.get('stallTorqueNm') or m.get('workingTorqueNm') or .16 for m in motor_specs))
 d['warnings']=(list(d.get('warnings',[]))+warnings+['Профиль механики сопоставлен с расположением деталей CAD. Электрические порты предложены; проверь подключение моторов и датчиков.'])[:20]
 glb=encode_glb(instances,geometries,point,rotation,scale)
 return {'descriptor':d,'glb':base64.b64encode(glb).decode()}

def prepared_assembly(instances,geometries,config):
 """Match a reviewed mechanism only to the exact native CAD part layout."""
 import copy
 directory=__import__('pathlib').Path(__file__).parent/'catalog'/'assembly-profiles'
 if not directory.is_dir():return None
 signature=model_signature(instances)
 for filename in sorted(directory.glob('*.json'))[:64]:
  if filename.stat().st_size>2000000:raise ValueError('Слишком большой профиль сборки.')
  profile=json.loads(filename.read_text(encoding='utf-8'))
  if profile.get('signature')!=signature:continue
  d=copy.deepcopy(profile['descriptor']);frame=profile['cadFrame'];front=config.get('front','auto')
  if front not in ('auto',d['front']):raise ValueError('Для этой настроенной сборки перед закреплён: '+d['front']+'. Выбери «Авто» или '+d['front']+'.')
  rotation=frame['rotation'];scale=frame['scale'];origin=frame['origin']
  def point(v):return [x*scale for x in mv(rotation,sub(v,origin))]
  ids={p['id'] for p in instances};bound={i for b in d.get('articulation',{}).get('bodies',[]) for i in b.get('partIds',[])}
  if not bound<=ids:raise ValueError('Профиль ссылается на отсутствующую деталь CAD.')
  glb=encode_glb(instances,geometries,point,rotation,scale,d['wheelNames'],d['wheelPartIds'],{int(k):v for k,v in d.get('hubAssignments',{}).items()},d['wheelPositions'],d.get('supports',[]),d.get('movingParts',[]))
  d['nativeAssembly']={'signature':signature,'frontLocked':True}
  return {'descriptor':d,'glb':base64.b64encode(glb).decode()}
 return None

def convert(data,config=None):
 instances,geometries=parse(data);config=config or {};
 warnings=[]
 if config.get('inspectOnly'):return {'inventory':[{k:p[k] for k in ('id','part','role','title')} for p in instances]}
 prepared=prepared_assembly(instances,geometries,config)
 if prepared:return prepared
 unsupported=[p for p in instances if p['role'] in ('unsupported','actuator')]
 if unsupported:warnings.append('Только геометрия, без работы устройств: '+', '.join(sorted({p['title'] for p in unsupported})))
 wheels=[p for p in instances if p['role']=='wheel'];controllers=[p for p in instances if p['role']=='controller'];motors=[p for p in instances if p['role']=='motor'];lights=[p for p in instances if p['role'] in ('light','color')]
 if not wheels:
  profile=articulated_profile(instances,config)
  if profile:return convert_articulated(instances,geometries,profile,config,warnings)
 if len(wheels) not in (2,4):raise ValueError('Нужно выбрать двухколёсную базу: распознано шин '+str(len(wheels))+'. Для другого привода требуется профиль механики.')
 if len(controllers)!=1 or len(motors)<2:raise ValueError('Нужны один контроллер и минимум два распознанных приводных мотора. Найдено контроллеров: '+str(len(controllers))+', моторов: '+str(len(motors))+'.')
 controller=controllers[0]['controller'];controller_spec=HARDWARE['controllers'][controller]
 if controller not in ('E6','E7','M6'):raise ValueError('Контроллер '+controller+' распознан, но его выполнение пока не поддерживается.')
 ismecanum=len(wheels)==4 and all(p.get('drive')=='mecanum' for p in wheels)
 if any(p.get('drive')=='mecanum' for p in wheels) and not ismecanum:raise ValueError('Меканум: нужны четыре совместимых роликовых колеса; смешанная база пока не поддерживается.')
 if ismecanum and len(motors)<4:raise ValueError('Меканум: нужны четыре независимых приводных мотора.')
 if len(motors)>(4 if ismecanum else 2):warnings.append('Моторов больше '+('четырёх' if ismecanum else 'двух')+'. Для привода предложены ближайшие к колёсам; остальные остаются неподвижными деталями. Проверь назначение.')
 iscar=len(wheels)==4 and not ismecanum
 isfour=len(wheels)==4
 wc=[add(mv(w['matrix'],center(w['localBounds'])),w['position']) for w in wheels];origin=[sum(p[i] for p in wc)/len(wc) for i in range(3)]
 front=config.get('front','auto')
 if front=='auto':
  vertical=[p for p in motors if abs(norm(mv(p['matrix'],[1,0,0]))[1])>.9]
  targets=vertical if iscar and vertical else lights or [p for p in instances if p['role']=='camera'] or [p for p in instances if p['role'] in ('sonar','caster','casterMount')]
  axis=norm(mv(wheels[0]['matrix'],wheels[0]['axis']));f=norm([-axis[2],0,axis[0]])
  if targets:
   v=sub([sum(p['position'][i] for p in targets)/len(targets) for i in range(3)],origin)
   if sum(v[i]*f[i] for i in range(3))<0:f=[-x for x in f]
  else:
   # A horizontal lamp is a useful front proposal on a symmetric mecanum base.
   # The user still confirms the green front arrow in the import preview.
   lamps=[p for p in instances if p['role']=='led'] if ismecanum else []
   if lamps:
    v=norm(mv(lamps[0]['matrix'],lamps[0]['direction']))
    if sum(v[i]*f[i] for i in range(3))<0:f=[-x for x in f]
   warnings.append('Перед предложен по оси колёс'+(' и направлению лампы' if lamps else '')+'. Проверь перед в предпросмотре.')
  front=('-' if f[0]<0 else '+')+'X' if abs(f[0])>abs(f[2]) else ('-' if f[2]<0 else '+')+'Z'
 fronts={'+X':[1,0,0],'-X':[-1,0,0],'+Z':[0,0,1],'-Z':[0,0,-1]}
 if front not in fronts:raise ValueError('Некорректное направление переда.')
 f=fronts[front];u=[0,-1,0];r=[f[2],0,-f[0]];rotation=f+u+r
 scale=wheels[0]['diameter']/max(hi-lo for lo,hi in wheels[0]['localBounds'])
 # Estimate the longitudinal mass centre from device masses and ABS part volume.
 weights={'controller':.25,'motor':.12,'light':.02,'sonar':.03,'caster':.03,'camera':.045}
 weighted=0;mass=0
 for p in instances:
  if p['role'] in ('wheel','hub','supportBall'):continue
  b=p['localBounds'];volume=math.prod((hi-lo)*scale for lo,hi in b);w=controller_spec['massKg'] if p['role']=='controller' else weights.get(p['role'],max(.001,min(.02,volume*250)))
  c=add(mv(p['matrix'],center(b)),p['position']);weighted+=sum((c[i]-origin[i])*f[i] for i in range(3))*w;mass+=w
 origin=add(origin,[v*weighted/mass for v in f])
 # Vendor CustomParts are twice millimetres (130 model units for a 65 mm tyre).
 scale=wheels[0]['diameter']/max(hi-lo for lo,hi in wheels[0]['localBounds'])
 def direction(v):return mv(rotation,v)
 def point(v):return [x*scale for x in direction(sub(v,origin))]
 wheelpts=[point(v) for v in wc];order=sorted(range(len(wheels)),key=lambda i:(-round(wheelpts[i][0],2) if isfour else 0,wheelpts[i][2]));wheels=[wheels[i] for i in order];wc=[wc[i] for i in order];wheelpts=[wheelpts[i] for i in order]
 radius=wheels[0]['diameter']/2
 if any(abs(w['diameter']-radius*2)>.0005 for w in wheels):raise ValueError('Разный диаметр ведущих колёс пока не поддерживается.')
 track=wheelpts[1][2]-wheelpts[0][2]
 if not .05<track<.6 or abs(wheelpts[0][0]-wheelpts[1][0])>(.01 if isfour else .003) or abs(wheelpts[0][1]-wheelpts[1][1])>.003:raise ValueError('Колёса не образуют общую горизонтальную ось. Проверь направление переда и сборку.')
 if ismecanum:
  if (abs(wheelpts[2][0]-wheelpts[3][0])>.01 or abs(wheelpts[2][1]-wheelpts[3][1])>.003
      or abs((wheelpts[3][2]-wheelpts[2][2])-track)>.01
      or min(wheelpts[i][0]-wheelpts[i+2][0] for i in (0,1))<.05):
   raise ValueError('Меканум: четыре колеса должны образовывать две параллельные горизонтальные оси.')
 for w in wheels:
  a=norm(direction(mv(w['matrix'],w['axis'])))
  if abs(a[2])<.995:raise ValueError('Ось колеса не поперёк робота. Нужен отдельный профиль такой механики.')
 deviceitems=[]
 for p in instances:
  if p['role'] in ('light','color','sonar','ir','laser','touch','gyro','led','line','camera'):
   v=point(add(mv(p['matrix'],p['point']),p['position']));d=norm(direction(mv(p['matrix'],p['direction'])))
   direction_mode='down' if d[1]<-.98 else 'forward' if abs(d[1])<.02 else 'model'
   if v[1]+radius<.001:warnings.append('Измерительная точка '+p['title']+' оказалась ниже поля. Проверь высоту и ориентацию устройства.')
   item={'id':p['id'],'title':p['title'],'pickBounds':bounds([point([a,b,c]) for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2]]),'kind':p['role'],'x':v[0],'z':v[2],'height':max(.001,v[1]+radius),'angle':math.degrees(math.atan2(d[2],d[0])),'direction':direction_mode,'axis':d,'poseEstimated':p.get('poseEstimated',False)}
   deviceitems.append(camera_device(p,item,rotation,controller) if p['role']=='camera' else item)
 deviceitems.sort(key=lambda d:(d['kind']!='light',d['z']));devices=assign_device_ports(deviceitems,controller)
 if ismecanum:
  # Suggest the teaching program's directional ports. These are suggestions,
  # never an inference of invisible electrical wiring from the CAD assembly.
  directional=[d for d in deviceitems if d['kind']=='laser' and d['direction']=='forward']
  lamps=[d for d in deviceitems if d['kind']=='led']
  if len(directional)==4 and len(lamps)==1 and controller_spec['sensorPorts']>=6 and not any(d['kind']=='camera' for d in deviceitems):
   suggested={};remaining=directional[:]
   for port,angle in ((1,-90),(2,180),(4,90),(5,0)):
    chosen=min(remaining,key=lambda d:abs((d['angle']-angle+180)%360-180))
    if abs((chosen['angle']-angle+180)%360-180)>10:break
    suggested[str(port)]=chosen;remaining.remove(chosen)
   if len(suggested)==4:
    suggested['6']=lamps[0];rest=[d for d in deviceitems if d not in directional and d not in lamps]
    for d in rest:
     port=next((p for p in range(1,controller_spec['sensorPorts']+1) if str(p) not in suggested),None)
     if port is None:raise ValueError('Число распознанных датчиков превышает порты '+controller+'.')
     suggested[str(port)]=d
    devices=dict(sorted(suggested.items(),key=lambda row:int(row[0])))
 if len(devices)>controller_spec['sensorPorts']:raise ValueError('Число распознанных датчиков превышает порты '+controller+'.')
 if any(d.get('poseEstimated') for d in devices.values()):warnings.append('Для новых датчиков измерительная точка оценена по лицевой поверхности детали. Проверь её положение в настройках.')
 wheelids=[w['id'] for w in wheels];hubs={}
 for p in instances:
  if p['role']=='hub':
   pc=add(mv(p['matrix'],center(p['localBounds'])),p['position']);j=min(range(len(wheels)),key=lambda i:length(sub(pc,wc[i])))
   if length(sub(pc,wc[j]))*scale<.012:hubs[p['id']]=j
 casters=[p for p in instances if p['role']=='caster']
 if casters:
  cp=point(center(casters[0]['bounds']));casterRadius=min((b-a)*scale for a,b in casters[0]['bounds'])/2;cp[1]=-radius+casterRadius
 else:
  cp=[0,0,0];casterRadius=0
  if not ismecanum:warnings.append('Шаровая опора не найдена. Контакт с полем определяют колёса и геометрия корпуса; добавочная опора не создаётся.')
 # Match drive motors by proximity, retaining mixed motor characteristics.
 available=list(motors);drive=[]
 for wheel in (wc[:1]+wc[2:3] if iscar else wc):
  chosen=min(available,key=lambda p:length(sub(center(p['bounds']),wheel)));available.remove(chosen);drive.append(chosen)
 if iscar:
  steering=min(motors,key=lambda p:-abs(norm(mv(p['matrix'],[1,0,0]))[1]));driving=min((p for p in motors if p['id']!=steering['id']),key=lambda p:length(sub(center(p['bounds']),wc[-1])));drive=[steering,driving]
 steer_indices=min(([0,1],[2,3]),key=lambda ids:sum(length(sub(wc[i],center(drive[0]['bounds']))) for i in ids)) if iscar else []
 drive_indices=[i for i in range(4) if i not in steer_indices] if iscar else []
 motor_models=[p['motor'] for p in drive];motor_specs=[HARDWARE['motors'][m] for m in motor_models]
 moving=[]
 for p in instances:
  if p['role'] in ('gear','shaft'):
   c=point(add(mv(p['matrix'],center(p['localBounds'])),p['position']));axis=norm(direction(mv(p['matrix'],p['axis'])))
   moving.append({'id':p['id'],'name':p['title'],'kind':p['role'],'teeth':p.get('teeth',0),'center':c,'axis':axis,'source':None,'connection':'shaft'})
 gears=[m for m in moving if m['kind']=='gear'];done=set()
 for root in sorted(gears,key=lambda g:min(length(sub(g['center'],point(center(p['bounds'])))) for p in drive)):
  if root['id'] in done:continue
  mi=min(range(len(drive)),key=lambda i:length(sub(root['center'],point(center(drive[i]['bounds'])))));root['source']='motor:'+str(mi);done.add(root['id']);queue=[root]
  while queue:
   a=queue.pop(0)
   for b in gears:
    if b['id'] in done:continue
    delta=sub(a['center'],b['center']);ax=abs(sum(delta[i]*a['axis'][i] for i in range(3)));dot=abs(sum(a['axis'][i]*b['axis'][i] for i in range(3)));pitch=(a['teeth']+b['teeth'])*.00125/2
    if dot>.98 and ax<.006 and abs(length(delta)-pitch)<.003:b['source']='part:'+str(a['id']);b['connection']='mesh';done.add(b['id']);queue.append(b)
 for sh in [m for m in moving if m['kind']=='shaft']:
  for g in gears:
   delta=sub(sh['center'],g['center']);ax=sum(delta[i]*g['axis'][i] for i in range(3));perp=length(sub(delta,[v*ax for v in g['axis']]))
   if perp<.002 and abs(ax)<.15:sh['source']='part:'+str(g['id']);break
 wheel_sources=[]
 for i,c in enumerate(wheelpts):
  source='motor:'+str(1 if iscar else i);best=.003
  for g in gears:
   delta=sub(c,g['center']);ax=sum(delta[k]*g['axis'][k] for k in range(3));perp=length(sub(delta,[v*ax for v in g['axis']]))
   if perp<best:source='part:'+str(g['id']);best=perp
  wheel_sources.append(source)
 supports=[]
 for p in instances:
  if p['role']=='supportBall':supports.append({'id':p['id'],'center':point(center(p['bounds'])),'radius':p['ballRadius'],'virtual':False,'friction':.15})
 for p in instances:
  if p['role']=='casterMount':
   c=point(center(p['bounds']));near=next((b for b in supports if length(sub(c,b['center']))<.04),None)
   if not near:
    c[1]=-radius+p['ballRadius'];supports.append({'id':-1-p['id'],'mountId':p['id'],'center':c,'radius':p['ballRadius'],'virtual':True,'friction':.15});warnings.append('Опорный шар добавлен по держателю. Его высота и трение требуют проверки.')
 if moving:warnings.append('Связи валов и шестерён предложены по геометрии. Подтверди их: близость деталей не доказывает механическое соединение.')
 if iscar:warnings.append('Машина: проверь рулевой и приводной моторы, ведущую ось и отношение рулевого узла.')
 boxes=[]
 for p in instances:
  if p['id'] in wheelids or p['id'] in hubs or p['role'] in ('caster','supportBall','gear','shaft'):continue
  b=p['localBounds'];corners=[point(add(mv(p['matrix'],[a,bv,c]),p['position'])) for a in b[0] for bv in b[1] for c in b[2]];bb=bounds(corners);size=[(b-a)/2 for a,b in bb]
  if min(size)>.001:boxes.append({'center':center(bb),'half':size,'partId':p['id']})
 # GLB: preserve native parts, while each physical wheel has its own root.
 wheel_names=['wheel-'+str(i) for i in range(len(wheels))] if isfour else ['wheel-left','wheel-right']
 glb=encode_glb(instances,geometries,point,rotation,scale,wheel_names,wheelids,hubs,wheelpts,supports,moving)
 ls=[d for d in devices.values() if d['kind']=='light'];sonar=next((d for d in devices.values() if d['kind']=='sonar'),None)
 descriptor={'version':1,'title':'Studio · '+str(len(instances))+' деталей','front':front,'kind':'mecanum' if ismecanum else 'car' if iscar else 'differential','wheelNames':wheel_names,'movingParts':moving,'wheelSources':wheel_sources,'supports':supports,'car':{'front':steer_indices,'drive':drive_indices,'steeringRatio':3,'steeringLimit':35} if iscar else None,'wheelDiameter':radius*2000,'track':track*1000,'axleX':sum(p[0] for p in wheelpts)/len(wheelpts),'wheelPositions':wheelpts,'wheelWidths':[min(hi-lo for lo,hi in w['localBounds'])*scale for w in wheels],'boxes':boxes,'caster':cp,'casterRadius':casterRadius,'devices':devices,'sensorForward':sum(d['x'] for d in ls)/len(ls)*1000 if ls else 80,'sensorGap':abs(ls[-1]['z']-ls[0]['z'])*1000 if len(ls)>1 else 40,'sensorHeight':min(d['height'] for d in ls)*1000 if ls else 8,'sonarPort':next((int(p) for p,d in devices.items() if d['kind']=='sonar'),None),'controller':controller,'controllerMassKg':controller_spec['massKg'],'mass':round(max(.2,mass),3),'motorModels':motor_models,'motorSpecs':motor_specs,'driveMotorIds':[p['id'] for p in drive],'wheelPartIds':wheelids,'hubAssignments':hubs,'rpm':sum(m['rpm'] for m in motor_specs)/len(motor_specs),'torque':max(m.get('stallTorqueNm') or m.get('workingTorqueNm') or .16 for m in motor_specs),'inventory':[{'id':p['id'],'part':p['part'],'role':p['role'],'title':p['title']} for p in instances],'warnings':warnings+['Порты моторов и датчиков назначены условно. Укажи реальные подключения в панели робота.','Корпус использует составные габаритные коллайдеры; распределение массы оценено. Связи механизмов требуют проверки; масса и трение оценены.']}
 descriptor['cadFrame']={'origin':origin,'rotation':rotation,'scale':scale}
 worldbounds=bounds([point([a,b,c]) for p in instances for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2]])
 descriptor['footprintMm']=[(worldbounds[i][1]-worldbounds[i][0])*1000 for i in (0,2)]
 descriptor['dimensionsMm']=[(worldbounds[i][1]-worldbounds[i][0])*1000 for i in range(3)]
 if ismecanum:
  angles=[]
  for wheel in wheels:
   axis=norm(direction(mv(wheel['matrix'],wheel['rollerTopAxis'])))
   angle=math.degrees(math.atan2(-axis[2],axis[0]));angle=(angle+90)%180-90
   angles.append(round(angle,6))
  worldbounds=bounds([point(v) for p in instances for v in ([a,b,c] for a in p['bounds'][0] for b in p['bounds'][1] for c in p['bounds'][2])])
  descriptor.update(drive='mecanum',ports=[3,4,1,2],reversed=[False]*4,
                    mecanum={'wheelbase':sum(wheelpts[i][0]-wheelpts[i+2][0] for i in (0,1))/2*100,
                             'track':sum(wheelpts[i+1][2]-wheelpts[i][2] for i in (0,2))/2*100,
                             'rollerAngles':angles},
                    footprintMm=[(worldbounds[i][1]-worldbounds[i][0])*1000 for i in (0,2)])
 return {'descriptor':descriptor,'glb':base64.b64encode(glb).decode()}
if __name__=='__main__':
 try:
  config=json.loads(sys.argv[1]) if len(sys.argv)>1 else {};result=convert(sys.stdin.buffer.read(),config);sys.stdout.write(json.dumps(result,ensure_ascii=False,separators=(',',':')))
 except Exception as e:sys.stderr.write('Импорт Studio: '+str(e));sys.exit(1)
