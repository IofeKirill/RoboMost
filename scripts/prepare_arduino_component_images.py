"""Prepare exact user-supplied component PNGs; no artwork is generated.
Run with --input-dir pointing at the uploaded PNG directory.
"""
from pathlib import Path
import argparse, hashlib, json
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import binary_propagation, binary_erosion, binary_dilation, distance_transform_edt

args=argparse.ArgumentParser();args.add_argument('--input-dir',required=True,type=Path);args=args.parse_args()
DEST=Path(__file__).resolve().parents[1]/'resources/arduino/components';DEST.mkdir(parents=True,exist_ok=True)
components={}
def image(time):return args.input_dir/f'image(20261118-{time}).png'

# Photographs contain soft shadows and JPEG-like white edge contamination.
# Their source-pixel outer contours are explicitly traced instead of treating
# shadows as part of the board. Electrical origins and contact positions are
# independent of the crop and therefore remain unchanged.
PHOTO_OUTLINES={
    'arduino-mega':[(72,58),(738,57),(738,94),(740,143),(750,155),(753,381),
                    (744,402),(744,417),(67,416),(68,369),(33,368),(33,311),
                    (72,312),(72,178),(13,178),(13,99),(72,98)],
    'arduino-nano':[(43,64),(634,65),(634,306),(42,306),(43,242),(21,239),
                    (22,124),(43,124)],
}

def remove_background(component,pixels):
    bg=pixels[0,0,:3].astype(float)
    candidate=(np.abs(pixels[:,:,:3].astype(float)-bg).max(2)<=10)
    seed=np.zeros(candidate.shape,dtype=bool);seed[0]=candidate[0];seed[-1]=candidate[-1];seed[:,0]=candidate[:,0];seed[:,-1]=candidate[:,-1]
    removed=binary_propagation(seed,mask=candidate)
    pixels[removed,3]=0
    if component in PHOTO_OUTLINES:
        factor=4
        mask=Image.new('L',(pixels.shape[1]*factor,pixels.shape[0]*factor),0)
        ImageDraw.Draw(mask).polygon([(x*factor,y*factor) for x,y in PHOTO_OUTLINES[component]],fill=255)
        mask=np.array(mask.resize((pixels.shape[1],pixels.shape[0]),Image.Resampling.LANCZOS))
        pixels[:,:,3]=np.minimum(pixels[:,:,3],mask)
        return pixels,'source-pixel exterior photo mask, antialiased transparent edge; source colours and electrical coordinates retained'
    # Recover alpha for antialiased pixels which were blended with the original
    # pale canvas. Clearing only exact canvas pixels leaves a white halo when
    # the very same artwork is placed on the dark circuit surface.
    foreground=(~removed)&(pixels[:,:,3]>0)
    core=binary_erosion(foreground)
    if core.any():
        distance,nearest=distance_transform_edt(~core,return_indices=True)
        edge=foreground&binary_dilation(removed)&(distance<=3)
        rgb=pixels[:,:,:3].astype(float)
        reference=rgb[nearest[0],nearest[1]]
        direction=reference-bg
        denominator=(direction*direction).sum(2)
        alpha=np.clip(((rgb-bg)*direction).sum(2)/np.maximum(1,denominator),0,1)
        reconstructed=bg+alpha[:,:,None]*direction
        clean=edge&(denominator>400)&(np.abs(reconstructed-rgb).max(2)<16)&(alpha<.98)
        recovered=(rgb-(1-alpha[:,:,None])*bg)/np.maximum(.01,alpha[:,:,None])
        pixels[clean,:3]=np.clip(np.rint(recovered[clean]),0,255).astype(np.uint8)
        pixels[clean,3]=np.rint(alpha[clean]*255).astype(np.uint8)
    return pixels,'border-connected canvas removal with edge alpha recovery; original artwork and electrical coordinates retained'

def prepare(component,time,scale=1.,origin=(0,0),pins=(),topology=None,readout=None):
    path=image(time);im=Image.open(path).convert('RGBA');pixels,processing=remove_background(component,np.array(im))
    im=Image.fromarray(pixels);box=im.getbbox()
    if not box:raise ValueError(component)
    box=(max(0,box[0]-2),max(0,box[1]-2),min(im.width,box[2]+2),min(im.height,box[3]+2));im=im.crop(box);im.save(DEST/(component+'.png'))
    rect=[round((box[0]-origin[0])*scale,5),round((box[1]-origin[1])*scale,5),round(im.width*scale,5),round(im.height*scale,5)]
    data={'file':component+'.png','source':{'input':path.name,'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'crop':list(box),'processing':processing},'rect':rect,'pins':[{'id':p[0],'label':p[1] if len(p)>3 else p[0],'position':[round(p[-2],5),round(p[-1],5)]} for p in pins]}
    if component in PHOTO_OUTLINES:data['source']['outline']=PHOTO_OUTLINES[component]
    if topology:data['topology']=topology
    if readout:
        data['readoutRect']=[round((readout[0]-origin[0])*scale,5),round((readout[1]-origin[1])*scale,5),round(readout[2]*scale,5),round(readout[3]*scale,5)]
    components[component]=data
    return data

def mapped(component,time,scale,origin,rawpins,**kw):
    return prepare(component,time,scale,origin,[(id,label,(x-origin[0])*scale,(y-origin[1])*scale) for id,label,x,y in rawpins],**kw)
# Small leaded parts. Actual source lead tips, not generic rectangles.
mapped('led','183516',10/13,(19,59),[('p','Анод +',19,59),('n','Катод −',32,59)])
mapped('button','183548',.625,(17,12),[('a','1',17,12),('a2','2',17,60),('b','3',49,12),('b2','4',49,60)])
mapped('capacitor','183555',10/15,(27,66),[('p','1',27,66),('n','2',42,66)])
mapped('capacitor-polarized','183943',20/48,(47,149),[('n','−',47,149),('p','+',95,149)])
mapped('diode','183938',50/104,(55,16),[('p','Анод',55,16),('n','Катод (полоса)',55,120)])
mapped('zener','183732',50/48,(23,9),[('p','Анод',23,9),('n','Катод (полоса)',23,57)])
mapped('inductor','183912',50/172,(49,44),[('p','1',49,44),('n','2',221,44)])
mapped('photoresistor','183736',10/12,(24,52),[('a','1',24,52),('b','2',36,52)])
mapped('flex-sensor','183957',10/12,(73,521),[('a','1',73,521),('b','2',85,521)])
mapped('resistor-power-5w','184018',50/84,(11,18),[('a','1',11,18),('b','2',95,18)])
# Instruments are external terminals and are not mechanically inserted in a breadboard.
mapped('multimeter','183812',.8,(62,61),[('p','+',72,61),('n','−',62,61)],readout=(11,22,93,22))
components['ammeter']=dict(components['multimeter']);components['ammeter']['pins']=[dict(p) for p in components['multimeter']['pins']]
mapped('voltage-source','184257',.6,(121,193),[('p','+',121,193),('n','−',143,193)],readout=(37,47,113,37))
mapped('signal-generator','184304',.45,(196,259),[('p','+',196,259),('n','−',216,259)],readout=(38,43,119,35))
mapped('oscilloscope','184308',.4,(208,385),[('p','+',208,385),('n','−',187,385)])
mapped('battery-9v','183825',.625,(9,65),[('p','+',9,65),('n','−',9,49)])
mapped('battery-1v5','184154',10/14,(55,29),[('p','+',69,29),('n','−',55,29)])
mapped('battery-3v','184204',.8,(55,20),[('p','+',55,20),('n','−',55,141)])
# Real breadboard contact grids. The full supplied picture has 64 terminal columns.
for id,time,columns,anchor,scale,rails in [('breadboard-mini','184230',17,(52,146),10/(157/16),False),('breadboard-half','184222',30,(32,182.5),10/(283/29),True),('breadboard-full','184217',64,(41,73),10/(616.5/63),True)]:
    pins=[]
    for column in range(1,columns+1):
        for row in range(10):
            y=row*10+(20 if row>=5 else 0)
            if columns!=64:y=-y
            label=chr(65+row)+str(column)
            if columns==64:label=(chr(65+row)+f', без №{column}') if column<=2 else chr(65+row)+str(column-2)
            pins.append((chr(65+row)+str(column),label,(column-1)*10,y))
    count=50 if columns==64 else columns
    if rails:
        xs=([20+g*60+k*10 for g in range(5) for k in range(5)]+[330+g*60+k*10 for g in range(5) for k in range(5)]) if columns==64 else [i*10 for i in range(columns)]
        railRows=[('L-',-40,'−'),('L+',-30,'+'),('R-',140,'−'),('R+',150,'+')] if columns==64 else [('L-',-150,'−'),('L+',-140,'+'),('R-',30,'−'),('R+',40,'+')]
        for rail,y,label in railRows:
            for i,x in enumerate(xs,1):pins.append((rail+str(i),label,x,y))
    prepare(id,time,scale,anchor,pins,topology={'rows':columns,'rails':rails,'railHoles':count if rails else 0,'railSplitAt':26 if columns==64 else 0})
# Uno R3: true socket coordinates and repeated GND contacts.
pins=[]
for n in range(8,14):pins.append((f'D{n}',f'D{n}',452+(13-n)*31,53))
for n in range(8):pins.append((f'D{n}',f'D{n}',875-n*31,53))
for n in range(6):pins.append((f'A{n}',f'A{n}',720+n*31,646))
pins += [('5V','5V',563,646),('3V3','3.3V',532,646),('GND','GND',594,646),('GND2','GND',625,646),('GND3','GND',421,53),('SDA','SDA / A4',359,53),('SCL','SCL / A5',328,53)]
mapped('arduino-uno','183501',10/31,(452,53),pins)
# The photo has extra PE holes; they do not belong to the classic ATmega328P profile.
pins=[]
for n in range(2,13):pins.append((f'D{n}',f'D{n}',92+(12-n)*35,79))
pins += [('D0','D0 / RX',512,79),('D1','D1 / TX',547,79),('D13','D13',92,289)]
for n in range(8):pins.append((f'A{n}',f'A{n}',197+n*35,289))
pins += [('3V3','3.3V',127,289),('5V','5V',477,289),('GND','GND',547,289),('GND2','GND',477,79)]
mapped('arduino-nano','184650',10/35,(92,79),pins)
# Mega: all 54 digital pins and 16 ADC inputs, including the side double header.
pins=[]
for n in range(8,14):pins.append((f'D{n}',f'D{n}',268+(13-n)*18,67))
for n in range(8):pins.append((f'D{n}',f'D{n}',508-n*18,67))
for n in range(14,22):pins.append((f'D{n}',f'D{n}',535+(n-14)*18,67))
for n in range(22,54):pins.append((f'D{n}',f'D{n}',714+(n%2)*18,83+((n-22)//2)*18))
for n in range(16):pins.append((f'A{n}',f'A{n}',410+n*18+(11 if n>=8 else 0),406))
pins += [('5V','5V',324,406),('5V2','5V',270,406),('5V3','5V',714,65),('5V4','5V',732,65),('3V3','3.3V',306,406),('GND','GND',342,406),('GND2','GND',360,406),('GND3','GND',250,67),('GND4','GND',714,371),('GND5','GND',732,371)]
mapped('arduino-mega','184624',10/18,(268,67),pins)
# Assets for later device models are retained but do not make them available.
for id,time,scale in [('slide-switch','183606',.8),('micro-servo','183651',.5),('led-rgb','183658',.8),('vibration-motor','183703',.65),('dc-motor','183708',.5),('transistor-npn-single','183717',.6),('gearmotor','183724',.4),('soil-moisture','183742',.5),('ultrasonic-three-pin','183751',.5),('pir','183756',.6),('piezo','183800',.5),('temperature-tmp36','183805',.8),('photodiode','183920',.5),('light-sensor','183927',.5),('impact-sensor','183952',.5),('ir-receiver','184004',.8),('keypad-4x4','184025',.6),('gas-sensor','184031',.7),('dip-switch-2','184039',.6),('dip-switch-4','184046',.6),('dip-switch-6','184048',.6),('lamp','184055',.35),('encoder-motor','184105',.5),('ir-remote','184114',.4),('lcd-16x2','184126',.5),('lcd-16x2-i2c','184130',.5),('seven-segment-four','184138',.5),('seven-segment','184145',.6),('solar-cell','184159',.4),('attiny-unspecified','184235',.6),('microbit','184242',.5),('microbit-breakout','184248',.5)]:
    prepare(id,time,scale)
fragment=DEST/'chips-fragment.json'
if fragment.is_file():
    chips=json.loads(fragment.read_text())['components']
    for component,data in chips.items():
        source=data['source'];path=args.input_dir/source['input']
        original=Image.open(path).convert('RGBA').crop(source['crop'])
        pixels,processing=remove_background(component,np.array(original))
        Image.fromarray(pixels).save(DEST/data['file'])
        source['processing']=processing;source.pop('background',None)
        if data['pins']:
            for pin in data['pins']:
                x,y=pin['position'];pin['position']=[round(x/10)*10,0 if abs(y)<15 else -30]
            data['contactGeometry']='DIP contacts normalized to 10-unit lead pitch and 30-unit row span; source image retained'
        if component in {'darlington-tip120','mosfet-n-depletion','mosfet-p-depletion','regulator-5v','regulator-3v3'}:
            data['rect']=[0,0,round(33*20/23,5),round(48*20/23,5)]
            data['contactGeometry']='TO-220 artwork scaled for 10-unit lead pitch; corresponding catalog lead positions use the same scale'
        # Simulation support belongs to ComponentCatalog and its tests, not to
        # artwork metadata which survives independently of electrical models.
        data.pop('simulationStatus',None)
    fragment.write_text(json.dumps({'schemaVersion':1,'components':chips},ensure_ascii=False,indent=2)+'\n')
    components.update(chips)
# These supplied front views have no mechanical scale. Fit the artwork
# proportionally inside a hole-grid footprint; the catalog owns the separate
# normalized terminal positions, and the renderer adds visible metal stubs.
for component in ('seven-segment','attiny-unspecified','dip-switch-2','dip-switch-4','dip-switch-6'):
    data=components[component];x,y,width,height=data['rect'];center=(x+width/2,y+height/2)
    factor=(40/width) if component=='attiny-unspecified' else ((50 if component=='seven-segment' else 24)/height)
    width*=factor;height*=factor
    data['rect']=[round(center[0]-width/2,5),round(center[1]-height/2,5),round(width,5),round(height,5)]
    data['contactGeometry']='Artwork fitted proportionally within normalized terminal footprint; source aspect ratio retained and terminal stubs rendered separately'
(DEST/'manifest.json').write_text(json.dumps({'schemaVersion':1,'sceneUnitsPerBreadboardPitch':10,'components':components},ensure_ascii=False,indent=2)+'\n')
print('Prepared',len(components),'component appearances')
