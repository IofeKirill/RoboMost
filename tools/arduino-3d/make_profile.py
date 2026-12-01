"""Create the physical description using axes measured on Robot.stp."""
import json
from math import cos, hypot, pi, sin, atan2
from pathlib import Path
import sys

def vec(x,y,z):
    return [round(x,6),round(y,6),round(z,6)]

def box(center, half, angle=0, friction=None):
    value = {"type":"box","position":center,"half":half}
    if angle:
        value["quaternion"]=[0,sin(angle/2),0,cos(angle/2)]
    if friction is not None:
        value["friction"]=friction
    return value

lift=vec(.041361,.008525,0)
drive=vec(.086361,-.007475,.01535)
idler=vec(.086361,-.007475,-.020182)
bodies=[]
joints=[]
inventory=[]
def mount(id, origin, parent, position, axis, limits, part_ids, shapes, mass, motor=None):
    bodies.append(dict(id=id,position=origin,mass=mass,friction=1.4,shapes=shapes,partIds=part_ids))
    joint=dict(id=id,type="hinge",parent=parent,child=id,pivotA=vec(*(a-b for a,b in zip(origin,position))),pivotB=[0,0,0],
               axisA=axis,axisB=axis,limits=dict(min=limits[0],max=limits[1]))
    if motor:
        joint["motor"]=dict(port=motor,rpm=60,torque=.6)
    joints.append(joint)
    for n in part_ids:
        inventory.append(dict(id=n,part=id,title={408:"Подъёмная площадка",417:"Серва захвата",418:"Ведущая губка",419:"Ведомая губка"}[n],role=id))
def jaw(origin,direction):
    # Contact boxes follow the measured 35–42 mm CAD contact arcs.
    shapes=[]
    for i in range(7):
        angle=(-37+i*11)*pi/180
        center=vec(.147361+.0385*sin(angle)-origin[0],0,-.002416+direction*.0385*cos(angle)-origin[2])
        tangent=direction*angle
        shapes.append(box(center,[.0045,.009,.0038],tangent,1.8))
    a=(.008,.004*direction)
    b=(.037,.017*direction)
    shapes.append(box(vec((a[0]+b[0])/2,0,(a[1]+b[1])/2),
                      [hypot(b[0]-a[0],b[1]-a[1])/2,.006,.004],-atan2(b[1]-a[1],b[0]-a[0])))
    return shapes
mount("lift",lift,"chassis",[0,0,0],[0,0,1],[0,.97],[408,417],
      [box([.032,-.012,0],[.030,.003,.024]),box([.041,.003,.012],[.015,.009,.009])],.14,4)
mount("jaw-drive",drive,"lift",lift,[0,1,0],[0,.48],[418],jaw(drive,1),.032,2)
mount("jaw-idler",idler,"lift",lift,[0,1,0],[-.48,0],[419],jaw(idler,-1),.032)
profile={
    "version":1,"controller":"UNO","kind":"differential","title":"Arduino Uno · робот с захватом",
    "asset":"arduino-uno/robot.glb","front":"+X","warnings":[],
    "wheelDiameter":100,"track":181,"wheelNames":["wheel-left","wheel-right"],
    "wheelPositions":[[0,0,-.0905],[0,0,.0905]],"wheelWidths":[.028,.028],
    "caster":[-.157139,-.0425,0],"casterRadius":.0075,
    "boxes":[{"center":[-.073639,-.019,0],"half":[.099,.002,.073]},
             {"center":[-.073639,.003,.073],"half":[.098,.022,.002]},
             {"center":[-.073639,.003,-.073],"half":[.098,.022,.002]},
             {"center":[-.171,.003,0],"half":[.002,.022,.073]},
             {"center":[.025,.003,0],"half":[.002,.022,.073]},
             {"center":[-.077,-.032,0],"half":[.043,.01,.038]}],
    "footprintMm":[347,104,209],"inventory":inventory,
    "articulation":{"version":1,"bodies":bodies,"joints":joints,"couplings":[
        {"id":"jaw-gear","jointA":"jaw-drive","jointB":"jaw-idler","ratio":-1,"maxTorque":1.8}
    ],"closedLoops":True,"contactFriction":"coulomb","solverIterations":90},
    "devices":{
        "1":{"kind":"sonar","title":"HC-SR04","x":.04476,"z":0,"height":.092,"angle":0,"direction":"model","axis":[.990268,-.139173,0]},
        "2":{"kind":"line","title":"Пятиканальная линейка","x":.0474,"z":0,"height":.0252,"angle":0,"direction":"down"}
    },
    "arduinoLineOffsets":[-.044,-.022,0,.022,.044],
    "motorModels":["jga25-371","jga25-371"],"ports":[1,3],"sensorPorts":[1,2],
    "sensorHeight":25,"rpm":150,"torque":.12,"friction":.8,"mass":.8,"reversed":[False,False],
}
# Chassis-local origin is the estimated loaded center of mass, 40 mm aft
# of the axle. Joints on other bodies are already in those bodies' frames.
def shift(center):
    center[0]=round(center[0]+.04,6)
for center in [profile["caster"],*profile["wheelPositions"],*[b["center"] for b in profile["boxes"]]]:
    shift(center)
for body in bodies:
    shift(body["position"])
shift(joints[0]["pivotA"])
for device in profile["devices"].values():
    device["x"]=round(device["x"]+.04,6)
Path(sys.argv[1]).write_text(json.dumps(profile,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
