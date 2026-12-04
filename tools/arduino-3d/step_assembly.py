from OCP.STEPCAFControl import STEPCAFControl_Reader
from OCP.TDocStd import TDocStd_Document
from OCP.TCollection import TCollection_ExtendedString
from OCP.XCAFDoc import XCAFDoc_DocumentTool,XCAFDoc_ShapeTool
from OCP.TDF import TDF_Label,TDF_LabelSequence
from OCP.TDataStd import TDataStd_Name
from OCP.TopLoc import TopLoc_Location
from OCP.Bnd import Bnd_Box
from OCP.BRepBndLib import BRepBndLib
from OCP.IFSelect import IFSelect_ReturnStatus
from pathlib import Path
import sys
def read(path):
 r=STEPCAFControl_Reader();r.SetColorMode(True);r.SetNameMode(True)
 assert r.ReadFile(str(path))==IFSelect_ReturnStatus.IFSelect_RetDone
 d=TDocStd_Document(TCollection_ExtendedString("MDTV-XCAF"));assert r.Transfer(d)
 return d
def name(l):
 a=TDataStd_Name()
 return a.Get().ToExtString() if l.FindAttribute(TDataStd_Name.GetID_s(),a) else ''
def parts(d):
 st=XCAFDoc_DocumentTool.ShapeTool_s(d.Main())
 seq=TDF_LabelSequence();st.GetFreeShapes(seq)
 def walk(l,base,path):
  p=base.Multiplied(st.GetLocation_s(l));target=TDF_Label()
  if not st.GetReferredShape_s(l,target):target=l
  label=name(target) or name(l)
  children=TDF_LabelSequence();st.GetComponents_s(target,children)
  if children.Length():
   for k in range(1,children.Length()+1):
    yield from walk(children.Value(k),p,path+(label,))
  else:
   shape=st.GetShape_s(target).Located(p)
   if not shape.IsNull():yield path+(label,),shape,target
 for i in range(1,seq.Length()+1):yield from walk(seq.Value(i),TopLoc_Location(),())
def bounds(s):
 b=Bnd_Box();BRepBndLib.Add_s(s,b,False)
 return tuple(round(x,3) for x in b.Get()) if not b.IsVoid() else ()
if __name__=='__main__':
 d=read(Path(sys.argv[1]))
 for i,(path,s,_) in enumerate(parts(d)): print(i,' / '.join(path),bounds(s),flush=True)
