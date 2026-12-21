"""Optional H3 V2.00 GUIOS contract test. Supply your own guios.bin.

Run the firmware extension parser, result builder and name accessor. Simulate
list control messages rather than booting GUIOS or accessing any real card.
"""
from pathlib import Path
import hashlib
import struct
import sys
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_MIPS32, UC_HOOK_CODE
from unicorn.mips_const import (UC_MIPS_REG_V0, UC_MIPS_REG_A0, UC_MIPS_REG_RA,
                                UC_MIPS_REG_PC, UC_MIPS_REG_SP)
from smoke_bua import System, words, BASE

def word(m, addr):
    return int.from_bytes(m.mem_read(addr,4),"little")

class Native(System):
    def __init__(self,image):
        super().__init__("gba")
        original=self.name
        self.name="E:\\Games\\测试.gba"
        self.files[self.name]=self.files.pop(original)
        self.change_game=True  # Select on startup, cancel after changing games.
        self.g=Uc(UC_ARCH_MIPS,UC_MODE_MIPS32)
        self.g.mem_map(0x750000,0x800000)
        self.g.mem_map(BASE,0x2000000)
        self.g.mem_write(0x750000,image)
        for addr in [0x8085de00,0x809e5bc0]:
            self.g.hook_add(UC_HOOK_CODE,self.control,begin=addr,end=addr)

    def control(self,m,addr,size,_):
        result=0
        if addr==0x809e5bc0:
            msg,index,dest=(m.reg_read(UC_MIPS_REG_A0+i) for i in [1,2,3])
            dest &= 0x1fffffff  # KSEG stack in the host-side memory API
            if msg==0xf191:
                if self.opened==1:
                    m.mem_write(dest,words(4,5))
                    result=2
            elif msg==0xf19f:
                result=-1 if self.opened==2 else 5
            elif msg==0xf189:
                m.mem_write(dest,("other.gba" if index==4 else "测试.gba").encode("gbk")+b"\0")
            elif msg==0x80a:
                m.mem_write(dest,b"E:\\Games\\\0")
            else:
                assert msg==0xf18e,hex(msg)
        m.reg_write(UC_MIPS_REG_V0,result&0xffffffff)
        m.reg_write(UC_MIPS_REG_PC,m.reg_read(UC_MIPS_REG_RA))

    def firmware(self,pc,*args):
        stop=0x80750100
        self.g.reg_write(UC_MIPS_REG_RA,stop)
        self.g.reg_write(UC_MIPS_REG_SP,0x80ef0000)
        for i,value in enumerate(args):
            self.g.reg_write(UC_MIPS_REG_A0+i,value)
        self.g.emu_start(pc,stop,count=200000)
        assert self.g.reg_read(UC_MIPS_REG_PC)==stop

    def call(self,g,i,a,b,c,d):
        if (g,i)==(1,399):
            self.opened+=1
            assert self.opened<=2
            desc=bytes(self.m.mem_read(a,120))
            fields=struct.unpack("<30I",desc)
            start,ext,directory,title,chain=fields[:5]
            if self.opened==2:
                assert self.name+".s0" in self.files and not self.audio_open
            expected="D:\\GBA\\" if self.opened==1 else "E:\\Games\\"
            assert self.string(start)==expected and self.string(title)=="选择游戏"
            assert self.string(ext)=="gba;gb;gbc"
            assert fields[6:8]==(0,0xffffffff) and fields[12]==0
            self.g.mem_write(a,desc)
            self.g.mem_write(ext,bytes(self.m.mem_read(ext,12)))
            self.g.mem_write(chain,bytes(self.m.mem_read(chain,36)))
            self.g.mem_write(0xe5b7a4,b"E:\\Games\\\0")
            self.firmware(0x809f73b0,0,a)
            assert self.g.mem_read(0xe5bbf2,1)==b"\3"
            assert [self.g.mem_read(0xe5bb84+j*11,11).split(b"\0")[0] for j in range(3)]==[b"gba",b"gb",b"gbc"]
            self.firmware(0x809f7bb4,0,a,0)
            assert word(self.g,a+24)==(0 if self.opened==2 else 2)
            if self.opened==1:assert word(self.g,a+28)==1
            for addr,size in [(a,120),(directory,512),(word(self.g,chain),512),
                              (word(self.g,chain+12),512)]:
                self.m.mem_write(addr,bytes(self.g.mem_read(addr,size)))
            return 0
        if (g,i)==(1,397):
            assert self.opened==1 and b==1
            self.firmware(0x809f7240,a,b,c)
            self.m.mem_write(c,bytes(self.g.mem_read(c,512)))
            assert self.string(c)==self.name
            return 0
        return super().call(g,i,a,b,c,d)

if __name__=="__main__":
    image=Path(sys.argv[1]).read_bytes()
    if hashlib.sha256(image).hexdigest()!="fc45317cc1feb8ac863a74652c9f8bbbe49dba0f9c67348607307c51dd5e45cc":
        raise ValueError("Expected H3 V2.00 guios.bin")
    test=Native(image)
    test.run()
    assert test.opened==2
    print("PASS GUIOS direct entry, E drive GBK selection, save before change, last folder, cancel")
