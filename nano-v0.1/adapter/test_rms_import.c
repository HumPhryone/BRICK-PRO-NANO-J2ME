/* Test against the exact FreeJ2ME v0.5.1 metadata layout and NANO NJRS bytes. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include "../../upstream-patched/src/port/libretro/brick_rms_import.inc"

static void put(const char *p,const void *b,size_t n){
    FILE *f=fopen(p,"wb");assert(f);assert(fwrite(b,1,n,f)==n);assert(!fclose(f));
}
static void meta(const char *path,const char *owner,const char *vendor,
                 const char *record,const char *base,const char *ids,unsigned next){
    char text[4096];int n=snprintf(text,sizeof text,
      "{\n  \"rmsVersion\": \"1.0\",\n  \"rmsDate\": \"2024-01-01 00:00:00\",\n"
      "  \"ownerVersion\": \"1.0\",\n  \"otherWrite\": 0,\n  \"lastModified\": 1704067200000,\n"
      "  \"modificationCount\": 2,\n  \"authentication\": 0,\n  \"ownerVendor\": \"%s\",\n"
      "  \"password\": \"\",\n  \"recordName\": \"%s\",\n  \"baseName\": \"%s\",\n"
      "  \"ownerName\": \"%s\",\n  \"compatibleLastId\": %u,\n  \"tag:1\": 0,\n  \"ids\": [%s]\n}\n",
      vendor,record,base,owner,next,ids);
    assert(n>0&&(size_t)n<sizeof text);put(path,text,(size_t)n);
}
static uint16_t get2(FILE *f){int a=fgetc(f),b=fgetc(f);assert(a>=0&&b>=0);return (uint16_t)((a<<8)|b);}
static uint32_t get4(FILE *f){uint32_t a=get2(f);return (a<<16)|get2(f);}
static void tag(FILE *f,const char *t){char b[4];assert(fread(b,1,4,f)==4&&!memcmp(b,t,4));}
int main(int argc,char **argv){
    char root[BI_PATH],dst[BI_PATH],suite[BI_PATH],p[BI_PATH],q[BI_PATH],pending[BI_PATH];
    unsigned char *big=malloc(70000);bi_plan *plan=malloc(sizeof *plan);
    FILE *f;DIR *d;struct dirent *e;int found=0;
    assert(argc==2&&big&&plan);memset(big,0x8c,70000);
    assert(bi_join(root,sizeof root,argv[1],"old")&&!mkdir(root,0700));
    assert(bi_join(dst,sizeof dst,argv[1],"nano")&&!mkdir(dst,0700));
    assert(bi_join(suite,sizeof suite,root,"encoded-suite")&&!mkdir(suite,0700));
    assert(bi_join(p,sizeof p,suite,"ABC.rms"));meta(p,"游戏","Vendor","/A/进度","ABC","1, 3, 8",10);
    assert(bi_join(p,sizeof p,suite,"ABC.1"));put(p,"abc",3);
    assert(bi_join(p,sizeof p,suite,"ABC.3"));put(p,"",0);
    assert(bi_join(p,sizeof p,suite,"ABC.8"));put(p,big,70000);
    assert(bi_join(p,sizeof p,suite,"EMPTY.rms"));meta(p,"游戏","Vendor","Empty","EMPTY","",1);
    assert(bi_scan(root,dst,"游戏","Other","1.0",plan)==0);
    assert(bi_scan(root,dst,"游戏","Vendor","2.0",plan)==0);
    assert(bi_join(p,sizeof p,dst,"A_进度.rms"));put(p,"OLD",3);
    assert(bi_scan(root,dst,"游戏","Vendor","1.0",plan)==2&&plan->conflicts==1);
    /* Missing record file: no staging, no target change. */
    assert(bi_join(q,sizeof q,suite,"ABC.3")&&!remove(q));
    assert(!bi_stage(dst,plan));f=fopen(p,"rb");assert(f&&fgetc(f)=='O');fclose(f);
    put(q,"",0);assert(bi_stage(dst,plan));
    assert(bi_join(pending,sizeof pending,dst,BI_PENDING)&&bi_kind(pending)==2);
    f=fopen(p,"rb");assert(f&&fgetc(f)=='O');fclose(f);
    assert(!bi_stage(dst,plan));
    /* A power-loss/truncated staged store must not replace any existing data. */
    assert(bi_join(q,sizeof q,pending,"Empty.rms"));put(q,"NJRS",4);
    assert(bi_apply(dst)<0);f=fopen(p,"rb");assert(f&&fgetc(f)=='O');fclose(f);
    assert(!remove(q));
    {char source[BI_PATH];assert(bi_join(source,sizeof source,suite,"EMPTY.rms")&&bi_convert(source,q));}
    assert(bi_apply(dst)==2&&bi_apply(dst)==0);
    f=fopen(p,"rb");assert(f);tag(f,"NJRS");assert(get2(f)==1&&get2(f)==0);
    assert(get2(f)==10&&get2(f)==3);
    assert(get2(f)==1&&get2(f)==3&&fgetc(f)=='a'&&fgetc(f)=='b'&&fgetc(f)=='c');
    assert(get2(f)==3&&get2(f)==0&&get2(f)==8&&get2(f)==0);
    tag(f,"NJBG");assert(get4(f)==1&&get4(f)==1&&get2(f)==8&&get2(f)==0&&get4(f)==70000);
    for(unsigned i=0;i<70000;i++)assert(fgetc(f)==0x8c);
    tag(f,"NJMT");assert(get4(f)==1);{uint64_t hi=get4(f);assert((hi<<32| get4(f))==1704067200000ULL);}
    assert(fgetc(f)==EOF&&!fclose(f));
    assert(bi_join(p,sizeof p,dst,"Empty.rms"));f=fopen(p,"rb");assert(f);tag(f,"NJRS");
    assert(get2(f)==1&&get2(f)==0&&get2(f)==1&&get2(f)==0);fclose(f);
    d=opendir(dst);assert(d);
    while((e=readdir(d)))if(!strncmp(e->d_name,".legacy-rms-backup-",19)){
        assert(bi_join(p,sizeof p,dst,e->d_name)&&bi_join(q,sizeof q,p,"A_进度.rms"));
        f=fopen(q,"rb");assert(f&&fgetc(f)=='O'&&fgetc(f)=='L'&&fgetc(f)=='D');fclose(f);found++;
    }
    closedir(d);assert(found==1);
    assert(bi_join(p,sizeof p,suite,"ABC.1"));f=fopen(p,"rb");assert(f&&fgetc(f)=='a');fclose(f);
    /* Ambiguous flattened store names must never overwrite each other. */
    assert(bi_join(p,sizeof p,suite,"DUP.rms"));meta(p,"游戏","Vendor","A_进度","DUP","",1);
    assert(bi_scan(root,dst,"游戏","Vendor","1.0",plan)<0);
    free(plan);free(big);puts("PASS: legacy RMS match, sparse IDs, empty records, overflow, timestamps, staging, backup, missing payload and collision");return 0;
}
