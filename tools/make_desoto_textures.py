"""Adapt Renafox's DeSoto textures and author simple cabin materials."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageEnhance, ImageOps, ImageDraw
ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT/'assets/work/desoto/source/textures'
OUTPUT = ROOT/'assets/work/desoto/textures_png'

def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    diffuse = Image.open(SOURCE/'desoto_d.png').convert('RGB')
    normal = Image.open(SOURCE/'desoto_n.png').convert('RGB')
    rough = Image.open(SOURCE/'desoto_r.png').convert('L')
    normal.putalpha(ImageEnhance.Brightness(ImageOps.invert(rough)).enhance(.45))
    glass = diffuse.convert('RGBA')
    #retain the authored dirt variation without hiding the new cabin
    glass.putalpha(ImageOps.grayscale(diffuse).point(lambda x: 35 + int(x*.18)))
    rng = np.random.default_rng(20092)
    y,x = np.mgrid[:256,:256]
    grain = rng.normal(0, 3, (256,256)) + 4*np.cos(y*np.pi/5)
    cabin = Image.fromarray(np.uint8(np.clip(np.array([111,66,56])+grain[:,:,None],0,255)))
    pixels=np.array(cabin).copy()
    for row in range(16,256,32):
        pixels[row:row+2,:,:]=np.clip(pixels[row:row+2,:,:].astype(int)-24,0,255)
        pixels[row+3:row+4,::4,:]=(164,129,105)
    cabin=Image.fromarray(pixels)
    trim=Image.fromarray(np.uint8(np.clip(np.array([39,35,31])+grain[:,:,None]*.35,0,255)))
    metal=Image.fromarray(np.uint8(np.clip(np.array([97,94,84])+grain[:,:,None]*.6,0,255)))
    instruments=Image.new('RGB',(256,256),(15,17,15));draw=ImageDraw.Draw(instruments)
    draw.ellipse((7,7,249,249),outline=(152,148,126),width=7)
    for i in range(31):
        angle=np.radians(135+i*9)
        points=[(128+r*np.cos(angle),128+r*np.sin(angle)) for r in (97,109)]
        draw.line(points,fill=(218,208,172),width=3)
    draw.line(((128,128),(79,195)),fill=(169,88,55),width=5)
    draw.ellipse((119,119,137,137),fill=(154,150,133))
    flat = Image.new('RGBA',(256,256),(128,128,255,15))
    manifest=[]
    for name,image,nmap in [('body',diffuse,normal),('glass',glass,normal),('interior',cabin,flat),('trim',trim,flat),('metal',metal,flat),('instruments',instruments,flat)]:
        image.save(OUTPUT/f'desoto_{name}_d.png')
        nmap.save(OUTPUT/f'desoto_{name}_n.png')
        grey=ImageEnhance.Contrast(ImageOps.grayscale(image)).enhance(1.15)
        soot=ImageOps.colorize(grey,(5,5,4),(75,59,43))
        wreck=Image.blend(image.convert('RGB'),soot,.72)
        if name=='glass': wreck.putalpha(glass.getchannel('A'))
        wreck.save(OUTPUT/f'desoto_{name}_hulk_d.png')
        fmt='DXT5' if name=='glass' else 'DXT1'
        manifest += [f'desoto_{name}_d.png|{fmt}|diffuse',f'desoto_{name}_n.png|DXT5|normal',f'desoto_{name}_hulk_d.png|{fmt}|diffuse']
    (OUTPUT/'manifest.txt').write_text('\n'.join(manifest)+'\n')
if __name__=='__main__': main()
