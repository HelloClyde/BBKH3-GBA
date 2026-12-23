"""Exercise the released renderer with a padded source pitch and no overlay."""
import struct
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_MIPS32, UC_HOOK_BLOCK
from unicorn.mips_const import UC_MIPS_REG_A0, UC_MIPS_REG_RA, UC_MIPS_REG_SP
from smoke_bua import ROOT, BASE, STOP, payload, words, rgb

with (ROOT/"build/release/H3GBA.elf").open("rb") as f:
    syms = {s.name:s["st_value"] for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()}
m=Uc(UC_ARCH_MIPS,UC_MODE_MIPS32)
m.mem_map(BASE,0x2000000)
m.mem_write(BASE,payload(ROOT/"dist/GameBoy.bua"))
m.mem_write(next(v for k,v in syms.items() if k.startswith("checked.")),words(1))
src,sp=0x11000000,0x11fff000
def capture(m,pc,size,partial):
    ptr=m.reg_read(UC_MIPS_REG_A0)
    assert partial==reuse
    if partial:
        assert [m.reg_read(UC_MIPS_REG_A0+i) for i in (1,2,3)]==[x,y,w*n]
        assert m.mem_read(m.reg_read(UC_MIPS_REG_SP)+16,4)==words(h*n)
        expected=b"".join(rows)
    else:
        line=bytes(4*x)
        edge=bytes(y*800*4)
        expected=edge+b"".join(line+r+line for r in rows)+edge
    assert m.mem_read(ptr,len(expected))==expected
    m.emu_stop()
    seen.append(pc)
for label,partial in [("h3_present",False),("h3_present_center",True)]:
    addr=syms[label]
    m.hook_add(UC_HOOK_BLOCK,capture,partial,begin=addr,end=addr)
seen=[]
for w,h in ((240,160),(160,144)):
    for index,(n,reuse) in enumerate(((2,False),(2,True),(2,True),(2,True),(3,False),(3,False),(2,False))):
        pitch=2*w+16
        x,y=(800-n*w)//2,(480-n*h)//2
        rows=[]
        for j in range(h):
            seed=1 if index in (1,2,3) else index
            pixels=[((j*w+i+seed)*40503)&65535 for i in range(w)]
            if index==3 and j==h-1:pixels[-1]^=1
            m.mem_write(src+j*pitch,struct.pack("<%dH"%w,*pixels)+bytes([255])*16)
            rows.extend([b"".join(words(rgb(p))*n for p in pixels)]*n)
        m.reg_write(UC_MIPS_REG_SP,sp)
        m.reg_write(UC_MIPS_REG_RA,STOP)
        m.mem_write(sp+16,words(0,n-2))
        for i,arg in enumerate((src,pitch,w,h)):
            m.reg_write(UC_MIPS_REG_A0+i,arg)
        m.emu_start(syms["h3_present_game"],STOP,count=30000000)
assert len(seen)==14
print("PASS 14 LCD frames, every pixel, 2x/3x, padded source, partial and mode switch")
