"""Decode the specific MXU1 row in the built BUA, independent of Unicorn."""
import struct

def row_code(image,scale=0):
    start=image.index(struct.pack("<3I",0x7008042e,0x35090007,0x7009042f))
    for _ in range({0:0,2:1,3:2}[scale]):
        start=image.index(image[start:start+12],start+12)
    end=image.index(struct.pack("<3I",0x7008042f,0x03e00008,0),start)+12
    return start,struct.unpack("<%dI"%((end-start)//4),image[start:end])

def rgb(pixel):
    r,g,b=pixel>>11,(pixel>>5)&63,pixel&31
    return ((r*8+r//4)<<16)|((g*4+g//16)<<8)|(b*8+b//4)

def simulate(code,src,scale=0):
    block=8 if scale else 24
    assert len(src)%block==0
    dst=bytearray(len(src)//block*(16*scale if scale else 80))
    xr=[0]*17
    xr[16]=0x80
    reg=[0]*32
    reg[6]=len(src)//block
    pc=0
    pending=None
    while pc<len(code):
        inst=code[pc]
        pc+=1
        target,pending=pending,None
        op=inst>>26
        rs,rt=(inst>>21)&31,(inst>>16)&31
        imm=inst&65535
        signed=imm-65536 if imm>=32768 else imm
        if op==15:reg[rt]=imm<<16
        elif op==13:reg[rt]=reg[rs]|imm
        elif op==9:reg[rt]=reg[rs]+signed
        elif op==5:
            if reg[rs]!=reg[rt]:pending=pc+signed
        elif op==28:
            fn=inst&63
            a,b,c,d=[(inst>>n)&15 for n in (6,10,14,18)]
            if fn==46:reg[rt]=xr[(inst>>6)&31]
            elif fn==47:xr[(inst>>6)&31]=reg[rt]
            else:
                assert xr[16]&1
                if fn in (16,17):
                    offset=reg[rs]+((inst>>10)&1023)*4
                    if fn==16:
                        assert rs==4
                        xr[a]=struct.unpack_from("<I",src,offset)[0]
                    else:
                        assert rs==5
                        struct.pack_into("<I",dst,offset,xr[a])
                elif fn in (52,53):
                    def shift(v):
                        n=(inst>>22)&15
                        def lane(x):return (x<<n)&65535 if fn==52 else x>>n
                        return lane(v&65535)|(lane(v>>16)<<16)
                    xr[a],xr[d]=shift(xr[b]),shift(xr[c])
                elif fn==39 and d in (5,6):
                    xr[a]=xr[b]&xr[c] if d==5 else xr[b]|xr[c]
                else:
                    assert fn==61 and inst>>24==0x73
                    xr[a],xr[d]=(xr[b]&0xffff0000)|(xr[c]>>16),((xr[b]&65535)<<16)|(xr[c]&65535)
        else:assert inst in (0x03e00008,0)
        if target is not None:pc=target
    assert xr[16]==0x80 and reg[4]==len(src) and reg[5]==len(dst) and reg[6]==0
    return bytes(dst)

if __name__=="__main__":
    from smoke_bua import ROOT,payload
    _,code=row_code(payload(ROOT/"dist/GameBoy.bua"))
    # Odd multiplier walks all 16-bit colors with different adjacent pixels.
    for k in range(0,65536,480):
        pixels=[(i*40503)&65535 for i in range(k,k+480)]
        result=simulate(code,struct.pack("<480H",*pixels))
        assert result==struct.pack("<800I",*(rgb(pixels[i*3//5]) for i in range(800)))
    for n in (2,3):
        _,code=row_code(payload(ROOT/"dist/GameBoy.bua"),n)
        for k in range(0,65536,240):
            pixels=[(i*40503)&65535 for i in range(k,k+240)]
            result=simulate(code,struct.pack("<240H",*pixels),n)
            assert result==struct.pack("<%dI"%(240*n),*(rgb(v) for v in pixels for _ in range(n)))
    print("PASS MXU all 65536 colors, 3:5 UI, 2x / 3x integer, bounds, XR16 restore")
