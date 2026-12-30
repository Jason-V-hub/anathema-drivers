# table.py QEMU FOLDER: does the laid-over engine see the table that the guest writes through the card's BAR, and is the table full as on the chip? (no guest, 1 s)
import socket,subprocess,sys,os,time
B=sys.argv[1]; T=sys.argv[2]+'/qt.sock'
if os.path.exists(T): os.unlink(T)
l=socket.socket(socket.AF_UNIX); l.bind(T); l.listen(1)
p=subprocess.Popen([B,"-machine","q35","-accel","qtest","-m","256","-display","none","-vga","none","-nodefaults","-qtest","unix:"+T,"-device","bdw-hd6000,id=igd,addr=2","-device","bdw-engine,id=eng","-L","/usr/share/qemu"],stderr=subprocess.DEVNULL)
c,_=l.accept(); f=c.makefile("rw")
def x(s):
    f.write(s+"\n"); f.flush()
    while 1:
        r=f.readline().strip()
        if r.startswith("OK"): return r[3:]
        if r.startswith("FAIL") or not r: print(s,r); return ""
def cfg(o,v=None):
    x(f"outl 0xcf8 {0x80001000|o:#x}")
    return x(f"outl 0xcfc {v:#x}") if v is not None else x("inl 0xcfc")
b=0xc0000000; cfg(0x10,b); cfg(0x14,0); cfg(4,6)
w=lambda a,v:x(f"writel {b+a:#x} {v:#x}"); r=lambda a:int(x(f"readl {b+a:#x}"),16)
def e(n): return hex(r(0x800000+n*8+4)<<32|r(0x800000+n*8))
S=[0,1,0x3ffe,0x3fff,0xffff,0x10000,0x7ffff,0xfffff]
r(0x130044); full=all(int(e(n),16)&1 for n in S)
w(0x800000+0x10090*8+4,0); w(0x800000+0x10090*8,0x100001); w(0xa188,0x10001)
w(0x209c,0x01000000); w(0x2038,0x10090000); w(0x203c,1); w(0x2030,8); head=r(0x2034); p.kill(); p.wait(); os.unlink(T)
print("table full:",full,"  ring read through the table:",head==8,hex(head)); sys.exit(not(full and head==8))
