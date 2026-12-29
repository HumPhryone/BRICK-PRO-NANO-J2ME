/* FreeJ2ME-Plus v0.5.1 RMS -> nano_j2me NJRS v1. Read-only source;
 * stage all stores before touching the destination, apply on next launch.
 * Included by the BRICK port, also exercised by a standalone host test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
#if !defined(_WIN32)
#include <dirent.h>
#include <unistd.h>
#include <strings.h>

#define BI_PATH 2200
#define BI_NAME 256
#define BI_MAX_STORES 256
#define BI_MAX_RECORD (1024u * 1024u)
#define BI_MAX_TOTAL (64u * 1024u * 1024u)
#define BI_MAX_META (2u * 1024u * 1024u)
#define BI_PENDING ".legacy-rms-pending"
#define BI_TEMP ".legacy-rms-staging"

/* Only a regular file/directory, never a symlink. */
static int bi_kind(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (S_ISREG(st.st_mode)) return 1;
    if (S_ISDIR(st.st_mode)) return 2;
    return -1;
}
static int bi_join(char *out, size_t cap, const char *a, const char *b)
{
    int n = snprintf(out, cap, "%s/%s", a, b);
    return n > 0 && (size_t)n < cap;
}
static int bi_leaf(const char *s)
{
    return *s && strcmp(s, ".") && strcmp(s, "..") &&
        !strchr(s, '/') && !strchr(s, '\\') && !strchr(s, ':');
}
static int bi_rms_name(const char *s)
{
    size_t n = strlen(s);
    return n > 4 && !strcmp(s+n-4, ".rms");
}
typedef struct {
    char owner[BI_NAME], vendor[BI_NAME], version[BI_NAME];
    char name[BI_NAME], base[BI_NAME];
    uint16_t *ids;
    unsigned count, next;
    uint64_t modified;
    unsigned seen;
} bi_meta;
typedef struct {
    char source[BI_PATH], target[BI_NAME];
} bi_item;
typedef struct {
    bi_item item[BI_MAX_STORES];
    unsigned count, conflicts;
} bi_plan;

static void bi_meta_free(bi_meta *m) { free(m->ids); m->ids = NULL; }
static const char *bi_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}
/* FreeJ2ME emits each value on its own line, enclosed in quotes, with no
 * escaping of embedded backslashes. Read the writer's actual representation
 * (do not interpret record names such as A\\B as JSON escape sequences). */
static int bi_string(const char *p, char *out, size_t cap)
{
    const char *e; size_t n;
    p = bi_ws(p);
    if (*p++ != '"') return 0;
    e = strrchr(p, '"');
    if (!e || (*bi_ws(e+1) && *bi_ws(e+1) != ',')) return 0;
    n = (size_t)(e-p);
    if (n >= cap) return 0;
    memcpy(out,p,n); out[n] = 0; return 1;
}
static int bi_number(const char *p, uint64_t *v, const char **end)
{
    uint64_t x=0; unsigned digit;
    p=bi_ws(p);
    if (*p<'0'||*p>'9') return 0;
    do {
        digit=(unsigned)(*p++-'0');
        if (x>(UINT64_MAX-digit)/10) return 0;
        x=x*10+digit;
    } while (*p>='0'&&*p<='9');
    *v=x; *end=bi_ws(p); return 1;
}
static int bi_ids(const char *p, bi_meta *m)
{
    uint8_t *seen=calloc(65536u,1); uint64_t v; int ok=0;
    if (!seen) return 0;
    m->ids=malloc(65535u*sizeof(*m->ids)); if (!m->ids) goto done;
    p=bi_ws(p); if (*p++!='[') goto done;
    p=bi_ws(p);
    if (*p!=']') for (;;) {
        if (!bi_number(p,&v,&p)||!v||v>=65535u||seen[v]||m->count>=4096u) goto done;
        seen[v]=1; m->ids[m->count++]=(uint16_t)v;
        if (*p==']') break;
        if (*p++!=',') goto done;
    }
    p=bi_ws(p+1); ok=(!*p||*p==',');
done: free(seen); return ok;
}
enum { BI_OWNER=1, BI_VENDOR=2, BI_VERSION=4, BI_STORE=8, BI_BASE=16,
       BI_IDS=32, BI_NEXT=64, BI_MOD=128, BI_ALL=255 };
static int bi_meta_read(const char *path, bi_meta *m)
{
    FILE *f=NULL; char *buf=NULL,*line,*e; long size; int ok=0; unsigned i;
    memset(m,0,sizeof(*m));
    if (bi_kind(path)!=1 || !(f=fopen(path,"rb"))) goto done;
    if (fseek(f,0,SEEK_END)|| (size=ftell(f))<=0 || size>BI_MAX_META ||
        fseek(f,0,SEEK_SET)) goto done;
    buf=malloc((size_t)size+1); if(!buf || fread(buf,1,(size_t)size,f)!=(size_t)size) goto done;
    if(memchr(buf,0,(size_t)size)) goto done;
    buf[size]=0;
    if (*bi_ws(buf)!='{') goto done;
    {char *tail=buf+size;while(tail>buf&&(tail[-1]==' '||tail[-1]=='\n'||tail[-1]=='\r'||tail[-1]=='\t'))--tail;
     if(tail==buf||tail[-1]!='}')goto done;}
    for(line=buf;line && *line;line=e) {
        const char *p,*val,*end; unsigned bit=0; char key[48],*dst=NULL; uint64_t x;
        size_t n; e=strchr(line,'\n'); if(e)*e++=0;
        p=bi_ws(line); if(*p!='"')continue;
        val=strchr(++p,'"'); if(!val)goto done;
        n=(size_t)(val-p); if(n>=sizeof key)continue;
        memcpy(key,p,n);key[n]=0;val=bi_ws(val+1);if(*val++!=':')goto done;
        if(!strcmp(key,"ownerName")){bit=BI_OWNER;dst=m->owner;}
        else if(!strcmp(key,"ownerVendor")){bit=BI_VENDOR;dst=m->vendor;}
        else if(!strcmp(key,"ownerVersion")){bit=BI_VERSION;dst=m->version;}
        else if(!strcmp(key,"recordName")){bit=BI_STORE;dst=m->name;}
        else if(!strcmp(key,"baseName")){bit=BI_BASE;dst=m->base;}
        else if(!strcmp(key,"ids"))bit=BI_IDS;
        else if(!strcmp(key,"compatibleLastId"))bit=BI_NEXT;
        else if(!strcmp(key,"lastModified"))bit=BI_MOD;
        else continue;
        if(m->seen&bit)goto done;
        if(dst){if(!bi_string(val,dst,BI_NAME))goto done;}
        else if(bit==BI_IDS){if(!bi_ids(val,m))goto done;}
        else {
            if(!bi_number(val,&x,&end)||(*end&&*end!=','))goto done;
            if(bit==BI_NEXT){if(x<1||x>=65535u)goto done;m->next=(unsigned)x;}
            else {if(x>INT64_MAX)goto done;m->modified=x;}
        }
        m->seen|=bit;
    }
    if(m->seen!=BI_ALL||!bi_leaf(m->base)||!*m->name)goto done;
    for(i=0;i<m->count;i++)if(m->ids[i]>=m->next)goto done;
    ok=1;
done: if(f)fclose(f);free(buf);if(!ok)bi_meta_free(m);return ok;
}
/* Same store-name normalization as nj_lib_rms.c:rs_path. */
static int bi_target(const char *name,char out[BI_NAME])
{
    size_t n=0; int first=1;
    if(strlen(name)>=128)return 0; /* nj_lib_rms.c uses 128-byte name buffer */
    while(*name) {
        char c=*name++;
        if(c=='/'||c=='\\'){if(first)continue;c='_';}
        if((unsigned char)c<32||strchr(":*?\"<>|",c)||n+5>=BI_NAME)return 0;
        out[n++]=c;first=0;
    }
    if(!n)return 0;
    memcpy(out+n,".rms",5);
    return bi_leaf(out);
}
static int bi_matches(const bi_meta *m,const char *suite,const char *vendor,const char *version)
{
    return !strcmp(m->owner,suite)&&!strcmp(m->vendor,vendor)&&!strcmp(m->version,version);
}
/* Scan the exact FreeJ2ME RMS root. We require owner + vendor + version,
 * and refuse duplicates or a mixture of stores from different suites.
 * No filename-only guessing: old RMS metadata has no JAR hash. */
static int bi_scan(const char *root,const char *dest,const char *suite,
                   const char *vendor,const char *version,bi_plan *plan)
{
    DIR *dirs,*files; struct dirent *d,*f; char folder[BI_PATH],path[BI_PATH],out[BI_PATH];
    unsigned selected=0; int result=0;
    memset(plan,0,sizeof *plan);
    if(!root||bi_kind(root)!=2||!(dirs=opendir(root)))return 0;
    while((d=readdir(dirs))) {
        unsigned start=plan->count; int bad=0,matched=0;
        if(!bi_leaf(d->d_name)||!bi_join(folder,sizeof folder,root,d->d_name)||
           bi_kind(folder)!=2||!(files=opendir(folder)))continue;
        while((f=readdir(files))) {
            bi_meta m; unsigned i; char target[BI_NAME];
            if(!bi_rms_name(f->d_name))continue;
            if(!bi_leaf(f->d_name)||!bi_join(path,sizeof path,folder,f->d_name)||
               !bi_meta_read(path,&m)){bad=1;continue;}
            if(!bi_matches(&m,suite,vendor,version)){bad=1;bi_meta_free(&m);continue;}
            matched=1;
            if(strlen(m.base)+4!=strlen(f->d_name)||strncmp(m.base,f->d_name,strlen(m.base))||
               !bi_target(m.name,target)||plan->count>=BI_MAX_STORES){bad=1;bi_meta_free(&m);continue;}
            for(i=start;i<plan->count;i++)if(!strcasecmp(target,plan->item[i].target))break;
            if(i!=plan->count){bad=1;bi_meta_free(&m);continue;}
            strcpy(plan->item[plan->count].source,path);
            strcpy(plan->item[plan->count++].target,target);
            bi_meta_free(&m);
        }
        closedir(files);
        if(matched){if(bad||selected++){result=-1;goto done;}}
    }
    for(unsigned i=0;i<plan->count;i++){
        int k;
        if(!bi_join(out,sizeof out,dest,plan->item[i].target)||strlen(out)>=320||(k=bi_kind(out))<0||k==2){result=-1;goto done;}
        if(k==1)plan->conflicts++;
    }
    result=(int)plan->count;
done:closedir(dirs);if(result<0)memset(plan,0,sizeof *plan);return result;
}
static int bi_u2(FILE *f,unsigned v){unsigned char b[]={v>>8,v};return fwrite(b,1,2,f)==2;}
static int bi_u4(FILE *f,uint32_t v){return bi_u2(f,v>>16)&&bi_u2(f,v);}
static int bi_u8(FILE *f,uint64_t v){return bi_u4(f,(uint32_t)(v>>32))&&bi_u4(f,(uint32_t)v);}
static int bi_data_path(const char *meta,unsigned id,char *out,size_t cap)
{
    size_t n=strlen(meta);int k;
    if(n<4||n>=cap)return 0;
    memcpy(out,meta,n-4);k=snprintf(out+n-4,cap-n+4,".%u",id);
    return k>0&&(size_t)k<cap-n+4;
}
static int bi_copy_record(FILE *out,const char *path,unsigned size)
{
    FILE *in;unsigned char b[4096]; unsigned n;int ok;
    if(bi_kind(path)!=1||!(in=fopen(path,"rb")))return 0;
    while(size){n=size>sizeof b?sizeof b:size;if(fread(b,1,n,in)!=n||fwrite(b,1,n,out)!=n){fclose(in);return 0;}size-=n;}
    ok=fgetc(in)==EOF&&!ferror(in);fclose(in);return ok;
}
static int bi_convert(const char *src,const char *dst)
{
    bi_meta m; uint32_t *lens=NULL,total=0,big=0; unsigned i; FILE *f=NULL;
    char path[BI_PATH];struct stat st;int ok=0;
    if(!bi_meta_read(src,&m))return 0;
    lens=calloc(m.count?m.count:1,sizeof(*lens));if(!lens)goto done;
    for(i=0;i<m.count;i++){
        if(!bi_data_path(src,m.ids[i],path,sizeof path)||bi_kind(path)!=1||
           stat(path,&st)||st.st_size<0||st.st_size>BI_MAX_RECORD||
           (uint64_t)total+st.st_size>BI_MAX_TOTAL)goto done;
        lens[i]=(uint32_t)st.st_size;total+=lens[i];if(lens[i]>65535u)big++;
    }
    if(big>4096u||bi_kind(dst)!=0||!(f=fopen(dst,"wb")))goto done;
    if(fwrite("NJRS",1,4,f)!=4||!bi_u2(f,1)||!bi_u2(f,0)||
       !bi_u2(f,m.next)||!bi_u2(f,m.count))goto done;
    for(i=0;i<m.count;i++){
        if(!bi_u2(f,m.ids[i])||!bi_u2(f,lens[i]>65535u?0:lens[i]))goto done;
        if(lens[i]<=65535u&&(!bi_data_path(src,m.ids[i],path,sizeof path)||!bi_copy_record(f,path,lens[i])))goto done;
    }
    if(big){
        if(fwrite("NJBG",1,4,f)!=4||!bi_u4(f,1)||!bi_u4(f,big))goto done;
        for(i=0;i<m.count;i++)if(lens[i]>65535u){
            if(!bi_u2(f,m.ids[i])||!bi_u2(f,0)||!bi_u4(f,lens[i])||
               !bi_data_path(src,m.ids[i],path,sizeof path)||!bi_copy_record(f,path,lens[i]))goto done;
        }
    }
    if(fwrite("NJMT",1,4,f)!=4||!bi_u4(f,1)||!bi_u8(f,m.modified)||fflush(f)||fsync(fileno(f)))goto done;
    ok=1;
done:if(f&&fclose(f))ok=0;if(!ok&&f)remove(dst);free(lens);bi_meta_free(&m);return ok;
}
/* Remove only the files this invocation created, never any user data. */
static int bi_stage(const char *dest,const bi_plan *p)
{
    char temp[BI_PATH],pending[BI_PATH],out[BI_PATH];unsigned i=0;int ok=0;
    if(!p->count||!bi_join(temp,sizeof temp,dest,BI_TEMP)||
       !bi_join(pending,sizeof pending,dest,BI_PENDING)||bi_kind(pending)!=0||
       bi_kind(temp)!=0||mkdir(temp,0700))return 0;
    for(;i<p->count;i++){
        if(!bi_join(out,sizeof out,temp,p->item[i].target)||!bi_convert(p->item[i].source,out))goto done;
    }
    if(bi_kind(pending)==0&&rename(temp,pending)==0)return 1;
done:
    while(i)if(bi_join(out,sizeof out,temp,p->item[--i].target))remove(out);
    rmdir(temp);return ok;
}
/* Validate staged data before touching any target. Power loss/truncation
 * cannot silently turn a previously working save into an empty store. */
static int bi_read_num(FILE *f,unsigned n,uint32_t *v){
    int c;*v=0;while(n--){if((c=fgetc(f))==EOF)return 0;*v=(*v<<8)|(unsigned)c;}return 1;
}
static int bi_skip(FILE *f,uint32_t n){
    unsigned char b[4096];while(n){size_t k=n>sizeof b?sizeof b:n;if(fread(b,1,k,f)!=k)return 0;n-=(uint32_t)k;}return 1;
}
static int bi_validate(const char *path){
    FILE *f=fopen(path,"rb");unsigned char *ids=calloc(65536u,1);
    uint32_t ver,res,next,count,id,len,n,i;char tag[4];int ok=0;
    if(!f||!ids)goto done;
    if(fread(tag,1,4,f)!=4||memcmp(tag,"NJRS",4)||!bi_read_num(f,2,&ver)||ver!=1||
       !bi_read_num(f,2,&res)||res||!bi_read_num(f,2,&next)||!next||next>=65535u||
       !bi_read_num(f,2,&count)||count>4096u)goto done;
    for(i=0;i<count;i++){
        if(!bi_read_num(f,2,&id)||!id||id>=next||ids[id]||
           !bi_read_num(f,2,&len)||!bi_skip(f,len))goto done;
        ids[id]=len?1:2;
    }
    if(fread(tag,1,4,f)!=4)goto done;
    if(!memcmp(tag,"NJBG",4)){
        if(!bi_read_num(f,4,&ver)||ver!=1||!bi_read_num(f,4,&n)||!n||n>count)goto done;
        for(i=0;i<n;i++){
            if(!bi_read_num(f,2,&id)||!id||id>=next||ids[id]!=2||
               !bi_read_num(f,2,&res)||res||!bi_read_num(f,4,&len)||
               len<=65535u||len>BI_MAX_RECORD||!bi_skip(f,len))goto done;
            ids[id]=3;
        }
        if(fread(tag,1,4,f)!=4)goto done;
    }
    if(memcmp(tag,"NJMT",4)||!bi_read_num(f,4,&ver)||ver!=1||
       !bi_skip(f,8)||fgetc(f)!=EOF||ferror(f))goto done;
    ok=1;
done:if(f)fclose(f);free(ids);return ok;
}
/* Supply pending files only before the MIDlet thread starts. Backups are
 * separate from the RMS root so listRecordStores never exposes them. */
static int bi_apply(const char *dest)
{
    char pending[BI_PATH],backup[BI_PATH],p[BI_PATH],q[BI_PATH],r[BI_PATH],name[64];
    char (*names)[BI_NAME]=NULL; unsigned char old[BI_MAX_STORES]={0};
    DIR *dir=NULL;struct dirent *e;unsigned count=0,i=0,j,attempt;int result=-1;
    if(!bi_join(pending,sizeof pending,dest,BI_PENDING))return -1;
    if(bi_kind(pending)==0)return 0;
    if(bi_kind(pending)!=2||!(dir=opendir(pending)))return -1;
    names=calloc(BI_MAX_STORES,sizeof *names);if(!names)goto done;
    while((e=readdir(dir))){
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        if(!bi_leaf(e->d_name)||!bi_rms_name(e->d_name)||strlen(e->d_name)>=BI_NAME||
           count>=BI_MAX_STORES||!bi_join(p,sizeof p,pending,e->d_name)||bi_kind(p)!=1||!bi_validate(p)||
           !bi_join(q,sizeof q,dest,e->d_name))goto done;
        for(j=0;j<count;j++)if(!strcasecmp(names[j],e->d_name))goto done;
        {int k=bi_kind(q);if(k!=0&&k!=1)goto done;old[count]=(unsigned char)k;}
        strcpy(names[count++],e->d_name);
    }
    closedir(dir);dir=NULL;if(!count)goto done;
    for(attempt=0;attempt<100;attempt++){
        snprintf(name,sizeof name,".legacy-rms-backup-%lld-%u",(long long)time(NULL),attempt);
        if(!bi_join(backup,sizeof backup,dest,name))goto done;
        if(bi_kind(backup)==0&&mkdir(backup,0700)==0)break;
    }
    if(attempt==100)goto done;
    for(i=0;i<count;i++){
        if(!bi_join(p,sizeof p,pending,names[i])||!bi_join(q,sizeof q,dest,names[i])||
           !bi_join(r,sizeof r,backup,names[i]))goto rollback;
        if(old[i]&&rename(q,r))goto rollback;
        if(rename(p,q)){
            if(old[i])rename(r,q);
            goto rollback;
        }
    }
    rmdir(pending);result=(int)count;goto done;
rollback:
    while(i){--i;
        if(bi_join(p,sizeof p,pending,names[i])&&bi_join(q,sizeof q,dest,names[i])&&
           bi_join(r,sizeof r,backup,names[i])){
            if(rename(q,p)==0&&old[i])rename(r,q);
        }
    }
done:if(dir)closedir(dir);free(names);return result;
}
#else
/* Legacy path layout is only present on the Linux handheld. */
static int bi_apply(const char *dest){(void)dest;return 0;}
#endif
