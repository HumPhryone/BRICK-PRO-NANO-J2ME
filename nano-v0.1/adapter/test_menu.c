/* Host test: navigation, actual saved-frame parsing, timestamps and safe overwrite. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <utime.h>
#include "libretro.h"
typedef uint8_t nj_u1;
typedef uint32_t nj_size;
typedef uint32_t nj_u4;
typedef int nj_vm;
#define NJ_OK 0
#define NJ_ERR_FORMAT -1
#define NJ_ERR_STATE -2
#define NJ_KEY_COUNT 32
#define NJ_EV_KEY_UP 0
#define LR_REQ_SAVE 1
#define LR_REQ_LOAD 2
#define LR_STATE_HEADER 64u
#define LR_STATE_MAGIC 0x524c4a4eu
#define LR_STATE_VERSION 2u
typedef struct {
    char base_dir[2048]; retro_audio_sample_batch_t batch_cb;
    retro_environment_t environ_cb; retro_input_state_t input_cb;
    retro_video_refresh_t video_cb; int bpp, external_io, input_bitmask, rotation;
    uint32_t jar_crc; uint8_t key_down[NJ_KEY_COUNT]; uint64_t last_run_us;
    int lock, out_h, out_w; nj_size state_bound; nj_vm *vm;
} nj_lr;
static int stub_shutdown,frames; static uint16_t buttons;
static int requests,last_request,fail_save,expected_bpp=2;
static int import_calls;
static int br_legacy(nj_lr *s,int stage,unsigned *conflicts,unsigned *warning){
    (void)s;if(conflicts)*conflicts=1;if(warning)*warning=8;if(stage)import_calls++;return 2;
}
static void lr_mutex_lock(int *l){(void)l;}
static void lr_mutex_unlock(int *l){(void)l;}
static void lr_publish_memory_maps(nj_lr *s){(void)s;}
static int lr_push_event(nj_lr *s,int event,nj_u1 key,int x,int y){(void)s;(void)event;(void)key;(void)x;(void)y;return 0;}
static uint64_t lr_real_us(void){return 10000;}
static uint32_t lr_state_u32(const nj_u1 *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void lr_state_put(nj_u1 *p,uint32_t x){for(int i=0;i<4;i++)p[i]=(nj_u1)(x>>(8*i));}
static uint32_t nj_crc32(const void *p,nj_size n,uint32_t v){(void)p;(void)n;return v;}
static uint32_t nj_vm_cheat_find(nj_vm *vm,const nj_u1 *p,unsigned w,unsigned a,uint32_t *o,unsigned n){(void)vm;(void)p;(void)w;(void)a;(void)o;(void)n;return 0;}
static uint32_t nj_vm_cheat_filter(nj_vm *vm,const uint32_t *in,unsigned n,const nj_u1 *p,unsigned w,uint32_t *o){(void)vm;(void)in;(void)n;(void)p;(void)w;(void)o;return 0;}
static int nj_vm_memory_region(nj_vm *vm,void **p,nj_size *n){(void)vm;*p=NULL;*n=0;return NJ_ERR_FORMAT;}
/* Match production v2 NJLR file layout: header, back buffer, front buffer, VM data.
 * Different back/front colors verify that the saved FRONT buffer is previewed. */
static nj_u1 *fixture(nj_lr *s,nj_size *n,int marker){
    uint32_t pixels=(uint32_t)(s->out_w*s->out_h*s->bpp);nj_u1 *p,*front;
    *n=LR_STATE_HEADER+2*pixels+4;p=(nj_u1*)calloc(1,*n);assert(p);
    lr_state_put(p,LR_STATE_MAGIC);lr_state_put(p+4,LR_STATE_VERSION);
    lr_state_put(p+8,*n);lr_state_put(p+16,s->jar_crc);lr_state_put(p+20,4);
    lr_state_put(p+24,pixels);lr_state_put(p+28,s->rotation);
    front=p+LR_STATE_HEADER+pixels;
    for(int y=0;y<s->out_h;y++)for(int x=0;x<s->out_w;x++){
        size_t i=((size_t)y*s->out_w+x)*s->bpp;
        if(s->bpp==2){
            unsigned v=x<s->out_w/2?0xf800:0x07e0;
            front[i]=(nj_u1)v;front[i+1]=(nj_u1)(v>>8);
        }else lr_state_put(front+i,x<s->out_w/2?0x00123456:0x00abcdef);
    }
    lr_state_put(p+*n-4,(uint32_t)marker);
    return p;
}
static int lr_request_state(nj_lr *s,int k,const void *p,nj_size n,nj_u1 **out,nj_size *z){
    requests++;last_request=k;
    if(out)*out=NULL;if(z)*z=0;
    if(k==LR_REQ_SAVE&&out&&z&&!fail_save){*out=fixture(s,z,100+requests);return NJ_OK;}
    if(k==LR_REQ_LOAD&&p&&n>=LR_STATE_HEADER&&lr_state_u32((const nj_u1*)p+8)==n)return NJ_OK;
    return NJ_ERR_STATE;
}
#include "../../upstream-patched/src/port/libretro/brick_menu.inc"
static bool environment(unsigned cmd,void *data){
    if(cmd==RETRO_ENVIRONMENT_SHUTDOWN)stub_shutdown++;
    if(cmd==RETRO_ENVIRONMENT_SET_GEOMETRY)assert(data);
    return true;
}
static int16_t input(unsigned port,unsigned device,unsigned index,unsigned id){
    (void)port;(void)device;(void)index;
    return id==RETRO_DEVICE_ID_JOYPAD_MASK?(int16_t)buttons:(buttons>>id)&1;
}
static void video(const void *buf,unsigned w,unsigned h,size_t pitch){
    assert(buf&&w==BR_W&&h==BR_H&&pitch==BR_W*expected_bpp);frames++;
}
static void tap(nj_lr *s,uint16_t mask){buttons=mask;br_frame(s);buttons=0;br_frame(s);}
static int read_marker(nj_lr *s,int slot){
    char path[2200];nj_u1 b[4];FILE *f;
    assert(br_slot_path(s,slot,path,sizeof path));f=fopen(path,"rb");assert(f);
    assert(fseek(f,-4,SEEK_END)==0&&fread(b,1,4,f)==4);fclose(f);return (int)lr_state_u32(b);
}
static void write_fixture(nj_lr *s,int slot,int marker){
    char path[2200];nj_size n;nj_u1 *p=fixture(s,&n,marker);
    assert(br_slot_path(s,slot,path,sizeof path)&&br_atomic(path,p,n));free(p);
}
int main(int argc,char **argv){
    nj_lr s={0};char path[2200];struct utimbuf times={1704164645,1704164645};int before;
    assert(argc==2&&setenv("BRICK_NANO_GAME_DIR",argv[1],1)==0&&setenv("TZ","UTC",1)==0);
    tzset();
    s.bpp=2;s.input_cb=input;s.input_bitmask=1;s.video_cb=video;s.environ_cb=environment;
    s.out_w=240;s.out_h=320;s.state_bound=4*1024*1024;s.jar_crc=0x23456789;
    /* A pre-existing state is visible, without sidecar metadata or re-saving. */
    write_fixture(&s,1,11);
    assert(br_slot_path(&s,1,path,sizeof path)&&utime(path,&times)==0);
    assert(br_slot_path(&s,3,path,sizeof path)&&br_atomic(path,"bad",3));
    assert(br_slot_path(&s,4,path,sizeof path)&&mkdir(path,0700)==0);
    br_reset();
    tap(&s,BR_KEY(L2)|BR_KEY(R2));assert(br.open&&br.page==BR_HOME&&br.row==4);
    assert(br.slots[0].state==BR_SLOT_USED&&br.slots[1].state==BR_SLOT_EMPTY);
    assert(br.slots[2].state==BR_SLOT_USED&&br.slots[3].state==BR_SLOT_UNKNOWN);
    assert(!strcmp(br.slots[0].date,"2024-01-02")&&!strcmp(br.slots[0].clock,"03:04:05"));
    assert(br.thumb_h==BR_TH_H&&br.thumb_w==64);
    assert(br.thumb[0]==0xff0000&&br.thumb[br.thumb_w-1]==0x00ff00);
    tap(&s,BR_KEY(DOWN));assert(br.row==0);
    /* First A shows confirmation only; holding it must never save. */
    buttons=BR_KEY(A);br_frame(&s);assert(br.confirm&&br.confirm_yes&&requests==0);
    br_frame(&s);assert(br.confirm&&requests==0);
    buttons=0;br_frame(&s);
    tap(&s,BR_KEY(RIGHT));assert(!br.confirm_yes);
    tap(&s,BR_KEY(A));assert(!br.confirm&&requests==0&&read_marker(&s,1)==11);
    tap(&s,BR_KEY(A));assert(br.confirm&&br.confirm_yes);
    tap(&s,BR_KEY(B));assert(!br.confirm&&requests==0&&read_marker(&s,1)==11);
    /* On failure an old save is untouched. Default Yes needs a second edge. */
    fail_save=1;tap(&s,BR_KEY(A));assert(br.confirm&&requests==0);
    tap(&s,BR_KEY(A));assert(!br.confirm&&requests==1&&read_marker(&s,1)==11);fail_save=0;
    tap(&s,BR_KEY(A));assert(br.confirm&&br.confirm_yes&&requests==1);
    tap(&s,BR_KEY(A));assert(!br.confirm&&requests==2&&read_marker(&s,1)==102);
    assert(br.slots[0].state==BR_SLOT_USED&&br.thumb_h>0);
    /* An empty slot saves on one A. Occupancy and preview refresh immediately. */
    tap(&s,BR_KEY(RIGHT));assert(br.slot==2&&br.thumb_w==0);
    tap(&s,BR_KEY(A));assert(requests==3&&last_request==LR_REQ_SAVE&&!br.confirm&&br.slots[1].state==BR_SLOT_USED&&br.thumb_h>0);
    /* Corrupt occupied file still requires confirmation; inaccessible path refuses. */
    tap(&s,BR_KEY(RIGHT));assert(br.slot==3&&br.thumb_w==0&&br.slots[2].state==BR_SLOT_USED);
    tap(&s,BR_KEY(A));assert(br.confirm&&requests==3);tap(&s,BR_KEY(B));assert(!br.confirm);
    tap(&s,BR_KEY(RIGHT));assert(br.slot==4&&br.slots[3].state==BR_SLOT_UNKNOWN);
    tap(&s,BR_KEY(A));assert(!br.confirm&&requests==3);
    /* 32-bit XRGB thumbnails use the saved framebuffer, not menu pixels. */
    s.bpp=4;expected_bpp=4;write_fixture(&s,5,55);br.slot=5;br_refresh_slots(&s);
    assert(br.thumb[0]==0x123456&&br.thumb[br.thumb_w-1]==0xabcdef);
    s.bpp=2;expected_bpp=2;br.slot=2;br_refresh_slots(&s);
    tap(&s,BR_KEY(DOWN));assert(br.row==1);
    tap(&s,BR_KEY(LEFT));assert(br.slot==1);
    before=requests;tap(&s,BR_KEY(A));assert(requests==before+1&&last_request==LR_REQ_LOAD&&!br.confirm);
    tap(&s,BR_KEY(DOWN));assert(br.row==2);
    tap(&s,BR_KEY(RIGHT));assert(br_speed()==125&&br.page==BR_HOME);
    tap(&s,BR_KEY(DOWN));tap(&s,BR_KEY(A));assert(br.page==BR_EDITOR);
    tap(&s,BR_KEY(RIGHT));assert(br.width==1&&br.page==BR_EDITOR);
    tap(&s,BR_KEY(DOWN));tap(&s,BR_KEY(A));assert(br.page==BR_NUMBER&&br.pending==BR_FIND);
    tap(&s,BR_KEY(B));assert(br.page==BR_EDITOR&&br.modrow==1);
    tap(&s,BR_KEY(DOWN));tap(&s,BR_KEY(DOWN));tap(&s,BR_KEY(A));assert(br.page==BR_RESULTS);
    tap(&s,BR_KEY(B));assert(br.page==BR_EDITOR&&br.modrow==3);
    tap(&s,BR_KEY(DOWN));assert(br.modrow==4);
    tap(&s,BR_KEY(RIGHT));assert(br.modrow==5);
    tap(&s,BR_KEY(B));assert(br.page==BR_HOME&&br.row==3);
    tap(&s,BR_KEY(B));assert(!br.open);
    tap(&s,BR_KEY(L2)|BR_KEY(R2));assert(br.open&&br.row==4);
    tap(&s,BR_KEY(RIGHT));assert(br.row==5);
    tap(&s,BR_KEY(LEFT));assert(br.row==4);
    tap(&s,BR_KEY(UP));assert(br.row==3);
    tap(&s,BR_KEY(RIGHT));assert(br.row==6);
    tap(&s,BR_KEY(A));assert(br.confirm==2&&!br.confirm_yes&&br.import_warning==8&&import_calls==0);
    tap(&s,BR_KEY(A));assert(!br.confirm&&import_calls==0);
    tap(&s,BR_KEY(A));tap(&s,BR_KEY(LEFT));assert(br.confirm_yes);
    tap(&s,BR_KEY(A));assert(!br.confirm&&import_calls==1);
    tap(&s,BR_KEY(L2)|BR_KEY(R2));assert(!br.open&&!stub_shutdown);
    assert(frames>40);
    puts("PASS: old state preview and timestamp; RGB565/XRGB8888; empty/occupied/error slots; two-edge overwrite; decline/cancel/failure preserve data; menu and load regressions");
    return 0;
}
