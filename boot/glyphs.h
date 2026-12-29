#pragma once
// The wire is UTF-8. Internally each supported letter occupies one bitmap cell.
// Latin-1 glyph indices for Ä, Ö, Ü and the sharp S (including capital ẞ).
enum { GL_AE=0xc4, GL_OE=0xd6, GL_UE=0xdc, GL_SHARP_S=0xdf };
static inline int next_cell(const unsigned char **cursor){
    const unsigned char *p=*cursor;
    unsigned c=*p++;
    if(c==0xc3 && (*p==0x84 || *p==0xa4 || *p==0x96 || *p==0xb6 ||
                  *p==0x9c || *p==0xbc || *p==0x9f)){
        c=0xc0+(*p++ & 0x3f);
        if(c!=GL_SHARP_S)c&=~32u;
    }else if(c==0xe1 && p[0]==0xba && p[1]==0x9e){
        p+=2;c=GL_SHARP_S;
    }else if(c>=127){
        *cursor=p;return -1;
    }else if((c=='A'||c=='a'||c=='O'||c=='o'||c=='U'||c=='u') && p[0]==0xcc && p[1]==0x88){
        p+=2;
        c=(c=='A'||c=='a')?GL_AE:(c=='O'||c=='o')?GL_OE:GL_UE;
    }
    *cursor=p;
    return c;
}
// In-place conversion can only shorten the string. Reject unknown bytes in commands.
static inline int display_cells(char *line){
    const unsigned char *p=(const unsigned char *)line;
    int n=0;
    while(*p){
        int c=next_cell(&p);
        if(c<32)return -1;
        line[n++]=(char)c;
    }
    line[n]=0;
    return n;
}
