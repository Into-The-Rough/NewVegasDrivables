"""Summarize and plot the local survey without changing game records."""
import ast
import json
import math
from pathlib import Path

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import PolyCollection
import numpy as np
from scipy.ndimage import convolve
from scipy.spatial.transform import Rotation

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'build/wild-horse-scout'
OUTPUT=ROOT/'docs/wild-horse-scout'
STEP=128
RADIUS=5120
RECOMMENDED=[(-60319,-36724),(43592,-7335),(-86086,92243)]


def height(land,x,y):
    gx,gy=math.floor(x/4096),math.floor(y/4096)
    h=land.get((gx,gy))
    if h is None:return float('nan')
    fx,fy=x/128-gx*32,y/128-gy*32
    ix,iy=int(fx),int(fy);tx,ty=fx-ix,fy-iy
    return h[iy,ix]*(1-tx)*(1-ty)+h[iy,ix+1]*tx*(1-ty)+h[iy+1,ix]*(1-tx)*ty+h[iy+1,ix+1]*tx*ty


def nav_height(x,y,tris):
    a,b,c=tris[:,0],tris[:,1],tris[:,2]
    ab=b-a;ac=c-a;det=ab[:,0]*ac[:,1]-ab[:,1]*ac[:,0]
    good=abs(det)>1e-6;safe=np.where(good,det,1)
    u=((x-a[:,0])*ac[:,1]-(y-a[:,1])*ac[:,0])/safe
    v=(ab[:,0]*(y-a[:,1])-ab[:,1]*(x-a[:,0]))/safe
    good&=(u>=-1e-5)&(v>=-1e-5)&(u+v<=1+1e-5)
    return (a[:,2]+u*ab[:,2]+v*ac[:,2])[good]


def analyse(i):
    site=json.loads((SOURCE/f'site{i}.json').read_text())
    pin=np.array(site['pin']);land={ast.literal_eval(k):np.array(v['heights']) for k,v in site['land'].items()}
    xs=np.arange(pin[0]-RADIUS,pin[0]+RADIUS+1,STEP)
    ys=np.arange(pin[1]-RADIUS,pin[1]+RADIUS+1,STEP)
    X,Y=np.meshgrid(xs,ys);Z=np.array([[height(land,x,y)for x in xs] for y in ys])
    dx,dy=np.gradient(Z,STEP);slope=np.degrees(np.arctan(np.hypot(dx,dy)))
    nav=np.zeros_like(Z,dtype=bool);navz=np.full_like(Z,np.nan);triangles=[];origins=[]
    for mesh in site['navmeshes']:
        verts=np.array(mesh['vertices']);ts=np.array(mesh['triangles'],dtype=int)[:,:3]
        ts=ts[np.all((ts>=0)&(ts<len(verts)),axis=1)]
        t=verts[ts]
        keep=(t[:,:,0].max(1)>=xs[0])&(t[:,:,0].min(1)<=xs[-1])&(t[:,:,1].max(1)>=ys[0])&(t[:,:,1].min(1)<=ys[-1])
        triangles.extend(t[keep]);origins.extend([mesh['id']]*int(keep.sum()))
    triangles=np.array(triangles)
    for t in triangles:
        ix0=max(0,int(math.ceil((t[:,0].min()-xs[0])/STEP)));ix1=min(len(xs)-1,int(math.floor((t[:,0].max()-xs[0])/STEP)))
        iy0=max(0,int(math.ceil((t[:,1].min()-ys[0])/STEP)));iy1=min(len(ys)-1,int(math.floor((t[:,1].max()-ys[0])/STEP)))
        if ix1<ix0 or iy1<iy0:continue
        s=np.s_[iy0:iy1+1,ix0:ix1+1];a,b,c=t;ab=b-a;ac=c-a;det=ab[0]*ac[1]-ab[1]*ac[0]
        if abs(det)<1e-6:continue
        u=((X[s]-a[0])*ac[1]-(Y[s]-a[1])*ac[0])/det
        v=(ab[0]*(Y[s]-a[1])-ab[1]*(X[s]-a[0]))/det
        z=a[2]+u*ab[2]+v*ac[2]
        hit=(u>=0)&(v>=0)&(u+v<=1)&(abs(z-Z[s])<180)
        nav[s]|=hit;navz[s]=np.where(hit,z,navz[s])
    offsets=np.arange(-7,8);kx,ky=np.meshgrid(offsets,offsets);kernel=(kx*kx+ky*ky <= (600/STEP)**2).astype(float)
    coverage=convolve(nav.astype(float),kernel,mode='constant',cval=0)/kernel.sum()
    gentle=convolve((slope<20).astype(float),kernel,mode='constant',cval=0)/kernel.sum()
    distances=np.hypot(X-pin[0],Y-pin[1]);eligible=nav&(coverage>=.85)&(gentle>=.90)&(slope<12)&(distances<=4000)
    actors=[r for r in site['refs'] if r['type'] in ('ACRE','ACHR')]
    if actors:
        nearest_actor=np.minimum.reduce([np.hypot(X-r['pose'][0],Y-r['pose'][1])for r in actors])
    else:nearest_actor=np.full_like(X,12000,dtype=float)
    score=distances+(1-coverage)*3000+(1-gentle)*2500+np.maximum(0,2500-nearest_actor)*1.3
    candidates=[]
    for flat in np.argsort(np.where(eligible,score,np.inf),axis=None):
        iy,ix=np.unravel_index(flat,X.shape)
        if not eligible[iy,ix]:break
        x,y=float(X[iy,ix]),float(Y[iy,ix])
        if any(math.hypot(x-c['xyz'][0],y-c['xyz'][1])<700 for c in candidates):continue
        candidates.append({'xyz':[int(x),int(y),round(float(navz[iy,ix]),2)],'shift':round(float(distances[iy,ix]),1),
                           'slope_deg':round(float(slope[iy,ix]),1),'nav_coverage_600':round(float(coverage[iy,ix]),3),
                           'gentle_coverage_600':round(float(gentle[iy,ix]),3),'nearest_actor':round(float(nearest_actor[iy,ix]),1)})
        if len(candidates)==8:break
    mid=len(xs)//2
    result={k:site[k] for k in ('herd','pin','cell','cell_edid','grid','z')}
    rx,ry=RECOMMENDED[i-1];rix=int((rx-xs[0])/STEP);riy=int((ry-ys[0])/STEP)
    result['recommended']={'xyz':[rx,ry,round(float(navz[riy,rix]),2)],'shift':round(math.hypot(rx-pin[0],ry-pin[1]),1),'slope_deg':round(float(slope[riy,rix]),1),'nav_coverage_600':round(float(coverage[riy,rix]),3),'gentle_coverage_600':round(float(gentle[riy,rix]),3),'nearest_actor':round(float(nearest_actor[riy,rix]),1)}
    result.update(slope_deg=round(float(slope[mid,mid]),2),nav_at_pin=[round(float(v),2)for v in nav_height(*pin,triangles)],
                  nav_coverage_600=round(float(coverage[mid,mid]),3),gentle_coverage_600=round(float(gentle[mid,mid]),3),
                  candidates=candidates,actors=actors,nearest_refs=site['refs'][:25])
    plt.style.use('dark_background')
    fig,ax=plt.subplots(figsize=(10,9),dpi=140)
    fig.patch.set_facecolor('#151e18');ax.set_facecolor('#151e18')
    ax.contourf(X,Y,Z,levels=25,cmap='gist_earth',alpha=.65)
    contours=ax.contour(X,Y,Z,levels=np.arange(math.floor(np.nanmin(Z)/200)*200,np.nanmax(Z)+200,200),colors='#eee4bf',linewidths=.4,alpha=.4)
    ax.clabel(contours,inline=True,fontsize=6,fmt='%d')
    ax.add_collection(PolyCollection(triangles[:,:,:2],facecolor='#81cfa5',edgecolor='#a6f2c3',linewidth=.15,alpha=.18))
    actor_labels=[]
    for r in site['refs']:
        x,y,z=r['pose'][:3]
        if abs(x-pin[0])>RADIUS or abs(y-pin[1])>RADIUS:continue
        name=r['base'].get('edid') or ''
        if r['type'] in ('ACRE','ACHR'):
            ax.scatter(x,y,c='#ff7479',s=35,marker='^',zorder=8)
            label=next((label for token,label in [('Gecko','Geckos'),('Cazador','Cazadores'),('Cyberdog','Cyberdog (mod)'),('YaoGuai','Yao guai (mod)'),('Mantis','Mantises'),('TrooperDead','NCR remains'),('Legion','Legion ambush / patrol')]if token in name),name)
            if r['distance']<6000 and not any(old==label and math.hypot(x-ox,y-oy)<950 for old,ox,oy in actor_labels):
                actor_labels.append((label,x,y));ax.annotate(label,(x,y),xytext=(5,6),textcoords='offset points',fontsize=7,color='#ffc4c4',zorder=8,clip_on=True)
        elif 'bounds'in r['base'] and any(w in name.lower() for w in ('rock','cliff','road','shack','building','collision')):
            lo=np.array(r['base']['bounds'][:3]);hi=np.array(r['base']['bounds'][3:]);corners=np.array([[a,b,c]for a in (lo[0],hi[0])for b in (lo[1],hi[1])for c in (lo[2],hi[2])])
            points=(corners*r['scale'])@Rotation.from_euler('XYZ',-np.array(r['pose'][3:])).as_matrix().T+r['pose'][:3]
            lower=points.min(0);upper=points.max(0)
            if upper[2]<height(land,x,y)-100:continue
            ax.add_patch(plt.Rectangle(lower[:2],*(upper-lower)[:2],facecolor='#e6a257' if 'collision' not in name.lower() else '#ed598e',edgecolor='none',alpha=.17))
    ax.scatter(*pin,c='#ffd27d',edgecolors='#151e18',marker='X',s=140,zorder=10,label='Your map pin')
    ax.add_patch(plt.Circle(pin,600,fill=False,ls='--',lw=1.2,color='#ffd27d',zorder=9))
    ax.annotate('',xy=(rx,ry),xytext=pin,arrowprops={'arrowstyle':'->','color':'#93eced','lw':2},zorder=9)
    ax.scatter(rx,ry,c='#93eced',s=150,edgecolor='#131e18',zorder=10,label='Suggested herd area')
    ax.add_patch(plt.Circle((rx,ry),600,fill=False,ls='--',lw=1.2,color='#93eced',zorder=9))
    ax.set_xlim(xs[0],xs[-1]);ax.set_ylim(ys[0],ys[-1]);ax.set_aspect('equal');ax.ticklabel_format(style='plain',useOffset=False)
    ax.set_xlabel('World X');ax.set_ylabel('World Y · north ↑');ax.set_title(f'Herd {i} · terrain and existing navigation',loc='left',fontsize=14,pad=15)
    ax.legend(loc='lower right',fontsize=8)
    fig.text(.10,.03,'Green: navigation mesh   Tan boxes: scenery bounds   Pink triangles: potential actor / creature spawns\nDashed circle: 600-unit starting area   Cyan: suggested area after scouting',fontsize=8,color='#d3ded3')
    fig.subplots_adjust(bottom=.13,top=.93,left=.11,right=.97)
    OUTPUT.mkdir(parents=True,exist_ok=True);fig.savefig(OUTPUT/f'herd-{i}.png');plt.close(fig)
    return result


def main():
    reports=[analyse(i)for i in range(1,4)]
    (OUTPUT/'survey.json').write_text(json.dumps(reports,indent=2))
    for r in reports:
        print(json.dumps({k:r[k]for k in ('herd','z','slope_deg','nav_at_pin','nav_coverage_600','gentle_coverage_600','candidates')},indent=2))

if __name__=='__main__':main()
