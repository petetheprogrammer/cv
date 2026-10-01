"""CUDA meter localization and bounded source-pixel ribbon measurement.

The model proposes a rectangle; visible rails, both head diagonals and a white
fill with a bottom notch must still support an observation. This module has no
controller access and never calculates or transmits a release deadline.
"""
import hashlib
import json
from pathlib import Path
import time
import cv2
import numpy as np

def measure_meter(frame,box):
    fh,fw=frame.shape[:2];bx0,by0,bx1,by1=map(float,box);bw=bx1-bx0;bh=by1-by0
    if not (15<=bw<=85 and 90<=bh<=350 and 2.5<=bh/bw<=9):return None
    pad=max(12,int(bw*.5));ox=max(0,int(bx0)-pad);oy=max(0,int(by0)-pad)
    ex=min(fw,int(bx1)+pad+1);ey=min(fh,int(by1)+pad+1)
    if bx0<=1 or by0<=1 or bx1>=fw-1 or by1>=fh-1:return None
    crop=frame[oy:ey,ox:ex];gray=cv2.cvtColor(crop,cv2.COLOR_BGR2GRAY).astype(np.float32);hsv=cv2.cvtColor(crop,cv2.COLOR_BGR2HSV)
    x0,x1,y0,y1=bx0-ox,bx1-ox,by0-oy,by1-oy;cx=(x0+x1)/2
    ya,yb=int(y0+bh*.18),int(y1-bh*.18)
    neutral=(hsv[ya:yb,:,1]<=100)&(hsv[ya:yb,:,2]>=75)
    left_diff=np.maximum(0,gray[ya:yb,:-2]-gray[ya:yb,2:])*neutral[:,:-2]
    right_diff=np.maximum(0,gray[ya:yb,2:]-gray[ya:yb,:-2])*neutral[:,2:]
    ls=(left_diff>12).mean(axis=0)+np.minimum(left_diff,80).mean(axis=0)/80
    rs=np.pad((right_diff>12).mean(axis=0)+np.minimum(right_diff,80).mean(axis=0)/80,(2,0))
    pairs=[]
    for left in range(max(2,int(x0)-5),min(gray.shape[1]-3,int(cx-bw*.2))):
        if ls[left]<.7:continue
        for right in range(max(2,int(cx+bw*.2)),min(gray.shape[1]-3,int(x1)+6)):
            width=right-left
            if rs[right]<.7 or not max(bh*.12,bw*.5)<=width<=bw*1.1:continue
            pairs.append((float(ls[left]+rs[right]-.8*abs(width-bw*.75)/bw-.5*abs((left+right)/2-cx)/bw),left,right))
    pairs.sort(reverse=True)
    fitted=[]
    for rail_score,left,right in pairs[:16]:
        center=(left+right)/2;width=right-left
        ks=np.arange(3,max(5,int(width/2)-2));xl=np.rint(center-ks).astype(int);xr=np.rint(center+ks).astype(int)
        if len(ks)<4:continue
        apexes=np.arange(max(1,int(y0)-7),min(gray.shape[0]-int(ks[-1])-3,int(y0+bh*.16)+1))
        if not len(apexes):continue
        ys=apexes[:,None]+ks[None,:]
        diffl=gray[ys,xl]-gray[ys+2,xl];diffr=gray[ys,xr]-gray[ys+2,xr]
        goodl=(diffl>10)&(hsv[ys,xl,1]<=100)&(hsv[ys,xl,2]>=75)
        goodr=(diffr>10)&(hsv[ys,xr,1]<=100)&(hsv[ys,xr,2]>=75)
        support=np.minimum(goodl.mean(axis=1),goodr.mean(axis=1))
        scores=support+(np.minimum(np.maximum(diffl,0),100).mean(axis=1)+np.minimum(np.maximum(diffr,0),100).mean(axis=1))/200
        scores[support<.5]=-1
        head_score=float(scores.max())
        if head_score<0:continue
        apex=int(apexes[np.flatnonzero(scores==head_score)[-1]])
        # Inner side of the bright head stroke; the peak isn't inferred from
        # the model's rectangle or the green cap.
        target=apex+2
        ix0,ix1=left+2,right-1
        if ix1-ix0<6:continue
        white=cv2.inRange(hsv[target:min(gray.shape[0],int(y1)+5),ix0:ix1],(0,0,165),(179,80,255))
        columns=np.arange(ix0,ix1)
        white[np.arange(target,target+white.shape[0])[:,None]<=apex+np.abs(columns-center)[None,:]+1]=0
        count,labels,stats,_=cv2.connectedComponentsWithStats(white,connectivity=8)
        for label,stat in enumerate(stats[1:],1):
            wx,wy,ww,wh,area=map(int,stat)
            if wh<max(5,width*.2) or area<max(15,ww*wh*.5):continue
            component=labels[wy:wy+wh,wx:wx+ww]==label
            mid=int(round(center-ix0-wx))
            if not 1<=mid<ww-1:continue
            bottoms=np.where(component.any(axis=0),wh-1-np.argmax(component[::-1],axis=0),-1)
            bottom=int(np.median(bottoms[max(0,mid-1):min(ww,mid+2)]))
            if bottom<0:continue
            full_bottom=target+wy+bottom
            if not y1-width*1.0<=full_bottom<=y1-width*.15:continue
            # Measure the real white notch around the center, not background
            # fragments that happen to touch the connected component.
            inset=max(2,int(width*.18));la=max(0,mid-inset);ra=min(ww-1,mid+inset)
            if min(bottoms[la],bottoms[ra])-bottom<max(2,width*.08):continue
            if abs(int(bottoms[la])-int(bottoms[ra]))>max(4,width*.2):continue
            tops=np.where(component.any(axis=0),np.argmax(component,axis=0),wh)
            tip=target+wy+int(np.median(tops[max(0,mid-1):min(ww,mid+2)]))
            if not target<=tip<=full_bottom-4:continue
            measured=dict(x=ox+left,y=oy+target,width=width+1,height=float(oy+int(y1)-(oy+target)),
                tip_y=float(oy+tip),entry_y=float(oy+target),bar_bottom_y=float(oy+full_bottom),score=float(min(1,head_score/2)),
                fit_score=rail_score+head_score)
            fitted.append(measured)
    return max(fitted,key=lambda r:r['fit_score']) if fitted else None


def decode_meter(output,size,scale,left,top,shape,confidence):
    if (not isinstance(output,np.ndarray) or output.ndim!=3 or output.shape[0]!=1
            or output.shape[1]!=5 or not 0<output.shape[2]<=100000 or not np.isfinite(output).all()):
        raise ValueError('Expected finite single-class YOLO [1,5,N] meter output')
    rows=output[0].T.astype(np.float32,copy=False)
    if np.any((rows[:,4]<0)|(rows[:,4]>1)):raise ValueError('Invalid meter confidence')
    indices=np.flatnonzero((rows[:,4]>=confidence)&(rows[:,2]>0)&(rows[:,3]>0))
    indices=indices[np.argsort(-rows[indices,4],kind='stable')]
    height,width=shape[:2];found=[]
    for i in indices[:1000]:
        x,y,w,h,score=rows[i]
        box=np.array([(x-w/2-left)/scale,(y-h/2-top)/scale,(x+w/2-left)/scale,(y+h/2-top)/scale],dtype=float)
        # Endpoints outside the source or in the excluded top third are not
        # clipped into plausible meters. This also rejects edge-truncated bars.
        if box[0]<=1 or box[1]<height/3 or box[2]>=width-1 or box[3]>=height-1:continue
        bw,bh=box[2]-box[0],box[3]-box[1]
        if not (15<=bw<=85 and 90<=bh<=350 and 2.5<=bh/bw<=9):continue
        duplicate=False
        for prior,_ in found:
            extent=np.maximum(0,np.minimum(box[2:],prior[2:])-np.maximum(box[:2],prior[:2]));intersection=float(extent.prod())
            overlap=intersection/max(1e-9,bw*bh+float((prior[2:]-prior[:2]).prod())-intersection)
            if overlap>.45:duplicate=True;break
        if not duplicate:found.append((box,float(score)))
        if len(found)>=16:break
    return found


class MeterModel:
    def __init__(self,manifest_path,confidence=.45):
        if not isinstance(manifest_path,str) or not manifest_path:raise ValueError('Choose a meter model JSON')
        if not isinstance(confidence,(int,float)) or isinstance(confidence,bool) or not .05<=confidence<=1:
            raise ValueError('meter_confidence must be between 0.05 and 1')
        path=Path(manifest_path).resolve(strict=True)
        if path.stat().st_size>65536:raise ValueError('Meter manifest is too large')
        meta=json.loads(path.read_text(encoding='utf-8-sig'))
        if (meta.get('schema')!='apollo.aim-model/1' or meta.get('output')!='yolov8'
                or meta.get('classes')!=['meter'] or meta.get('target_classes')!=['meter']
                or meta.get('preprocessing')!='letterbox'):
            raise ValueError('Choose a single-class meter detection model with letterbox preprocessing')
        self.size=meta.get('input_size')
        if type(self.size) is not int or not 320<=self.size<=960 or self.size%32:raise ValueError('Invalid meter input size')
        model=(path.parent/meta['model']).resolve(strict=True)
        if model.suffix.lower()!='.onnx' or model.stat().st_size>128*1024*1024:raise ValueError('Expected a local meter ONNX model of at most 128 MiB')
        with model.open('rb') as stream:checksum=hashlib.file_digest(stream,'sha256').hexdigest()
        if checksum!=meta.get('sha256'):raise ValueError('Meter model checksum mismatch')
        from apollo_cv.cuda import prepare_cuda
        ort=prepare_cuda()
        if 'CUDAExecutionProvider' not in ort.get_available_providers():raise RuntimeError('The meter model requires ONNX Runtime CUDA')
        options=ort.SessionOptions();options.intra_op_num_threads=2;options.log_severity_level=3
        self.session=ort.InferenceSession(str(model),sess_options=options,
            providers=[('CUDAExecutionProvider',{'device_id':0}),'CPUExecutionProvider'])
        if self.session.get_providers()[0]!='CUDAExecutionProvider':raise RuntimeError('Meter CUDA initialization failed; CPU inference fallback is disabled')
        self.session.disable_fallback()
        inputs=self.session.get_inputs();outputs=self.session.get_outputs()
        if len(inputs)!=1 or inputs[0].type not in ('tensor(float)','tensor(float16)') or inputs[0].shape!=[1,3,self.size,self.size] or len(outputs)!=1:
            raise ValueError('Expected a static float32 or float16 batch-1 meter ONNX model')
        self.dtype=np.float16 if inputs[0].type=='tensor(float16)' else np.float32
        self.input_name=inputs[0].name;self.confidence=float(confidence);self.last_ms=0.
        warm=self.session.run(None,{self.input_name:np.zeros((1,3,self.size,self.size),self.dtype)})[0]
        decode_meter(warm,self.size,1.,0,0,(self.size,self.size),1.)
        self.name=model.name

    def detect(self,frame):
        started=time.perf_counter_ns();h,w=frame.shape[:2];scale=min(self.size/w,self.size/h)
        nw,nh=round(w*scale),round(h*scale);left=(self.size-nw)//2;top=(self.size-nh)//2
        canvas=np.full((self.size,self.size,3),114,np.uint8)
        canvas[top:top+nh,left:left+nw]=cv2.resize(frame,(nw,nh),interpolation=cv2.INTER_LINEAR)
        tensor=(np.ascontiguousarray(canvas[:,:,::-1].transpose(2,0,1)[None],dtype=np.float32)/255.).astype(self.dtype,copy=False)
        output=self.session.run(None,{self.input_name:tensor})[0]
        found=decode_meter(output,self.size,scale,left,top,frame.shape,self.confidence)
        self.last_ms=(time.perf_counter_ns()-started)/1e6
        return found

    def close(self):self.session=None
