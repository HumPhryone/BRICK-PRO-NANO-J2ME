/* Host-side navigation smoke test. This does not emulate a J2ME game. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
#define LR_STATE_HEADER 32
typedef struct {
    char base_dir[1024]; retro_audio_sample_batch_t batch_cb;
    retro_environment_t environ_cb; retro_input_state_t input_cb;
    retro_video_refresh_t video_cb; int bpp, external_io, input_bitmask;
    uint32_t jar_crc; uint8_t key_down[NJ_KEY_COUNT]; uint64_t last_run_us;
    int lock, out_h, out_w; nj_size state_bound; nj_vm *vm;
} nj_lr;
static int stub_shutdown,frames; static uint16_t buttons;
static int requests, last_request;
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
static int lr_request_state(nj_lr *s,int k,const void *p,nj_size n,nj_u1 **out,nj_size *z){
    (void)s;(void)p;(void)n;requests++;last_request=k;
    if(out)*out=NULL;if(z)*z=0;return NJ_ERR_STATE;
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
    assert(buf && w==BR_W && h==BR_H && pitch==BR_W*2);frames++;
}
static void tap(nj_lr *s,uint16_t mask){buttons=mask;br_frame(s);buttons=0;br_frame(s);}
int main(void){
    nj_lr s={0};s.bpp=2;s.input_cb=input;s.input_bitmask=1;s.video_cb=video;s.environ_cb=environment;
    s.out_w=240;s.out_h=320;s.state_bound=100;
    br_reset();
    tap(&s,BR_KEY(L2)|BR_KEY(R2));assert(br.open&&br.page==BR_HOME&&br.row==4);
    tap(&s,BR_KEY(DOWN));assert(br.row==0);
    tap(&s,BR_KEY(RIGHT));assert(br.slot==2);
    tap(&s,BR_KEY(A));assert(requests==1&&last_request==LR_REQ_SAVE&&br.page==BR_HOME);
    tap(&s,BR_KEY(DOWN));assert(br.row==1);
    tap(&s,BR_KEY(LEFT));assert(br.slot==1);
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
    tap(&s,BR_KEY(L2)|BR_KEY(R2));assert(!br.open&&!stub_shutdown);
    assert(frames>20);
    puts("PASS: grouped home/editor navigation, slot and speed controls, chord, back/exit focus");
    return 0;
}

