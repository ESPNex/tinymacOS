#!/usr/bin/env python3
"""Record a QEMU UEFI live-session showcase from the 10.3/31A1 ISO.
The desktop pixels are unmodified QMP screendumps, including the OS-rendered native cursor;
USB tablet movements are sent to the guest. No cursor is drawn or composited by the recorder.
Output canvas is 1280x720 (720p).
"""
import os, sys, time, threading, tempfile, subprocess, json, hashlib
from pathlib import Path
import cv2
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, '/var/tmp/tmc-10.3-build-31A1/tinymacOS/tests')
from retail_guest import Retail

ISO=Path('/var/tmp/tmc-10.3-build-31A1-output/tinymacOS-10.3-x86_64.iso')
OUT=Path('/home/user/workspace/local-10.3/macroblocco-8/fresh-vm-60-20261118/retest-results-20261118/tinymacOS-10.3-build-31A1-showcase-720p.webm')
WORK=Path(tempfile.mkdtemp(prefix='tmc-showcase-10.3-',dir='/var/tmp'))
(WORK/'evidence').mkdir(parents=True,exist_ok=True)
OUT.parent.mkdir(parents=True,exist_ok=True)
os.environ.update({'ISO':str(ISO),'LIVE':'1','BOOT_DISK':'1','TMC_BUILD':'/var/tmp/tmc-10.3-build-31A1-output','TMC_QA_DIR':str(WORK/'evidence'),'TMC_MEM':'1024','TMC_SMP':'2','TMC_POINTER':'tablet','TMC_QA_KEY_GAP':'0.14'})

# A light, legible 720p frame. The 16:10 guest viewport is scaled without crop
# into 16:9; this adds only narrow side rails, not stretched guest pixels.
W,H=1280,720; VIEW_W=1152; SCALE=VIEW_W/1280; FPS=20
font_path='/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
font=ImageFont.truetype(font_path,18); small=ImageFont.truetype(font_path,13)
font_b=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',22)
lock=threading.RLock(); stop=threading.Event(); shared={'caption':'Avvio live da ISO · QEMU UEFI','error':None,'frames':0}
writer=cv2.VideoWriter(str(OUT),cv2.VideoWriter_fourcc(*'VP80'),FPS,(W,H))
assert writer.isOpened(), 'OpenCV VP8 encoder unavailable'

def render(screen, caption):
    screen=screen.resize((VIEW_W,H),Image.Resampling.LANCZOS)
    canvas=Image.new('RGB',(W,H),(14,18,27)); canvas.paste(screen,(64,0))
    d=ImageDraw.Draw(canvas)
    d.text((9,20),'TMC',font=font_b,fill=(122,190,255))
    d.text((11,57),'10.3',font=small,fill=(230,237,246))
    d.text((11,78),'31A1',font=small,fill=(230,237,246))
    d.line((17,112,47,112),fill=(73,91,116),width=2)
    # Rotated side labels state exactly what the capture is.
    left=Image.new('RGBA',(250,22),(0,0,0,0));ImageDraw.Draw(left).text((3,2),'DEMO SOFTWARE · QEMU UEFI · LIVE ISO',font=small,fill=(192,205,224,255));left=left.rotate(90,expand=True)
    canvas.paste(left,(19,260),left)
    right=Image.new('RGBA',(370,22),(0,0,0,0));ImageDraw.Draw(right).text((3,2),'NO CERTIFICAZIONE HARDWARE',font=small,fill=(192,205,224,255));right=right.rotate(270,expand=True)
    canvas.paste(right,(1240,190),right)
    # No pointer graphic is drawn here: the cursor already exists in the QMP
    # framebuffer capture as the guest OS's native cursor sprite.
    d.text((8,H-25),caption,font=small,fill=(209,221,238))
    return canvas

def capture(g):
    try:
        while not stop.is_set():
            t=time.monotonic()
            with lock:
                im=g.snap()
                cap=shared['caption']
            frame=render(im,cap)
            writer.write(cv2.cvtColor(__import__('numpy').array(frame),cv2.COLOR_RGB2BGR))
            shared['frames']+=1
            stop.wait(max(.001,1/FPS-(time.monotonic()-t)))
    except Exception as ex: shared['error']=repr(ex);stop.set()

def setcap(s): shared['caption']=s

try:
    with Retail(ISO,WORK,WORK/'evidence','showcase-10.3',live=True) as g:
        # Serialise QMP: the concurrent recorder and interactive driver share one QMP socket.
        original=g.req
        def guarded(cmd,**args):
            with lock: return original(cmd,**args)
        g.req=guarded
        original_snap=g.snap
        def guarded_snap():
            with lock: return original_snap()
        g.snap=guarded_snap
        g.enroll('Demo31A1','local-test-285')
        # Begin recording on the authenticated live desktop; avoid showing test credentials.
        setcap('Desktop live · sessione dimostrativa')
        th=threading.Thread(target=capture,args=(g,),daemon=True);th.start();time.sleep(12)
        # Gentle, actual QEMU USB tablet motion across the desktop before interaction.
        for x,y in [(1050,630),(900,600),(760,570),(620,540),(500,500),(390,460),(280,420)]:
            g.move(x,y);time.sleep(.35)
        setcap('Finder · cartella utente live')
        g.visible('Preferiti');time.sleep(12)
        # Launch the terminal using the visible system search UI, then show the local-backup wording.
        setcap('Terminale · sessione locale')
        g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(6)
        g.cmd('open -a "Time Machine"')
        g.visible('Snapshot sullo stesso disco');g.visible('Non protegge dai guasti del disco.');g.visible('Nessun backup presente.')
        setcap('Time Machine · snapshot locale, non backup esterno')
        for x,y in [(390,230),(540,245),(710,270),(860,295),(990,330),(800,370)]:g.move(x,y);time.sleep(.28)
        time.sleep(15)
        # Display settings are verified against actual guest text and selected emulated capability.
        setcap('Impostazioni di Sistema')
        g.key('meta_l-spc');g.type('Impostazioni di Sistema');g.key('ret');x,y=g.visible('Schermo')
        g.click(x+15,y+8);x,y=g.visible('Risoluzione');g.click(x+250,y+10);g.visible('1280 × 800')
        setcap('Schermo · risoluzione emulata 1280 × 800')
        for x,y in [(430,165),(570,205),(720,250),(870,300),(1020,350)]:g.move(x,y);time.sleep(.28)
        time.sleep(15)
        # Keep the final, verified display settings on screen for the closing hold.
        time.sleep(10)
        assert shared['error'] is None, shared['error']
        stop.set();th.join(timeout=10)
        assert not th.is_alive(), 'capture thread did not stop'
        # Keep the recorded live session; teardown the disposable VM after capture.
        g.p.terminate();g.p.wait(timeout=8)
finally:
    stop.set();writer.release()

# Validate actual encoded file and exact 720p output dimensions.
cap=cv2.VideoCapture(str(OUT));n=0
while True:
    ok,frame=cap.read()
    if not ok: break
    assert frame.shape[:2]==(H,W),frame.shape
    n+=1
cap.release()
assert n>200, f'too few video frames: {n}'
sha=hashlib.file_digest(OUT.open('rb'),'sha256').hexdigest()
meta={'file':str(OUT),'iso':str(ISO),'iso_sha256':hashlib.file_digest(ISO.open('rb'),'sha256').hexdigest(),'frames':n,'fps':FPS,'dimensions':'1280x720','duration_seconds':round(n/FPS,2),'size_bytes':OUT.stat().st_size,'sha256':sha,'mouse':'Actual QEMU USB-tablet pointer inputs; native OS cursor sprite captured in QMP framebuffer; recorder draws no cursor','scope':'Live-session UI showcase; not a hardware or full acceptance certification'}
(OUT.with_suffix('.json')).write_text(json.dumps(meta,indent=2)+'\n')
print(json.dumps(meta,indent=2))
