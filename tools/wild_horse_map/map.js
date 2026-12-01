'use strict';
const data = JSON.parse(document.getElementById('mapData').textContent);
const canvas = document.getElementById('map');
const ctx = canvas.getContext('2d');
const viewport = document.getElementById('viewport');
const image = document.getElementById('mapImage');
const $ = id => document.getElementById(id);
const colors = ['#f7c56c', '#74dcd3', '#d1a2ff'];
const storageKey = 'drivables-wild-horse-picker-v1';
const major = new Set(['Goodsprings', 'Goodsprings Source', 'Primm', 'Nipton', 'Mojave Outpost', 'Novac', 'Wolfhorn Ranch', 'The Strip North Gate', 'Freeside North Gate', 'Camp McCarran', 'Nellis Air Force Base', 'Bitter Springs', 'Hoover Dam', 'Boulder City', 'Cottonwood Cove', 'Camp Searchlight', 'Camp Golf', 'Jacobstown', 'Red Rock Canyon', 'Spring Mt. Ranch State Park', 'Quarry Junction', '188 Trading Post', 'Camp Forlorn Hope', 'Brooks Tumbleweed Ranch']);
let width = 0, height = 0, view = {x: 0, y: 0, size: 1}, fitSize = 1;
let pins = [null, null, null], selected = 0, history = [], focused = null, hover = null, drag = null;
let queued = false;
const pointers = new Set();

function project(x, y) {
    const b = data.bounds;
    return {u: data.border + data.area * (x - b.west) / (b.east - b.west),
        v: data.border + data.area * (b.north - y) / (b.north - b.south)};
}
function unproject(u, v) {
    const b = data.bounds;
    return {x: Math.round(b.west + (u - data.border) / data.area * (b.east - b.west)),
        y: Math.round(b.north - (v - data.border) / data.area * (b.north - b.south))};
}
function screen(p) {
    const uv = project(p.x, p.y);
    return {x: view.x + uv.u * view.size, y: view.y + uv.v * view.size};
}
function cursor(event) {
    const r = canvas.getBoundingClientRect();
    return {x: event.clientX - r.left, y: event.clientY - r.top};
}
function worldAt(point) {
    const u = (point.x - view.x) / view.size, v = (point.y - view.y) / view.size;
    return u >= 0 && u <= 1 && v >= 0 && v <= 1 ? unproject(u, v) : null;
}
function closest(point) {
    return data.landmarks.reduce((best, mark) => {
        const distance = Math.hypot(mark.x - point.x, mark.y - point.y);
        return !best || distance < best.distance ? {mark, distance} : best;
    }, null);
}
function nearestText(point) {
    const nearest = closest(point);
    const dx = point.x - nearest.mark.x, dy = point.y - nearest.mark.y;
    if (nearest.distance < 600) return `At ${nearest.mark.name}`;
    const angle = Math.atan2(dx, dy);
    const direction = ['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'][(Math.round(angle / (Math.PI / 4)) + 8) % 8];
    return `${direction} of ${nearest.mark.name}`;
}
function requestDraw() {
    if (queued) return;
    queued = true;
    requestAnimationFrame(() => {queued = false; draw();});
}
function circle(x, y, radius, fill, stroke) {
    ctx.beginPath(); ctx.arc(x, y, radius, 0, Math.PI * 2);
    if (fill) {ctx.fillStyle = fill; ctx.fill();}
    if (stroke) {ctx.strokeStyle = stroke; ctx.stroke();}
}
function draw() {
    const dpr = window.devicePixelRatio || 1;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, width, height);
    ctx.fillStyle = '#07100a'; ctx.fillRect(0, 0, width, height);
    if (image.complete && image.naturalWidth) {
        ctx.globalAlpha = 0.84;
        ctx.drawImage(image, view.x, view.y, view.size, view.size);
        ctx.globalAlpha = 1;
    }
    const visible = data.landmarks.map(mark => ({mark, ...screen(mark)}))
        .filter(p => p.x > 5 && p.x < width - 5 && p.y > 5 && p.y < height - 5);
    ctx.lineWidth = 1;
    for (const p of visible) circle(p.x, p.y, major.has(p.mark.name) ? 3 : 2, '#b1c6aa', '#101b12');
    const occupied = [];
    if ($('labels').checked) {
        visible.sort((a, b) => Number(major.has(b.mark.name)) - Number(major.has(a.mark.name)));
        ctx.font = '12px system-ui, sans-serif';
        for (const p of visible) {
            if (hover === p.mark || focused === p.mark) continue;
            if (!major.has(p.mark.name) && view.size < fitSize * 1.8) continue;
            const textWidth = ctx.measureText(p.mark.name).width;
            const x = p.x + textWidth + 12 > width ? p.x - textWidth - 10 : p.x + 7;
            const box = {x: x - 3, y: p.y - 11, w: textWidth + 6, h: 18};
            if (box.x < 0 || box.y < 0 || box.y + box.h > height - 45) continue;
            if (occupied.some(b => box.x < b.x+b.w+4 && box.x+box.w+4 > b.x && box.y < b.y+b.h+3 && box.y+box.h+3 > b.y)) continue;
            occupied.push(box);
            ctx.fillStyle = '#07120de6'; ctx.fillRect(box.x, box.y, box.w, box.h);
            ctx.fillStyle = major.has(p.mark.name) ? '#e1ead6' : '#b9ccb1';
            ctx.fillText(p.mark.name, x, p.y + 2);
        }
    }
    if (focused) {
        const p = screen(focused); ctx.lineWidth = 2;
        circle(p.x, p.y, 11, null, '#fff5c5');
        ctx.fillStyle = '#fff5c5'; ctx.font = 'bold 13px system-ui';
        const x = Math.min(width - ctx.measureText(focused.name).width - 10, Math.max(10, p.x + 16));
        ctx.strokeStyle = '#07120d'; ctx.lineWidth = 5;
        ctx.strokeText(focused.name, x, p.y - 12); ctx.fillText(focused.name, x, p.y - 12);
    }
    pins.forEach((pin, index) => {
        if (!pin) return;
        const p = screen(pin);
        ctx.lineWidth = 2;
        if (index === selected) circle(p.x, p.y, 22, '#07120d60', colors[index]);
        circle(p.x, p.y, 15, colors[index], '#121b13');
        ctx.fillStyle = '#142017'; ctx.font = 'bold 15px system-ui';
        ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
        ctx.fillText(String(index+1), p.x, p.y);
        ctx.textAlign = 'left'; ctx.textBaseline = 'alphabetic';
    });
}
function fit() {
    fitSize = Math.min(width, height) - 18;
    view = {x: (width-fitSize)/2, y: (height-fitSize)/2, size: fitSize};
    requestDraw();
}
function resize() {
    const oldWidth = width, oldHeight = height;
    width = viewport.clientWidth; height = viewport.clientHeight;
    const dpr = window.devicePixelRatio || 1;
    canvas.width = Math.round(width*dpr); canvas.height = Math.round(height*dpr);
    if (!oldWidth) fit();
    else {
        const u = (oldWidth/2 - view.x)/view.size, v = (oldHeight/2 - view.y)/view.size;
        const ratio = view.size/fitSize;
        fitSize = Math.min(width, height)-18; view.size = fitSize*ratio;
        view.x = width/2-u*view.size; view.y = height/2-v*view.size;
        requestDraw();
    }
}
function zoom(factor, x=width/2, y=height/2) {
    const size = Math.max(fitSize, Math.min(fitSize*9, view.size*factor));
    const scale = size/view.size;
    view.x = x-(x-view.x)*scale; view.y = y-(y-view.y)*scale; view.size = size;
    requestDraw();
}
function persist() {
    try {localStorage.setItem(storageKey, JSON.stringify({pins, selected, notes: $('notes').value}));}
    catch (_) { $('status').textContent = 'Browser storage is unavailable. Copy or save your choices before closing.'; }
}
function remember() {
    history.push(JSON.stringify({pins, selected}));
    if (history.length > 40) history.shift();
}
function exportText() {
    const rows = ['Wild horse herd locations', 'Worldspace: WastelandNV (000DA726)', 'Map selections for scouting; ground height still to check.', ''];
    pins.forEach((pin, i) => {
        rows.push(pin ? `Herd ${i+1}: X ${pin.x}, Y ${pin.y} — ${nearestText(pin)}` : `Herd ${i+1}: not selected`);
    });
    if ($('notes').value.trim()) rows.push('', `Notes: ${$('notes').value.trim()}`);
    return rows.join('\n');
}
function update() {
    const container = $('herds'); container.replaceChildren();
    pins.forEach((pin, i) => {
        const button = document.createElement('button');
        button.className = `herd${selected===i ? ' active' : ''}`;
        button.style.setProperty('--pin', colors[i]); button.dataset.herd = i;
        button.setAttribute('aria-pressed', String(selected===i));
        const badge = document.createElement('span'); badge.className='badge'; badge.textContent=i+1;
        const content = document.createElement('span');
        const title = document.createElement('strong'); title.textContent=`Herd ${i+1}`;
        const where = document.createElement('span'); where.className='where'; where.textContent=pin ? nearestText(pin) : 'Click the map to choose';
        content.append(title, where);
        if (pin) {const xy=document.createElement('span');xy.className='xy';xy.textContent=`X ${pin.x} · Y ${pin.y}`;content.append(xy);}
        button.append(badge, content);button.onclick=()=>select(i);container.append(button);
    });
    const placed = pins.filter(Boolean).length;
    $('count').textContent=`${placed} / 3 placed`;
    $('mapHint').textContent=`Click to ${pins[selected] ? 'move' : 'place'} Herd ${selected+1}`;
    $('mapHint').style.borderColor=colors[selected];
    $('undo').disabled=!history.length;
    $('output').value=exportText();
    requestDraw();
}
function select(index) {selected=index;update();persist();}
function place(point) {
    remember();const index=selected;pins[index]={x:Math.round(point.x),y:Math.round(point.y)};
    const next=pins.findIndex(p=>!p);if(next!==-1)selected=next;
    const n=pins.filter(Boolean).length;
    $('status').textContent=n===3 ? 'All three placed. Copy your choices and paste them into chat.' : `Herd ${index+1} placed. Choose ${3-n} more ${n===2 ? 'area' : 'areas'}.`;
    update();persist();
}
function hitMarker(point) {
    let best=null, distance=13;
    for(const mark of data.landmarks){const p=screen(mark),d=Math.hypot(p.x-point.x,p.y-point.y);if(d<distance){best=mark;distance=d;}}
    return best;
}
canvas.addEventListener('pointerdown', event=>{
    if(event.button!==0 && event.button!==1)return;
    pointers.add(event.pointerId);canvas.setPointerCapture(event.pointerId);
    if(pointers.size>1){drag=null;return;}
    const p=cursor(event);drag={id:event.pointerId,x:p.x,y:p.y,viewX:view.x,viewY:view.y,moved:false,panOnly:event.button===1};
});
canvas.addEventListener('pointermove', event=>{
    const p=cursor(event),world=worldAt(p);
    $('coordinates').textContent=world ? `X ${world.x} · Y ${world.y}` : 'Mojave Wasteland';
    if(drag && drag.id===event.pointerId){
        const dx=p.x-drag.x,dy=p.y-drag.y;
        if(Math.hypot(dx,dy)>5)drag.moved=true;
        if(drag.moved){view.x=drag.viewX+dx;view.y=drag.viewY+dy;canvas.style.cursor='grabbing';$('tooltip').hidden=true;requestDraw();}
        return;
    }
    const previous=hover;hover=hitMarker(p);
    $('tooltip').hidden=!hover;
    if(hover){$('tooltip').textContent=hover.name;$('tooltip').style.left=`${Math.max(5,Math.min(width-$('tooltip').offsetWidth-8,p.x+15))}px`;$('tooltip').style.top=`${Math.max(5,p.y-35)}px`;}
    if(previous!==hover)requestDraw();
});
canvas.addEventListener('pointerup', event=>{
    pointers.delete(event.pointerId);canvas.style.cursor='crosshair';
    const current=drag;drag=null;
    if(!current || current.id!==event.pointerId || current.moved || current.panOnly)return;
    const p=cursor(event);
    const hit=pins.findIndex(pin=>pin && Math.hypot(screen(pin).x-p.x,screen(pin).y-p.y)<18);
    if(hit!==-1){select(hit);return;}
    const point=worldAt(p);if(point)place(point);
});
canvas.addEventListener('pointercancel', event=>{pointers.delete(event.pointerId);drag=null;canvas.style.cursor='crosshair';});
canvas.addEventListener('pointerleave', ()=>{hover=null;$('tooltip').hidden=true;requestDraw();});
canvas.addEventListener('wheel', event=>{event.preventDefault();const p=cursor(event);zoom(Math.exp(-event.deltaY*0.0015),p.x,p.y);},{passive:false});
$('zoomIn').onclick=()=>zoom(1.45);$('zoomOut').onclick=()=>zoom(1/1.45);$('fit').onclick=fit;$('labels').onchange=requestDraw;
document.addEventListener('keydown',event=>{
    if(/INPUT|TEXTAREA|SELECT/.test(event.target.tagName))return;
    if(['1','2','3'].includes(event.key)){event.preventDefault();select(Number(event.key)-1);}
    if(event.target===canvas && ['ArrowUp','ArrowDown','ArrowLeft','ArrowRight'].includes(event.key)){
        event.preventDefault();view.x+=event.key==='ArrowLeft'?60:event.key==='ArrowRight'?-60:0;view.y+=event.key==='ArrowUp'?60:event.key==='ArrowDown'?-60:0;requestDraw();
    }
    if(event.target===canvas && (event.key==='+' || event.key==='=')){event.preventDefault();zoom(1.45);}
    if(event.target===canvas && event.key==='-'){event.preventDefault();zoom(1/1.45);}
});
function focusLocation(mark) {
    focused=mark;const p=project(mark.x,mark.y);view.size=Math.max(view.size,fitSize*2.5);view.x=width/2-p.u*view.size;view.y=height/2-p.v*view.size;
    $('results').hidden=true;$('search').value=mark.name;$('focusName').textContent=mark.name;$('focused').hidden=false;requestDraw();
}
$('search').addEventListener('input',()=>{
    const query=$('search').value.trim().toLocaleLowerCase();$('results').replaceChildren();$('results').hidden=!query;if(!query)return;
    const matches=data.landmarks.filter(p=>p.name.toLocaleLowerCase().includes(query)).sort((a,b)=>a.name.localeCompare(b.name)).slice(0,14);
    if(!matches.length){const p=document.createElement('p');p.textContent='No matching location.';$('results').append(p);}
    for(const mark of matches){const button=document.createElement('button');button.textContent=mark.name;button.onclick=()=>focusLocation(mark);$('results').append(button);}
});
$('search').addEventListener('keydown',event=>{
    if(event.key==='Enter'){$('results').querySelector('button')?.click();event.preventDefault();}
    if(event.key==='Escape')$('results').hidden=true;
    if(event.key==='ArrowDown'){$('results').querySelector('button')?.focus();event.preventDefault();}
});
document.addEventListener('pointerdown',event=>{if(!event.target.closest('.search-label,.results'))$('results').hidden=true;});
$('placeHere').onclick=()=>{if(focused)place(focused);};
$('undo').onclick=()=>{if(!history.length)return;const last=JSON.parse(history.pop());pins=last.pins;selected=last.selected;update();persist();$('status').textContent='Last pin change undone.';};
$('clear').onclick=()=>{if(!pins.some(Boolean))return;remember();pins=[null,null,null];selected=0;update();persist();$('status').textContent='Pins cleared. Undo restores them.';};
$('notes').addEventListener('input',()=>{$('output').value=exportText();persist();});
$('copy').onclick=async()=>{
    if(!pins.some(Boolean)){$('status').textContent='Place at least one herd on the map first.';return;}
    const text=exportText();let copied=false;
    try {if(navigator.clipboard){await navigator.clipboard.writeText(text);copied=true;}}catch(_){}
    if(!copied){$('outputDetails').open=true;$('output').value=text;$('output').focus();$('output').select();try{copied=document.execCommand('copy');}catch(_){}}
    $('status').textContent=copied?'Copied. Paste the locations into chat.':'The text is selected below. Press Ctrl+C, then paste it into chat.';
};
$('download').onclick=()=>{
    if(!pins.some(Boolean)){$('status').textContent='Place a herd first, then save your choices.';return;}
    const url=URL.createObjectURL(new Blob([exportText()],{type:'text/plain;charset=utf-8'}));
    const link=document.createElement('a');link.href=url;link.download='wild-horse-locations.txt';document.body.append(link);link.click();link.remove();setTimeout(()=>URL.revokeObjectURL(url),1000);
    $('status').textContent='Saved wild-horse-locations.txt.';
};
try {
    const saved=JSON.parse(localStorage.getItem(storageKey));
    if(saved && Array.isArray(saved.pins) && saved.pins.length===3 && saved.pins.every(p=>p===null || (Number.isFinite(p.x)&&Number.isFinite(p.y)&&project(p.x,p.y).u>=0&&project(p.x,p.y).u<=1&&project(p.x,p.y).v>=0&&project(p.x,p.y).v<=1))){
        pins=saved.pins;selected=Number.isInteger(saved.selected)&&saved.selected>=0&&saved.selected<3?saved.selected:0;
        $('notes').value=typeof saved.notes==='string'?saved.notes:'';
        if(pins.some(Boolean))$('status').textContent='Restored your saved pins. Move them or copy your choices.';
    }
}catch(_){}
image.addEventListener('load',requestDraw);
image.addEventListener('error',()=>{$('status').textContent='The background map could not load. Landmark coordinates are still available.';});
new ResizeObserver(resize).observe(viewport);
resize();update();
