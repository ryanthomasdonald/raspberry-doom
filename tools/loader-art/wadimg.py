import struct, sys
def lumps(path):
    d=open(path,'rb').read()
    n,off=struct.unpack('<II',d[4:12])
    L={}
    for i in range(n):
        p,s,name=struct.unpack('<II8s',d[off+16*i:off+16*i+16])
        L[name.rstrip(b'\0').decode()]=d[p:p+s]
    return L
def patch(data):
    w,h,lo,to=struct.unpack('<hhhh',data[:8])
    cols=struct.unpack('<%dI'%w,data[8:8+4*w])
    px=[[None]*w for _ in range(h)]
    for x,c in enumerate(cols):
        p=c
        while data[p]!=255:
            top=data[p]; n=data[p+1]
            for j in range(n): 
                if top+j<h: px[top+j][x]=data[p+3+j]
            p+=n+4
    return w,h,px
def palette(L):
    p=L['PLAYPAL'][:768]
    return [tuple(p[i*3:i*3+3]) for i in range(256)]
