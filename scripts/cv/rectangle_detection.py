"""Raw HUD rectangle measurements; no timing or controller logic.

Temporal confirmation and adoption belong to the native consumer.
"""
from dataclasses import dataclass
import math
import cv2
import numpy as np


@dataclass(frozen=True)
class RectangleDetection:
    box: tuple
    score: float


def find_rectangle(frame, hint):
    height, width = frame.shape[:2]
    x,y,w,h = hint
    cx,cy = x+w/2,y+h/2
    # Hitter height can change substantially; avoid the corner feedback HUD,
    # scoreboard and batting menus while allowing the center zone to resize.
    rx,ry = max(.12,w*.85),max(.20,h*.85)
    x0,x1 = round(max(0,cx-rx)*width),round(min(1,cx+rx)*width)
    y0,y1 = round(max(.25,cy-ry)*height),round(min(.96,cy+ry)*height)
    if x1-x0<20 or y1-y0<20:
        return None
    crop=frame[y0:y1,x0:x1]
    scale=min(1,640/max(crop.shape[:2]))
    if scale<1:
        crop=cv2.resize(crop,None,fx=scale,fy=scale,interpolation=cv2.INTER_AREA)
    gray=cv2.cvtColor(crop,cv2.COLOR_BGR2GRAY)
    edges=cv2.Canny(gray,35,90)
    contours,_=cv2.findContours(edges,cv2.RETR_LIST,cv2.CHAIN_APPROX_SIMPLE)
    rectangles=[]
    for contour in contours:
        left,top,bw,bh=cv2.boundingRect(contour)
        nw,nh=bw/scale/width,bh/scale/height
        if not (.035<=nw<=.23 and .07<=nh<=.45 and .4<=bw/bh<=1.2):
            continue
        perimeter=cv2.arcLength(contour,True)
        corners=cv2.approxPolyDP(contour,.015*perimeter,True)
        if len(corners)!=4 or not cv2.isContourConvex(corners):
            continue
        if cv2.contourArea(contour)/(bw*bh)<.92:
            continue
        right,bottom=left+bw-1,top+bh-1
        ideal=np.array(((left,top),(right,top),(right,bottom),(left,bottom)))
        tolerance=max(2,3*height/1080*scale)
        if any(np.min(np.linalg.norm(ideal-p[0],axis=1))>tolerance for p in corners):
            continue
        rectangles.append((left,top,bw,bh))
    # The field or a player's silhouette can join a HUD contour. Recover its
    # geometry from the two upright borders, still requiring all four sides.
    lines=cv2.HoughLinesP(edges,1,np.pi/180,threshold=45,
        minLineLength=max(25,round(height*.075*scale)),maxLineGap=max(4,round(height*.008*scale)))
    verticals=[]
    if lines is not None:
        for ax,ay,bx,by in lines[:,0]:
            if abs(ax-bx)<=2 and abs(ay-by)>=height*.075*scale:
                verticals.append((int(round((ax+bx)/2)),int(min(ay,by)),int(max(ay,by))))
    merged=[]
    for x,top,bottom in sorted(verticals):
        match=next((i for i,(mx,mt,mb) in enumerate(merged)
                    if abs(mx-x)<=3 and max(mt,top)<=min(mb,bottom)+12),None)
        if match is None:
            merged.append((x,top,bottom))
        else:
            mx,mt,mb=merged[match]
            merged[match]=(min(mx,x) if x<crop.shape[1]/2 else max(mx,x),min(mt,top),max(mb,bottom))
    verticals=sorted(merged,key=lambda v:-(v[2]-v[1]))[:20]
    tolerance=max(4,round(height*.005*scale))
    for index,(a,at,ab) in enumerate(verticals):
        for b,bt,bb in verticals[index+1:]:
            if abs(at-bt)>tolerance or abs(ab-bb)>tolerance:
                continue
            left,right=sorted((a,b));top,bottom=round((at+bt)/2),round((ab+bb)/2)
            bw,bh=right-left+1,bottom-top+1
            nw,nh=bw/scale/width,bh/scale/height
            if .035<=nw<=.23 and .07<=nh<=.45 and .4<=bw/bh<=1.2:
                rectangles.append((left,top,bw,bh))
    candidates=[]
    for left,top,bw,bh in rectangles:
        right,bottom=left+bw-1,top+bh-1
        # Require continuous support on each side, not a rectangular extent
        # around a player, a ball marker, or disconnected field markings.
        pad=max(2,round(2*height/1080*scale))
        inset=max(3,round(min(bw,bh)*.06))
        def vertical(at):
            return float((edges[top+inset:bottom-inset,max(0,at-pad):at+pad+1]>0).any(axis=1).mean())
        def horizontal(at):
            return float((edges[max(0,at-pad):at+pad+1,left+inset:right-inset]>0).any(axis=0).mean())
        support=min(vertical(left),vertical(right),horizontal(top),horizontal(bottom))
        if support<.78:
            continue
        # Border center is just inside the outer Canny contour.
        border=max(.5,1.5*height/1080*scale)
        box=((x0+(left+border)/scale)/width,(y0+(top+border)/scale)/height,
             (bw-1-2*border)/scale/width,(bh-1-2*border)/scale/height)
        distance=math.hypot((box[0]+box[2]/2-cx)/rx,(box[1]+box[3]/2-cy)/ry)
        score=support-.12*distance
        candidates.append(RectangleDetection(box,score))
    candidates.sort(key=lambda c:-c.score)
    if not candidates:
        return None
    best=candidates[0]
    def overlap_ratio(a,b):
        overlap=max(0,min(a[0]+a[2],b[0]+b[2])-max(a[0],b[0]))*max(0,min(a[1]+a[3],b[1]+b[3])-max(a[1],b[1]))
        union=a[2]*a[3]+b[2]*b[3]-overlap
        return overlap/union if union>0 else 0
    # Prefer the outside contour before insetting to the border center. An
    # inner contour must not shrink the estimated zone by the line thickness.
    equivalents=[c for c in candidates if best.score-c.score<.05 and overlap_ratio(best.box,c.box)>.82]
    best=max(equivalents,key=lambda c:c.box[2]*c.box[3])
    for other in candidates:
        if overlap_ratio(best.box,other.box)>.82:
            continue
        if best.score-other.score<.12:
            return None
    return best
