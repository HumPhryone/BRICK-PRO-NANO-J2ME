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
    /* Historical RetroArch directory and alternate manifest names/version:
     * exact match first, unique owner+vendor fallback only, never merge
     * candidates from two distinct roots. */
    {
        char altroot[BI_PATH],altfolder[BI_PATH],a[BI_PATH],b[BI_PATH],c[BI_PATH];
        const char *names[]={"Unknown name","Alternate"};
        assert(bi_join(a,sizeof a,argv[1],"RetroArch")&&!mkdir(a,0700));
        assert(bi_join(b,sizeof b,a,"saves")&&!mkdir(b,0700));
        assert(bi_join(c,sizeof c,b,"freej2me")&&!mkdir(c,0700));
        assert(bi_join(altroot,sizeof altroot,c,"rms")&&!mkdir(altroot,0700));
        assert(bi_join(altfolder,sizeof altfolder,altroot,"alt")&&!mkdir(altfolder,0700));
        assert(bi_join(p,sizeof p,altfolder,"S.rms"));
        meta(p,"Alternate","Vendor","Alt","S","1",2);
        assert(bi_join(p,sizeof p,altfolder,"S.1"));put(p,"x",1);
        assert(bi_discover(root,argv[1],dst,names,2,"Vendor","1.0",plan)==1);
        assert(plan->alternate_name&&!plan->version_mismatch);
        assert(bi_discover(root,argv[1],dst,names,2,"Vendor","2.0",plan)==1);
        assert(plan->alternate_name&&plan->version_mismatch);
        assert(bi_discover(root,argv[1],dst,names,2,"WRONG","2.0",plan)==0);
        assert(bi_join(a,sizeof a,root,"second")&&!mkdir(a,0700));
        assert(bi_join(b,sizeof b,a,"S.rms"));meta(b,"Alternate","Vendor","Alt","S","1",2);
        assert(bi_join(b,sizeof b,a,"S.1"));put(b,"y",1);
        assert(bi_discover(root,argv[1],dst,names,2,"Vendor","1.0",plan)<0);
    }
    /* Device charset regression: both Chinese JSON identities became '?',
     * but the exact suite folder and vendor/suite filename hash survived.
     * Synthetic payloads, not an actual user's saved game. */
    {
        const char *names[]={"中文-名称"};
        char encoded[BI_PATH],folder[BI_PATH],fakedir[BI_PATH],a[BI_PATH];
        const char *base="7bdfeb3208chjvz3jlc3m_";
        const char *broken="?" "?-??"; /* split literal to avoid C99 trigraph */
        assert(bi_suite_dir(names[0],encoded)&&!strcmp(encoded,"7bd59936_5Lit5paHLeWQjeensA"));
        assert(bi_owner_prefix(base,names[0],"厂商"));
        assert(!bi_owner_prefix(base,names[0],"仿商"));
        assert(bi_lossy_identity(broken,names[0])&&bi_lossy_identity("??","厂商"));
        assert(!bi_lossy_identity("?" "?-xx",names[0])&&!bi_lossy_identity("????",names[0]));
        assert(!bi_lossy_identity("??","AB"));
        assert(bi_join(folder,sizeof folder,root,encoded)&&!mkdir(folder,0700));
        assert(bi_join(p,sizeof p,folder,"7bdfeb3208chjvz3jlc3m_.rms"));
        meta(p,broken,"??","progress",base,"1, 3",4);
        assert(bi_join(p,sizeof p,folder,"7bdfeb3208chjvz3jlc3m_.1"));put(p,"save",4);
        assert(bi_join(p,sizeof p,folder,"7bdfeb3208chjvz3jlc3m_.3"));put(p,"data",4);
        /* A matching replacement pattern with the wrong filename hash
         * or the wrong suite directory must not be accepted. */
        assert(bi_join(p,sizeof p,folder,"00000000BAD.rms"));
        meta(p,broken,"??","Other","00000000BAD","",1);
        assert(bi_join(fakedir,sizeof fakedir,root,"7bd59936_fake")&&!mkdir(fakedir,0700));
        assert(bi_join(a,sizeof a,fakedir,"7bdfeb3208chjvz3jlc3m_.rms"));
        meta(a,broken,"??","Other",base,"",1);
        assert(bi_discover(root,NULL,dst,names,1,"仿商","1.0",plan)==0);
        assert(bi_discover(root,NULL,dst,names,1,"厂商","1.0",plan)==1);
        assert(plan->encoding_recovered&&!plan->version_mismatch&&!plan->alternate_name);
        assert(!strcmp(plan->item[0].target,"progress.rms"));
        assert(bi_discover(root,NULL,dst,names,1,"厂商","2.0",plan)==1);
        assert(plan->encoding_recovered&&plan->version_mismatch);
        assert(bi_discover(root,NULL,dst,names,1,"厂商","1.0",plan)==1);
        assert(bi_stage(dst,plan)&&bi_apply(dst)==1);
        assert(bi_join(p,sizeof p,dst,"progress.rms"));
        f=fopen(p,"rb");assert(f);tag(f,"NJRS");
        assert(get2(f)==1&&get2(f)==0&&get2(f)==4&&get2(f)==2);
        assert(get2(f)==1&&get2(f)==4);{char b[4];assert(fread(b,1,4,f)==4&&!memcmp(b,"save",4));}
        assert(get2(f)==3&&get2(f)==4);{char b[4];assert(fread(b,1,4,f)==4&&!memcmp(b,"data",4));}
        tag(f,"NJMT");assert(get4(f)==1);{uint64_t hi=get4(f);assert((hi<<32| get4(f))==1704067200000ULL);}
        assert(fgetc(f)==EOF&&!fclose(f));
    }
    /* Pre-JSON formats: exact FreeJ2ME directory identity, preserved sparse
     * IDs, byte payloads and timestamps, with explicit old-format warning. */
    {
        char enc[BI_PATH],folder[BI_PATH],oldfile[BI_PATH];
        const char *names[]={"Ancient"};
        assert(bi_suite_dir("A",enc)&&!strcmp(enc,"00000041_QQ"));
        assert(bi_suite_dir("Ancient",enc));
        assert(bi_join(folder,sizeof folder,root,enc)&&!mkdir(folder,0700));
        assert(bi_join(oldfile,sizeof oldfile,folder,"Progress"));
        f=fopen(oldfile,"wb");assert(f);
        assert(bi_u2(f,1)&&bi_u2(f,8)&&bi_u2(f,2));
        assert(bi_u2(f,3)&&fwrite("xyz",1,3,f)==3&&bi_u2(f,0));
        assert(bi_u8(f,1704067200000ULL)&&bi_u4(f,2)&&bi_u4(f,6)&&!fclose(f));
        assert(bi_discover(root,NULL,dst,names,1,"Vendor","1.0",plan)==1&&plan->legacy_binary);
        assert(bi_stage(dst,plan)&&bi_apply(dst)==1);
        assert(bi_join(p,sizeof p,dst,"Progress.rms"));
        f=fopen(p,"rb");assert(f);tag(f,"NJRS");
        assert(get2(f)==1&&get2(f)==0&&get2(f)==8&&get2(f)==2);
        assert(get2(f)==2&&get2(f)==3&&fgetc(f)=='x'&&fgetc(f)=='y'&&fgetc(f)=='z');
        assert(get2(f)==6&&get2(f)==0);tag(f,"NJMT");assert(get4(f)==1);
        {uint64_t hi=get4(f);assert((hi<<32| get4(f))==1704067200000ULL);}
        assert(fgetc(f)==EOF&&!fclose(f)&&bi_kind(oldfile)==1);
        assert(bi_join(p,sizeof p,folder,"corrupt"));put(p,"bad",3);
        assert(bi_discover(root,NULL,dst,names,1,"Vendor","1.0",plan)<0);
    }
    /* Ambiguous flattened store names must never overwrite each other. */
    assert(bi_join(p,sizeof p,suite,"DUP.rms"));meta(p,"游戏","Vendor","A_进度","DUP","",1);
    assert(bi_scan(root,dst,"游戏","Vendor","1.0",plan)<0);
    free(plan);free(big);puts("PASS: legacy RMS match, Chinese charset recovery with independent suite/vendor checks, sparse IDs, empty records, overflow, timestamps, staging, backup, missing payload and collision");return 0;
}
