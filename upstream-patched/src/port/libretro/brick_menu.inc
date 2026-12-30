/* BRICK-PRO-NANO-J2ME 0.1.5, MIT. Included by the software libretro port. */
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
#include "brick_font.h"
#define BR_MAX 65536u
#define BR_W 480
#define BR_H 360
#define BR_REQ 3
#define BR_SLOT_COUNT 5
#define BR_TH_W 144
#define BR_TH_H 86
/* Occupied includes corrupt/incompatible regular files: never overwrite silently. */
enum { BR_SLOT_UNKNOWN=-1, BR_SLOT_EMPTY=0, BR_SLOT_USED=1 };
typedef struct { int state; uint64_t size; char date[11], clock[9]; } br_slot_meta;
enum { BR_FIND=1, BR_FILTER, BR_READ, BR_WRITE };
enum { BR_HOME=0, BR_RESULTS=1, BR_NUMBER=2, BR_EDITOR=3 };
typedef struct {
    uint32_t op, width, count, offset;
    int32_t value, expected;
    uint32_t offsets[BR_MAX];
} br_packet;
/* Only the VM worker touches the arena. The request owns its copied packet. */
static int br_worker(nj_lr *s, nj_u1 *blob, nj_size size)
{
    br_packet *p = (br_packet *)blob;
    nj_u1 bytes[4];
    void *mem = NULL;
    nj_size len = 0;
    unsigned i;
    if (size != sizeof(*p) || !p || p->count > BR_MAX ||
        (p->width != 1 && p->width != 2 && p->width != 4)) return NJ_ERR_FORMAT;
    for (i=0;i<p->width;i++) bytes[i]=(nj_u1)((uint32_t)p->value>>(i*8));
    if (p->op==BR_FIND) {
        p->count=nj_vm_cheat_find(s->vm,bytes,p->width,p->width,p->offsets,BR_MAX);
    } else if (p->op==BR_FILTER) {
        p->count=nj_vm_cheat_filter(s->vm,p->offsets,p->count,bytes,p->width,p->offsets);
    } else if (p->op==BR_READ || p->op==BR_WRITE) {
        uint32_t x=0;
        if (nj_vm_memory_region(s->vm,&mem,&len)!=NJ_OK || !mem ||
            p->offset>len || p->width>len-p->offset || p->offset%p->width) return NJ_ERR_FORMAT;
        for(i=0;i<p->width;i++) x|=(uint32_t)((nj_u1*)mem)[p->offset+i]<<(i*8);
        if(p->width==1) x=(uint32_t)(int32_t)(int8_t)x;
        if(p->width==2) x=(uint32_t)(int32_t)(int16_t)x;
        if(p->op==BR_WRITE){
            if((int32_t)x!=p->expected) return NJ_ERR_STATE;
            memcpy((nj_u1*)mem+p->offset,bytes,p->width);
        } else p->value=(int32_t)x;
    } else return NJ_ERR_FORMAT;
    return NJ_OK;
}

static struct {
    int open, page, row, modrow, slot, speed, width, trusted, pending, cursor, neg;
    int selected, count, history_stage, history;
    int confirm, confirm_yes, thumb_w, thumb_h;
    int import_count;
    unsigned import_conflicts, import_warning;
    br_slot_meta slots[BR_SLOT_COUNT];
    uint32_t thumb[BR_TH_W*BR_TH_H];
    uint16_t prev;
    int32_t last, expected;
    uint32_t offsets[BR_MAX];
    char digits[11], status[96];
} br;
static const unsigned br_rates[]={50,75,100,125,150,175,200,225,250,275,300};
static unsigned br_speed(void){return br_rates[br.speed>=0&&br.speed<=10?br.speed:2];}
static void br_reset(void){memset(&br,0,sizeof br);br.speed=2;br.width=4;br.slot=1;}
static void br_notice(const char *s){snprintf(br.status,sizeof br.status,"%s",s);}
static int br_path(nj_lr *s,char *path,size_t n,const char *name){
    const char *dir=getenv("BRICK_NANO_GAME_DIR");
    int k;
    if(!dir||!*dir) dir=s->base_dir;
    k=snprintf(path,n,"%s/%s",dir,name);
    return k>0 && (size_t)k<n;
}
static int br_slot_path(nj_lr *s,int slot,char *path,size_t n){
    char name[32];
    if(slot<1||slot>BR_SLOT_COUNT)return 0;
    snprintf(name,sizeof name,"slot-%d.njs",slot);
    return br_path(s,path,n,name);
}
/* File mtime gives local device time for both old and new saves. No sidecars. */
static void br_slot_stat(nj_lr *s,int slot,br_slot_meta *m){
    char path[2200];struct stat st;struct tm *local=NULL;
#if !defined(_WIN32)
    struct tm local_value;
#endif
    memset(m,0,sizeof *m);m->state=BR_SLOT_UNKNOWN;
    if(!br_slot_path(s,slot,path,sizeof path))return;
    if(stat(path,&st)!=0){if(errno==ENOENT)m->state=BR_SLOT_EMPTY;return;}
    if(!S_ISREG(st.st_mode))return;
    m->state=BR_SLOT_USED;m->size=st.st_size>0?(uint64_t)st.st_size:0;
    if(st.st_mtime>0){
#if defined(_WIN32)
        local=localtime(&st.st_mtime);
#else
        local=localtime_r(&st.st_mtime,&local_value);
#endif
    }
    if(local){
        if(!strftime(m->date,sizeof m->date,"%Y-%m-%d",local))m->date[0]=0;
        if(!strftime(m->clock,sizeof m->clock,"%H:%M:%S",local))m->clock[0]=0;
    }
}
/* v2 NJLR snapshot stores the exact complete rotated front framebuffer
 * after its back buffer. Read only that bounded image, not the VM heap.
 * Header checks are for preview safety; the existing loader verifies full CRC. */
static void br_slot_preview(nj_lr *s){
    br_slot_meta *m=&br.slots[br.slot-1];
    char path[2200];nj_u1 h[LR_STATE_HEADER],*raw=NULL;
    uint64_t pixels,offset;uint32_t total,vm;int w=s->out_w,hgt=s->out_h,tw,th,x,y;
    FILE *f=NULL;
    br.thumb_w=br.thumb_h=0;
    if(m->state!=BR_SLOT_USED||m->size<LR_STATE_HEADER||
       w<=0||hgt<=0||(s->bpp!=2&&s->bpp!=4))return;
    pixels=(uint64_t)w*(uint64_t)hgt*(unsigned)s->bpp;
    if(!pixels||pixels>16u*1024u*1024u||!br_slot_path(s,br.slot,path,sizeof path))return;
    f=fopen(path,"rb");if(!f)return;
    if(fread(h,1,sizeof h,f)!=sizeof h||
       lr_state_u32(h)!=LR_STATE_MAGIC||lr_state_u32(h+4)!=LR_STATE_VERSION||
       lr_state_u32(h+16)!=s->jar_crc||lr_state_u32(h+24)!=pixels||
       lr_state_u32(h+28)!=(nj_u4)s->rotation)goto done;
    total=lr_state_u32(h+8);vm=lr_state_u32(h+20);
    if((uint64_t)total!=m->size||(uint64_t)total!=LR_STATE_HEADER+2u*pixels+(uint64_t)vm||
       (s->state_bound&&total>s->state_bound))goto done;
    offset=LR_STATE_HEADER+pixels; /* bounded above, fits long on 32-bit too */
    raw=(nj_u1*)malloc((size_t)pixels);
    if(!raw||fseek(f,(long)offset,SEEK_SET)!=0||fread(raw,1,(size_t)pixels,f)!=(size_t)pixels)goto done;
    if((uint64_t)w*BR_TH_H>(uint64_t)hgt*BR_TH_W){tw=BR_TH_W;th=(int)((uint64_t)hgt*tw/w);}
    else{th=BR_TH_H;tw=(int)((uint64_t)w*th/hgt);}
    if(tw<1)tw=1;if(th<1)th=1;
    for(y=0;y<th;y++)for(x=0;x<tw;x++){
        size_t p=((size_t)((uint64_t)y*hgt/th)*w+(size_t)((uint64_t)x*w/tw))*s->bpp;
        uint32_t rgb;
        if(s->bpp==2){
            unsigned v=(unsigned)raw[p]|((unsigned)raw[p+1]<<8);
            unsigned r=(v>>11)&31,g=(v>>5)&63,b=v&31;
            rgb=((r<<3|r>>2)<<16)|((g<<2|g>>4)<<8)|(b<<3|b>>2);
        }else rgb=lr_state_u32(raw+p)&0xffffffu;
        br.thumb[(size_t)y*BR_TH_W+x]=rgb;
    }
    br.thumb_w=tw;br.thumb_h=th;
done:
    free(raw);fclose(f);
}
/* Refresh only on opening, changing the selected slot, or completing a save. */
static void br_refresh_slots(nj_lr *s){
    int i;for(i=1;i<=BR_SLOT_COUNT;i++)br_slot_stat(s,i,&br.slots[i-1]);
    br_slot_preview(s);
}
static int br_atomic(const char *path,const void *buf,size_t size){
    char tmp[2304]; FILE *f; int ok;
    if(snprintf(tmp,sizeof tmp,"%s.tmp",path)>=(int)sizeof tmp) return 0;
    f=fopen(tmp,"wb");if(!f)return 0;
    ok=fwrite(buf,1,size,f)==size && fflush(f)==0;
    if(fclose(f)!=0) ok=0;
    if(ok && rename(tmp,path)==0)return 1;
    remove(tmp);return 0;
}
static int br_req(nj_lr *s,br_packet *p){
    nj_u1 *out=NULL;nj_size n=0;
    int rc=lr_request_state(s,BR_REQ,p,sizeof(*p),&out,&n);
    if(rc==NJ_OK && out && n==sizeof(*p)) memcpy(p,out,sizeof(*p));
    else rc=NJ_ERR_STATE;
    free(out);return rc==NJ_OK;
}
/* Search table is scoped by JAR hash directory; never automatically writes
 * historic offsets. The user must re-filter at two distinct values first. */
static int br_table_save(nj_lr *s){
    char path[2200];size_t n=24+(size_t)br.count*4;unsigned i;
    nj_u1 *b=(nj_u1*)malloc(n);int ok;
    if(!b)return 0;
    memcpy(b,"BCT1",4);lr_state_put(b+4,s->jar_crc);
    lr_state_put(b+8,(uint32_t)br.width);lr_state_put(b+12,(uint32_t)br.count);
    lr_state_put(b+16,(uint32_t)br.last);
    for(i=0;i<(unsigned)br.count;i++)lr_state_put(b+24+i*4,br.offsets[i]);
    lr_state_put(b+20,nj_crc32(b+24,(nj_u4)(n-24),0));
    ok=br_path(s,path,sizeof path,"search.bct")&&br_atomic(path,b,n);free(b);return ok;
}
static int br_table_load(nj_lr *s){
    char path[2200];FILE *f;nj_u1 h[24],*buf;uint32_t n,w,i;int ok=0;
    if(!br_path(s,path,sizeof path,"search.bct")||!(f=fopen(path,"rb")))return 0;
    if(fread(h,1,24,f)!=24||memcmp(h,"BCT1",4)||lr_state_u32(h+4)!=s->jar_crc){fclose(f);return 0;}
    w=lr_state_u32(h+8);n=lr_state_u32(h+12);
    if((w!=1&&w!=2&&w!=4)||n>BR_MAX){fclose(f);return 0;}
    buf=(nj_u1*)malloc(n*4u+1);if(!buf){fclose(f);return 0;}
    if(fread(buf,1,n*4u,f)==n*4u && fgetc(f)==EOF && lr_state_u32(h+20)==nj_crc32(buf,n*4u,0)){
        br.width=(int)w;br.count=(int)n;br.last=(int32_t)lr_state_u32(h+16);
        for(i=0;i<n;i++)br.offsets[i]=lr_state_u32(buf+i*4);
        br.trusted=0;br.history_stage=0;br.history=1;br.selected=0;ok=1;
    }
    free(buf);fclose(f);return ok;
}
static void br_search(nj_lr *s,int filter,int32_t value){
    br_packet *p=(br_packet*)calloc(1,sizeof(*p));
    if(!p){br_notice("内存不足");return;}
    if(filter&&!br.count){br_notice("没有候选，请先搜索");free(p);return;}
    p->op=filter?BR_FILTER:BR_FIND;p->width=br.width;p->value=value;
    if(filter){p->count=br.count;memcpy(p->offsets,br.offsets,(size_t)br.count*4);}
    if(br_req(s,p)){
        if(!filter){br.trusted=1;br.history=0;br.history_stage=0;}
        else if(!br.trusted&&value!=br.last&&p->count){
            if(++br.history_stage>=2)br.trusted=1;
        }
        br.last=value;br.count=(int)p->count;br.selected=0;
        memcpy(br.offsets,p->offsets,(size_t)br.count*4);
        if(!br_table_save(s))br_notice("已搜索，记录保存失败");
        else if(p->count==BR_MAX)br_notice("结果已达上限，请筛选");
        else if(br.history&&!br.trusted)br_notice("历史候选，继续改变数值筛选");
        else br_notice("搜索完成，记录已保存");
    }else br_notice("搜索失败，当前无安全帧");
    free(p);
}
static void br_state(nj_lr *s,int load){
    char path[2200];nj_u1 *blob=NULL;nj_size n=0;int ok=0;FILE *f;
    if(!br_slot_path(s,br.slot,path,sizeof path)){br_notice("路径过长");return;}
    if(s->external_io||!s->state_bound){br_notice("当前游戏不支持即时存档");return;}
    if(!load){
        if(lr_request_state(s,LR_REQ_SAVE,NULL,0,&blob,&n)==NJ_OK&&blob&&n<=s->state_bound)
            ok=br_atomic(path,blob,n);
        free(blob);br_refresh_slots(s);br_notice(ok?"即时存档成功":"即时存档失败");return;
    }
    f=fopen(path,"rb");if(!f){br_notice("这个槽位没有存档");return;}
    if(fseek(f,0,SEEK_END)==0){
        long length=ftell(f);
        if(length>=LR_STATE_HEADER&&(uint64_t)length<=s->state_bound&&fseek(f,0,SEEK_SET)==0){
            n=(nj_size)length;blob=(nj_u1*)malloc(n);
            if(blob&&fread(blob,1,n,f)==n&&lr_state_u32(blob+8)==n)
                ok=lr_request_state(s,LR_REQ_LOAD,blob,n,NULL,NULL)==NJ_OK;
        }
    }
    fclose(f);free(blob);
    if(ok){lr_publish_memory_maps(s);br.trusted=0;br.history=1;br.history_stage=0;
        br_notice("即时读档成功，候选需验证");}
    else br_notice("即时读档失败，原游戏保留");
}
/* An occupied regular file always requires a second A edge, even if its
 * header/thumbnail is invalid. If we cannot determine occupancy, refuse. */
static void br_save_action(nj_lr *s){
    if(s->external_io||!s->state_bound){br_notice("当前游戏不支持即时存档");return;}
    br_refresh_slots(s);
    if(br.slots[br.slot-1].state==BR_SLOT_USED){
        br.confirm=1;br.confirm_yes=1;br_notice("请确认覆盖");
    }else if(br.slots[br.slot-1].state==BR_SLOT_EMPTY)br_state(s,0);
    else br_notice("无法检查槽位");
}
static uint16_t br_buttons(nj_lr *s){
    unsigned i;uint16_t mask=0;
    if(!s->input_cb)return 0;
    if(s->input_bitmask)return (uint16_t)s->input_cb(0,RETRO_DEVICE_JOYPAD,0,RETRO_DEVICE_ID_JOYPAD_MASK);
    for(i=0;i<16;i++)if(s->input_cb(0,RETRO_DEVICE_JOYPAD,0,i))mask|=(uint16_t)(1u<<i);
    return mask;
}
#define BR_KEY(ID) (1u<<RETRO_DEVICE_ID_JOYPAD_##ID)
static void br_geom(nj_lr *s,int menu){
    struct retro_game_geometry g;
    if(!s->environ_cb)return;
    memset(&g,0,sizeof g);g.base_width=menu?BR_W:s->out_w;g.base_height=menu?BR_H:s->out_h;
    g.max_width=s->out_w>BR_W?s->out_w:BR_W;g.max_height=s->out_h>BR_H?s->out_h:BR_H;
    g.aspect_ratio=(float)g.base_width/g.base_height;
    s->environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY,&g);
}
static void br_release_keys(nj_lr *s){
    int k;lr_mutex_lock(&s->lock);
    for(k=0;k<NJ_KEY_COUNT;k++)if(s->key_down[k]){
        s->key_down[k]=0;(void)lr_push_event(s,NJ_EV_KEY_UP,(nj_u1)k,0,0);
    }
    lr_mutex_unlock(&s->lock);
}
static void br_close(nj_lr *s){br.open=0;br.confirm=0;br.page=BR_HOME;br_geom(s,0);s->last_run_us=lr_real_us();}
static void br_number(int op,int32_t val){
    uint32_t v=val<0?(uint32_t)(-(int64_t)val):(uint32_t)val;
    br.page=BR_NUMBER;br.pending=op;br.cursor=9;br.neg=val<0;
    snprintf(br.digits,sizeof br.digits,"%010u",v);
}
static void br_edit(nj_lr *s){
    br_packet *p;
    if(!br.trusted){br_notice("历史候选需两次不同值筛选");return;}
    if(br.selected<0||br.selected>=br.count)return;
    p=(br_packet*)calloc(1,sizeof(*p));if(!p){br_notice("内存不足");return;}
    p->op=BR_READ;p->width=br.width;p->offset=br.offsets[br.selected];
    if(br_req(s,p)){br.expected=p->value;br_number(BR_WRITE,p->value);}
    else br_notice("读取数值失败");
    free(p);
}
static void br_commit_number(nj_lr *s){
    int64_t n=strtoll(br.digits,NULL,10);br_packet *p;
    if(br.neg)n=-n;
    if(n<(br.width==1?-128:br.width==2?-32768:INT32_MIN)||
       n>(br.width==1?127:br.width==2?32767:INT32_MAX)){br_notice("数值超出类型范围");return;}
    if(br.pending==BR_FIND||br.pending==BR_FILTER){br_search(s,br.pending==BR_FILTER,(int32_t)n);br.page=BR_EDITOR;return;}
    if(br.pending!=BR_WRITE||!br.trusted||br.selected>=br.count){br.page=BR_RESULTS;return;}
    p=(br_packet*)calloc(1,sizeof(*p));if(!p){br_notice("内存不足");return;}
    p->op=BR_WRITE;p->width=br.width;p->offset=br.offsets[br.selected];p->expected=br.expected;p->value=(int32_t)n;
    if(br_req(s,p))br_notice("修改成功");
    else br_notice("修改失败，数值已变化或无安全帧");
    free(p);br.page=BR_RESULTS;
}
static uint32_t br_pixels[BR_W*BR_H];
static uint32_t br_color(nj_lr *s,unsigned c){
    if(s->bpp==2)return ((c>>19)&31u)<<11|((c>>10)&63u)<<5|((c>>3)&31u);
    return c;
}
static void br_rect(nj_lr *s,int x,int y,int w,int h,unsigned c){
    int a,b;uint32_t col=br_color(s,c);
    for(b=y;b<y+h && b<BR_H;b++)for(a=x;a<x+w && a<BR_W;a++)
        if(a>=0&&b>=0){size_t i=(size_t)b*BR_W+a;
            if(s->bpp==2)((uint16_t*)br_pixels)[i]=(uint16_t)col;else br_pixels[i]=col;}
}
static unsigned br_utf8(const unsigned char **p){
    unsigned c=*(*p)++;
    if(c<128)return c;
    if((c&0xe0)==0xc0&&**p){c=(c&31)<<6;c|=*(*p)++&63;return c;}
    if((c&0xf0)==0xe0&&**p&&(*p)[1]){c=(c&15)<<12;c|=(*(*p)++&63)<<6;c|=*(*p)++&63;return c;}
    return '?';
}
static void br_text(nj_lr *s,int x,int y,const char *str,unsigned col){
    const unsigned char *p=(const unsigned char*)str;size_t g;int a,b;
    while(*p&&x<BR_W-8){
        unsigned u=br_utf8(&p);const br_glyph *glyph=NULL;
        for(g=0;g<sizeof(br_font)/sizeof(br_font[0]);g++)if(br_font[g].cp==u){glyph=&br_font[g];break;}
        if(glyph){for(b=0;b<BR_FONT_H;b++)for(a=0;a<BR_FONT_W;a++)
            if(glyph->rows[b]&(1u<<a))br_rect(s,x+a,y+b,1,1,col);
            x+=glyph->advance;
        }else x+=12;
    }
}
/* Two small panels with an independent editor page, rather than one list. */
static int br_text_width(const char *str){
    const unsigned char *p=(const unsigned char*)str;int w=0;size_t g;
    while(*p){unsigned u=br_utf8(&p);
        for(g=0;g<sizeof(br_font)/sizeof(br_font[0]);g++)if(br_font[g].cp==u)break;
        w+=g<sizeof(br_font)/sizeof(br_font[0])?br_font[g].advance:12;
    }
    return w;
}
static void br_right(nj_lr *s,int right,int y,const char *str,unsigned col){
    br_text(s,right-br_text_width(str),y,str,col);
}
static void br_panel(nj_lr *s,int y,int h,const char *label){
    br_rect(s,10,y,460,h,0x1a2935);
    br_rect(s,10,y,3,h,0x3a6571);
    br_text(s,23,y+4,label,0x9cc5ce);
}
static void br_row_at(nj_lr *s,int x,int y,int w,const char *label,const char *value,int focus){
    br_rect(s,x,y,w,30,focus?0x087c83:0x202f3c);
    br_text(s,x+11,y+4,label,0xffffff);
    if(value&&*value)br_right(s,x+w-13,y+4,value,focus?0xffffff:0xccebee);
}
static void br_row(nj_lr *s,int y,const char *label,const char *value,int focus){
    br_row_at(s,18,y,444,label,value,focus);
}
static void br_center(nj_lr *s,int x,int w,int y,const char *label,unsigned c){
    br_text(s,x+(w-br_text_width(label))/2,y,label,c);
}
static void br_preview_panel(nj_lr *s){
    br_slot_meta *m=&br.slots[br.slot-1];char line[32];int i,x,y;
    snprintf(line,sizeof line,"槽位 %d",br.slot);
    br_center(s,300,163,47,line,0x9cc5ce);
    br_rect(s,303,70,158,90,0x0b141b);
    if(br.thumb_w>0&&br.thumb_h>0){
        int ox=303+(158-br.thumb_w)/2,oy=70+(90-br.thumb_h)/2;
        for(y=0;y<br.thumb_h;y++)for(x=0;x<br.thumb_w;x++){
            uint32_t c=br_color(s,br.thumb[(size_t)y*BR_TH_W+x]);
            size_t p=(size_t)(oy+y)*BR_W+ox+x;
            if(s->bpp==2)((uint16_t*)br_pixels)[p]=(uint16_t)c;else br_pixels[p]=c;
        }
    }else br_center(s,303,158,104,m->state==BR_SLOT_EMPTY?"空槽位":m->state==BR_SLOT_UNKNOWN?"无法读取":"无法预览",0x829ca8);
    if(m->state==BR_SLOT_USED){
        br_center(s,300,163,160,m->date[0]?m->date:"时间未知",0xe7f7f7);
        if(m->clock[0])br_center(s,300,163,181,m->clock,0xccebee);
    }else br_center(s,300,163,171,m->state==BR_SLOT_EMPTY?"未存档":"状态未知",0x829ca8);
    /* Slot strip gives occupancy at a glance; active number matches both rows. */
    for(i=0;i<BR_SLOT_COUNT;i++){
        int sx=18+i*55,used=br.slots[i].state==BR_SLOT_USED;
        char n[2]={(char)('1'+i),0};
        br_rect(s,sx,173,50,26,i+1==br.slot?0x087c83:used?0x395563:0x23313d);
        br_center(s,sx,50,174,n,used||i+1==br.slot?0xffffff:0x829ca8);
        if(used)br_rect(s,sx+8,196,34,3,0x8cd2a8);
    }
}
static void br_button(nj_lr *s,int x,int y,int w,const char *label,int focus,int danger){
    br_rect(s,x,y,w,32,focus?(danger?0x98474a:0x087c83):0x263643);
    br_text(s,x+(w-br_text_width(label))/2,y+5,label,0xffffff);
}
static void br_draw(nj_lr *s){
    int i,y;char line[100];
    if(!s->video_cb)return;
    br_rect(s,0,0,BR_W,BR_H,0x101923);
    br_rect(s,0,0,BR_W,36,0x203340);
    br_text(s,12,7,br.page==BR_HOME?"暂停菜单":br.page==BR_EDITOR?"数值修改器":br.page==BR_RESULTS?"搜索结果":"数值输入",0xffffff);
    br_right(s,468,7,"0.1.5",0xaecbd1);
    if(br.page==BR_HOME){
        br_panel(s,43,162,"游戏控制");
        snprintf(line,sizeof line,"< 槽位 %d >",br.slot);
        br_row_at(s,18,70,278,"即时存档",line,br.row==0);
        br_row_at(s,18,103,278,"即时读档",line,br.row==1);
        snprintf(line,sizeof line,"< %u.%02ux >",br_speed()/100,br_speed()%100);
        br_row_at(s,18,136,278,"游戏速度",line,br.row==2);
        br_preview_panel(s);
        br_panel(s,211,54,"功能");
        br_button(s,18,235,216,"进入修改器",br.row==3,0);
        br_button(s,246,235,216,"导入旧版存档",br.row==6,0);
        br_button(s,10,269,224,"继续游戏",br.row==4,0);
        br_button(s,246,269,224,"退出游戏",br.row==5,1);
    }else if(br.page==BR_EDITOR){
        br_panel(s,43,166,"数值搜索");
        snprintf(line,sizeof line,"< %d 位 >",br.width*8);
        br_row(s,72,"数值类型",line,br.modrow==0);
        br_row(s,105,"搜索数值",">",br.modrow==1);
        br_row(s,138,"继续筛选",">",br.modrow==2);
        snprintf(line,sizeof line,"%d %s  >",br.count,br.trusted?"结果":"候选");
        br_row(s,171,"搜索结果",line,br.modrow==3);
        br_panel(s,218,84,"搜索记录");
        br_button(s,18,255,216,"保存记录",br.modrow==4,0);
        br_button(s,246,255,216,"读取记录",br.modrow==5,0);
    }else if(br.page==BR_RESULTS){
        snprintf(line,sizeof line,"搜索结果 %d  %s",br.count,br.trusted?"当前":"历史");
        br_text(s,15,39,line,0xe7f7f7);
        for(i=0;i<8;i++){
            int index=(br.selected/8)*8+i;if(index>=br.count)break;y=67+i*29;
            if(index==br.selected)br_rect(s,7,y,466,27,0x087c83);
            snprintf(line,sizeof line,"%d.  @%08X",index+1,br.offsets[index]);
            br_text(s,15,y+1,line,0xffffff);
        }
    }else{
        br_text(s,15,55,br.pending==BR_WRITE?"输入新数值":"输入搜索数值",0xffffff);
        br_text(s,18,105,br.neg?"-":"+",0xf0d07a);
        for(i=0;i<10;i++){
            char digit[2]={br.digits[i],0};int x=42+i*39;
            br_rect(s,x,95,35,38,i==br.cursor?0x087c83:0x203340);
            br_text(s,x+11,101,digit,0xffffff);
        }
        br_text(s,15,155,"左右选择位数，上下修改数字",0xffffff);
        br_text(s,15,187,"Y 正负  X 清零  A 确认",0xaecbd1);
    }
    if(br.confirm==2){
        br_rect(s,35,88,410,188,0x47616c);
        br_rect(s,38,91,404,182,0x172630);
        br_center(s,38,404,104,br.import_warning&4?"旧格式，核对后导入？":(br.import_warning&9)==9?"中文乱码，版本不同":br.import_warning&8?"中文乱码，核对后导入？":br.import_warning&1?"版本不同，仍导入？":br.import_warning&2?"名称不同，仍导入？":"导入旧版游戏存档？",0xffffff);
        snprintf(line,sizeof line,"匹配 %d 个记录库，覆盖 %u 个",br.import_count,br.import_conflicts);
        br_center(s,38,404,136,line,0xf4d58b);
        br_center(s,38,404,161,br.import_warning?"请核对同一游戏，重进生效":"备份原存档，重进游戏生效",0xccebee);
        br_button(s,58,206,174,"是",br.confirm_yes,1);
        br_button(s,248,206,174,"否",!br.confirm_yes,0);
        br_center(s,38,404,244,"A 确认  B 取消",0xaecbd1);
    }else if(br.confirm){
        br_slot_meta *m=&br.slots[br.slot-1];
        br_rect(s,35,88,410,188,0x47616c);
        br_rect(s,38,91,404,182,0x172630);
        br_center(s,38,404,104,"覆盖存档？",0xffffff);
        snprintf(line,sizeof line,"槽位 %d 已有存档",br.slot);
        br_center(s,38,404,136,line,0xf4d58b);
        if(m->date[0]&&m->clock[0])snprintf(line,sizeof line,"%s %s",m->date,m->clock);
        else snprintf(line,sizeof line,"时间未知");
        br_center(s,38,404,161,line,0xccebee);
        br_button(s,58,206,174,"是",br.confirm_yes,1);
        br_button(s,248,206,174,"否",!br.confirm_yes,0);
        br_center(s,38,404,244,"A 确认  B 取消",0xaecbd1);
    }
    br_text(s,12,315,br.status,0xf4d58b);
    br_text(s,12,338,br.confirm?"A 确认  B 取消  L2+R2 关闭":br.page==BR_RESULTS?"A 修改  B 返回  左右翻页":br.page==BR_HOME?"A 确认  B 继续  L2+R2 关闭":"A 确认  B 返回  L2+R2 关闭",0xaecbd1);
    s->video_cb(br_pixels,BR_W,BR_H,(size_t)BR_W*s->bpp);
    { static const int16_t silence[735*2]={0}; if(s->batch_cb) s->batch_cb(silence,735); }
}
/* The pair of buttons in the last visual row share one vertical position. */
static int br_panel_move(int row,int up,int down){
    if(up)return row>=4?3:row==0?4:row-1;
    if(down)return row>=4?0:row+1;
    return row;
}
static int br_home_move(int row,int up,int down){
    if(up){
        if(row==4)return 3;if(row==5)return 6;
        if(row==6||row==3)return 2;
        return row==0?4:row-1;
    }
    if(down){
        if(row==4||row==5)return 0;
        if(row==3)return 4;if(row==6)return 5;
        return row+1;
    }
    return row;
}
/* Return nonzero when this frontend frame belongs to the menu. No VM clock
 * tick or game input while open; safe-point operations use the existing worker. */
static int br_frame(nj_lr *s){
    uint16_t now=br_buttons(s),edge=now&~br.prev;
    int chord=(now&(BR_KEY(L2)|BR_KEY(R2)))==(BR_KEY(L2)|BR_KEY(R2));
    int was=(br.prev&(BR_KEY(L2)|BR_KEY(R2)))==(BR_KEY(L2)|BR_KEY(R2));
    int left=(edge&BR_KEY(LEFT))!=0,right=(edge&BR_KEY(RIGHT))!=0;
    int up=(edge&BR_KEY(UP))!=0,down=(edge&BR_KEY(DOWN))!=0;
    br.prev=now;
    if(chord&&!was){
        if(br.open){br_close(s);return 1;}
        br.open=1;br.page=BR_HOME;br.row=4;br.modrow=0;br.confirm=0;br_release_keys(s);br_geom(s,1);
        br_refresh_slots(s);br_notice("游戏已暂停");br_draw(s);return 1;
    }
    if(!br.open)return 0;
    s->last_run_us=lr_real_us();
    if(br.confirm){
        if(edge&BR_KEY(B)){br.confirm=0;br_notice("已取消");}
        else if(left||right)br.confirm_yes=left?1:0;
        else if(edge&BR_KEY(A)){
            int action=br.confirm;
            br.confirm=0;
            if(br.confirm_yes&&action==2){
                unsigned conflicts=0,warning=0;int rc=br_legacy(s,1,&conflicts,&warning);
                br_notice(rc>0?"导入已准备，请退出并重新进入":rc==-2?"已有待导入存档，请重新进入":"导入失败，原存档未改变");
            }else if(br.confirm_yes)br_state(s,0);else br_notice("已取消");
        }
        br_draw(s);return 1;
    }
    if(edge&BR_KEY(B)){
        if(br.page==BR_NUMBER)br.page=br.pending==BR_WRITE?BR_RESULTS:BR_EDITOR;
        else if(br.page==BR_RESULTS)br.page=BR_EDITOR;
        else if(br.page==BR_EDITOR){br.page=BR_HOME;br.row=3;}
        else{br_close(s);return 1;}
    }else if(br.page==BR_HOME){
        br.row=br_home_move(br.row,up,down);
        if(left||right){
            int d=right?1:-1;
            if(br.row<2){br.slot=(br.slot-1+d+BR_SLOT_COUNT)%BR_SLOT_COUNT+1;br_refresh_slots(s);}
            else if(br.row==2)br.speed=(br.speed+d+11)%11;
            else if(br.row==3||br.row==6)br.row=right?6:3;
            else if(br.row==4||br.row==5)br.row=right?5:4;
        }
        if(edge&BR_KEY(A))switch(br.row){
        case 0:br_save_action(s);break;
        case 1:br_state(s,1);break;
        case 3:br.page=BR_EDITOR;break;
        case 4:br_close(s);return 1;
        case 5:br_close(s);if(s->environ_cb)s->environ_cb(RETRO_ENVIRONMENT_SHUTDOWN,NULL);return 1;
        case 6:
            br.import_count=br_legacy(s,0,&br.import_conflicts,&br.import_warning);
            if(br.import_count>0){br.confirm=2;br.confirm_yes=0;}
            else br_notice(br.import_count==-2?"已有待导入存档，请重新进入":br.import_count<0?"旧版存档冲突，查看日志":"未匹配旧存档，查看日志");
            break;
        }
    }else if(br.page==BR_EDITOR){
        br.modrow=br_panel_move(br.modrow,up,down);
        if(left||right){
            if(br.modrow==0){
                br.width=right?(br.width==4?1:br.width*2):(br.width==1?4:br.width/2);
                br.count=0;br.history=0;br.trusted=0;br.selected=0;
            }else if(br.modrow>=4)br.modrow=right?5:4;
        }
        if(edge&BR_KEY(A))switch(br.modrow){
        case 1:br_number(BR_FIND,br.last);break;
        case 2:br_number(BR_FILTER,br.last);break;
        case 3:br.page=BR_RESULTS;break;
        case 4:br_notice(br_table_save(s)?"搜索记录已保存":"保存记录失败");break;
        case 5:br_notice(br_table_load(s)?"历史候选已读取，需重新筛选":"没有有效记录");break;
        }
    }else if(br.page==BR_RESULTS){
        if(up)br.selected--;if(down)br.selected++;
        if(left)br.selected-=8;if(right)br.selected+=8;
        if(br.selected<0)br.selected=0;if(br.selected>=br.count)br.selected=br.count?br.count-1:0;
        if(edge&BR_KEY(A))br_edit(s);
    }else{
        if(left)br.cursor=(br.cursor+9)%10;if(right)br.cursor=(br.cursor+1)%10;
        if(up)br.digits[br.cursor]=(char)('0'+(br.digits[br.cursor]-'0'+1)%10);
        if(down)br.digits[br.cursor]=(char)('0'+(br.digits[br.cursor]-'0'+9)%10);
        if(edge&BR_KEY(X))memset(br.digits,'0',10);
        if(edge&BR_KEY(Y))br.neg=!br.neg;
        if(edge&BR_KEY(A))br_commit_number(s);
    }
    br_draw(s);return 1;
}
