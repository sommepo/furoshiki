# fat.py IMAGE [NAME...] : files of a PC-98 hard disk image's first partition (12 or 16 bit FAT); returns/prints
import struct,sys
class Fat:
    def __init__(s,p):
        s.raw=bytearray(open(p,'rb').read());s.h=struct.unpack('<I',s.raw[8:12])[0]
        d=s.raw
        for o in range(s.h,len(d)//2,256):
            b=d[o:o+36]
            if b[0] in(0xeb,0xe9) and struct.unpack('<H',b[11:13])[0] in(256,512,1024,2048) and b[13] in(1,2,4,8,16) and b[16] in(1,2): break
        s.o=o;s.bps,s.spc,s.rs,s.nf,s.re,s.ts,md,s.spf=struct.unpack('<HBHBHHBH',b[11:24])
        if s.ts==0: s.ts=struct.unpack('<I',b[32:36])[0]
        s.fat=o+s.rs*s.bps;s.root=s.fat+s.nf*s.spf*s.bps;s.data=s.root+s.re*32;s.cb=s.bps*s.spc
        s.n=(s.ts*s.bps-(s.data-o))//s.cb;s.f16=s.n>=4085
    def get(s,c):
        if s.f16: return struct.unpack('<H',s.raw[s.fat+c*2:s.fat+c*2+2])[0]
        v=struct.unpack('<H',s.raw[s.fat+c*3//2:s.fat+c*3//2+2])[0];return v>>4 if c&1 else v&0xfff
    def chain(s,c):
        r=[]
        while 2<=c<(0xfff0 if s.f16 else 0xff0): r.append(c);c=s.get(c)
        return r
    def at(s,c): return s.data+(c-2)*s.cb
    def read(s,c,z): return b''.join(bytes(s.raw[s.at(x):s.at(x)+s.cb]) for x in s.chain(c))[:z]
    def slots(s,c):
        if c==0: return [s.root+i*32 for i in range(s.re)]
        return [s.at(x)+i*32 for x in s.chain(c) for i in range(s.cb//32)]
    def walk(s,c=0,path=''):
        for a in s.slots(c):
            e=s.raw[a:a+32]
            if e[0]==0: break
            if e[0]==0xe5 or e[11]&8 or e[0]==46: continue
            n=bytes(e[:8]).decode('cp932','replace').rstrip()+('.'+bytes(e[8:11]).decode('cp932','replace').rstrip()).rstrip('.')
            cl,z=struct.unpack('<HI',e[26:32]);yield path+n,cl,z,e[11],a
            if e[11]&16: yield from s.walk(cl,path+n+'/')
if __name__=='__main__':
    f=Fat(sys.argv[1]);print('fat16' if f.f16 else 'fat12','clusters',f.n,'free',sum(f.get(c)==0 for c in range(2,f.n+2))*f.cb)
    for n,c,z,a,_ in f.walk():
        if n in sys.argv[2:]: print('#####',n,z);print(f.read(c,z)[:3000].decode('cp932','replace'))
