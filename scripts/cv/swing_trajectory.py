"""Bounded screen-space trajectory projection from measured ball centers.

This estimates future image coordinates, not physical 3-D depth. It never adds
projected samples to the track or changes the swing scheduler.
"""
import math
import numpy as np


def project_depth(samples, sizes, target_ns, height):
    """Use inverse measured ball size to constrain perspective acceleration."""
    if sizes is None or len(samples)<6 or len(sizes)!=len(samples):
        return None
    end=samples[-1][0]
    indices=[i for i,s in enumerate(samples) if 0 <= end-s[0] <= 200_000_000]
    if len(indices)<6:
        return None
    recent=[samples[i] for i in indices]
    dimensions=np.asarray([sizes[i] for i in indices],dtype=float)
    span=(end-recent[0][0])/1e6
    horizon=(target_ns-end)/1e6
    if span<70 or not 0<=horizon<=min(400,span*3):
        return None
    if (not np.isfinite(dimensions).all() or dimensions.min()<2 or
            np.max(dimensions.max(axis=1)/dimensions.min(axis=1))>1.8):
        return None
    ts=np.array([(s[0]-end)/1e6/span for s in recent])
    positions=np.array([s[1:] for s in recent],dtype=float)
    if not np.isfinite(positions).all() or not np.all(np.diff(ts)>0) or np.max(np.diff(ts))*span>75:
        return None
    anchor=positions[-1]
    offsets=positions-anchor
    linear=np.column_stack((np.ones(len(ts)),ts))
    quadratic=np.column_stack((np.ones(len(ts)),ts,ts*ts))
    inverse=2/dimensions.mean(axis=1)
    q=np.linalg.lstsq(linear,inverse,rcond=None)[0]
    if not np.isfinite(q).all() or q[0]<=0:
        return None
    c=q[1]/q[0]
    size_error=np.sqrt(np.mean((inverse-linear@q)**2))/q[0]
    if c>=-.06 or size_error>.07 or abs(c)<size_error*3:
        return None
    depth=linear@q/q[0]
    future=horizon/span
    denominator=1+c*future
    if denominator<.25 or np.min(depth)<=0:
        return None
    cx=np.linalg.lstsq(linear,offsets[:,0]*depth,rcond=None)[0]
    cy=np.linalg.lstsq(quadratic,offsets[:,1]*depth,rcond=None)[0]
    fitted=np.column_stack(((linear@cx)/depth,(quadratic@cy)/depth))
    error=np.sqrt(np.mean((offsets-fitted)**2,axis=0))
    uncertainty=2*math.hypot(*error)*max((1+future)**1.5,1/denominator)
    a,b=cx;d,e,f=cy
    vx=(b-a*c)/(span*denominator**2)
    vy=(e-d*c+2*f*future+c*f*future**2)/(span*denominator**2)
    if (max(error)>max(2,height*.004) or uncertainty>height*.05 or
            math.hypot(vx,vy)>height*.008):
        return None
    point=anchor+np.array((np.array((1,future))@cx,
                          np.array((1,future,future*future))@cy))/denominator
    return tuple(map(float,point)) if np.isfinite(point).all() else None


def project_ball(samples, target_ns, height, sizes=None):
    projected=project_depth(samples,sizes,target_ns,height)
    if projected is not None:
        return projected
    if len(samples) < 5:
        return None
    end = samples[-1][0]
    recent = [s for s in samples if 0 <= end-s[0] <= 180_000_000]
    if len(recent) < 5:
        return None
    span = (end-recent[0][0])/1e6
    horizon = (target_ns-end)/1e6
    if not 50 <= span <= 180 or not 0 <= horizon <= min(200, span*1.5):
        return None
    times = np.array([(s[0]-end)/1e6/span for s in recent])
    points = np.array([s[1:] for s in recent], dtype=float)
    if (not np.isfinite(points).all() or not np.all(np.diff(times)>0)
            or np.max(np.diff(times))*span > 75):
        return None
    design = np.column_stack((np.ones(len(times)), times, times*times))
    # A few-pixel detector jitter should not create a large downward/upward
    # acceleration. Robustly downweight isolated position outliers.
    weights = np.ones(len(times))
    for _ in range(2):
        weighted = design*np.sqrt(weights[:,None])
        coeff, _, rank, _ = np.linalg.lstsq(weighted, points*np.sqrt(weights[:,None]), rcond=None)
        if rank < 3 or not np.isfinite(coeff).all():
            return None
        residual = np.linalg.norm(points-design@coeff,axis=1)
        weights = np.minimum(1.0,max(1.5,height*.0015)/np.maximum(residual,1e-6))
    rms = np.sqrt(np.mean((points-design@coeff)**2,axis=0))
    if max(rms) > max(2.0,height*.004):
        return None
    t = horizon/span
    basis = np.array((1,t,t*t))
    uncertainty = np.sqrt(max(0,float(basis@np.linalg.pinv(weighted.T@weighted)@basis))) * max(.5,float(max(rms)))
    velocity = (coeff[1]+2*t*coeff[2])/span
    if uncertainty > height*.025 or math.hypot(*velocity) > height*.008:
        return None
    position = basis@coeff
    return (float(position[0]),float(position[1]))
