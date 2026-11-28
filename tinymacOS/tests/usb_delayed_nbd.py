"""Tiny OLDSTYLE NBD test fixture. One externally delayed read, no guest hooks.
The delay runs outside QEMU: unlike block throttle timers it can finish while
QEMU synchronously drains SCSI cancellation with its big lock held. It is a
host-backend model, not a physical USB device. Only loopback is exposed.
"""
import os,socket,struct,threading,time
class DelayedNBD:
    def __init__(self,path,seconds=6):
        self.fd=os.open(path,os.O_RDWR);self.seconds=seconds
        self.trigger=threading.Event();self.delayed=threading.Event();self.closed=False
        self.s=socket.socket();self.s.bind(('127.0.0.1',0));self.s.listen()
        self.port=self.s.getsockname()[1];self.clients=[];self.errors=[];self.reads=0;self.writes=0
        self.thread=threading.Thread(target=self.serve,daemon=True);self.thread.start()
    @staticmethod
    def exact(c,n):
        out=bytearray()
        while len(out)<n:
            data=c.recv(n-len(out))
            if not data:raise EOFError
            out.extend(data)
        return bytes(out)
    def serve(self):
        try:
            c,_=self.s.accept();self.clients.append(c)
            # oldstyle NBD fixed header: magic, size, flags, reserved padding.
            c.sendall(b'NBDMAGIC'+struct.pack('>QQI',0x0000420281861253,os.fstat(self.fd).st_size,1|4)+bytes(124))
            while not self.closed:
                magic,flags,kind,handle,offset,length=struct.unpack('>IHH8sQI',self.exact(c,28))
                assert magic==0x25609513 and length<=32*1024*1024
                if kind==2:break
                data=b'';error=0
                if offset>os.fstat(self.fd).st_size or length>os.fstat(self.fd).st_size-offset:error=22
                if kind==0:
                    self.reads+=1
                    if self.trigger.is_set() and not self.delayed.is_set():
                        self.delayed.set();time.sleep(self.seconds)
                    if not error:data=os.pread(self.fd,length,offset)
                elif kind==1:
                    raw=self.exact(c,length);self.writes+=1
                    if not error:assert os.pwrite(self.fd,raw,offset)==length
                elif kind==3:os.fsync(self.fd)
                else:error=22
                c.sendall(struct.pack('>II8s',0x67446698,error,handle)+(data if not error else b''))
        except (EOFError,OSError) as e:
            if not self.closed and not isinstance(e,EOFError):self.errors.append(repr(e))
        except Exception as e:self.errors.append(repr(e))
    def close(self):
        self.closed=True
        for c in self.clients:
            try:c.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            c.close()
        self.s.close();self.thread.join(timeout=self.seconds+1);os.close(self.fd)
