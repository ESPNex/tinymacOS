"""NEW missing session-lock continuation scenario, not a repeat of the previous
cancel/unplug case: dying USB owner drains WHILE LOCKED; unplug follows unlock.
Uses original black-box fixture/HID/controller/assertion implementation plus
additional lock/owner/drain assertions, same6s delayed backend. No source edit.
"""
from pathlib import Path
import hashlib,os,sys
source=Path('/home/user/tinymacOS/tests/usb_executor_fault_guest.py')
text=source.read_text();assert hashlib.sha256(text.encode()).hexdigest()=='969bbc0312d68557f5b166fcdafc1493daba936fc3a63d539ae3ff1506b2f8b5'
smp=int(os.environ['TMC_LOCK_SMP']);assert smp in (1,2)
old="TMC_SMP='1'";assert text.count(old)==1;text=text.replace(old,"TMC_SMP=str(int(os.environ['TMC_LOCK_SMP']))")
old="                g.req('device_del',id='usbworkerfault')"
extra="""                # New, independently identified session race. Real lock input
                # must become visible while the killed continuation still owns
                # the gate; it must then drain without unlocking first.
                assert owner(g),'Request drained before lock scenario began'
                g.key('meta_l-ctrl-q');g.visible('FaultQA',20,faces=(3,))
                locked=counters(g);assert owner(g),'No active continuation overlapped the visible locked session'
                g.shot('03-session-locked-with-dying-usb-owner')
                limit=time.monotonic()+30
                while time.monotonic()<limit:
                    locked_drained=counters(g)
                    if not owner(g) and locked_drained['usb_executor_submitted']==locked_drained['usb_executor_completed']:break
                    time.sleep(.1)
                else:raise AssertionError(('Dying USB continuation did not drain while session locked',locked_drained))
                g.visible('FaultQA',10,faces=(3,))
                record('Dying USB continuation drained while real session remained locked',smp=int(os.environ['TMC_LOCK_SMP']),locked_counters=locked,drained_counters=locked_drained)
                g.unlock();g.visible('Sessione locale',30,faces=(0,))
                record('Actual password unlock after locked-session kernel cleanup',smp=int(os.environ['TMC_LOCK_SMP']))
                # The original simultaneous cancel/unplug case was already
                # tested. This NEW case unplugs only AFTER locked cleanup.
                g.req('device_del',id='usbworkerfault')"""
assert text.count(old)==1;text=text.replace(old,extra)
text=text.replace("'cancel_unplug':cancel,","'cancel_unplug':cancel,'additional_scope':'New missing UP/SMP session lock while dying USB owner remains pinned; drain before unlock; unplug after unlock, not simultaneous cancel/unplug',")
assert '--cancel-unplug' in sys.argv
exec(compile(text,str(source),'exec'),{'__name__':'__main__','__file__':str(source),'__package__':None})
