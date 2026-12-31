# For making a hard disk image out of a game on a CD: W changes the files of a formatted image, Cd
# reads the data track (raw sectors of 2352 bytes) of a disc. A script of a few lines per game:
#   disk = W("dos.hdi"); disc = Cd("game (Track 1).bin")
#   folder = disk.mkdir(0, "GAME")
#   for name, at, size in disc.files():
#       if at is not None and "/" not in name: disk.write(folder, name, disc.read(at, size))
#   open("GAME.hdi", "wb").write(disk.raw)
import sys,struct
sys.path.insert(0,sys.argv[0].rsplit('/',1)[0])
from fat import Fat
class W(Fat):
    def put(s,c,v):
        for k in range(s.nf):
            b=s.fat+k*s.spf*s.bps
            if s.f16: s.raw[b+c*2:b+c*2+2]=struct.pack('<H',v)
            else:
                o=b+c*3//2;w,=struct.unpack('<H',s.raw[o:o+2]);w=(w&0xf)|v<<4 if c&1 else (w&0xf000)|v
                s.raw[o:o+2]=struct.pack('<H',w)
    def alloc(s,n):
        r=[c for c in range(2,s.n+2) if s.get(c)==0][:n];assert len(r)==n,'full'
        for a,b in zip(r,r[1:]+[0xffff if s.f16 else 0xfff]): s.put(a,b)
        return r
    def entry(s,d,name,attr,c,z):
        n,_,x=name.partition('.');e=n.encode('cp932').ljust(8)+x.encode('cp932').ljust(3)+bytes([attr])+b'\0'*10+struct.pack('<HHHI',0,0x2a21,c,z)
        for a in s.slots(d):
            if s.raw[a] in(0,0xe5): s.raw[a:a+32]=e;return
        assert d,'root full'
        c2=s.alloc(1)[0];s.put(s.chain(d)[-1],c2);a=s.at(c2);s.raw[a:a+s.cb]=b'\0'*s.cb;s.raw[a:a+32]=e
    def write(s,d,name,data):
        n=(len(data)+s.cb-1)//s.cb;r=s.alloc(n) if n else []
        for i,c in enumerate(r): p=data[i*s.cb:(i+1)*s.cb];s.raw[s.at(c):s.at(c)+len(p)]=p
        s.entry(d,name,0x20,r[0] if r else 0,len(data))
    def mkdir(s,d,name):
        c=s.alloc(1)[0];a=s.at(c);s.raw[a:a+s.cb]=b'\0'*s.cb
        for i,(n,t) in enumerate(((b'.',c),(b'..',d))): s.raw[a+32*i:a+32*i+32]=n.ljust(11)+b'\x10'+b'\0'*10+struct.pack('<HHHI',0,0x2a21,t,0)
        s.entry(d,name,0x10,c,0);return c
    def remove(s,path):
        for n,c,z,a,e in list(s.walk())[::-1]:
            if n==path or n.startswith(path+'/'):
                for x in s.chain(c): s.put(x,0)
                s.raw[e]=0xe5
class Cd:
    def __init__(s,p):
        s.f=open(p,'rb');s.f.seek(15);s.off=24 if s.f.read(1)==b'\2' else 16
    def sec(s,n,c=1):
        o=b''
        for i in range(c): s.f.seek((n+i)*2352+s.off);o+=s.f.read(2048)
        return o
    def files(s,l=None,z=None,path=''):
        if l is None: r=s.sec(16)[156:190];l,=struct.unpack('<I',r[2:6]);z,=struct.unpack('<I',r[10:14])
        b=s.sec(l,(z+2047)//2048);i=0
        while i<len(b):
            n=b[i]
            if n==0: i=(i//2048+1)*2048;continue
            e=b[i:i+n];lb,=struct.unpack('<I',e[2:6]);sz,=struct.unpack('<I',e[10:14]);nm=e[33:33+e[32]]
            if nm not in(b'\0',b'\1'):
                q=path+nm.decode('cp932','replace').split(';')[0]
                if e[25]&2: yield q,None,0;yield from s.files(lb,sz,q+'/')
                else: yield q,lb,sz
            i+=n
    def read(s,l,z): return s.sec(l,(z+2047)//2048)[:z]
