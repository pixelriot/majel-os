#!/usr/bin/env python3
"""Draws the ship of the home screen and writes boot/ship.h.

An original design for MAJEL OS: a wedge hull, a long spine and two engines on
struts that reach back. Each row holds the right half, column 0 is the centre.
Colours are the indices of the palette in boot/ship.h.
"""
from math import hypot
from pathlib import Path

W,H=85,230

def ellipse(x,y,cx,cy,rx,ry):return (hypot((x-cx)/rx,(y-cy)/ry)-1)*min(rx,ry)

def capsule(x,y,ax,ay,bx,by,r0,r1):
    t=((x-ax)*(bx-ax)+(y-ay)*(by-ay))/((bx-ax)**2+(by-ay)**2)
    t=min(1,max(0,t))
    return hypot(x-ax-t*(bx-ax),y-ay-t*(by-ay))-(r0+(r1-r0)*t)

def shell(c,d,fill=1,seam=False):
    """Hull with a bright edge. d is the distance to it, negative inside."""
    if d>=0:return c
    return 5 if d>-1.3 else 2 if d>-4 else 3 if seam else fill

def ship(x,y):
    c=shell(0,capsule(x,y,8,170,58,118,6,5))                               # struts
    c=shell(c,capsule(x,y,0,110,0,206,17,7),1,y%12<1 or abs(x-9)<.6)       # spine
    if y<92:half=62*min(1,max(0,(y-4)/88))**.62
    else:half=62-(min(40,y-92)/40)**2*34
    d=max((x-half)*.85,4-y,y-126)                                          # wedge
    c=shell(c,d,1,y%18<1 or abs(x-y*.42)<.7 or abs(x-y*.2)<.7)
    if d<-4:
        if abs(x-half+9)<1.6 and y<88:c=6
        if (abs(x-half+15)<1.1 or abs(y-112)<1.1) and (x+2*y)%7<3:c=5      # windows
    c=shell(c,ellipse(x,y,0,78,24,21))                                     # bridge
    for r,k in ((14,5),(12.5,2),(14*.62,6),(14*.38,2),(14*.2,7)):
        if ellipse(x,y,0,78,r,r*.8)<0:c=k
    if x<3 and 138<y<190:c=3 if y%6<1 else 8
    if x<4 and 198<y<205:c=7
    z,r,top=abs(x-66),10,84                                                # engines
    d=capsule(x,y,66,top+r,66,203,r,r*.45);collar=top+r*1.1
    c=shell(c,d,2,y%10<1)
    if d<-1.3:
        if y<collar:c=7 if z<r*.6 else 6
        if abs(y-collar-1)<1:c=5
        if collar+8<y<192 and z<r*.35:c=3 if y%6<1 else 8
    return c

def runs():
    line=[ship(x,y) for y in range(H) for x in range(W)];out=[];i=0
    while i<len(line):
        n=1
        while n<16 and i+n<len(line) and line[i+n]==line[i]:n+=1
        out.append(line[i]<<4|n-1);i+=n
    return out

if __name__=='__main__':
    data=runs()
    rows=[''.join(f'{b},' for b in data[i:i+28]) for i in range(0,len(data),28)]
    Path(__file__).resolve().parents[1].joinpath('boot/ship.h').write_text(f'''// The ship of the home screen on a five-pixel grid, written by tools/ship.py.
// Right half only, mirrored about the centreline. Each byte is a run: colour in
// the upper four bits, length minus one in the lower four. Colour 0 stays dark.
enum {{ SHIP_W={W}, SHIP_H={H}, SHIP_Y=490 }};   // in the middle between the rails
static const unsigned char ship_runs[]={{
{chr(10).join(rows)}
}};
static void ship(void){{
    static const unsigned int palette[]={{0,0x071723,0x113549,0x22526a,0x468da5,
        0x98dfeb,0xe68c47,0xffd18a,0x42e3e1}};
    int at=0;
    for(unsigned i=0;i<sizeof ship_runs;i++){{
        int colour=ship_runs[i]>>4;
        for(int n=(ship_runs[i]&15)+1;n>0;n--,at++){{
            if(!colour)continue;
            int x=at%SHIP_W*5,y=SHIP_Y+at/SHIP_W*5;
            rect(718+x,y,5,5,pixel(palette[colour]));
            if(x)rect(718-x,y,5,5,pixel(palette[colour]));
        }}
    }}
    for(int i=-1;i<=1;i+=2){{
        int x=720+i*534;
        for(int k=0;k<=24;k++){{
            int w=k%6?12:38;
            rect(x-(i>0?w:0),SHIP_Y-24+50*k,w,4,k%6?rule():muted());
        }}
        rect(x-6,SHIP_Y+290,12,12,amber());
    }}
}}
''')
    print(len(data),'bytes')
