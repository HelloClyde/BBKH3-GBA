"""Run the release program on MIPS with simulated GUIOS calls and memory-only files."""
import struct
from pathlib import Path
import zlib
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_MIPS32, UC_HOOK_INTR, UC_HOOK_BLOCK
from unicorn.mips_const import (UC_MIPS_REG_V0, UC_MIPS_REG_V1, UC_MIPS_REG_A0,
    UC_MIPS_REG_RA, UC_MIPS_REG_PC, UC_MIPS_REG_SP)
import make_test_rom, make_gb_test_rom
from mxu_row import row_code,simulate,rgb

ROOT = Path(__file__).resolve().parents[1]
BASE, ENV, STOP = 0x10000000, 0x10f00000, 0x10f01000

def words(*args):
    return struct.pack("<%dI" % len(args), *args)

def payload(path):
    raw = path.read_bytes()
    head = bytes(a ^ b for a,b in zip(raw, b"DWRD"*16)) + raw[64:160]
    h = struct.unpack_from("<16I",head)
    assert h[4] == len(raw)-4 and h[5] == 160+sum(h[7:11])
    assert sum(head[:156]) ^ 0x312d464b == struct.unpack_from("<I",head,156)[0]
    body = raw[h[5]:-4]
    a = list(struct.unpack("<%dI" % (len(body)//4),body))
    assert a[6:9] == [BASE,BASE+len(body),h[13]] and a[7] <= a[8] < ENV
    for part, check in [(a[:14],a[14]),(a[16:],a[15])]:
        assert sum(x*y for x,y in zip(part[::2],part[1::2])) & 0xffffffff == check
    base = a[9]*a[10]*a[11]
    for i in range(16,len(a)):
        a[i] ^= (base+i-16)&0xffffffff
    return words(*a)

class System:
    def __init__(self,kind):
        self.kind = kind
        self.m = m = Uc(UC_ARCH_MIPS,UC_MODE_MIPS32)
        m.mem_map(BASE,0x2000000)
        image=payload(ROOT/"dist/GameBoy.bua")
        m.mem_write(BASE,image)
        self.mx_rows=0
        for scale in (0,2,3):
            addr,code=row_code(image,scale)
            m.hook_add(UC_HOOK_BLOCK,self.mx_row,(scale,code),begin=addr+BASE,end=addr+BASE)
        m.mem_write(ENV,words(0x11000000,0x11f00000,0x11f00000,0x12000000))
        m.reg_write(UC_MIPS_REG_RA,STOP)
        m.reg_write(UC_MIPS_REG_SP,0x11ffff00)
        m.hook_add(UC_HOOK_INTR,self.interrupt)
        self.files = {r"D:\GBA\NO_MXU.TXT":bytearray()}
        self.handles = {}
        self.events = []
        self.polls=self.sleeps=self.volume_updates=0
        self.tick_step=8
        self.pressed_pixels={}
        self.b_pixels={}
        self.route="media"
        self.xy=None
        self.xy_reads=0
        self.ticks = self.frames = self.stage = 0
        self.name = ("E" if kind=="gbc" else "D")+":\\GBA\\Test."+kind
        self.files[self.name] = bytearray(make_test_rom.make_rom(tone=True) if kind=="gba"
                                           else make_gb_test_rom.make_rom(kind=="gbc"))
        self.opened = 0
        self.change_game = False
        self.cancel = False
        self.colors = set()
        self.pcm_packets = []
        self.audio_open = False
        self.a_colors=set()
        self.syncs=0
        self.dirty=False
        self.executed=False
        self.fallback=False
        self.mode_labels=[]
        self.samples={}
        self.clipped=False
        self.pending_frame=False
        self.drawn=False
        self.partial=0
        self.foreground=True
        self.lcd_updates=self.draws=self.recovered=0
        m.hook_add(UC_HOOK_BLOCK,self.first_translation,begin=0x11000000,end=0x11efffff)

    def mx_row(self,m,pc,size,_):
        # Unicorn has no XBurst extension. Decode the actual probe instructions
        # and use a reference expansion for the subsequent full frames.
        src,dst,n=(m.reg_read(UC_MIPS_REG_A0+j) for j in range(3))
        scale,code=_
        assert not src%4 and not dst%4 and 0<n<=60
        buf=bytes(m.mem_read(src,(8 if scale else 24)*n))
        if self.mx_rows<3:
            assert n==(6 if scale else 2)
            out=simulate(code,buf,scale)
        elif scale:
            pixels=struct.unpack("<%dH"%(4*n),buf)
            out=words(*(rgb(p) for p in pixels for _ in range(scale)))
        else:
            pixels=struct.unpack("<%dH"%(12*n),buf)
            out=struct.pack("<%dI"%(20*n),*(rgb(pixels[i*3//5]) for i in range(n*20)))
        self.mx_rows+=1
        m.mem_write(dst,out)
        m.reg_write(UC_MIPS_REG_PC,m.reg_read(UC_MIPS_REG_RA))

    def first_translation(self,m,pc,size,_):
        assert self.kind=="gba" and self.syncs and not self.dirty
        self.executed=True

    def tap(self,x,y):
        self.events.extend([(1,0,x+(y<<16)),(2,0,x+(y<<16))])

    def string(self,p):
        return bytes(self.m.mem_read(p,300)).split(b"\0")[0].decode("gbk")

    def file(self,i,a,b,c,d):
        if i==0:
            name,mode=self.string(a),self.string(b)
            if mode=="wb":
                assert name!=self.name
                self.files[name]=bytearray()
            if name not in self.files:return 0
            key=max(self.handles,default=200)+1
            self.handles[key]=[name,0]
            return key
        if i==1:
            del self.handles[a]
            return 0
        if i in (2,3):
            name,pos=self.handles[d]
            buf=self.files[name]
            size=b*c
            if i==2:
                part=buf[pos:pos+size]
                if part:self.m.mem_write(a,bytes(part))
                size=len(part)
            else:
                assert name!=self.name
                buf[pos:pos+size]=self.m.mem_read(a,size)
            self.handles[d][1]+=size
            return size//b if b else 0
        if i==4:
            name,pos=self.handles[a]
            self.handles[a][1]=[0,pos,len(self.files[name])][c]+struct.unpack("<i",words(b))[0]
            return 0
        if i==5:return self.handles[a][1]
        assert i==12,("unexpected file service",i)
        return 0

    def pixel(self,x,y):
        left,top,width,height,buf=self.box
        if left<=x<left+width and top<=y<top+height:
            return self.m.mem_read(buf+4*((y-top)*width+x-left),4)
        return self.m.mem_read(self.ptr+4*(y*800+x),4)

    def call(self,g,i,a,b,c,d):
        if (g,i)==(6,320):
            assert (a,b,c)==(0,0,0) and 0<d<=16
            self.sleeps+=1
            if self.tick_step:self.ticks+=d
            return 0
        if (g,i)==(6,219):return 5
        if (g,i)==(6,204):return 17
        if (g,i)==(6,313):
            self.polls+=1
            assert self.polls<500,"Unbounded input wait"
            assert self.foreground and self.xy is None
            if not self.events:
                self.m.mem_write(a,words(0))
                return 0
            assert self.route=="media"
            msg,key,pos=self.events.pop(0)
            code={1:11,2:8,4:12,0x10:9,0x12:10}[msg]
            if msg==4:
                self.xy=(pos&65535,pos>>16)
                value=0
            elif msg in (1,2):
                value=((pos&65535)<<16)|(pos>>16)
            else:
                value=key
            self.m.mem_write(a,words(code))
            self.m.mem_write(b,words(value))
            return 0
        if (g,i)==(6,48):
            x,y=self.xy
            self.xy=None
            self.xy_reads+=1
            self.m.mem_write(a,struct.pack("<H",x))
            self.m.mem_write(b,struct.pack("<H",y))
            return 0
        if (g,i)==(6,19):
            assert (a,b,c,d)==(0,0,0,0) and self.pending_frame
            self.pending_frame=False
            self.lcd_updates+=1
            return 0
        if g==6 and i in (43,44):
            assert self.dirty==(i==44)
            self.dirty=i==43
            if i==44:
                self.syncs+=1
                self.m.ctl_remove_cache(0x11000000,0x11f00000)
            return 0
        if (g,i)==(6,303):return ENV
        if (g,i)==(6,5):
            self.m.mem_write(a,words(0,34,12,21,12,2026,1))
            return 0
        if g==2:return self.file(i,a,b,c,d)
        if g==3:
            if i==24:
                assert not self.audio_open and self.m.mem_read(b,20)==words(2,22050,16,0,0)
                self.m.mem_write(a,words(55))
                self.audio_open=True
                self.level=None
                return 0
            assert a==55 and self.audio_open
            if i==29:
                assert b==17
                self.level=b
                self.volume_updates+=1
                return 0
            if i==25:
                self.audio_open=False
                return 0
            addr,size,_,_,flags,_,_,_=struct.unpack("<8I",self.m.mem_read(b,32))
            if i==27:
                assert flags==0
                self.m.mem_write(b+16,words(2))
                return 0
            assert self.level==17
            assert i==34 and flags in (2,3) and addr%32==0 and 0<size<=4096 and size%16==0
            self.pcm_packets.append(bytes(self.m.mem_read(addr,size)))
            self.m.mem_write(b+16,words(3))
            return 1 if self.route=="media" else size
        assert g==1,(g,i)
        if i==399:
            self.opened+=1
            assert self.opened==1 and not self.frames
            start,ext,folder,title,chain=struct.unpack("<5I",self.m.mem_read(a,20))
            assert self.string(start)=="D:\\GBA\\" and self.string(title)=="选择游戏"
            assert self.string(ext)=="gba;gb;gbc"
            if self.cancel:return 0
            self.m.mem_write(folder,self.name[:7].encode()+b"\0")
            name=self.name[7:] if self.kind=="gb" else self.name
            buf=struct.unpack("<I",self.m.mem_read(chain,4))[0]
            self.m.mem_write(buf,name.encode()+b"\0")
            self.m.mem_write(a+24,words(1,0))
            return 0
        if i==397:
            assert b==0 and not self.cancel
            buf=struct.unpack("<I",self.m.mem_read(a,4))[0]
            self.m.mem_write(c,self.string(buf).encode()+b"\0")
            return 0
        if i==31:
            spec=struct.unpack("<13I",self.m.mem_read(a,52))
            assert spec[9:11]==(800,480) and spec[6]>=BASE
            assert self.m.mem_read(a+52,28)==bytes(28)
            return 41
        if i==13:return self.route!="media" and bool(self.events)
        if i==12:
            assert self.events,"unexpected blocking read"
            self.m.mem_write(a,words(0 if self.route=="global" else 41,*self.events.pop(0)))
            return 1
        if i==109:
            self.ticks+=self.tick_step
            return self.ticks
        if i==171:raise AssertionError(self.string(b))
        if i==191:return 42
        if i==79:return 41 if self.foreground else 9
        if i in (251,253):
            p,=struct.unpack("<I",self.m.mem_read(self.m.reg_read(UC_MIPS_REG_SP)+16,4))
            if i==251:
                assert (a,b,c,d)==(400,240,1,1)
                pixel=self.pixel(a,b)
                self.m.mem_write(p,bytes(pixel) if self.drawn else words(0))
            else:
                assert self.foreground and (a,b,c,d,p)==self.box
                self.drawn=True
                self.recovered+=1
            return 0
        if i==254:
            height,ptr=struct.unpack("<II",self.m.mem_read(self.m.reg_read(UC_MIPS_REG_SP)+16,8))
            assert a==42
            if d<=160:
                assert (b==0 or b+d==800) and c+height<=480
                for j in range(height):
                    assert self.m.mem_read(ptr+j*d*4,d*4)==self.m.mem_read(self.ptr+((c+j)*800+b)*4,d*4)
                self.side_pixels=getattr(self,'side_pixels',0)+d*height
                return 1
            self.box=(b,c,d,height,ptr)
            if d==800:
                assert (b,c,height)==(0,0,480)
                self.ptr=ptr
            else:
                assert (b,c,d,height)==((160,80,480,320) if self.kind=="gba" else (240,96,320,288)),self.box
                assert self.ptr!=ptr
                self.partial+=1
            assert not self.pending_frame
            self.pending_frame=True
            self.drawn=not self.clipped
            self.draws+=1
            return 1
        if i==313:
            text=self.string(d)
            if "触点峰值" in text:self.mode_labels.append(text)
            if text=="SELECT":
                self.frames+=1
                pixel=self.pixel(400,240)
                self.colors.add(int.from_bytes(pixel,"little"))
                if self.kind=="gba":
                    # Top left of the game viewport is blue, turning green on A.
                    dot=self.pixel(160,80)
                    self.a_colors.add(int.from_bytes(dot,"little"))
                    self.samples[self.frames]=int.from_bytes(dot,"little")
                    self.pressed_pixels[self.frames]=bytes(self.pixel(765,284))
                    self.b_pixels[self.frames]=bytes(self.pixel(700,357))
                    if self.frames==1:self.tap(740,284)
                    if self.frames==3:self.events.extend([(0x10,105,0),(0x12,105,0)])
                direction=40+(310<<16)
                if self.frames==4:self.events.append((1,0,740+(284<<16)))
                if self.frames==5:self.events.append((1,0,direction))
                if self.frames==6:self.events.append((4,0,50+(325<<16)))
                if self.frames==7:self.events.append((2,0,740+(284<<16)))
                if self.frames==9:self.events.append((2,0,50+(325<<16)))
                if self.frames==10:self.events.extend([(0x10,102,0),(0x12,102,0)])
                if self.frames==11:self.events.extend([(1,0,direction),(0x10,106,0)])
                if self.frames==13:self.events.append((2,0,direction))
                if self.frames==14:self.events.extend([(0x12,106,0),(0x10,79,0)])
                if self.frames==15:self.events.append((0x12,79,0))
                if self.frames==16:self.tap(740,62)
                assert self.frames<=22
            if text=="游戏已暂停" and self.stage==0:
                self.stage=1
                assert self.pcm_packets and not self.audio_open
                # Save slot one, load the same slot, mute, unmute, resume.
                for xy in [(175,212),(350,126),(350,337),(567,212),(350,126),(350,337),
                           (567,289),(350,126),(350,126),(350,337)]:
                    self.tap(*xy)
                self.events.extend([(0x10,102,0),(0x12,102,0)])
            elif text=="游戏已暂停" and self.stage==1 and self.frames>=16:
                self.stage=2
                self.tap(175 if self.change_game else 567,373)
            return 1
        assert i in (32,93,192,203,204),i
        return 0

    def interrupt(self,m,n,_):
        assert n==17,(n,hex(m.reg_read(UC_MIPS_REG_PC)))
        result=self.call(m.reg_read(UC_MIPS_REG_V0),m.reg_read(UC_MIPS_REG_V1),
                         *(m.reg_read(UC_MIPS_REG_A0+j) for j in range(4)))
        m.reg_write(UC_MIPS_REG_V0,result & 0xffffffff)

    def run(self):
        try:
            self.m.emu_start(BASE,STOP,timeout=30000000)
            assert self.m.reg_read(UC_MIPS_REG_PC)==STOP and self.m.reg_read(UC_MIPS_REG_V0)==0
            assert self.opened==(2 if self.change_game else 1)
            if self.cancel:
                assert not self.frames and not self.handles and self.name+".s0" not in self.files
                print("PASS cancel on startup")
                return
            assert self.stage==2 and self.frames>=16 and not self.handles and not self.audio_open
            assert self.draws==self.lcd_updates>=self.frames and not self.pending_frame
            assert self.partial>0
            if not self.clipped:assert self.side_pixels>0
            save=self.files[self.name+".s0"]
            assert save[28]==0x5a and zlib.crc32(save[28:])==struct.unpack_from("<I",save,20)[0]
            assert self.name+".st1.s0" in self.files
            log=self.files[r"D:\GBA\h3gba.log"]
            assert b"LCD_V2 video=4" in log
            assert (b"VIDEO_V8 mxu=1" in log)==(self.mx_rows>1)
            assert b"PACE_V4" in log and b"WAVE_V4 stereo=22050 step=5 level=17 set=0" in log
            assert self.volume_updates==2
            assert b"INPUT_V3" in log and b"KEY_V3 down=1 scan=102 mapped=26" in log
            assert b"PEN_V3 code=11 x=740 y=284" in log
            assert b"AUDIO_V3 open=1" in log and b"sound=1 volume=50" in log
            assert self.xy_reads==(1 if self.route=="media" else 0)
            assert b"STATE_SAVE slot=1 status=1" in log and b"STATE_LOAD slot=1 status=1" in log
            if self.name != r"D:\GBA\H3TEST.GBA":
                assert self.pcm_packets and any(any(packet) for packet in self.pcm_packets)
            if self.kind=="gba":
                if self.fallback:
                    assert b"JIT_FALLBACK" in log and not self.executed and not self.syncs
                    assert "解释器" in self.mode_labels[0]
                else:
                    assert b"JIT_STATE enabled=1" in log and self.executed and not self.dirty,log[-1600:]
                    assert "GBA JIT" in self.mode_labels[0]
                print("cache publications",self.syncs,"pause",self.mode_labels[0])
                assert "峰值 2" in self.mode_labels[0]
                assert self.samples[2]==0xfb00 and self.samples[4]==0xff,self.samples
                p=self.pressed_pixels
                assert p[1]==p[4]!=p[2]==p[3],p
                assert self.b_pixels[15]!=self.b_pixels[1]==self.b_pixels[13],self.b_pixels
                assert p[13]!=p[1]==p[15],p
                print("PASS left idle, Home pause/resume, right A, search B")
                print("PASS quick tap and highlight, polls",self.polls,"sleeps",self.sleeps)
                assert self.samples[7]==self.samples[13]==0xfffb00,self.samples  # combo
                assert self.samples[9]==0xfbff,self.samples                       # direction
                assert self.samples[15]==self.samples[5]==0xfb00,self.samples     # action
                assert self.samples[10]==self.samples[16]==0xff,self.samples      # released
                assert 0xff0000 in self.colors,self.colors
                assert 0xff in self.a_colors and any(0xf800<=v<=0xff00 for v in self.a_colors),self.a_colors
            print("PASS",self.kind,self.frames,"video frames, audio packets",len(self.pcm_packets),"pause, save/load, exit, SRAM",len(save)-28)
        except Exception:
            print("PC",hex(self.m.reg_read(UC_MIPS_REG_PC)),"frames",self.frames,"files",self.files.keys())
            print(self.files.get("D:\\GBA\\h3gba.log",b"")[-900:].decode("gbk","replace"))
            raise

if __name__=="__main__":
    for ext in ("gba","gb","gbc"):
        game=System(ext)
        if ext=="gba":
            game.tick_step=0
            game.files.pop(r"D:\GBA\NO_MXU.TXT")
        if ext=="gb":game.tick_step=1
        game.run()
        if ext=="gba":assert not game.sleeps and game.mx_rows>1000
        if ext=="gb":assert game.sleeps>0

    exact=System("gba")
    exact.route="window"
    exact.files.pop(exact.name)
    exact.name=r"D:\GBA\H3TEST.GBA"
    exact.files[exact.name]=bytearray((ROOT/"dist/GBA/H3TEST.gba").read_bytes())
    assert exact.files[exact.name]==make_test_rom.make_rom()
    exact.run()
    assert not exact.recovered
    print("H3TEST LCD updates",exact.lcd_updates)

    large=System("gba")
    large.route="global"
    large.clipped=True
    large.files[large.name].extend(bytes(4*1024*1024-len(large.files[large.name])))
    old=bytearray(words(0x31474643,3,0,1,1)+bytes(48))
    old[20+40]=1 # Left used to map to B
    old[20+35]=9
    old[65]=50
    ident=zlib.crc32(large.files[large.name][:192])^len(large.files[large.name])
    header=words(0x31534748,1,ident,1,len(old),zlib.crc32(old))
    large.files[large.name+".cfg.s0"]=bytearray(header+words(zlib.crc32(header))+old)

    large.run()
    cfg=large.files[large.name+".cfg.s1"][28:]
    assert cfg[4]==4 and cfg[65]==50 and [cfg[20+i] for i in (40,26,35,28)]==[0,0,9,1]
    assert large.recovered>=16
    constrained=System("gba")
    constrained.fallback=True
    constrained.m.mem_write(ENV,words(0x11000000,0x11360000,0x11f00000,0x12000000))
    constrained.run()
    cancelled=System("gba")
    cancelled.cancel=True
    cancelled.run()
