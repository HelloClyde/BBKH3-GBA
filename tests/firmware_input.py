"""Optional check using only a matching, already loaded V2.00 kernel in RAM.
Usage: python tests/firmware_input.py path/to/postload.bin
No card, hardware, or firmware writes.
"""
from unicorn import *
from unicorn.mips_const import *
import hashlib,struct
def check(data):
 assert hashlib.sha256(data).hexdigest()=='485b420caa6a3e458a90073325747a6613f255a71a8486198fc80193fad2bdb2'
 cpu=Uc(UC_ARCH_MIPS,UC_MODE_MIPS32)
 cpu.mem_map(0,0x800000)
 cpu.mem_write(0x5000,data)
 def word(addr):return int.from_bytes(cpu.mem_read(addr&0x1fffffff,4),'little')
 def put(addr,v):cpu.mem_write(addr&0x1fffffff,struct.pack('<I',v))
 stop=0x80600000
 def run(entry,*args):
    cpu.reg_write(UC_MIPS_REG_RA,stop)
    cpu.reg_write(UC_MIPS_REG_SP,0x80500000)
    for i,x in enumerate(args):cpu.reg_write(UC_MIPS_REG_A0+i,x)
    cpu.emu_start(entry,stop,count=50000)
    assert cpu.reg_read(UC_MIPS_REG_PC)==stop
 run(0x80013170)
 def slot(i):return word(word(0x4018)+4*i)
 assert (slot(43),slot(44))==(0x800360f8,0x80036040)
 assert word(0x8000cb08)==0x0c00d83e and word(0x8000cb10)==0x0c00d810
 print("PASS D/I flush order and service directory")
 # Feed synthetic two-finger packets to the FocalTech parser.
 reports=[]
 for raw_x,raw_y in [(300,800),(700,500)]:
    cpu.mem_write(0x400100,struct.pack(">B4H",3,3250,715,raw_x,raw_y))
    run(0x800581e0,0x80400100,9,0x80400200)
    report=struct.unpack("<5I",cpu.mem_read(0x400200,20))
    assert report[0]==2 and all(0<v<bound for v,bound in zip(report[1:],(800,480,800,480)))
    reports.append(report)
 assert reports[0][:3]==reports[1][:3] and reports[0][3:]!=reports[1][3:]
 print("PASS two decoded contacts",reports)
 # Snapshot of controller state after a two-contact report. Exercise
 # stock getters, substituting only scheduler lock/unlock and queue delivery.
 def external(c,pc,n,_):
    if pc==0x8000a468:
        p=c.reg_read(UC_MIPS_REG_A1)
        queue.append((word(p+4),word(p)))
    c.reg_write(UC_MIPS_REG_V0,0)
    c.reg_write(UC_MIPS_REG_PC,c.reg_read(UC_MIPS_REG_RA))
 for pc in (0x80055ed4,0x80055eec,0x8000a468):cpu.hook_add(UC_HOOK_CODE,external,begin=pc,end=pc)
 put(0x188180,1)
 put(0x188388,0x801881e0)
 queue=[]
 for _,px,py,x,y in reports:
    put(0x1881e8,px+(py<<16))
    put(0x1881ec,x<<16)
    put(0x1881f0,y)
    put(0x400000,0xabcd0000)
    put(0x400004,0x12340000)
    run(slot(48),0x80400000,0x80400004)
    assert (word(0x400000),word(0x400004))==(0xabcd0000+px,0x12340000+py)
    run(slot(292),11,(px<<16)+py,(x<<16)+y)
 assert queue==[(11,(px<<16)+py)]*2,queue
 print("PASS 6/48 and 6/292 expose identical first coordinate for two different second points")

if __name__=="__main__":
 from pathlib import Path
 import sys
 check(Path(sys.argv[1]).read_bytes())
