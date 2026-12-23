from smoke_bua import System, BASE, STOP, words

class Pressure(System):
    def __init__(self, mode):
        super().__init__('gba')
        self.tick_step = 0
        self.mode = mode
        self.log_opens=0
        self.files.pop(r"D:\GBA\NO_MXU.TXT")

    def call(self,g,i,a,b,c,d):
        if (g,i)==(1,313) and self.string(d)=='SELECT':
            self.frames+=1
            if self.frames==10:
                self.m.emu_stop()
            return 0
        if (g,i)==(2,0) and self.frames and self.string(a).endswith('h3gba.log'):
            self.log_opens+=1
        if (g,i)==(6,313) and self.frames and self.mode=='key':
            self.events.append((0x10,106,0))
        if (g,i)==(6,313) and self.frames and self.mode=='hold':
            self.events.append((4 if self.xy_reads or self.down_sent else 1,0,(284<<16)|740))
            self.down_sent=True
        if (g,i)==(3,34) and self.mode=='busy' and 1<=self.frames<=2:
            return 0
        if (g,i)==(6,5) and self.mode=='slow':
            self.m.mem_write(a,words(self.frames//2,34,12,21,12,2026,1))
            return 0
        return super().call(g,i,a,b,c,d)

def run(mode):
    s=Pressure(mode)
    s.down_sent=False
    s.m.emu_start(BASE,STOP,timeout=30000000)
    assert s.frames==10
    print(mode,s.polls,s.xy_reads,s.sleeps,len(s.pcm_packets))
    return s

if __name__=='__main__':
    normal=run('normal')
    hold=run('hold')
    key=run('key')
    assert not key.log_opens and not hold.log_opens
    assert key.polls<=normal.polls+1 and key.side_pixels==hold.side_pixels==8000
    busy=run('busy')
    slow=run('slow')
    assert hold.xy_reads>20 and hold.polls<=normal.polls+1
    assert busy.sleeps>0 and b''.join(busy.pcm_packets)==b''.join(normal.pcm_packets)
    assert len(slow.pcm_packets)>len(normal.pcm_packets)
    print('PASS sustained MOVE, PCM recovery and adaptive skipping')
